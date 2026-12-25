//go:build !(linux || openbsd || solaris || illumos || aix || freebsd || darwin || netbsd || dragonfly || windows)

package main

import (
	"io/fs"
	"time"
)

// accessed is when the file was last written, where the time it was read is not to be had
func accessed(info fs.FileInfo) time.Time {
	return info.ModTime()
}
