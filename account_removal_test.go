package main

import (
	"os"
	"path/filepath"
	"testing"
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
	count, _ := find_log_links(ours, "", media, documents)
	if count != 1 {
		t.Errorf("log files: %d", count)
	}
	others_media, others_documents := new_log_links(), new_log_links()
	find_log_links(logs, ours, others_media, others_documents)
	found_media := linked_files(media, others_media, others_documents)
	found_documents := linked_files(documents, others_media, others_documents)
	if len(found_media) != 1 || found_media[photo] != 4 {
		t.Errorf("media: %v", found_media)
	}
	if len(found_documents) != 1 || found_documents[document] != 4 {
		t.Errorf("documents: %v", found_documents)
	}
}
