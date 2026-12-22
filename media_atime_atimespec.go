//go:build freebsd || darwin || netbsd || dragonfly

package main

import (
	"io/fs"
	"syscall"
	"time"
)

// accessed is when the file was last read, or, unknown, written
func accessed(info fs.FileInfo) time.Time {
	if stat, ok := info.Sys().(*syscall.Stat_t); ok {
		return time.Unix(int64(stat.Atimespec.Sec), int64(stat.Atimespec.Nsec))
	}
	return info.ModTime()
}
