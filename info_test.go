package main

import (
	"bytes"
	"image"
	"image/color"
	"image/png"
	"testing"
)

func test_picture(t *testing.T, width int, height int) []byte {
	picture := image.NewRGBA(image.Rect(0, 0, width, height))
	for y := 0; y < height; y++ {
		for x := 0; x < width; x++ {
			picture.Set(x, y, color.RGBA{uint8(x), uint8(y), 128, 255})
		}
	}
	var b bytes.Buffer
	if err := png.Encode(&b, picture); err != nil {
		t.Fatal(err)
	}
	return b.Bytes()
}

func TestScaledPicture(t *testing.T) {
	for _, c := range []struct{ width, height, scaled_width, scaled_height int }{
		{640, 640, 320, 320},
		{1280, 960, 320, 240},
		{480, 960, 160, 320},
		{2000, 3, 320, 1},
	} {
		scaled := scaled_picture(test_picture(t, c.width, c.height), info_picture_size)
		config, format, err := image.DecodeConfig(bytes.NewReader(scaled))
		if err != nil {
			t.Fatalf("%dx%d: %v", c.width, c.height, err)
		}
		if format != "jpeg" || config.Width != c.scaled_width || config.Height != c.scaled_height {
			t.Errorf("%dx%d: got %s %dx%d, want jpeg %dx%d", c.width, c.height, format, config.Width, config.Height, c.scaled_width, c.scaled_height)
		}
	}
	// small enough: as it was
	small := test_picture(t, 100, 50)
	if !bytes.Equal(scaled_picture(small, info_picture_size), small) {
		t.Error("a small picture was changed")
	}
	if scaled_picture([]byte("not a picture"), info_picture_size) != nil {
		t.Error("not a picture, yet something came back")
	}
}

func TestInfoLines(t *testing.T) {
	var info info_lines
	info.text("Address", "Floor 1\nBuilding B\t<2>")
	info.text("Empty", "")
	info.add("Link", "<a href=\"x\">x</a>")
	want := []string{"Address\tFloor 1<br>Building B &lt;2&gt;", "Link\t<a href=\"x\">x</a>"}
	if len(info.lines) != len(want) {
		t.Fatalf("got %q", info.lines)
	}
	for i := range want {
		if info.lines[i] != want[i] {
			t.Errorf("line %d: got %q, want %q", i, info.lines[i], want[i])
		}
	}
}
