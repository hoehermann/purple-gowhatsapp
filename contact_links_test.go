package main

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
	"unicode/utf8"
)

func TestTruncateUTF8(t *testing.T) {
	long := strings.Repeat("ї", 200) // 400 bytes
	got := truncate_utf8(long, 255)
	if len(got) > 255 || !utf8.ValidString(got) || len(got) != 254 {
		t.Errorf("truncate_utf8 gave %d bytes, valid %v", len(got), utf8.ValidString(got))
	}
	if truncate_utf8("short", 255) != "short" {
		t.Errorf("a short name was changed")
	}
}

// A vCard told again is one file; another under the same name is another file, the first left as it is
func TestSaveVcard(t *testing.T) {
	directory := t.TempDir()
	long := strings.Repeat("ї", 200)
	for _, c := range []struct{ name, card, file string }{
		{"Слива", "one", "Слива ID-1.vcf"},
		{"Слива", "one", "Слива ID-1.vcf"},
		{"Слива", "two", "Слива ID-1 (2).vcf"},
		{"Слива", "three", "Слива ID-1 (3).vcf"},
		{"Слива", "two", "Слива ID-1 (2).vcf"},
		{long, "one", strings.Repeat("ї", 123) + " ID-1.vcf"},
		{long, "two", strings.Repeat("ї", 121) + " ID-1 (2).vcf"},
	} {
		path, err := save_vcard(directory, c.name, " ID-1", []byte(c.card))
		if err != nil || filepath.Base(path) != c.file {
			t.Errorf("%s %s saved as %q, %v", c.name, c.card, filepath.Base(path), err)
			continue
		}
		if saved, _ := os.ReadFile(path); string(saved) != c.card {
			t.Errorf("%s has %q", c.file, saved)
		}
	}
	if saved, _ := os.ReadFile(filepath.Join(directory, "Слива ID-1.vcf")); string(saved) != "one" {
		t.Errorf("the first card changed: %q", saved)
	}
	if _, err := save_vcard(filepath.Join(directory, "none"), "a", "b", nil); err == nil {
		t.Errorf("saved where there is no directory")
	}
}
