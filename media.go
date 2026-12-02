package main

/*
#include "bridge.h"
*/
import "C"

import (
	"bufio"
	"context"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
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
	media_variant_original  = "o" // the file as sent
	media_variant_thumbnail = "t" // the bigger thumbnail of a video, kept in memory only
	media_variant_processed = "v" // followed by the index of one of a video's other encodings
	media_variant_hd        = "h" // the photo or video in HD, sent as a message of its own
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
	// announced by the first message, not here yet
	pending bool
}

type media_entry struct {
	media_key  []byte
	media_type whatsmeow.MediaType
	original   whatsmeow.DownloadableMessage
	thumbnail  whatsmeow.DownloadableThumbnail // nil if the message has no thumbnail to download
	variants   []media_variant
}

// so long a click on the link to a medium announced but not here yet waits for it
const media_pending_wait = 2 * time.Minute

// so many media are remembered for each account before the oldest are forgotten
const media_entries_max = 2000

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
		store.entries = make(map[string]*media_entry)
		store.fetching = make(map[string]bool)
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

// variant gives a copy of one of the message's variants, as fetches run while others are added
func (store *media_store) variant(chat string, id string, key string) (media_variant, bool) {
	store.mutex.Lock()
	defer store.mutex.Unlock()
	if entry := store.entries[media_entry_key(chat, id)]; entry != nil {
		for _, variant := range entry.variants {
			if variant.key == key {
				return variant, true
			}
		}
	}
	return media_variant{}, false
}

