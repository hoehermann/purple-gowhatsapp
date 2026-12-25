package main

/*
void gowhatsapp_account_logout_done(char *text);
*/
import "C"

import (
	"context"
	"database/sql"
	"fmt"
	"io/fs"
	"net/url"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"sync"
	"time"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/store/sqlstore"
	"go.mau.fi/whatsmeow/types/events"
	waLog "go.mau.fi/whatsmeow/util/log"
)

/*
 * An account deleted in Pidgin (see glue/account_removal.c): logged out of WhatsApp, and what is
 * kept of it here found, for the user to delete or keep, nothing deleted unasked: its logs, with
 * the rows of the plug-in's tables that point into them, and the files of its chats in the folder
 * of downloads, found by their links in its logs (by their hash, as the index of downloads has
 * them, or by their path), unless another account's logs link them too.
 */
type removed_account struct {
	user_dir  string
	username  string
	address   string            // of the database, for the rows of the plug-in's tables
	logs      string            // the folder of the account's logs, "" if none
	media     map[string]uint64 // pictures, videos and voice messages: their sizes, by path
	documents map[string]uint64 // the other files
}

var removed_accounts = struct {
	sync.Mutex
	next  int
	plans map[int]*removed_account
}{plans: map[int]*removed_account{}}

var (
	// whatsmeow://<account>/<chat>/<message id>/<variant>/<sha256>/<file name>, and the link's
	// text, starting with the medium's type, or with a document's name, then its type
	media_link = regexp.MustCompile(`href="whatsmeow://([^/"]*)/[^/"]*/[^/"]*/[^/"]*/([0-9a-fA-F]*)/[^"]*"[^>]*>([^<]*)`)
	// a file's link, as upstream logs them
	file_link = regexp.MustCompile(`href="(file:[^"]*)"`)
)

var (
	pictured_extensions = map[string]bool{"jpg": true, "jpeg": true, "png": true, "gif": true, "webp": true, "heic": true, "mp4": true, "webm": true, "mov": true, "3gp": true, "mkv": true}
	heard_extensions    = map[string]bool{"ogg": true, "oga": true, "opus": true, "m4a": true, "mp3": true, "aac": true, "wav": true, "flac": true}
)

// a picture, video or voice message, by its link's text: the type is first ("image/jpeg, 4 kB")
func is_media_text(text string) bool {
	return strings.HasPrefix(text, "image/") || strings.HasPrefix(text, "video/") || strings.HasPrefix(text, "audio/")
}

func is_media_path(path string) bool {
	extension := strings.ToLower(strings.TrimPrefix(filepath.Ext(path), "."))
	return pictured_extensions[extension] || heard_extensions[extension]
}

// the path a file: link gives, "" if none
func file_link_path(link string) string {
	parsed, err := url.Parse(link)
	if err != nil || parsed.Scheme != "file" {
		return ""
	}
	return filepath.Clean(parsed.Path)
}

type log_links struct {
	hashes map[string]bool // by the hash, in lower case: a picture, video or voice message
	paths  map[string]bool
}

/*
 * The files the logs under a folder link: by their hash, or their path, each as a medium or not.
 * A folder skipped: another account's logs, when looking for the files this one's alone link.
 */
func find_log_links(root string, skip string, media *log_links, documents *log_links) (count int, bytes uint64) {
	filepath.WalkDir(root, func(path string, entry fs.DirEntry, err error) error {
		if err != nil {
			return nil
		}
		if entry.IsDir() {
			if skip != "" && path == skip {
				return filepath.SkipDir
			}
			return nil
		}
		if info, info_err := entry.Info(); info_err == nil {
			count++
			bytes += uint64(info.Size())
		}
		data, read_err := os.ReadFile(path)
		if read_err != nil {
			return nil
		}
		text := string(data)
		for _, match := range media_link.FindAllStringSubmatch(text, -1) {
			if match[2] == "" {
				continue
			}
			links := documents
			if is_media_text(match[3]) {
				links = media
			}
			links.hashes[strings.ToLower(match[2])] = true
		}
		for _, match := range file_link.FindAllStringSubmatch(text, -1) {
			if file := file_link_path(match[1]); file != "" {
				links := documents
				if is_media_path(file) {
					links = media
				}
				links.paths[file] = true
			}
		}
		return nil
	})
	return count, bytes
}

func new_log_links() *log_links {
	return &log_links{hashes: map[string]bool{}, paths: map[string]bool{}}
}

