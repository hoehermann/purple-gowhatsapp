package main

import "golang.org/x/sys/unix"

// mark_downloaded says where a file came from, as freedesktop.org's common extended attributes
// have it (and Chromium, for one, writes them); nothing heeds them yet
func mark_downloaded(path string, origin string) {
	if origin != "" {
		unix.Setxattr(path, "user.xdg.origin.url", []byte(origin), 0)
	}
	unix.Setxattr(path, "user.xdg.publisher", []byte(mark_publisher), 0)
}
