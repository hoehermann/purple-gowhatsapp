package main

/*
#include "constants.h"
*/
import "C"

import (
	"bytes"
	"context"
	"encoding/binary"
	"image"
	_ "image/gif"
	"image/jpeg"
	_ "image/png"
	"math"
	"mime"
	"net/url"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"time"
)

/*
 * What a file sent shows before it is downloaded: a small JPEG picture of it, as WhatsApp's own
 * apps send with pictures, videos and documents. Made by the desktop's thumbnailers, if there is
 * one for the file's type (freedesktop.org's thumbnail specification), as file managers make
 * theirs: of a picture, a video's frame, a document's first page; a picture's made here otherwise.
 */

// previews are sent unless the account says not to: the sizes are, either way
func (handler *Handler) sends_previews() bool {
	return purple_get_bool(handler.account, C.GOWHATSAPP_SEND_PREVIEWS_OPTION, true)
}

// the longer side of a preview, in pixels
const preview_size = 100

// a picture of more pixels gets no preview made here: decoding it would take 4 bytes for each
const preview_max_pixels = 50 * 1000 * 1000

// a thumbnailer taking longer is given up on
const thumbnailer_timeout = 10 * time.Second

// a JPEG of the picture, no larger than preview_size either way, and its size
func preview_of_image(picture image.Image) ([]byte, uint32, uint32) {
	small := shrink(picture, preview_size)
	var out bytes.Buffer
	if jpeg.Encode(&out, small, &jpeg.Options{Quality: 75}) != nil {
		return nil, 0, 0
	}
	bounds := small.Bounds()
	return out.Bytes(), uint32(bounds.Dx()), uint32(bounds.Dy())
}

// a picture's preview: by the desktop's thumbnailer, as for any file, or else made here
func preview_of_picture(data []byte, mimetype string) []byte {
	preview, _, _ := preview_by_thumbnailer(data, mimetype, "picture")
	if preview == nil {
		preview, _, _ = preview_of_made(data)
	}
	return preview
}

// a picture's preview, made of it here, unless it is too large to decode
func preview_of_made(data []byte) ([]byte, uint32, uint32) {
	config, _, err := image.DecodeConfig(bytes.NewReader(data))
	if err != nil || config.Width <= 0 || config.Height <= 0 || int64(config.Width)*int64(config.Height) > preview_max_pixels {
		return nil, 0, 0
	}
	picture, _, err := image.Decode(bytes.NewReader(data))
	if err != nil {
		return nil, 0, 0
	}
	return preview_of_image(picture)
}

// n*size/of, whose product is more than an int of 32 bits holds, for a picture long and thin
func scale(n int, size int, of int) int {
	return int(int64(n) * int64(size) / int64(of))
}

// each pixel the average of those it stands for: no larger than size either way, never enlarged
func shrink(picture image.Image, size int) image.Image {
	bounds := picture.Bounds()
	w, h := bounds.Dx(), bounds.Dy()
	if w <= size && h <= size || w == 0 || h == 0 {
		return picture
	}
	nw, nh := size, size
	if w > h {
		nh = max(1, scale(h, size, w))
	} else {
		nw = max(1, scale(w, size, h))
	}
	small := image.NewRGBA(image.Rect(0, 0, nw, nh))
	for y := 0; y < nh; y++ {
		y0, y1 := bounds.Min.Y+scale(y, h, nh), bounds.Min.Y+max(scale(y+1, h, nh), scale(y, h, nh)+1)
		for x := 0; x < nw; x++ {
			x0, x1 := bounds.Min.X+scale(x, w, nw), bounds.Min.X+max(scale(x+1, w, nw), scale(x, w, nw)+1)
			var r, g, b, a, n uint64
			for sy := y0; sy < y1; sy++ {
				for sx := x0; sx < x1; sx++ {
					pr, pg, pb, pa := picture.At(sx, sy).RGBA()
					r, g, b, a, n = r+uint64(pr), g+uint64(pg), b+uint64(pb), a+uint64(pa), n+1
				}
			}
			i := small.PixOffset(x, y)
			small.Pix[i], small.Pix[i+1], small.Pix[i+2], small.Pix[i+3] = uint8(r/n>>8), uint8(g/n>>8), uint8(b/n>>8), uint8(a/n>>8)
		}
	}
	return small
}

