package main

/*
#include "bridge.h"
*/
import "C"

import (
	"bufio"
	"bytes"
	"context"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"image"
	"image/draw"
	_ "image/gif"
	_ "image/jpeg"
	_ "image/png"
	"io"
	"io/fs"
	"mime"
	"net/http"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"time"
	"unicode"
	"unicode/utf8"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/proto/waE2E"
)

/*
 * Media of received messages are fetched only when the purple part asks for them:
 * at once if the conversation downloads media automatically, else when a link or
 * a stand-in picture is clicked. A message's media are remembered here until then.
 */

// the keys of a message's variants, as the purple part names them in its requests
const (
	media_variant_original   = "o" // the file as sent
	media_variant_processed  = "v" // followed by the index of one of a video's other encodings
	media_variant_associated = "a" // followed by the id of a message of its own carrying another form of the medium
	media_variant_cover      = "c" // a bigger cover of a video or document than the one in the message, kept in memory only
)

type media_variant struct {
	key         string
	label       string // what the link to it says
	direct_path string
	sha256      []byte
	enc_sha256  []byte
	length      uint64
	extension   string // put into the name of the file, before the dot
	// a medium sent as a message of its own has keys of its own
	downloadable whatsmeow.DownloadableMessage
	// what its sender says it is
	mimetype string
	// how its name does not fit that, said before it is downloaded
	note string
}

/*
 * A cover uploaded apart from the medium: bigger than the thumbnail the message carries.
 * whatsmeow downloads such thumbnails for link previews only; the keys of others are made
 * from labels of their own, as other WhatsApp libraries (Baileys) have them.
 */
type media_cover struct {
	direct_path string
	sha256      []byte
	enc_sha256  []byte
	media_type  whatsmeow.MediaType
	mms_type    string
}

func video_cover(vm *waE2E.VideoMessage) *media_cover {
	if vm.GetThumbnailDirectPath() == "" {
		return nil
	}
	return &media_cover{vm.GetThumbnailDirectPath(), vm.GetThumbnailSHA256(), vm.GetThumbnailEncSHA256(), "WhatsApp Video Thumbnail Keys", "thumbnail-video"}
}

func document_cover(dm *waE2E.DocumentMessage) *media_cover {
	if dm.GetThumbnailDirectPath() == "" {
		return nil
	}
	return &media_cover{dm.GetThumbnailDirectPath(), dm.GetThumbnailSHA256(), dm.GetThumbnailEncSHA256(), "WhatsApp Document Thumbnail Keys", "thumbnail-document"}
}

// fetch_cover downloads the cover and decodes it into pixels
func (handler *Handler) fetch_cover(chat string, id string) ([]byte, int, int, error) {
	entry := handler.media.get(chat, id)
	if entry == nil || entry.cover == nil {
		return nil, 0, 0, errors.New("This message has no cover to download.")
	}
	cover := entry.cover
	media_key, enc_sha256 := entry.media_key, cover.enc_sha256
	if enc_sha256 == nil || bytes.Equal(enc_sha256, cover.sha256) {
		// not encrypted, as whatsmeow tells it
		media_key, enc_sha256 = nil, nil
	}
	// downloaded to a file, not into memory, whatever its size: only its header is read before its size is known
	file, err := os.CreateTemp("", "gowhatsapp-cover-*")
	if err != nil {
		return nil, 0, 0, err
	}
	defer os.Remove(file.Name())
	defer file.Close()
	err = handler.client.DownloadMediaWithPathToFile(context.TODO(), cover.direct_path, enc_sha256, cover.sha256, media_key, cover.media_type, cover.mms_type, false, file)
	if err != nil {
		return nil, 0, 0, err
	}
	if _, err = file.Seek(0, io.SeekStart); err != nil {
		return nil, 0, 0, err
	}
	return thumbnail_pixels_from(file)
}

type media_entry struct {
	media_key  []byte
	media_type whatsmeow.MediaType
	sender     string // only the medium's own sender may give it in other forms
	original   whatsmeow.DownloadableMessage
	cover      *media_cover // nil if there is none to download
	variants   []media_variant
	local_path string // where the medium is saved, as the front-end says
}

// so many media are remembered for each account before the oldest are forgotten
const media_entries_max = 2000

// so many forms of one medium are taken; messages with more are shown as messages of their own
const media_variants_max = 31

type media_store struct {
	mutex    sync.Mutex
	entries  map[string]*media_entry
	order    []string
	fetching map[string]bool
}

