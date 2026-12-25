package main

/*
#include "bridge.h"
*/
import "C"

import (
	"context"
	"encoding/hex"
	"errors"
	"io"
	"mime"
	"os"
	"path/filepath"
	"strings"
	"time"
	"unicode"

	"go.mau.fi/util/fallocate"
	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
)

func extension_from_mimetype(mimeType *string) string {
	extension := ".data"
	if mimeType != nil {
		// use the most poplular default for some common mimetypes
		if *mimeType == "image/jpeg" {
			return ".jpg"
		}
		if *mimeType == "image/png" {
			return ".png"
		}
		if *mimeType == "video/mp4" {
			return ".mp4"
		}
		// anything else is looked up
		extensions, _ := mime.ExtensionsByType(*mimeType)
		if extensions != nil {
			extension = extensions[0]
		}
	}
	return extension
}

/*
 * The file name of a document is chosen by the sender.
 * Make it a single path component so it cannot point outside the attachment directory
 * when it is used in a file-naming template or suggested for a file transfer.
 * The list of potentially problematic file-names originates form
 * https://stackoverflow.com/questions/1976007/what-characters-are-forbidden-in-windows-and-linux-directory-names
 */
func sanitize_file_name(name string) string {
	name = strings.Map(func(r rune) rune {
		// control characters too: a tab or a newline in a name would break lists of names
		if strings.ContainsRune("/<>:|?*\x00\\\"", r) || unicode.IsControl(r) {
			return '_'
		}
		return r
	}, name)
	if name == "." || name == ".." {
		return "_"
	}
	return name
}

