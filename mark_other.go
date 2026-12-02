//go:build !windows && !darwin && !linux && !freebsd

package main

// mark_downloaded would say where a file came from, where the system keeps such marks
func mark_downloaded(path string, origin string) {
}