func media_entry_key(chat string, id string) string {
	return chat + "/" + id
}

func (store *media_store) put(chat string, id string, entry *media_entry) {
	store.mutex.Lock()
	defer store.mutex.Unlock()
	if store.entries == nil {
		// fetches begun before, as of a link from the log, are not forgotten
		store.entries = make(map[string]*media_entry)
	}
	key := media_entry_key(chat, id)
	if _, ok := store.entries[key]; !ok {
		store.order = append(store.order, key)
	}
	store.entries[key] = entry
	for len(store.order) > media_entries_max {
		delete(store.entries, store.order[0])
		store.order = store.order[1:]
	}
}

func (store *media_store) get(chat string, id string) *media_entry {
	store.mutex.Lock()
	defer store.mutex.Unlock()
	return store.entries[media_entry_key(chat, id)]
}

// set_path remembers where the medium is saved, for links followed when the front-end no longer says it
func (store *media_store) set_path(chat string, id string, path string) {
	store.mutex.Lock()
	defer store.mutex.Unlock()
	if entry := store.entries[media_entry_key(chat, id)]; entry != nil {
		entry.local_path = path
	}
}

// variant gives a copy of one of the message's variants, as fetches run while others are added, and where the medium is saved
func (store *media_store) variant(chat string, id string, key string) (media_variant, string, bool) {
	store.mutex.Lock()
	defer store.mutex.Unlock()
	if entry := store.entries[media_entry_key(chat, id)]; entry != nil {
		for _, variant := range entry.variants {
			if variant.key == key {
				return variant, entry.local_path, true
			}
		}
	}
	return media_variant{}, "", false
}

// add_variant adds a form the message's medium came in later; false if the message is not known, or not the sender's
func (store *media_store) add_variant(chat string, id string, sender string, variant media_variant) bool {
	store.mutex.Lock()
	defer store.mutex.Unlock()
	entry := store.entries[media_entry_key(chat, id)]
	if entry == nil || entry.sender != sender {
		return false
	}
	for i := range entry.variants {
		if entry.variants[i].key == variant.key {
			entry.variants[i] = variant
			return true
		}
	}
	if len(entry.variants) >= media_variants_max {
		return false
	}
	entry.variants = append(entry.variants, variant)
	return true
}

// start_fetch tells whether this variant is not being fetched already, and marks it so
func (store *media_store) start_fetch(key string) bool {
	store.mutex.Lock()
	defer store.mutex.Unlock()
	if store.fetching == nil {
		store.fetching = make(map[string]bool)
	}
	if store.fetching[key] {
		return false
	}
	store.fetching[key] = true
	return true
}

func (store *media_store) end_fetch(key string) {
	store.mutex.Lock()
	defer store.mutex.Unlock()
	delete(store.fetching, key)
}

/*
 * The index of files downloaded, of every kind, by their SHA-256, shared by all accounts:
 * a file already here, wherever it went, is not downloaded again.
 * One line per file: the hash in hex, the size and the path, separated by tabs.
 *
 * The plug-in's own directory, whatsapp-media in purple's, is its cache: a file there is
 * taken off once it has not been opened for the days the accounts say (media-cache-days, the
 * most any account says; 0 for ever), by its access time, and its line with it. Each time the
 * plug-in finds one here its times are set, so that this holds where access times are not kept.
 * The user may take files off there too: the index forgets them at the next pruning. Files the
 * file-naming template puts elsewhere are the user's: found here, but never taken off.
 */
type indexed_file struct {
	length uint64
	path   string
}

type media_index struct {
	mutex  sync.Mutex
	path   string
	cache  string
	loaded bool
	files  map[string]indexed_file
	days   map[*PurpleAccount]int // how long each account would have files kept
}

var downloaded_media media_index

var media_pruning sync.Once

func (index *media_index) set_directory(purple_user_dir string, account *PurpleAccount, days int) {
	index.mutex.Lock()
	index.path = filepath.Join(purple_user_dir, "whatsmeow-media.index")
	index.cache = filepath.Join(purple_user_dir, "whatsapp-media")
	if index.days == nil {
		index.days = map[*PurpleAccount]int{}
	}
	index.days[account] = days
	index.mutex.Unlock()
	// once for all accounts, at the first login and daily after
	media_pruning.Do(func() {
		go func() {
			for {
				index.prune()
				time.Sleep(24 * time.Hour)
			}
		}()
	})
}

