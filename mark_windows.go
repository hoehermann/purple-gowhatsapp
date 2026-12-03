package main

import "os"

// mark_downloaded marks a file as come from the Internet, as browsers do: Explorer, SmartScreen
// and Office warn of such a file, or refuse it, by this "Mark of the Web"
func mark_downloaded(path string, origin string) {
	os.WriteFile(path+":Zone.Identifier", []byte("[ZoneTransfer]\r\nZoneId=3\r\n"), 0644)
}
