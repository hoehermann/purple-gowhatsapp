//go:build windows

package main

import (
	"io/fs"
	"syscall"
	"time"
)

// accessed is when the file was last read, or, unknown, written
func accessed(info fs.FileInfo) time.Time {
	if data, ok := info.Sys().(*syscall.Win32FileAttributeData); ok {
		return time.Unix(0, data.LastAccessTime.Nanoseconds())
	}
	return info.ModTime()
}