// set_paths sets where the index and the cache are, with no account logged in yet
func (index *media_index) set_paths(purple_user_dir string) {
	index.mutex.Lock()
	defer index.mutex.Unlock()
	if index.path == "" {
		index.path = filepath.Join(purple_user_dir, "whatsmeow-media.index")
		index.cache = filepath.Join(purple_user_dir, "whatsapp-media")
	}
}

// path_of gives where the file with this hash was downloaded, "" if it was not, unchecked
func (index *media_index) path_of(sha256_hex string) string {
	index.mutex.Lock()
	defer index.mutex.Unlock()
	if index.path == "" {
		return ""
	}
	if !index.loaded {
		index.load()
	}
	return index.files[sha256_hex].path
}

// in_cache tells whether a path is in the plug-in's own directory
func (index *media_index) in_cache(path string) bool {
	relative, err := filepath.Rel(index.cache, filepath.Clean(path))
	return err == nil && relative != "." && relative != ".." && !strings.HasPrefix(relative, ".."+string(filepath.Separator))
}

// wanted marks a file of the cache as wanted now
func (index *media_index) wanted(path string) {
	if index.in_cache(path) {
		now := time.Now()
		os.Chtimes(path, now, now)
	}
}

/*
 * prune takes off the files of the cache not opened for the days kept, indexed or not, and
 * the directories they leave empty, then writes the index anew without the files gone.
 */
func (index *media_index) prune() {
	index.mutex.Lock()
	cache := index.cache
	days := 0
	for _, d := range index.days {
		if d <= 0 {
			days = 0 // one account keeping them for ever keeps them for all
			break
		}
		if d > days {
			days = d
		}
	}
	index.mutex.Unlock()
	if cache == "" || days <= 0 {
		return
	}
	oldest := time.Now().AddDate(0, 0, -days)
	var directories []string
	emptied := make(map[string]bool)
	filepath.WalkDir(cache, func(path string, entry fs.DirEntry, err error) error {
		if err != nil {
			return nil
		}
		info, info_err := entry.Info()
		if info_err != nil || path == cache {
			return nil
		}
		if entry.IsDir() {
			directories = append(directories, path)
			if accessed(info).Before(oldest) {
				emptied[path] = true
			}
		} else if accessed(info).Before(oldest) && os.Remove(path) == nil {
			emptied[filepath.Dir(path)] = true
		}
		return nil
	})
	// the deepest first, so that one emptied empties its parent; one not empty stays, and one
	// neither old nor emptied here may have just been made for a download
	for i := len(directories) - 1; i >= 0; i-- {
		if emptied[directories[i]] && os.Remove(directories[i]) == nil {
			emptied[filepath.Dir(directories[i])] = true
		}
	}
	index.mutex.Lock()
	defer index.mutex.Unlock()
	if !index.loaded {
		index.load()
	}
	for hash, indexed := range index.files {
		if _, err := os.Lstat(indexed.path); err != nil {
			delete(index.files, hash)
		}
	}
	index.save()
}

// save writes the index anew, one line per file known, in place of the one added to line by line
func (index *media_index) save() {
	partial := index.path + ".new"
	file, err := os.OpenFile(partial, os.O_CREATE|os.O_TRUNC|os.O_WRONLY, 0o600)
	if err != nil {
		return
	}
	writer := bufio.NewWriter(file)
	for hash, indexed := range index.files {
		fmt.Fprintf(writer, "%s\t%d\t%s\n", hash, indexed.length, strconv.Quote(indexed.path))
	}
	err = writer.Flush()
	if close_err := file.Close(); err == nil {
		err = close_err
	}
	if err != nil {
		os.Remove(partial)
		return
	}
	os.Rename(partial, index.path)
}

func (index *media_index) load() {
	index.files = make(map[string]indexed_file)
	index.loaded = true
	file, err := os.Open(index.path)
	if err != nil {
		return
	}
	defer file.Close()
	scanner := bufio.NewScanner(file)
	for scanner.Scan() {
		fields := strings.SplitN(scanner.Text(), "\t", 3)
		if len(fields) == 3 {
			length, err := strconv.ParseUint(fields[1], 10, 64)
			path := fields[2]
			if unquoted, unquote_err := strconv.Unquote(path); unquote_err == nil {
				// written quoted, as paths may hold anything; earlier ones were not
				path = unquoted
			}
			if err == nil {
				// a later line about the same hash wins
				index.files[fields[0]] = indexed_file{length, path}
			}
		}
	}
}

