package main

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	waLog "go.mau.fi/whatsmeow/util/log"
)

// the files an account's logs alone link, in the folder of downloads, sorted as media or not
func TestRemovedAccountFiles(t *testing.T) {
	dir := t.TempDir()
	downloaded_media = media_index{}
	downloaded_media.set_paths(dir)
	cache := filepath.Join(dir, "whatsapp-media")
	write := func(path string, text string) {
		os.MkdirAll(filepath.Dir(path), 0o700)
		if err := os.WriteFile(path, []byte(text), 0o600); err != nil {
			t.Fatal(err)
		}
	}
	photo := filepath.Join(cache, "A", "photo.jpg")
	shared := filepath.Join(cache, "B", "shared.jpg")
	document := filepath.Join(cache, "A", "report.pdf")
	outside := filepath.Join(dir, "elsewhere", "kept.pdf")
	for _, path := range []string{photo, shared, document, outside} {
		write(path, "data")
	}
	write(filepath.Join(dir, "whatsmeow-media.index"),
		"aa11\t4\t"+photo+"\n"+
			"bb22\t4\t"+shared+"\n")
	logs := filepath.Join(dir, "logs", "whatsapp")
	ours := filepath.Join(logs, "123")
	write(filepath.Join(ours, "x@s.whatsapp.net", "1.html"),
		`<a href="whatsmeow://123/x/ID1/original/AA11/photo.jpg">image/jpeg, 4 B</a>`+
			`<a href="whatsmeow://123/x/ID2/original/bb22/shared.jpg">image/jpeg, 4 B</a>`+
			`<a href="file://`+document+`">report.pdf</a>`+
			`<a href="file://`+outside+`">kept.pdf</a>`)
	write(filepath.Join(logs, "456", "y@s.whatsapp.net", "1.html"),
		`<a href="whatsmeow://456/y/ID3/original/bb22/shared.jpg">image/jpeg, 4 B</a>`)

	media, documents := new_log_links(), new_log_links()
	count, _, complete := find_log_links(ours, "", media, documents)
	if count != 1 || !complete {
		t.Errorf("log files: %d", count)
	}
	others := files_of_others(logs, ours)
	found_media := linked_files(media, others)
	found_documents := linked_files(documents, others)
	if len(found_media) != 1 || found_media[photo] != 4 {
		t.Errorf("media: %v", found_media)
	}
	if len(found_documents) != 1 || found_documents[document] != 4 {
		t.Errorf("documents: %v", found_documents)
	}
}

// two accounts' logs in a folder of downloads: ours, and another's, with what the other's says
func removed_account_for_test(t *testing.T, ours string, theirs string) (*removed_account, string, func(string, string)) {
	dir := t.TempDir()
	downloaded_media = media_index{}
	downloaded_media.set_paths(dir)
	write := func(path string, text string) {
		path = filepath.Join(dir, path)
		os.MkdirAll(filepath.Dir(path), 0o700)
		if err := os.WriteFile(path, []byte(text), 0o600); err != nil {
			t.Fatal(err)
		}
	}
	photo := filepath.Join(dir, "whatsapp-media", "A", "photo.jpg")
	write("whatsapp-media/A/photo.jpg", "data")
	write("whatsmeow-media.index", "aa11\t4\t"+photo+"\n")
	replace := func(text string) string { return strings.ReplaceAll(text, "PHOTO", photo) }
	if ours != "" {
		write("logs/123/x/1.html", replace(ours))
	}
	write("logs/456/y/1.html", replace(theirs))
	return &removed_account{user_dir: dir, username: "123", address: "file:" + filepath.Join(dir, "test.db"),
		logs: filepath.Join(dir, "logs", "123"), all_logs: filepath.Join(dir, "logs")}, photo, write
}

const (
	by_path = `<a href="file://PHOTO">photo.jpg</a>`
	by_hash = `<a href="whatsmeow://456/y/ID3/original/AA11/photo.jpg">image/jpeg, 4 B</a>`
)

func (plan *removed_account) find_media() bool {
	media, documents := new_log_links(), new_log_links()
	find_log_links(plan.logs, "", media, documents)
	others := files_of_others(plan.all_logs, plan.logs)
	plan.media = linked_files(media, others)
	return others != nil
}

