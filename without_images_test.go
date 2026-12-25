package main

import "testing"

// An edit refused for a picture tells all of its text, also what comes after the picture
func TestWithoutImages(t *testing.T) {
	in := `?edit ID before <IMG ID="7"> after &lt;img&gt; <b>bold</b><img id="8"/>`
	text, images, err := decompose_html(without_images(in))
	if want := "?edit ID before  after <img> bold"; err != nil || len(images) != 0 || text != want {
		t.Errorf("got %q, %v, %v; want %q", text, images, err, want)
	}
}
