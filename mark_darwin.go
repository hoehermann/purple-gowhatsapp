package main

import (
	"fmt"
	"time"

	"golang.org/x/sys/unix"
)

// mark_downloaded quarantines a file, as browsers and Mail do: Gatekeeper asks before opening
// such a program, or refuses it
func mark_downloaded(path string, origin string) {
	unix.Setxattr(path, "com.apple.quarantine", []byte(fmt.Sprintf("0081;%08x;Pidgin;", time.Now().Unix())), 0)
}