// find gives the path of a file with this hash downloaded earlier, if it is still there; a length of 0 is not checked
func (index *media_index) find(sha256_hex string, length uint64) string {
	index.mutex.Lock()
	defer index.mutex.Unlock()
	if index.path == "" || sha256_hex == "" {
		return ""
	}
	if !index.loaded {
		index.load()
	}
	indexed, ok := index.files[sha256_hex]
	if !ok {
		return ""
	}
	if length != 0 && length != indexed.length {
		return ""
	}
	// hashed without the lock, as it takes a moment for a big file
	index.mutex.Unlock()
	unchanged := file_has_hash(indexed.path, sha256_hex, indexed.length)
	index.mutex.Lock()
	if !unchanged {
		// gone, or changed since: the file is left as it is, but not taken for the one with this hash
		if index.files[sha256_hex] == indexed {
			delete(index.files, sha256_hex)
		}
		return ""
	}
	index.wanted(indexed.path)
	return indexed.path
}

func (index *media_index) add(sha256_hex string, length uint64, path string) {
	index.mutex.Lock()
	defer index.mutex.Unlock()
	if index.path == "" || sha256_hex == "" {
		return
	}
	if !index.loaded {
		index.load()
	}
	if info, err := os.Stat(path); err == nil {
		// the message may not have said
		length = uint64(info.Size())
	}
	if indexed, ok := index.files[sha256_hex]; ok && indexed.path == path && indexed.length == length {
		return
	}
	index.files[sha256_hex] = indexed_file{length, path}
	file, err := os.OpenFile(index.path, os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o600)
	if err != nil {
		return
	}
	fmt.Fprintf(file, "%s\t%d\t%s\n", sha256_hex, length, strconv.Quote(path))
	file.Close()
}

// file_has_hash tells whether the file at path is the one with this hash already
func file_has_hash(path string, sha256_hex string, length uint64) bool {
	// a named pipe, or a device, opened would wait for whoever writes to it
	if info, err := os.Lstat(path); err != nil || !info.Mode().IsRegular() {
		return false
	}
	file, err := os.Open(path)
	if err != nil {
		return false
	}
	defer file.Close()
	info, err := file.Stat()
	if err != nil || !info.Mode().IsRegular() || (length != 0 && uint64(info.Size()) != length) {
		return false
	}
	hash := sha256.New()
	if _, err := io.Copy(hash, file); err != nil {
		return false
	}
	return hex.EncodeToString(hash.Sum(nil)) == sha256_hex
}

/*
 * reserve_path creates the file at path, or, if a different file is there, the first of
 * "name (2).ext", "name (3).ext"… that is not. Created exclusively, a name is not given to two
 * downloads at once. A file with this hash there already is returned as it is, not opened.
 */
func reserve_path(path string, sha256_hex string, length uint64) (string, *os.File, error) {
	err := os.MkdirAll(filepath.Dir(path), 0o755)
	if err != nil {
		return "", nil, err
	}
	extension := filepath.Ext(path)
	base := strings.TrimSuffix(path, extension)
	candidate := path
	for n := 2; ; n++ {
		file, err := os.OpenFile(candidate, os.O_RDWR|os.O_CREATE|os.O_EXCL, 0o644)
		if err == nil {
			return candidate, file, nil
		}
		if !errors.Is(err, os.ErrExist) {
			return "", nil, err
		}
		if file_has_hash(candidate, sha256_hex, length) {
			return candidate, nil, nil
		}
		candidate = fmt.Sprintf("%s (%d)%s", base, n, extension)
	}
}

/*
 * The name a medium is saved under, its extension aside.
 * A document has its own. A photo, video, sticker or recording has none:
 * it is named after the first words of its caption, with the date,
 * else as the phone names it, after its kind, the date and the message id.
 */
func media_file_name(kind string, caption string, id string, timestamp time.Time) string {
	date := timestamp.Local()
	caption = strings.TrimSpace(strings.SplitN(caption, "\n", 2)[0])
	caption = strings.Map(func(r rune) rune {
		if unicode.IsControl(r) {
			return -1
		}
		return r
	}, caption)
	if caption != "" {
		const max_length = 60
		if utf8.RuneCountInString(caption) > max_length {
			runes := []rune(caption)[:max_length]
			cut := string(runes)
			// end at a word, if there is one to end at
			if space := strings.LastIndexFunc(cut, unicode.IsSpace); space > max_length/2 {
				cut = cut[:space]
			}
			caption = strings.TrimRightFunc(cut, func(r rune) bool { return unicode.IsSpace(r) || unicode.IsPunct(r) })
		}
		// a file's name may have 255 bytes: room is left for the date, a size, a number and the extension
		const max_bytes = 191
		for len(caption) > max_bytes {
			_, size := utf8.DecodeLastRuneInString(caption)
			caption = caption[:len(caption)-size]
		}
		return sanitize_file_name(fmt.Sprintf("%s %s", caption, date.Format("2006-01-02")))
	}
	return sanitize_file_name(fmt.Sprintf("%s-%s-%s", kind, date.Format("20060102"), id))
}