// the type a file's thumbnailer is found by: by its name's extension, where its content says little
func preview_mimetype(detected string, filename string) string {
	detected, _, _ = strings.Cut(detected, ";")
	switch detected {
	case "application/octet-stream", "application/zip", "text/plain", "text/xml":
		if byname := mime.TypeByExtension(filepath.Ext(filename)); byname != "" {
			byname, _, _ = strings.Cut(byname, ";")
			return byname
		}
	}
	return detected
}

// the folders thumbnailers are described in: the user's first, then the system's
func thumbnailer_directories() []string {
	home := os.Getenv("XDG_DATA_HOME")
	if home == "" {
		home = filepath.Join(os.Getenv("HOME"), ".local", "share")
	}
	dirs := os.Getenv("XDG_DATA_DIRS")
	if dirs == "" {
		dirs = "/usr/local/share:/usr/share"
	}
	directories := []string{filepath.Join(home, "thumbnailers")}
	for _, dir := range filepath.SplitList(dirs) {
		directories = append(directories, filepath.Join(dir, "thumbnailers"))
	}
	return directories
}

// the command of the first thumbnailer for the type, whose program is there too
func find_thumbnailer(mimetype string) string {
	for _, directory := range thumbnailer_directories() {
		entries, err := os.ReadDir(directory)
		if err != nil {
			continue
		}
		for _, entry := range entries {
			if !strings.HasSuffix(entry.Name(), ".thumbnailer") {
				continue
			}
			text, err := os.ReadFile(filepath.Join(directory, entry.Name()))
			if err != nil {
				continue
			}
			var command, try string
			types := []string{}
			for _, line := range strings.Split(string(text), "\n") {
				key, value, found := strings.Cut(line, "=")
				if !found {
					continue
				}
				switch strings.TrimSpace(key) {
				case "Exec":
					command = strings.TrimSpace(value)
				case "TryExec":
					try = strings.TrimSpace(value)
				case "MimeType":
					types = strings.Split(strings.TrimSpace(value), ";")
				}
			}
			if command == "" {
				continue
			}
			// the program run, if it is not named to try
			if try == "" {
				if argv := thumbnailer_argv(command, "", "", preview_size); len(argv) > 0 {
					try = argv[0]
				}
			}
			if _, err := exec.LookPath(try); try == "" || err != nil {
				continue
			}
			for _, t := range types {
				if t == mimetype {
					return command
				}
			}
		}
	}
	return ""
}

// a thumbnailer's command split into its words, as desktop entries quote them, its codes filled in
func thumbnailer_argv(command string, input string, output string, size int) []string {
	var argv []string
	var word strings.Builder
	inword, quoted := false, false
	for i := 0; i < len(command); i++ {
		c := command[i]
		switch {
		case c == '"':
			quoted, inword = !quoted, true
		case c == '\\' && quoted && i+1 < len(command):
			i++
			word.WriteByte(command[i])
		case (c == ' ' || c == '\t') && !quoted:
			if inword {
				argv = append(argv, word.String())
				word.Reset()
				inword = false
			}
		case c == '%' && i+1 < len(command):
			i++
			inword = true
			switch command[i] {
			case 'i':
				word.WriteString(input)
			case 'u':
				word.WriteString((&url.URL{Scheme: "file", Path: input}).String())
			case 'o':
				word.WriteString(output)
			case 's':
				word.WriteString(strconv.Itoa(size))
			case '%':
				word.WriteByte('%')
			}
		default:
			word.WriteByte(c)
			inword = true
		}
	}
	if inword {
		argv = append(argv, word.String())
	}
	return argv
}

