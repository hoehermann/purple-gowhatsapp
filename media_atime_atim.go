//go:build linux || openbsd || solaris || illumos || aix

package main

import (
	"io/fs"
	"syscall"
	"time"
)

// accessed is when the file was last read, or, unknown, written
func accessed(info fs.FileInfo) time.Time {
	if stat, ok := info.Sys().(*syscall.Stat_t); ok {
		return time.Unix(int64(stat.Atim.Sec), int64(stat.Atim.Nsec))
	}
	return info.ModTime()
}