// add_variant adds a form the message's medium came in later; false if the message is not known
func (store *media_store) add_variant(chat string, id string, variant media_variant) bool {
	store.mutex.Lock()
	defer store.mutex.Unlock()
	entry := store.entries[media_entry_key(chat, id)]
	if entry == nil {
		return false
	}
	for i := range entry.variants {
		if entry.variants[i].key == variant.key {
			entry.variants[i] = variant
			return true
		}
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
 * The index of files downloaded, by their SHA-256, shared by all accounts:
 * a file already here, wherever it went, is not downloaded again.
 * One line per file: the hash in hex, the size and the path, separated by tabs.
 */
type indexed_file struct {
	length uint64
	path   string
}

type media_index struct {
	mutex  sync.Mutex
	path   string
	loaded bool
	files  map[string]indexed_file
}

var downloaded_media media_index

func (index *media_index) set_directory(purple_user_dir string) {
	index.mutex.Lock()
	defer index.mutex.Unlock()
	index.path = filepath.Join(purple_user_dir, "whatsmeow-media.index")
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
			if err == nil {
				// a later line about the same hash wins
				index.files[fields[0]] = indexed_file{length, fields[2]}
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
	fmt.Fprintf(file, "%s\t%d\t%s\n", sha256_hex, length, path)
	file.Close()
}

// file_has_hash tells whether the file at path is the one with this hash already
func file_has_hash(path string, sha256_hex string, length uint64) bool {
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

// describe joins what is known of a medium into the text of its link
func describe(what string, width uint32, height uint32, seconds uint32, extra string, length uint64) string {
	parts := []string{}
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
		return what
	}
	return what + ": " + strings.Join(parts, ", ")
}

// video_variants lists a video as sent and the other encodings WhatsApp made of it
func video_variants(vm *waE2E.VideoMessage) []media_variant {
	what := "Video"
	if hd_follows(vm.GetContextInfo()) {
		what = standard_quality
	}
	variants := []media_variant{{
		key:         media_variant_original,
		label:       describe(what, vm.GetWidth(), vm.GetHeight(), vm.GetSeconds(), "", vm.GetFileLength()),
		direct_path: vm.GetDirectPath(),
		sha256:      vm.GetFileSHA256(),
		enc_sha256:  vm.GetFileEncSHA256(),
		length:      vm.GetFileLength(),
	}}
	for i, processed := range vm.GetProcessedVideos() {
		if processed.GetDirectPath() == "" {
			continue
		}
		quality := strings.ToLower(processed.GetQuality().String())
		if processed.GetQuality() == waE2E.ProcessedVideo_UNDEFINED {
			quality = "other"
		}
		bitrate := ""
		if processed.GetBitrate() > 0 {
			bitrate = fmt.Sprintf("%d kbit/s", processed.GetBitrate())
		}
		variants = append(variants, media_variant{
			key:         fmt.Sprintf("%s%d", media_variant_processed, i),
			label:       describe("Video, "+quality+" quality", processed.GetWidth(), processed.GetHeight(), vm.GetSeconds(), bitrate, processed.GetFileLength()),
			direct_path: processed.GetDirectPath(),
			sha256:      processed.GetFileSHA256(),
			length:      processed.GetFileLength(),
			extension:   fmt.Sprintf(" (%s %dp)", quality, processed.GetHeight()),
		})
	}
	return variants
}

// path_for_variant puts what tells a video's other encodings apart into its file name
func path_for_variant(path string, variant media_variant) string {
	if variant.extension == "" {
		return path
	}
	extension := filepath.Ext(path)
	return strings.TrimSuffix(path, extension) + variant.extension + extension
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
		path, data, err := handler.fetch_media_now(chat, id, variant_key, local_path, sha256_hex)
		purple_media_fetched(handler.account, chat, id, variant_key, path, data, err)
	}()
}

func (handler *Handler) fetch_media_now(chat string, id string, variant_key string, local_path string, sha256_hex string) (string, []byte, error) {
	entry := handler.media.get(chat, id)
	if entry == nil {
		if path := downloaded_media.find(sha256_hex, 0); path != "" {
			return path, nil, nil
		}
		return "", nil, errors.New("This message's media are no longer known. They are remembered only while Pidgin runs, for the most recent messages.")
	}
	if variant_key == media_variant_thumbnail {
		if entry.thumbnail == nil {
			return "", nil, errors.New("This message has no thumbnail to download.")
		}
		data, err := handler.client.DownloadThumbnail(context.TODO(), entry.thumbnail)
		return "", data, err
	}
	found, ok := handler.media.variant(chat, id, variant_key)
	// one announced comes in a message of its own, which may be on its way still
	for waited := time.Duration(0); ok && found.pending && waited < media_pending_wait; waited += time.Second {
		time.Sleep(time.Second)
		found, ok = handler.media.variant(chat, id, variant_key)
	}
	if !ok {
		return "", nil, fmt.Errorf("This message has no medium %q.", variant_key)
	}
	if found.pending {
		return "", nil, errors.New("The HD version has not arrived.")
	}
	variant := &found
	hash := hex.EncodeToString(variant.sha256)
	if path := downloaded_media.find(hash, variant.length); path != "" {
		return path, nil, nil
	}
	if local_path == "" {
		return "", nil, errors.New("No place to save the file was given.")
	}
	path, file, err := reserve_path(path_for_variant(local_path, *variant), hash, variant.length)
	if err != nil {
		return "", nil, fmt.Errorf("Failed to save the file: %v", err)
	}
	if file != nil {
		err := handler.download_variant(file, entry, variant)
		close_err := file.Close()
		if err == nil {
			err = close_err
		}
		if err != nil {
			// created by this download, so no one else's
			os.Remove(path)
			return "", nil, fmt.Errorf("Failed to download: %v", err)
		}
	}
	downloaded_media.add(hash, variant.length, path)
	return path, nil, nil
}

// download_variant writes the variant into the file reserved for it, which the caller closes
func (handler *Handler) download_variant(file *os.File, entry *media_entry, variant *media_variant) error {
	if variant.downloadable != nil {
		return handler.download_attachment_to(file, variant.downloadable)
	}
	if variant.key == media_variant_original && entry.original != nil {
		return handler.download_attachment_to(file, entry.original)
	}
	// another encoding of a video: the message gives its path and hash only, not keys of its own
	var destination whatsmeow.File = file
	if !fallocate_supported(file) {
		destination = unpreallocated_file{file}
	}
	return handler.client.DownloadMediaWithPathToFile(context.TODO(), variant.direct_path, variant.enc_sha256, variant.sha256, entry.media_key, entry.media_type, "", false, destination)
}

/*
 * A photo or video sent in HD comes as one in standard quality, as WhatsApp calls it,
 * followed by the original, in a message of its own.
 */
const (
	standard_quality = "Standard quality"
	original_quality = "Original"
)

// hd_follows tells whether the medium says its original follows in a message of its own
func hd_follows(context_info *waE2E.ContextInfo) bool {
	switch context_info.GetPairedMediaType() {
	case waE2E.ContextInfo_SD_IMAGE_PARENT, waE2E.ContextInfo_SD_VIDEO_PARENT:
		return true
	}
	return false
}

// hd_announced is the link to the original of a medium, whose size comes with the message to follow, if one will
func hd_announced(context_info *waE2E.ContextInfo) []media_variant {
	if !hd_follows(context_info) {
		return nil
	}
	return []media_variant{{key: media_variant_hd, label: original_quality, extension: " (HD)", pending: true}}
}

/*
 * A photo or video sent in HD comes twice: as usual, and then in HD, as a message of its own
 * naming the first. The HD one becomes a form the first can be had in, linked to but not shown.
 */
func (handler *Handler) handle_associated_media(message *waE2E.Message, child *waE2E.Message, chat string) {
	association := child.GetMessageContextInfo().GetMessageAssociation()
	if association == nil {
		association = message.GetMessageContextInfo().GetMessageAssociation()
	}
	parent := association.GetParentMessageKey().GetID()
	var variant media_variant
	switch association.GetAssociationType() {
	case waE2E.MessageAssociation_HD_IMAGE_DUAL_UPLOAD:
		im := child.GetImageMessage()
		if im == nil {
			break
		}
		variant = media_variant{
			key:          media_variant_hd,
			label:        describe(original_quality, im.GetWidth(), im.GetHeight(), 0, "", im.GetFileLength()),
			sha256:       im.GetFileSHA256(),
			length:       im.GetFileLength(),
			extension:    " (HD)",
			downloadable: im,
		}
	case waE2E.MessageAssociation_HD_VIDEO_DUAL_UPLOAD, waE2E.MessageAssociation_STREAMED_HD_VIDEO_DUAL_UPLOAD:
		vm := child.GetVideoMessage()
		if vm == nil {
			break
		}
		variant = media_variant{
			key:          media_variant_hd,
			label:        describe(original_quality, vm.GetWidth(), vm.GetHeight(), vm.GetSeconds(), "", vm.GetFileLength()),
			sha256:       vm.GetFileSHA256(),
			length:       vm.GetFileLength(),
			extension:    " (HD)",
			downloadable: vm,
		}
	}
	if variant.downloadable == nil {
		handler.log.Infof("Ignoring associated message of type %v for %s.", association.GetAssociationType(), parent)
		return
	}
	if !handler.media.add_variant(chat, parent, variant) {
		handler.log.Infof("Ignoring the HD medium of message %s, which is not known.", parent)
		return
	}
	purple_media_variant(handler.account, chat, parent, variant)
}