/*
 * The files of the folder of downloads these links give, with their sizes, but those the other
 * accounts' logs link too.
 */
func linked_files(links *log_links, others_media *log_links, others_documents *log_links) map[string]uint64 {
	files := map[string]uint64{}
	add := func(path string) {
		if !downloaded_media.in_cache(path) || others_media.paths[path] || others_documents.paths[path] {
			return
		}
		if info, err := os.Stat(path); err == nil && info.Mode().IsRegular() {
			files[path] = uint64(info.Size())
		}
	}
	for hash := range links.hashes {
		if others_media.hashes[hash] || others_documents.hashes[hash] {
			continue
		}
		if path := downloaded_media.path_of(hash); path != "" {
			add(path)
		}
	}
	for path := range links.paths {
		add(path)
	}
	return files
}

func total_size(files map[string]uint64) uint64 {
	total := uint64(0)
	for _, size := range files {
		total += size
	}
	return total
}

//export gowhatsapp_go_account_removed
func gowhatsapp_go_account_removed(purple_user_dir *C.char, username *C.char, credentials *C.char, address *C.char, logs *C.char, all_logs *C.char,
	log_count *C.int, log_bytes *C.longlong, media_count *C.int, media_bytes *C.longlong, document_count *C.int, document_bytes *C.longlong) C.int {
	user_dir := C.GoString(purple_user_dir)
	name := C.GoString(username)
	go log_out_removed(user_dir, name, C.GoString(credentials), C.GoString(address))

	plan := &removed_account{user_dir: user_dir, username: name, address: C.GoString(address), logs: C.GoString(logs)}
	downloaded_media.set_paths(user_dir)
	media, documents := new_log_links(), new_log_links()
	if plan.logs != "" {
		count, bytes := find_log_links(plan.logs, "", media, documents)
		if count == 0 {
			plan.logs = ""
		}
		*log_count, *log_bytes = C.int(count), C.longlong(bytes)
	}
	others_media, others_documents := new_log_links(), new_log_links()
	if root := C.GoString(all_logs); root != "" && plan.logs != "" {
		find_log_links(root, plan.logs, others_media, others_documents)
	}
	plan.media = linked_files(media, others_media, others_documents)
	plan.documents = linked_files(documents, others_media, others_documents)
	// a file linked as either is one
	for path := range plan.media {
		delete(plan.documents, path)
	}
	*media_count, *media_bytes = C.int(len(plan.media)), C.longlong(total_size(plan.media))
	*document_count, *document_bytes = C.int(len(plan.documents)), C.longlong(total_size(plan.documents))

	removed_accounts.Lock()
	defer removed_accounts.Unlock()
	removed_accounts.next++
	removed_accounts.plans[removed_accounts.next] = plan
	return C.int(removed_accounts.next)
}

/*
 * The user's choice: what is chosen deleted. Answered "keep", nothing is. What was deleted is said,
 * for the user to see; the caller frees it.
 */
//export gowhatsapp_go_wipe_account
func gowhatsapp_go_wipe_account(token C.int, logs C.int, media C.int, documents C.int) *C.char {
	removed_accounts.Lock()
	plan := removed_accounts.plans[int(token)]
	delete(removed_accounts.plans, int(token))
	removed_accounts.Unlock()
	if plan == nil {
		return C.CString("")
	}
	done := []string{}
	failed := 0
	remove_files := func(files map[string]uint64, one string, many string) {
		count := 0
		for path := range files {
			if err := os.Remove(path); err == nil || os.IsNotExist(err) {
				count++
			} else {
				failed++
			}
		}
		what := many
		if count == 1 {
			what = one
		}
		done = append(done, fmt.Sprintf("%d %s deleted.", count, what))
	}
	if logs != 0 && plan.logs != "" {
		if err := os.RemoveAll(plan.logs); err != nil {
			done = append(done, fmt.Sprintf("The logs were not all deleted: %v", err))
		} else {
			done = append(done, "The logs deleted.")
		}
		// the messages and reactions stored with them, which point into them
		if db, _, err := open_database(plan.address, plan.user_dir, plan.username, waLog.Noop); err == nil {
			db.Exec(`DELETE FROM gowhatsapp_reactions WHERE account = $1`, plan.username)
			db.Exec(`DELETE FROM gowhatsapp_messages WHERE account = $1`, plan.username)
			db.Close()
		}
		os.Remove(filepath.Join(plan.user_dir, plan.username+".json"))
		os.Remove(filepath.Join(plan.user_dir, plan.username+"-reactions.json"))
	}
	if media != 0 {
		remove_files(plan.media, "picture, video or voice message", "pictures, videos and voice messages")
	}
	if documents != 0 {
		remove_files(plan.documents, "document or other file", "documents and other files")
	}
	if failed > 0 {
		done = append(done, fmt.Sprintf("%d could not be deleted.", failed))
	}
	return C.CString(strings.Join(done, "\n"))
}