// a file's preview, by a thumbnailer of its type, if there is one
func preview_by_thumbnailer(data []byte, mimetype string, filename string) ([]byte, uint32, uint32) {
	command := find_thumbnailer(mimetype)
	if command == "" {
		return nil, 0, 0
	}
	directory, err := os.MkdirTemp("", "gowhatsapp-preview-")
	if err != nil {
		return nil, 0, 0
	}
	defer os.RemoveAll(directory)
	// under its own extension, which some thumbnailers go by
	input := filepath.Join(directory, "file"+filepath.Ext(filename))
	output := filepath.Join(directory, "preview.png")
	if os.WriteFile(input, data, 0600) != nil {
		return nil, 0, 0
	}
	argv := thumbnailer_argv(command, input, output, preview_size)
	if len(argv) == 0 {
		return nil, 0, 0
	}
	ctx, cancel := context.WithTimeout(context.Background(), thumbnailer_timeout)
	defer cancel()
	if exec.CommandContext(ctx, argv[0], argv[1:]...).Run() != nil {
		return nil, 0, 0
	}
	made, err := os.ReadFile(output)
	if err != nil {
		return nil, 0, 0
	}
	return preview_of_made(made)
}

/*
 * A video's length in seconds and its picture's size, from its header (ISO base media: MP4 and
 * QuickTime): the movie header's duration and time scale, and the size in the header of its first
 * video track. Both headers come in version 0 and 1, the latter with 64-bit times.
 */
func video_info(data []byte) (seconds uint32, width uint32, height uint32) {
	moov := mp4_box(data, "moov")
	if moov == nil {
		return 0, 0, 0
	}
	if mvhd := mp4_box(moov, "mvhd"); len(mvhd) >= 4 {
		var timescale uint32
		var duration uint64
		if mvhd[0] == 1 && len(mvhd) >= 32 {
			timescale, duration = binary.BigEndian.Uint32(mvhd[20:]), binary.BigEndian.Uint64(mvhd[24:])
		} else if mvhd[0] == 0 && len(mvhd) >= 20 {
			timescale, duration = binary.BigEndian.Uint32(mvhd[12:]), uint64(binary.BigEndian.Uint32(mvhd[16:]))
		}
		if timescale > 0 {
			whole, rest := duration/uint64(timescale), duration%uint64(timescale)
			if rest >= uint64(timescale)-rest {
				whole++
			}
			// one that does not fit is not known
			if whole <= math.MaxUint32 {
				seconds = uint32(whole)
			}
		}
	}
	for rest := moov; ; {
		var trak []byte
		trak, rest = mp4_next_box(rest, "trak")
		if trak == nil {
			break
		}
		hdlr := mp4_box(mp4_box(trak, "mdia"), "hdlr")
		if len(hdlr) < 12 || string(hdlr[8:12]) != "vide" {
			continue
		}
		tkhd := mp4_box(trak, "tkhd")
		// past the times, IDs and duration: reserved 8, layer 2, group 2, volume 2, reserved 2, matrix 36
		offset := 4 + 20 + 52
		if len(tkhd) > 0 && tkhd[0] == 1 {
			offset = 4 + 32 + 52
		}
		if len(tkhd) >= offset+8 {
			// fixed-point 16.16
			width, height = binary.BigEndian.Uint32(tkhd[offset:])>>16, binary.BigEndian.Uint32(tkhd[offset+4:])>>16
		}
		break
	}
	return seconds, width, height
}

// the content of the first box of the type among the boxes in data, or nil
func mp4_box(data []byte, kind string) []byte {
	box, _ := mp4_next_box(data, kind)
	return box
}

// the content of the first box of the type among the boxes in data, and the boxes after it
func mp4_next_box(data []byte, kind string) ([]byte, []byte) {
	for len(data) >= 8 {
		size, header := uint64(binary.BigEndian.Uint32(data)), uint64(8)
		switch size {
		case 0: // to the end
			size = uint64(len(data))
		case 1: // 64-bit size
			if len(data) < 16 {
				return nil, nil
			}
			size, header = binary.BigEndian.Uint64(data[8:]), 16
		}
		if size < header || size > uint64(len(data)) {
			return nil, nil
		}
		if string(data[4:8]) == kind {
			return data[header:size], data[size:]
		}
		data = data[size:]
	}
	return nil, nil
}
