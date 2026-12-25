package main

import (
	"bytes"
	"encoding/binary"
	"hash/crc32"
	"image"
	"testing"
)

// a picture of few bytes declaring many pixels is not decoded
func TestPictureTooBig(t *testing.T) {
	data := test_picture(t, 640, 640)
	// width and height, in PNG's first chunk, with its checksum
	copy(data[16:], []byte{0, 0, 0x40, 0, 0, 0, 0x40, 0})
	binary.BigEndian.PutUint32(data[29:], crc32.ChecksumIEEE(data[12:29]))
	if config, _, err := image.DecodeConfig(bytes.NewReader(data)); err != nil || config.Width != 16384 {
		t.Fatalf("no picture to test with: %v, %v", config, err)
	}
	if scaled_picture(data, info_picture_size) != nil {
		t.Error("decoded")
	}
}

func TestInfoRequests(t *testing.T) {
	account := new(PurpleAccount)
	earlier, now := &Handler{account: account}, &Handler{account: account}
	first := new_info_request(earlier, "1")
	if take_info_request(now, account, "1", first) {
		t.Error("shown to the next connection")
	}
	first = new_info_request(now, "1")
	second := new_info_request(now, "1")
	other := new_info_request(now, "2")
	if take_info_request(now, account, "1", first) {
		t.Error("the earlier answer is shown")
	}
	if !take_info_request(now, account, "1", second) || !take_info_request(now, account, "2", other) {
		t.Error("an answer awaited is not shown")
	}
	if take_info_request(now, account, "1", second) {
		t.Error("an answer is shown twice")
	}
	if len(info_requests) != 0 {
		t.Errorf("%d requests left", len(info_requests))
	}
}
