package main

import (
	"encoding/binary"
	"image"
	"image/color"
	"math"
	"testing"
)

func test_box(kind string, content []byte) []byte {
	box := binary.BigEndian.AppendUint32(nil, uint32(8+len(content)))
	return append(append(box, kind...), content...)
}

func test_movie(version byte, timescale uint32, duration uint64) []byte {
	header := []byte{version, 0, 0, 0}
	if version == 1 {
		header = append(header, make([]byte, 16)...)
		header = binary.BigEndian.AppendUint32(header, timescale)
		header = binary.BigEndian.AppendUint64(header, duration)
	} else {
		header = append(header, make([]byte, 8)...)
		header = binary.BigEndian.AppendUint32(header, timescale)
		header = binary.BigEndian.AppendUint32(header, uint32(duration))
	}
	return test_box("moov", test_box("mvhd", header))
}

func TestVideoLength(t *testing.T) {
	for _, test := range []struct {
		version   byte
		timescale uint32
		duration  uint64
		want      uint32
	}{
		{0, 1000, 1499, 1},
		{0, 1000, 1500, 2},
		{0, 0, 1500, 0},
		{1, 2, 2*math.MaxUint32 - 1, math.MaxUint32},
		{1, 2, 2*math.MaxUint32 + 1, 0}, // rounded up, it does not fit
		{1, 1, math.MaxUint64, 0},
		{1, math.MaxUint32, math.MaxUint64, 0},
	} {
		if got, _, _ := video_info(test_movie(test.version, test.timescale, test.duration)); got != test.want {
			t.Errorf("%d/%d: %d, not %d", test.duration, test.timescale, got, test.want)
		}
	}
}

// long and thin: every part of it is in its place
func TestShrinkLong(t *testing.T) {
	const long = 1000000
	picture := image.NewGray(image.Rect(0, 0, long, 1))
	for x := long / 2; x < long; x++ {
		picture.Pix[x] = 255
	}
	small := shrink(picture, 100)
	if size := small.Bounds().Size(); size != image.Pt(100, 1) {
		t.Fatalf("size %v", size)
	}
	for x := 0; x < 100; x++ {
		want := uint8(0)
		if x >= 50 {
			want = 255
		}
		if got := color.GrayModel.Convert(small.At(x, 0)).(color.Gray).Y; got != want {
			t.Errorf("at %d: %d, not %d", x, got, want)
		}
	}
	// beyond what an int of 32 bits holds
	if got := scale(99, 50000000, 100); got != 49500000 {
		t.Errorf("scaled to %d", got)
	}
}
