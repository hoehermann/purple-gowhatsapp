package main

/*
#include "bridge.h"
*/
import "C"

import (
	"context"
	"encoding/hex"
	"errors"
	"mime"
	"os"
	"path/filepath"
	"strings"
	"time"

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
		if strings.ContainsRune("/<>:|?*\x00\\\"", r) {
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
		paired                    = waE2E.ContextInfo_NOT_PAIRED_MEDIA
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
			what := "Photo"
			if hd_follows(im.GetContextInfo()) {
				what = standard_quality
			}
			variants = []media_variant{{key: media_variant_original, label: describe(what, width, height, 0, "", length)}}
			variants = append(variants, hd_announced(im.GetContextInfo())...)
			paired = im.GetContextInfo().GetPairedMediaType()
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
			variants = append(variants, hd_announced(vm.GetContextInfo())...)
			paired = vm.GetContextInfo().GetPairedMediaType()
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
			what := "Audio"
			kind = "AUD"
			if am.GetPTT() {
				what = "Voice message"
				kind = "PTT"
			}
			variants = []media_variant{{key: media_variant_original, label: describe(what, 0, 0, am.GetSeconds(), "", length)}}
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
			variants = []media_variant{{key: media_variant_original, label: describe("Sticker", width, height, 0, "", length)}}
		}
	}
	{
		dm := message.GetDocumentMessage()
		if dm != nil {
			downloadable = dm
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
			variants = []media_variant{{key: media_variant_original, label: describe(filename+extension, 0, 0, 0, "", length)}}
		}
	}
	if data_type != C.gowhatsapp_attachment_type_none {
		if cover != nil {
			handler.log.Infof("Medium of message %s has a cover to download.", id)
		}
		if paired != waE2E.ContextInfo_NOT_PAIRED_MEDIA {
			handler.log.Infof("Medium of message %s is paired: %v", id, paired)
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
			media_key:  downloadable.GetMediaKey(),
			media_type: whatsmeow.GetMediaType(downloadable),
			original:   downloadable,
			cover:      cover,
			variants:   variants,
		})
		caption = escape_text(caption)
		purple_handle_attachment(handler.account, chat, source.IsGroup, sender, caption, id, timestamp, data_type, filename, extension, mimetype, hash, length, downloadable,
			width, height, thumbnail_rgba, thumbnail_width, thumbnail_height, cover != nil, variants)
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

func (handler *Handler) download_attachment(local_file_path string, message whatsmeow.DownloadableMessage) error {
	err := os.MkdirAll(filepath.Dir(local_file_path), 0o755)
	if err != nil {
		return err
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
	return close_err
}

// download_attachment_to writes the attachment into a file opened for it, which the caller closes
func (handler *Handler) download_attachment_to(file *os.File, message whatsmeow.DownloadableMessage) error {
	var destination whatsmeow.File = file
	if !fallocate_supported(file) {
		destination = unpreallocated_file{file}
	}
	return handler.client.DownloadToFile(context.TODO(), message, destination)
}