// based on https://github.com/FKLC/WhatsAppToDiscord/blob/master/WA2DC.go
func (handler *Handler) handle_attachment(message *waE2E.Message, id string, source types.MessageSource, timestamp time.Time) {
	var (
		caption                                    = ""
		length       uint64                        = 0
		hash                                       = ""
		filename                                   = ""
		extension                                  = ""
		data_type    C.int                         = C.gowhatsapp_attachment_type_none
		downloadable whatsmeow.DownloadableMessage = nil
		mimetype                                   = ""
		// what is shown while the medium itself is not here
		width     uint32          = 0
		height    uint32          = 0
		thumbnail []byte          = nil
		variants  []media_variant = nil
		cover     *media_cover    = nil
		kind                      = ""
	)
	{
		im := message.GetImageMessage()
		if im != nil {
			downloadable = im
			hash = hex.EncodeToString(im.GetFileSHA256())
			extension = extension_from_mimetype(im.Mimetype)
			data_type = C.gowhatsapp_attachment_type_image
			mimetype = im.GetMimetype()
			length = im.GetFileLength()
			caption = im.GetCaption()
			width, height, thumbnail = im.GetWidth(), im.GetHeight(), im.GetJPEGThumbnail()
			kind = "IMG"
			variants = []media_variant{{key: media_variant_original, label: describe("", mimetype, width, height, 0, "", length)}}
		}
	}
	{
		vm := message.GetVideoMessage()
		if vm != nil {
			downloadable = vm
			hash = hex.EncodeToString(vm.GetFileSHA256())
			extension = extension_from_mimetype(vm.Mimetype)
			data_type = C.gowhatsapp_attachment_type_video
			mimetype = vm.GetMimetype()
			length = vm.GetFileLength()
			caption = vm.GetCaption()
			width, height, thumbnail = vm.GetWidth(), vm.GetHeight(), vm.GetJPEGThumbnail()
			cover = video_cover(vm)
			kind = "VID"
			variants = video_variants(vm)
		}
	}
	{
		ptv := message.GetPtvMessage()
		if ptv != nil {
			downloadable = ptv
			hash = hex.EncodeToString(ptv.GetFileSHA256())
			extension = extension_from_mimetype(ptv.Mimetype)
			data_type = C.gowhatsapp_attachment_type_video
			mimetype = ptv.GetMimetype()
			length = ptv.GetFileLength()
			caption = ptv.GetCaption()
			width, height, thumbnail = ptv.GetWidth(), ptv.GetHeight(), ptv.GetJPEGThumbnail()
			cover = video_cover(ptv)
			kind = "PTV"
			variants = video_variants(ptv)
		}
	}
	{
		am := message.GetAudioMessage()
		if am != nil {
			downloadable = am
			hash = hex.EncodeToString(am.GetFileSHA256())
			extension = extension_from_mimetype(am.Mimetype)
			data_type = C.gowhatsapp_attachment_type_audio
			mimetype = am.GetMimetype()
			length = am.GetFileLength()
			kind = "AUD"
			if am.GetPTT() {
				kind = "PTT"
			}
			variants = []media_variant{{key: media_variant_original, label: describe("", mimetype, 0, 0, am.GetSeconds(), "", length)}}
		}
	}
	{
		sm := message.GetStickerMessage()
		if sm != nil {
			downloadable = sm
			hash = hex.EncodeToString(sm.GetFileSHA256())
			extension = extension_from_mimetype(sm.Mimetype)
			data_type = C.gowhatsapp_attachment_type_sticker
			mimetype = sm.GetMimetype()
			length = sm.GetFileLength()
			width, height, thumbnail = sm.GetWidth(), sm.GetHeight(), sm.GetPngThumbnail()
			kind = "STK"
			variants = []media_variant{{key: media_variant_original, label: describe("", mimetype, width, height, 0, "", length)}}
		}
	}
	{
		dm := message.GetDocumentMessage()
		if dm != nil {
			downloadable = dm
			kind = "DOC"
			hash = hex.EncodeToString(dm.GetFileSHA256())
			filename = dm.GetFileName()
			if filename == "" {
				// documents sent by older versions of this plug-in carry their name only as the title
                                // TODO: delete this some day in 2027
				filename = dm.GetTitle()
			}
			extension = filepath.Ext(filename)
			if extension != "" {
				// remove extension from filename for consistency when using file-naming template
				filename = strings.TrimSuffix(filename, extension)
				extension = sanitize_file_name(extension)
			} else {
				extension = extension_from_mimetype(dm.Mimetype)
			}
			filename = sanitize_file_name(filename)
			data_type = C.gowhatsapp_attachment_type_document
			mimetype = dm.GetMimetype()
			length = dm.GetFileLength()
			caption = dm.GetCaption()
			// a preview of the document, such as its first page, if the sender's app made one
			thumbnail = dm.GetJPEGThumbnail()
			cover = document_cover(dm)
			variants = []media_variant{{key: media_variant_original, label: describe(filename+extension, mimetype, 0, 0, 0, "", length),
				note: name_note(extension, mimetype)}}
		}
	}
	if data_type != C.gowhatsapp_attachment_type_none {
		if cover != nil {
			handler.log.Infof("Medium of message %s has a cover to download.", id)
		}
		if filename == "" {
			filename = media_file_name(kind, caption, id, timestamp)
		}
		for i := range variants {
			if variants[i].key == media_variant_original {
				variants[i].sha256 = downloadable.GetFileSHA256()
				variants[i].length = length
			}
			if variants[i].mimetype == "" {
				variants[i].mimetype = mimetype
			}
		}
		// decoded here, the stand-in is made of its pixels; one that is no picture leaves it a box
		thumbnail_rgba, thumbnail_width, thumbnail_height, err := thumbnail_pixels(thumbnail)
		if err != nil && len(thumbnail) > 0 {
			handler.log.Warnf("Thumbnail of message %s not shown: %v", id, err)
		}
		chat := source.Chat.ToNonAD().String()
		sender := source.Sender.ToNonAD().String()
		handler.media.put(chat, id, &media_entry{
			sender:     sender,
			media_key:  downloadable.GetMediaKey(),
			media_type: whatsmeow.GetMediaType(downloadable),
			original:   downloadable,
			cover:      cover,
			variants:   variants,
		})
		caption = escape_text(caption)
		local_path := ""
		if data_type == C.gowhatsapp_attachment_type_image || data_type == C.gowhatsapp_attachment_type_sticker {
			// a picture downloaded before is shown at once, without a stand-in
			local_path = downloaded_media.find(hash, length)
		}
		purple_handle_attachment(handler.account, chat, source.IsGroup, sender, caption, id, timestamp, data_type, filename, extension, mimetype, hash, length, downloadable,
			width, height, thumbnail_rgba, thumbnail_width, thumbnail_height, cover != nil, variants, local_path)
	}
}