func format_size(length uint64) string {
	switch {
	case length >= 1000*1000*1000:
		return fmt.Sprintf("%.1f GB", float64(length)/1e9)
	case length >= 1000*1000:
		return fmt.Sprintf("%.1f MB", float64(length)/1e6)
	case length >= 1000:
		return fmt.Sprintf("%.0f kB", float64(length)/1e3)
	}
	return fmt.Sprintf("%d bytes", length)
}

// format_duration says how long a recording is, its units named, so it is not taken for anything else
func format_duration(seconds uint32) string {
	switch {
	case seconds >= 3600:
		return fmt.Sprintf("%d h %d min %d s", seconds/3600, seconds/60%60, seconds%60)
	case seconds >= 60:
		return fmt.Sprintf("%d min %d s", seconds/60, seconds%60)
	}
	return fmt.Sprintf("%d s", seconds)
}

// describe joins what the message says of a medium into the text of its link: a document's name,
// if any, its MIME type, without parameters, its size, length, bit rate, and file size
func describe(what string, mimetype string, width uint32, height uint32, seconds uint32, extra string, length uint64) string {
	parts := []string{}
	if what != "" {
		parts = append(parts, what)
	}
	if base := strings.TrimSpace(strings.SplitN(mimetype, ";", 2)[0]); base != "" {
		parts = append(parts, base)
	}
	if width > 0 && height > 0 {
		parts = append(parts, fmt.Sprintf("%d×%d", width, height))
	}
	if seconds > 0 {
		parts = append(parts, format_duration(seconds))
	}
	if extra != "" {
		parts = append(parts, extra)
	}
	if length > 0 {
		parts = append(parts, format_size(length))
	}
	if len(parts) == 0 {
		return "Download"
	}
	return strings.Join(parts, ", ")
}

// video_variants lists a video as sent and the other encodings WhatsApp made of it
func video_variants(vm *waE2E.VideoMessage) []media_variant {
	variants := []media_variant{{
		key:         media_variant_original,
		label:       describe("", vm.GetMimetype(), vm.GetWidth(), vm.GetHeight(), vm.GetSeconds(), "", vm.GetFileLength()),
		direct_path: vm.GetDirectPath(),
		sha256:      vm.GetFileSHA256(),
		enc_sha256:  vm.GetFileEncSHA256(),
		length:      vm.GetFileLength(),
	}}
	for i, processed := range vm.GetProcessedVideos() {
		if len(variants) >= media_variants_max {
			break
		}
		if processed.GetDirectPath() == "" {
			continue
		}
		bitrate := ""
		if processed.GetBitrate() > 0 {
			bitrate = fmt.Sprintf("%d kbit/s", processed.GetBitrate())
		}
		variants = append(variants, media_variant{
			key:         fmt.Sprintf("%s%d", media_variant_processed, i),
			label:       describe("", vm.GetMimetype(), processed.GetWidth(), processed.GetHeight(), vm.GetSeconds(), bitrate, processed.GetFileLength()),
			direct_path: processed.GetDirectPath(),
			sha256:      processed.GetFileSHA256(),
			length:      processed.GetFileLength(),
			extension:   form_extension(processed.GetWidth(), processed.GetHeight(), fmt.Sprintf("%d", i)),
			mimetype:    vm.GetMimetype(),
		})
	}
	return variants
}

// path_for_variant puts what tells a medium's other forms apart into its file name, with the extension of
// the form's own type, where that is not the medium's
func path_for_variant(path string, variant media_variant) string {
	if variant.extension == "" {
		// the medium's own file, named as its sender says
		return path
	}
	extension := filepath.Ext(path)
	own := extension
	if named := mime_base(mime.TypeByExtension(extension)); variant.mimetype != "" && named != "" && !same_type(variant.mimetype, named) {
		own = extension_from_mimetype(&variant.mimetype)
	}
	return strings.TrimSuffix(path, extension) + variant.extension + own
}

/*
 * Fetches one variant of a message's medium, in the background.
 * A file is saved at local_path, or found where it was saved before.
 * The thumbnail of a video is handed over as it is.
 * sha256_hex identifies a file from before the plug-in was last started.
 */
