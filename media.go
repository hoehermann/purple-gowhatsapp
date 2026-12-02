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
	media_variant_original  = "o" // the file as sent
	media_variant_processed = "v" // followed by the index of one of a video's other encodings
	media_variant_hd        = "h" // the photo or video in HD, sent as a message of its own
	media_variant_cover     = "c" // a bigger cover of a video or document than the one in the message, kept in memory only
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
	// what its sender says it is
	mimetype string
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
	data, err := handler.client.DownloadMediaWithPath(context.TODO(), cover.direct_path, enc_sha256, cover.sha256, media_key, cover.media_type, cover.mms_type, false)
	if err != nil {
		return nil, 0, 0, err
	}
	return thumbnail_pixels(data)
}

type media_entry struct {
	media_key  []byte
	media_type whatsmeow.MediaType
	original   whatsmeow.DownloadableMessage
	cover      *media_cover // nil if there is none to download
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
			mimetype:    vm.GetMimetype(),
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
		if variant_key == media_variant_cover {
			pixels, width, height, err := handler.fetch_cover(chat, id)
			purple_media_cover(handler.account, chat, id, pixels, width, height, err)
			return
		}
		path, err := handler.fetch_media_now(chat, id, variant_key, local_path, sha256_hex)
		warning := ""
		if err == nil && path != "" {
			claimed := ""
			if variant, ok := handler.media.variant(chat, id, variant_key); ok {
				claimed = variant.mimetype
			}
			warning = type_mismatch(path, claimed)
		}
		purple_media_fetched(handler.account, chat, id, variant_key, path, warning, err)
	}()
}

/*
 * What a medium is, its sender's app says: WhatsApp's servers never see it unencrypted.
 * A file whose start Go recognises as something else is neither shown nor opened.
 * One Go does not recognise is taken to be what its sender says.
 */

// media_family names the kind of a MIME type, so that types meaning the same compare equal
func media_family(mimetype string) string {
	base := strings.ToLower(strings.TrimSpace(strings.SplitN(mimetype, ";", 2)[0]))
	switch {
	case base == "image/jpg":
		return "image/jpeg"
	case base == "audio/mp4" || base == "audio/x-m4a" || base == "audio/m4a" || base == "video/mp4":
		return "mp4"
	case base == "audio/ogg" || base == "video/ogg" || base == "application/ogg" || base == "audio/opus":
		return "ogg"
	case base == "audio/webm" || base == "video/webm":
		return "webm"
	case base == "audio/wav" || base == "audio/wave" || base == "audio/x-wav":
		return "wav"
	case base == "application/zip" || base == "application/x-zip-compressed" || strings.HasSuffix(base, "+zip") ||
		strings.Contains(base, "openxmlformats") || strings.Contains(base, "opendocument") || strings.Contains(base, "epub"):
		// documents of office suites and e-books are ZIP archives
		return "zip"
	}
	return base
}

// the families http.DetectContentType recognises: a file said to be one of them must be found to be it
var detected_families = map[string]bool{
	"image/jpeg": true, "image/png": true, "image/gif": true, "image/webp": true, "image/bmp": true,
	"application/pdf": true, "mp4": true, "webm": true, "ogg": true, "wav": true, "audio/mpeg": true,
	"zip": true, "application/x-gzip": true, "application/x-rar-compressed": true, "video/avi": true,
}

// type_mismatch says how the file is not what its sender says; empty if it is, or if Go cannot tell
func type_mismatch(path string, claimed string) string {
	file, err := os.Open(path)
	if err != nil {
		return err.Error()
	}
	head := make([]byte, 512)
	n, _ := io.ReadFull(file, head)
	file.Close()
	detected_type := http.DetectContentType(head[:n])
	detected := media_family(detected_type)
	expected := media_family(claimed)
	switch {
	case expected == "" || expected == detected:
		return ""
	case detected == "application/octet-stream":
		if !detected_families[expected] {
			return ""
		}
		return fmt.Sprintf("Its sender says it is %s, but it is not.", claimed)
	case detected == "text/plain" && !detected_families[expected]:
		return ""
	}
	return fmt.Sprintf("Its sender says it is %s, but it is %s.", claimed, strings.SplitN(detected_type, ";", 2)[0])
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
	if !is_thumbnail(data) {
		return nil, 0, 0, errors.New("The thumbnail is not a picture.")
	}
	config, format, err := image.DecodeConfig(bytes.NewReader(data))
	if err != nil {
		return nil, 0, 0, err
	}
	if (format != "jpeg" && format != "png" && format != "gif") || config.Width <= 0 || config.Height <= 0 ||
		config.Width > max_thumbnail_side || config.Height > max_thumbnail_side {
		return nil, 0, 0, fmt.Errorf("A thumbnail of %d×%d in %s is not shown.", config.Width, config.Height, format)
	}
	picture, _, err := image.Decode(bytes.NewReader(data))
	if err != nil {
		return nil, 0, 0, err
	}
	bounds := picture.Bounds()
	pixels := image.NewNRGBA(image.Rect(0, 0, bounds.Dx(), bounds.Dy()))
	draw.Draw(pixels, pixels.Bounds(), picture, bounds.Min, draw.Src)
	return pixels.Pix, bounds.Dx(), bounds.Dy(), nil
}

func (handler *Handler) fetch_media_now(chat string, id string, variant_key string, local_path string, sha256_hex string) (string, error) {
	entry := handler.media.get(chat, id)
	if entry == nil {
		if path := downloaded_media.find(sha256_hex, 0); path != "" {
			return path, nil
		}
		return "", errors.New("This message's media are no longer known. They are remembered only while Pidgin runs, for the most recent messages.")
	}
	found, ok := handler.media.variant(chat, id, variant_key)
	// one announced comes in a message of its own, which may be on its way still
	for waited := time.Duration(0); ok && found.pending && waited < media_pending_wait; waited += time.Second {
		time.Sleep(time.Second)
		found, ok = handler.media.variant(chat, id, variant_key)
	}
	if !ok {
		return "", fmt.Errorf("This message has no medium %q.", variant_key)
	}
	if found.pending {
		return "", errors.New("The HD version has not arrived.")
	}
	variant := &found
	hash := hex.EncodeToString(variant.sha256)
	if path := downloaded_media.find(hash, variant.length); path != "" {
		return path, nil
	}
	if local_path == "" {
		return "", errors.New("No place to save the file was given.")
	}
	path, file, err := reserve_path(path_for_variant(local_path, *variant), hash, variant.length)
	if err != nil {
		return "", fmt.Errorf("Failed to save the file: %v", err)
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
			return "", fmt.Errorf("Failed to download: %v", err)
		}
	}
	downloaded_media.add(hash, variant.length, path)
	return path, nil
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
			mimetype:     im.GetMimetype(),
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
			mimetype:     vm.GetMimetype(),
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
