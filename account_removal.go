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
	all_logs  string            // the folder of all accounts' logs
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
 * A folder skipped: this account's logs, when looking for the files the others link too. Whether
 * all was read is told: what is not may link any file.
 */
func find_log_links(root string, skip string, media *log_links, documents *log_links) (count int, bytes uint64, complete bool) {
	complete = true
	unread := func(path string, err error) {
		// one gone meanwhile links nothing
		if !os.IsNotExist(err) {
			fmt.Fprintf(os.Stderr, "whatsmeow: %s could not be read: %v\n", path, err)
			complete = false
		}
	}
	filepath.WalkDir(root, func(path string, entry fs.DirEntry, err error) error {
		if err != nil {
			unread(path, err)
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
			unread(path, read_err)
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
	return count, bytes, complete
}

func new_log_links() *log_links {
	return &log_links{hashes: map[string]bool{}, paths: map[string]bool{}}
}

/*
 * The files the logs of the other accounts link, by path or by hash, by their paths; nil if not
 * all of those logs could be read.
 */
func files_of_others(all_logs string, logs string) map[string]bool {
	files := map[string]bool{}
	if all_logs == "" {
		return files
	}
	links := new_log_links()
	if _, _, complete := find_log_links(all_logs, logs, links, links); !complete {
		return nil
	}
	for path := range links.paths {
		files[path] = true
	}
	for hash := range links.hashes {
		if path := downloaded_media.path_of(hash); path != "" {
			files[filepath.Clean(path)] = true
		}
	}
	return files
}

/*
 * The files of the folder of downloads these links give, with their sizes, but those the other
 * accounts' logs link too.
 */
func linked_files(links *log_links, others map[string]bool) map[string]uint64 {
	files := map[string]uint64{}
	add := func(path string) {
		path = filepath.Clean(path)
		if !downloaded_media.in_cache(path) || others[path] {
			return
		}
		if info, err := os.Stat(path); err == nil && info.Mode().IsRegular() {
			files[path] = uint64(info.Size())
		}
	}
	for hash := range links.hashes {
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

// how long the database may take to tell or forget what is stored
const stored_wait = 5 * time.Second

/*
 * Does something with each of the plug-in's own tables which the account's database has, all of
 * it or nothing.
 */
func (plan *removed_account) in_tables(do func(tx *sql.Tx, table string) error) error {
	db, _, err := open_database(plan.address, plan.user_dir, plan.username, waLog.Noop)
	if err != nil {
		return err
	}
	defer db.Close()
	ctx, cancel := context.WithTimeout(context.Background(), stored_wait)
	defer cancel()
	tx, err := db.BeginTx(ctx, nil)
	if err != nil {
		return err
	}
	defer tx.Rollback()
	has_table := `SELECT COUNT(*) FROM sqlite_master WHERE type = 'table' AND name = $1`
	if strings.HasPrefix(plan.address, "postgres:") {
		has_table = `SELECT COUNT(*) FROM information_schema.tables WHERE table_schema = ANY (current_schemas(false)) AND table_name = $1`
	}
	for _, table := range []string{"gowhatsapp_reactions", "gowhatsapp_messages"} {
		found := 0
		if err := tx.QueryRow(has_table, table).Scan(&found); err != nil {
			return err
		}
		if found == 0 {
			continue
		}
		if err := do(tx, table); err != nil {
			return err
		}
	}
	return tx.Commit()
}

// the files the messages and reactions are kept in, where there is no table for them
func (plan *removed_account) stored_files() []string {
	return []string{filepath.Join(plan.user_dir, plan.username+".json"), filepath.Join(plan.user_dir, plan.username+"-reactions.json")}
}

// whether messages or reactions of the account are stored, logged or not; also if that cannot be told
func (plan *removed_account) has_stored() bool {
	for _, path := range plan.stored_files() {
		// none is written as "null" or "[]"
		if info, err := os.Stat(path); err == nil && info.Size() > 4 {
			return true
		}
	}
	stored := 0
	err := plan.in_tables(func(tx *sql.Tx, table string) error {
		count := 0
		err := tx.QueryRow(`SELECT COUNT(*) FROM `+table+` WHERE account = $1`, plan.username).Scan(&count)
		stored += count
		return err
	})
	return err != nil || stored > 0
}

func (plan *removed_account) forget_stored() error {
	err := plan.in_tables(func(tx *sql.Tx, table string) error {
		_, err := tx.Exec(`DELETE FROM `+table+` WHERE account = $1`, plan.username)
		return err
	})
	for _, path := range plan.stored_files() {
		if remove_err := os.Remove(path); remove_err != nil && !os.IsNotExist(remove_err) && err == nil {
			err = remove_err
		}
	}
	return err
}

/*
 * Tells what is kept of the account: the counts of files are -1 if it is not known which of them
 * the other accounts' logs show, and none of them is offered then.
 */
//export gowhatsapp_go_account_removed
func gowhatsapp_go_account_removed(purple_user_dir *C.char, username *C.char, credentials *C.char, address *C.char, logs *C.char, all_logs *C.char,
	log_count *C.int, log_bytes *C.longlong, stored *C.int, media_count *C.int, media_bytes *C.longlong, document_count *C.int, document_bytes *C.longlong) C.int {
	user_dir := C.GoString(purple_user_dir)
	name := C.GoString(username)
	plan := &removed_account{user_dir: user_dir, username: name, address: C.GoString(address), logs: C.GoString(logs), all_logs: C.GoString(all_logs)}
	if plan.has_stored() {
		*stored = 1
	}
	go log_out_removed(user_dir, name, C.GoString(credentials), plan.address)
	downloaded_media.set_paths(user_dir)
	media, documents := new_log_links(), new_log_links()
	if plan.logs != "" {
		count, bytes, _ := find_log_links(plan.logs, "", media, documents)
		if count == 0 {
			plan.logs = ""
		}
		*log_count, *log_bytes = C.int(count), C.longlong(bytes)
	}
	*media_count, *document_count = 0, 0
	if plan.logs != "" {
		if others := files_of_others(plan.all_logs, plan.logs); others != nil {
			plan.media = linked_files(media, others)
			plan.documents = linked_files(documents, others)
			// a file linked as either is one
			for path := range plan.media {
				delete(plan.documents, path)
			}
			*media_count, *media_bytes = C.int(len(plan.media)), C.longlong(total_size(plan.media))
			*document_count, *document_bytes = C.int(len(plan.documents)), C.longlong(total_size(plan.documents))
		} else {
			*media_count, *document_count = -1, -1
		}
	}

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
	return C.CString(strings.Join(plan.wipe(logs != 0, media != 0, documents != 0), "\n"))
}

func (plan *removed_account) wipe(logs bool, media bool, documents bool) []string {
	done := []string{}
	failed, shared := 0, 0
	var others map[string]bool
	if (media && len(plan.media) > 0) || (documents && len(plan.documents) > 0) {
		// asked anew: the question may have been left open for long, the other accounts going on
		if others = files_of_others(plan.all_logs, plan.logs); others == nil {
			done = append(done, "None of the files was deleted: another account's logs could not be read, and may show them.")
			media, documents = false, false
		}
	}
	remove_files := func(files map[string]uint64, one string, many string) {
		count := 0
		for path := range files {
			if others[path] {
				shared++
				continue
			}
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
	if logs && plan.logs != "" {
		if err := os.RemoveAll(plan.logs); err != nil {
			done = append(done, fmt.Sprintf("The logs were not all deleted: %v", err))
		} else {
			done = append(done, "The logs deleted.")
		}
	}
	if logs {
		// the messages and reactions stored with them, which point into them
		if err := plan.forget_stored(); err != nil {
			done = append(done, fmt.Sprintf("The messages and reactions stored were not all deleted: %v", err))
		} else if plan.logs == "" {
			done = append(done, "The messages and reactions stored deleted.")
		}
	}
	if media {
		remove_files(plan.media, "picture, video or voice message", "pictures, videos and voice messages")
	}
	if documents {
		remove_files(plan.documents, "document or other file", "documents and other files")
	}
	if shared > 0 {
		done = append(done, fmt.Sprintf("%d kept: another account's logs show them now.", shared))
	}
	if failed > 0 {
		done = append(done, fmt.Sprintf("%d could not be deleted.", failed))
	}
	return done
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
	still_linked := func(reason string) {
		tell(fmt.Sprintf("%s could not be logged out of WhatsApp (%s). To unlink the device, remove it in the phone app's \"Linked devices\".", username, reason))
	}
	creds := strings.Split(credentials, "|")
	if len(creds) != 2 {
		return // never linked
	}
	jid, err := parseJID(creds[0])
	if err != nil {
		return
	}
	db, container, err := open_database(address, user_dir, username, waLog.Noop)
	if err != nil {
		still_linked(err.Error())
		return
	}
	defer db.Close()
	ctx, cancel := context.WithTimeout(context.Background(), logout_wait)
	defer cancel()
	device, err := container.GetDevice(ctx, jid)
	if err != nil {
		still_linked(err.Error())
		return
	}
	if device == nil {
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
		still_linked(reason)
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
	if err != nil {
		return nil, nil, fmt.Errorf("Database driver %s is unable to establish connection to %s due to %v.", dialect, address, err)
	}
	if max_open_conns > 0 {
		db.SetMaxOpenConns(max_open_conns)
	}
	container := sqlstore.NewWithDB(db, dialect, dbLog)
	return db, container, nil
}