func (handler *Handler) fetch_media(chat string, id string, variant_key string, local_path string, sha256_hex string) {
	fetch_key := media_entry_key(chat, id) + "/" + variant_key
	if !handler.media.start_fetch(fetch_key) {
		return
	}
	go func() {
		defer handler.media.end_fetch(fetch_key)
		if variant_key == media_variant_cover {
			pixels, width, height, err := handler.fetch_cover(chat, id)
			purple_media_cover(handler.account, chat, id, pixels, width, height, err)
			return
		}
		// the type its sender said, as read with the variant: not looked up again, as it may be forgotten meanwhile
		path, claimed, _, err := handler.fetch_media_now(chat, id, variant_key, local_path, sha256_hex)
		var found verdict
		if err == nil && path != "" {
			// a file here before is given when asked once more, the finding said for this message
			// (see media.c), or without it where the message is not known, as after a restart
			found = inspect_file(path, claimed)
		}
		purple_media_fetched(handler.account, chat, id, variant_key, path, found, err)
	}()
}

// media_family names the kind of a MIME type, so that types meaning the same compare equal
func media_family(mimetype string) string {
	base := strings.ToLower(strings.TrimSpace(strings.SplitN(mimetype, ";", 2)[0]))
	switch {
	case base == "image/jpg":
		return "image/jpeg"
	case base == "text/rtf" || base == "application/rtf":
		return "application/rtf"
	case base == "text/x-vcard" || base == "text/directory":
		return "text/vcard"
	case base == "application/msword" || base == "application/vnd.ms-excel" || base == "application/vnd.ms-powerpoint" ||
		base == "application/vnd.ms-outlook" || base == "application/x-ole-storage" || base == "application/cdfv2":
		// documents of old office suites
		return "ole"
	case strings.HasSuffix(base, "+ogg"):
		// as shared-mime-info names Ogg files by what they hold: audio/x-opus+ogg, audio/x-vorbis+ogg
		return "ogg"
	case base == "audio/vnd.wave":
		return "wav"
	case base == "video/x-matroska" || base == "video/matroska" || base == "application/x-matroska" || base == "audio/x-matroska":
		return "matroska"
	case base == "image/x-icon" || base == "image/vnd.microsoft.icon":
		return "image/x-icon"
	case base == "text/html" || base == "application/xhtml+xml":
		return "text/html"
	case base == "text/xml" || base == "application/xml" || strings.HasSuffix(base, "+xml"):
		return "xml"
	case base == "audio/mp4" || base == "audio/x-m4a" || base == "audio/m4a" || base == "video/mp4":
		return "mp4"
	case base == "audio/ogg" || base == "video/ogg" || base == "application/ogg" || base == "audio/opus":
		return "ogg"
	case base == "audio/webm" || base == "video/webm":
		return "webm"
	case base == "audio/wav" || base == "audio/wave" || base == "audio/x-wav":
		return "wav"
	case base == "application/zip" || base == "application/x-zip-compressed" || strings.HasSuffix(base, "+zip") ||
		strings.Contains(base, "openxmlformats") || strings.Contains(base, "opendocument") || strings.Contains(base, "epub") ||
		base == "application/java-archive" || base == "application/x-java-archive" || base == "application/vnd.android.package-archive":
		// documents of office suites and e-books are ZIP archives
		return "zip"
	}
	return base
}

// is_thumbnail tells whether a thumbnail is in a format Go's standard library decodes: JPEG, as
// WhatsApp's apps make them, PNG, as they make stickers', or GIF, of which the first frame is shown
func is_thumbnail(data []byte) bool {
	detected := http.DetectContentType(data)
	return detected == "image/jpeg" || detected == "image/png" || detected == "image/gif"
}

// thumbnails and covers are small by design: one bigger than this, as its header says, is not decoded
const max_thumbnail_side = 1021

/*
 * thumbnail_pixels decodes a thumbnail or cover, which is JPEG, PNG or GIF, into RGBA pixels, not
 * premultiplied, as GdkPixbuf takes them. Decoded by Go's decoders, which cannot overrun a buffer:
 * no decoder in C sees what the sender's app made.
 */
func thumbnail_pixels(data []byte) ([]byte, int, int, error) {
	return thumbnail_pixels_from(bytes.NewReader(data))
}

