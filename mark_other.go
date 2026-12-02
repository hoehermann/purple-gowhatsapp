//go:build !windows && !darwin && !linux && !freebsd && !netbsd

package main

// mark_downloaded would say where a file came from, where the system keeps such marks:
// golang.org/x/sys has Setxattr for none of the others (see mark_xdg.go)
func mark_downloaded(path string, origin string) {
}