// how long a logout may take, connecting first
const logout_wait = 30 * time.Second

/*
 * Logged out of WhatsApp, as the account's "Logout" does, but with a connection of its own, the
 * account's being closed: the device is no longer linked, and whatsmeow takes its session, of no
 * more use, out of the database. Not reached, the session is left, and the phone still lists the
 * device, for the user to unlink.
 */
func log_out_removed(user_dir string, username string, credentials string, address string) {
	tell := func(text string) {
		C.gowhatsapp_account_logout_done(C.CString(text))
	}
	db, container, err := open_database(address, user_dir, username, waLog.Noop)
	if err != nil {
		tell(fmt.Sprintf("%s was not logged out of WhatsApp: %v", username, err))
		return
	}
	defer db.Close()

	creds := strings.Split(credentials, "|")
	if len(creds) != 2 {
		return // never linked
	}
	jid, err := parseJID(creds[0])
	if err != nil {
		return
	}
	ctx, cancel := context.WithTimeout(context.Background(), logout_wait)
	defer cancel()
	device, err := container.GetDevice(ctx, jid)
	if err != nil || device == nil {
		return // not in the database: logged out already
	}
	client := whatsmeow.NewClient(device, waLog.Noop)
	connected := make(chan struct{}, 1)
	client.AddEventHandler(func(evt interface{}) {
		if _, ok := evt.(*events.Connected); ok {
			select {
			case connected <- struct{}{}:
			default:
			}
		}
	})
	not_logged_out := func(reason string) {
		client.Disconnect()
		tell(fmt.Sprintf("%s could not be logged out of WhatsApp (%s). To unlink the device, remove it in the phone app's \"Linked devices\".", username, reason))
	}
	if err := client.Connect(); err != nil {
		not_logged_out(err.Error())
		return
	}
	select {
	case <-connected:
	case <-ctx.Done():
		not_logged_out("no connection")
		return
	}
	if err := client.Logout(ctx); err != nil {
		not_logged_out(err.Error())
		return
	}
	client.Disconnect()
	tell(fmt.Sprintf("%s was logged out of WhatsApp: the phone no longer lists this device.", username))
}

/*
 * The database of the sessions and of the plug-in's own tables, at the address the account's
 * setting gives ($purple_user_dir and $username replaced), as login opens it.
 */
func open_database(address string, purple_user_dir string, username string, dbLog waLog.Logger) (*sql.DB, *sqlstore.Container, error) {
	address = strings.Replace(address, "$purple_user_dir", purple_user_dir, -1)
	address = strings.Replace(address, "$username", username, -1)
	address = strings.Replace(address, "_foreign_keys=on", "_pragma=foreign_keys(1)", -1) // backwards compatibility with github.com/mattn/go-sqlite3 URI variant
	dialect := "sqlite"                                                                   // see https://pkg.go.dev/modernc.org/sqlite#hdr-Connecting_to_a_database
	max_open_conns := 1
	if strings.HasPrefix(address, "postgres:") {
		dialect = "postgres"
		max_open_conns = 0
		address = strings.Replace(address, "postgres:", "", -1)
		// } else if strings.HasPrefix(address, "mysql:") {
		// dialect = "mysql"
		// max_open_conns = 0
		// address = strings.Replace(address, "mysql:", "", -1)
		// disabled until https://github.com/tulir/whatsmeow/pull/48 has been merged
	} else {
		// nothing else, see https://github.com/tulir/whatsmeow/blob/b078a9e/store/sqlstore/container.go#L34
		// and https://github.com/tulir/whatsmeow/blob/4ea4925/mdtest/main.go#L44
	}

	dbLog.Infof("%s connecting to %s", dialect, address)
	db, err := sql.Open(dialect, address)
	if max_open_conns > 0 {
		db.SetMaxOpenConns(max_open_conns)
	}
	if err != nil {
		return nil, nil, fmt.Errorf("Database driver %s is unable to establish connection to %s due to %v.", dialect, address, err)
	}
	container := sqlstore.NewWithDB(db, dialect, dbLog)
	return db, container, nil
}
