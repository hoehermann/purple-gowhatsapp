package main

import (
	"unsafe"

	"golang.org/x/sys/unix"
)

// mark_downloaded says where a file came from, as freedesktop.org's common extended attributes
// have it, in FreeBSD's user namespace; nothing heeds them yet
func mark_downloaded(path string, origin string) {
	set := func(name string, value string) {
		data := []byte(value)
		if len(data) > 0 {
			unix.ExtattrSetFile(path, unix.EXTATTR_NAMESPACE_USER, name, uintptr(unsafe.Pointer(&data[0])), len(data))
		}
	}
	set("xdg.origin.url", origin)
	set("xdg.publisher", mark_publisher)
}