func thumbnail_pixels_from(file io.ReadSeeker) ([]byte, int, int, error) {
	start := make([]byte, 512) // as much as http.DetectContentType looks at
	n, _ := io.ReadFull(file, start)
	if !is_thumbnail(start[:n]) {
		return nil, 0, 0, errors.New("The thumbnail is not a picture.")
	}
	if _, err := file.Seek(0, io.SeekStart); err != nil {
		return nil, 0, 0, err
	}
	config, format, err := image.DecodeConfig(file)
	if err != nil {
		return nil, 0, 0, err
	}
	if (format != "jpeg" && format != "png" && format != "gif") || config.Width <= 0 || config.Height <= 0 ||
		config.Width > max_thumbnail_side || config.Height > max_thumbnail_side {
		return nil, 0, 0, fmt.Errorf("A thumbnail of %d×%d in %s is not shown.", config.Width, config.Height, format)
	}
	if _, err = file.Seek(0, io.SeekStart); err != nil {
		return nil, 0, 0, err
	}
	picture, _, err := image.Decode(file)
	if err != nil {
		return nil, 0, 0, err
	}
	bounds := picture.Bounds()
	pixels := image.NewNRGBA(image.Rect(0, 0, bounds.Dx(), bounds.Dy()))
	draw.Draw(pixels, pixels.Bounds(), picture, bounds.Min, draw.Src)
	return pixels.Pix, bounds.Dx(), bounds.Dy(), nil
}

// fetch_media_now gives the file's path, the type its sender says, and whether it was downloaded just now
func (handler *Handler) fetch_media_now(chat string, id string, variant_key string, local_path string, sha256_hex string) (string, string, bool, error) {
	entry := handler.media.get(chat, id)
	if entry == nil {
		if path := downloaded_media.find(sha256_hex, 0); path != "" {
			// what its sender said it is is not known any more: the file's extension, by which the
			// desktop opens it, says what it should be
			return path, mime.TypeByExtension(filepath.Ext(path)), false, nil
		}
		return "", "", false, errors.New("This message's media are no longer known. They are remembered only while Pidgin runs, for the most recent messages.")
	}
	found, stored_path, ok := handler.media.variant(chat, id, variant_key)
	if !ok {
		return "", "", false, fmt.Errorf("This message has no medium %q.", variant_key)
	}
	variant := &found
	hash := hex.EncodeToString(variant.sha256)
	if path := downloaded_media.find(hash, variant.length); path != "" {
		return path, variant.mimetype, false, nil
	}
	if local_path == "" {
		// as it was when the variant was read: the entry may be forgotten meanwhile
		local_path = stored_path
	}
	if local_path == "" {
		return "", "", false, errors.New("No place to save the file was given.")
	}
	path, file, err := reserve_path(path_for_variant(local_path, *variant), hash, variant.length)
	if err != nil {
		return "", "", false, fmt.Errorf("Failed to save the file: %v", err)
	}
	if file != nil {
		// the start of a big file is inspected while the rest still comes
		on_start := func(start []byte) {
			if found := inspect("", start, variant.mimetype); found.note != "" {
				purple_media_verdict(handler.account, chat, id, variant_key, found)
			}
		}
		err := handler.download_variant(file, entry, variant, on_start)
		close_err := file.Close()
		if err == nil {
			err = close_err
		}
		if err != nil {
			// created by this download, so no one else's
			os.Remove(path)
			return "", "", false, fmt.Errorf("Failed to download: %v", err)
		}
	}
	if file != nil {
		mark_downloaded(path, media_origin(entry.sender))
	}
	downloaded_media.add(hash, variant.length, path)
	return path, variant.mimetype, file != nil, nil
}

// download_variant writes the variant into the file reserved for it, which the caller closes
func (handler *Handler) download_variant(file *os.File, entry *media_entry, variant *media_variant, on_start func([]byte)) error {
	if variant.length <= inspect_bytes {
		// inspected once it is all here
		on_start = nil
	}
	if variant.downloadable != nil {
		return handler.download_attachment_inspected(file, variant.downloadable, on_start)
	}
	if variant.key == media_variant_original && entry.original != nil {
		return handler.download_attachment_inspected(file, entry.original, on_start)
	}
	// another encoding of a video: the message gives its path and hash only, not keys of its own
	var destination whatsmeow.File = file
	if !fallocate_supported(file) {
		destination = unpreallocated_file{file}
	}
	media_key := entry.media_key
	if variant.enc_sha256 == nil {
		// not encrypted, as whatsmeow tells it
		media_key = nil
	}
	if on_start != nil {
		destination = new_inspecting_file(destination, media_key, entry.media_type, on_start)
	}
	return handler.client.DownloadMediaWithPathToFile(context.TODO(), variant.direct_path, variant.enc_sha256, variant.sha256, media_key, entry.media_type, "", false, destination)
}