// unpreallocated_file hides the *os.File from whatsmeow, so DownloadToFile does not try to
// preallocate it. The media is still written to disk as it arrives.
type unpreallocated_file struct {
	*os.File
}

// fallocate_supported tells whether the file system holding file can preallocate space.
// whatsmeow's DownloadToFile preallocates an *os.File with fallocate(2) and gives up on the
// media host if that fails, which it does on every host where the file system lacks it
// (tmpfs and vfat on older Linux kernels, for example).
func fallocate_supported(file *os.File) bool {
	// the same call whatsmeow makes; on Linux it keeps the file size, so the empty file stays empty
	err := fallocate.Fallocate(file, 1)
	return !errors.Is(err, errors.ErrUnsupported)
}

/*
 * Downloads an attachment to the path asked for, for front-ends other than Pidgin. One downloaded
 * before, found by its hash in the index, is linked there (or copied, across file systems)
 * instead; one downloaded is indexed.
 */
func (handler *Handler) download_attachment(local_file_path string, message whatsmeow.DownloadableMessage) error {
	err := os.MkdirAll(filepath.Dir(local_file_path), 0o755)
	if err != nil {
		return err
	}
	hash := hex.EncodeToString(message.GetFileSHA256())
	length := uint64(0)
	if sized, ok := message.(interface{ GetFileLength() uint64 }); ok {
		length = sized.GetFileLength()
	}
	if found := downloaded_media.find(hash, length); found != "" {
		if err := place_downloaded(found, local_file_path); err == nil {
			return nil
		} else {
			handler.log.Warnf("File %s downloaded before not used for %s: %v", found, local_file_path, err)
		}
	}
	file, err := os.Create(local_file_path)
	if err != nil {
		return err
	}
	err = handler.download_attachment_to(file, message)
	close_err := file.Close()
	if err != nil {
		return err
	}
	if close_err == nil {
		downloaded_media.add(hash, length, local_file_path)
	}
	return close_err
}

// place_downloaded puts a file downloaded before at the path asked for: the file itself, linked, or a copy
func place_downloaded(found string, path string) error {
	if found_info, err := os.Stat(found); err != nil {
		return err
	} else if info, err := os.Stat(path); err == nil && os.SameFile(found_info, info) {
		return nil
	}
	part := path + ".part"
	os.Remove(part)
	if err := os.Link(found, part); err != nil {
		source, err := os.Open(found)
		if err != nil {
			return err
		}
		defer source.Close()
		target, err := os.Create(part)
		if err != nil {
			return err
		}
		_, err = io.Copy(target, source)
		if close_err := target.Close(); err == nil {
			err = close_err
		}
		if err != nil {
			os.Remove(part)
			return err
		}
	}
	return os.Rename(part, path)
}

// download_attachment_to writes the attachment into a file opened for it, which the caller closes
func (handler *Handler) download_attachment_to(file *os.File, message whatsmeow.DownloadableMessage) error {
	return handler.download_attachment_inspected(file, message, nil)
}

// download_attachment_inspected downloads the attachment, its start inspected while the rest comes, if on_start is given
func (handler *Handler) download_attachment_inspected(file *os.File, message whatsmeow.DownloadableMessage, on_start func([]byte)) error {
	var destination whatsmeow.File = file
	if !fallocate_supported(file) {
		destination = unpreallocated_file{file}
	}
	if on_start != nil {
		destination = new_inspecting_file(destination, message.GetMediaKey(), whatsmeow.GetMediaType(message), on_start)
	}
	return handler.client.DownloadToFile(context.TODO(), message, destination)
}