// a file one account's logs have by its path and another's by its hash is of both
func TestRemovedAccountSharedOtherwise(t *testing.T) {
	for _, logs := range [][2]string{{by_path, by_hash}, {by_hash, by_path}, {by_hash, by_hash}, {by_path, by_path}} {
		plan, _, _ := removed_account_for_test(t, logs[0], logs[1])
		if !plan.find_media() || len(plan.media) != 0 {
			t.Errorf("%v: offered %v", logs, plan.media)
		}
	}
	plan, photo, _ := removed_account_for_test(t, by_hash, "nothing")
	if !plan.find_media() || plan.media[photo] != 4 {
		t.Errorf("not offered: %v", plan.media)
	}
}

// what the others' logs show is not known if one cannot be read
func TestRemovedAccountOthersUnreadable(t *testing.T) {
	if os.Getuid() == 0 {
		t.Skip("root reads all")
	}
	for _, unreadable := range []string{"logs/456/y/1.html", "logs/456/y"} {
		plan, photo, _ := removed_account_for_test(t, by_path, by_path)
		if !plan.find_media() {
			t.Fatal("not read")
		}
		plan.media = map[string]uint64{photo: 4}
		path := filepath.Join(plan.user_dir, unreadable)
		os.Chmod(path, 0)
		if files_of_others(plan.all_logs, plan.logs) != nil {
			t.Errorf("%s: taken as read", unreadable)
		}
		said := strings.Join(plan.wipe(false, true, true), "\n")
		os.Chmod(path, 0o700)
		if _, err := os.Stat(photo); err != nil || !strings.HasPrefix(said, "None of the files was deleted") {
			t.Errorf("%s: %v, said %q", unreadable, err, said)
		}
	}
}

// a file another account's logs came to show while the user was being asked
func TestRemovedAccountSharedSince(t *testing.T) {
	plan, photo, write := removed_account_for_test(t, by_path, "nothing")
	if !plan.find_media() || len(plan.media) != 1 {
		t.Fatal("not offered")
	}
	write("logs/456/y/2.html", by_hash)
	said := strings.Join(plan.wipe(true, true, false), "\n")
	if _, err := os.Stat(photo); err != nil || !strings.Contains(said, "1 kept") {
		t.Errorf("%v, said %q", err, said)
	}
	if _, err := os.Stat(plan.logs); !os.IsNotExist(err) {
		t.Error("the logs left")
	}
	os.Remove(filepath.Join(plan.all_logs, "456", "y", "2.html"))
	plan.wipe(false, true, false)
	if _, err := os.Stat(photo); !os.IsNotExist(err) {
		t.Error("the file left")
	}
}

// the messages and reactions stored: told of and deleted with no logs too, a failure said
func TestRemovedAccountStored(t *testing.T) {
	plan, _, write := removed_account_for_test(t, "", "nothing")
	if plan.has_stored() {
		t.Error("something with no tables and no files")
	}
	write("123.json", "null")
	if plan.has_stored() {
		t.Error("something in an empty cache")
	}
	write("123.json", `[{"ID": "A"}]`)
	if !plan.has_stored() {
		t.Error("the file not seen")
	}
	db, _, err := open_database(plan.address, plan.user_dir, plan.username, waLog.Noop)
	if err != nil {
		t.Fatal(err)
	}
	defer db.Close()
	do := func(query string) {
		if _, err := db.Exec(query); err != nil {
			t.Fatal(query, err)
		}
	}
	rows := func(account string) (count int) {
		db.QueryRow(`SELECT COUNT(*) FROM gowhatsapp_messages WHERE account = $1`, account).Scan(&count)
		return count
	}
	do(`CREATE TABLE gowhatsapp_messages (account TEXT, id TEXT)`)
	do(`INSERT INTO gowhatsapp_messages VALUES ('123', 'A'), ('456', 'B')`)
	plan.logs = ""
	os.Remove(filepath.Join(plan.user_dir, "123.json"))
	if !plan.has_stored() {
		t.Error("the row not seen")
	}
	do(`CREATE TRIGGER refuse BEFORE DELETE ON gowhatsapp_messages BEGIN SELECT RAISE(ABORT, 'refused'); END`)
	if said := strings.Join(plan.wipe(true, false, false), "\n"); !strings.Contains(said, "not all deleted") || !strings.Contains(said, "refused") {
		t.Errorf("a failure: said %q", said)
	}
	do(`DROP TRIGGER refuse`)
	if said := strings.Join(plan.wipe(true, false, false), "\n"); said != "The messages and reactions stored deleted." || rows("123") != 0 || rows("456") != 1 {
		t.Errorf("said %q, left %d, the other's %d", said, rows("123"), rows("456"))
	}
	if plan.has_stored() {
		t.Error("something left")
	}
}