/*
 * A message may refer to an earlier one and carry nothing but another form of its medium: a photo
 * or video in HD, an original, another encoding, as it may call it. That message is not shown:
 * the earlier one gets a link to the form, saying its type and size, not what it is called.
 * Whether the earlier one said such a message would follow does not matter: it is not waited
 * for, and need not come.
 */

// form_extension tells the file of another form from the medium's: by its size, else by what is given
func form_extension(width uint32, height uint32, otherwise string) string {
	if width > 0 && height > 0 {
		return fmt.Sprintf(" (%dx%d)", width, height)
	}
	return " (" + sanitize_file_name(otherwise) + ")"
}

// associated_medium is the form of a medium the message carries, or nil if it carries none
func associated_medium(child *waE2E.Message, key string, id string) *media_variant {
	variant := media_variant{key: key, extension: form_extension(0, 0, id)}
	if im := child.GetImageMessage(); im != nil {
		variant.downloadable, variant.mimetype = im, im.GetMimetype()
		variant.label = describe("", im.GetMimetype(), im.GetWidth(), im.GetHeight(), 0, "", im.GetFileLength())
		variant.extension = form_extension(im.GetWidth(), im.GetHeight(), id)
	} else if vm := child.GetVideoMessage(); vm != nil {
		variant.downloadable, variant.mimetype = vm, vm.GetMimetype()
		variant.label = describe("", vm.GetMimetype(), vm.GetWidth(), vm.GetHeight(), vm.GetSeconds(), "", vm.GetFileLength())
		variant.extension = form_extension(vm.GetWidth(), vm.GetHeight(), id)
	} else if vm := child.GetPtvMessage(); vm != nil {
		variant.downloadable, variant.mimetype = vm, vm.GetMimetype()
		variant.label = describe("", vm.GetMimetype(), vm.GetWidth(), vm.GetHeight(), vm.GetSeconds(), "", vm.GetFileLength())
		variant.extension = form_extension(vm.GetWidth(), vm.GetHeight(), id)
	} else if am := child.GetAudioMessage(); am != nil {
		variant.downloadable, variant.mimetype = am, am.GetMimetype()
		variant.label = describe("", am.GetMimetype(), 0, 0, am.GetSeconds(), "", am.GetFileLength())
	} else if sm := child.GetStickerMessage(); sm != nil {
		variant.downloadable, variant.mimetype = sm, sm.GetMimetype()
		variant.label = describe("", sm.GetMimetype(), sm.GetWidth(), sm.GetHeight(), 0, "", sm.GetFileLength())
		variant.extension = form_extension(sm.GetWidth(), sm.GetHeight(), id)
	} else if dm := child.GetDocumentMessage(); dm != nil {
		variant.downloadable, variant.mimetype = dm, dm.GetMimetype()
		variant.label = describe(dm.GetFileName(), dm.GetMimetype(), 0, 0, 0, "", dm.GetFileLength())
	} else {
		return nil
	}
	variant.sha256 = variant.downloadable.GetFileSHA256()
	variant.length = uint64(0)
	if sized, ok := variant.downloadable.(interface{ GetFileLength() uint64 }); ok {
		variant.length = sized.GetFileLength()
	}
	return &variant
}

/*
 * handle_associated_media makes the medium the message carries a form of the earlier message's,
 * telling whether it did. One whose earlier message is not known here, such as an album's photos,
 * whose earlier message carries none, or one come before it, or one from another sender, is shown
 * as a message of its own.
 */
func (handler *Handler) handle_associated_media(message *waE2E.Message, child *waE2E.Message, chat string, sender string, id string, timestamp time.Time) bool {
	association := child.GetMessageContextInfo().GetMessageAssociation()
	if association == nil {
		association = message.GetMessageContextInfo().GetMessageAssociation()
	}
	parent := association.GetParentMessageKey().GetID()
	if parent == "" {
		return false
	}
	variant := associated_medium(child, media_variant_associated+id, id)
	// a group's member cannot give another's medium in a form of their own
	if variant == nil || !handler.media.add_variant(chat, parent, sender, *variant) {
		handler.log.Infof("Message %s, of association %v to %s, is shown on its own.", id, association.GetAssociationType(), parent)
		return false
	}
	purple_media_variant(handler.account, chat, parent, *variant, timestamp)
	return true
}
