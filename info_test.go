package main

import (
	"bytes"
	"image"
	"image/color"
	"image/png"
	"net/http"
	"net/http/httptest"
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

// the picture is asked of the account's proxy, not of its site
func TestInfoHttpClient(t *testing.T) {
	asked := ""
	proxy := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		asked = r.URL.String()
	}))
	defer proxy.Close()
	client, err := info_http_client(proxy.URL)
	if err != nil {
		t.Fatal(err)
	}
	resp, err := client.Get("http://picture.invalid/a.jpg")
	if err != nil {
		t.Fatal(err)
	}
	resp.Body.Close()
	if asked != "http://picture.invalid/a.jpg" {
		t.Errorf("the proxy was asked for %q", asked)
	}
	if client, err := info_http_client(""); err != nil || client.Transport != nil {
		t.Errorf("no proxy: %v, %v", client, err)
	}
	if _, err := info_http_client("socks5://user:%zz@host:1080"); err == nil {
		t.Error("a proxy not understood: the picture would be asked for without it")
	}
}
