package main

import (
	"database/sql"
	"encoding/base64"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
	waLog "go.mau.fi/whatsmeow/util/log"
	"google.golang.org/protobuf/proto"
)

// as the C part tells where a line is logged (gowhatsapp_go_message_logged), without cgo
func gowhatsapp_store_logged_go(handler *Handler, id string, path string, end int64) {
	gowhatsapp_store_logged_edit_go(handler, id, path, end, 0)
}

// the same, for an edit's notice too
func gowhatsapp_store_logged_edit_go(handler *Handler, id string, path string, end int64, edit int) {
	handler.store_logged(id, path, end, edit != 0)
}

// a log as libpurple's HTML logger writes it, each line's end where the store keeps it
func test_log(t *testing.T, lines ...string) (string, []int64) {
	path := filepath.Join(t.TempDir(), "2026-12-03.195844-0500EST.html")
	content := "<html><head><title>Conversation</title></head><body><h1>Conversation</h1><p>\n"
	ends := []int64{}
	for _, line := range lines {
		content += line + "<br>\n"
		ends = append(ends, int64(len(content)))
	}
	if err := os.WriteFile(path, []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	return path, ends
}

func TestLoggedText(t *testing.T) {
	path, ends := test_log(t,
		`<span style="color: #16569E"><span style="font-size: smaller">(19:58:50)</span> <b>MT:</b></span> Тепер, гадаю, знайде путь &amp; &lt;місце&gt;<!--gowhatsapp-message ID1-->`,
		`<span style="font-size: smaller">(20:05:08)</span><b> MT edited the message from 19:58:49: <!--gowhatsapp-text-->Тепер виправлено!<!--gowhatsapp-edit ID1--></b>`,
		`<span style="color: #A82F2F"><span style="font-size: smaller">(10:02:20)</span> <b>A Z:</b></span> <a href="whatsmeow://x">image/png, 4 kB</a><br>Підпис<!--gowhatsapp-message ID2-->`,
	)
	for _, c := range []struct {
		end  int64
		edit bool
		id   string
		want string
	}{
		{ends[0], false, "ID1", "Тепер, гадаю, знайде путь & <місце>"},
		{ends[1], true, "ID1", "Тепер виправлено!"},
		{ends[2], false, "ID2", "Підпис"},
		// the line there is another message's
		{ends[0], false, "ID2", ""},
	} {
		if got := logged_text(path, c.end, c.edit, c.id); got != c.want {
			t.Errorf("%s at %d (edit %v): got %q, want %q", c.id, c.end, c.edit, got, c.want)
		}
	}
	if got := logged_text(filepath.Join(t.TempDir(), "gone.html"), 10, false, "ID1"); got != "" {
		t.Errorf("a log gone: got %q", got)
	}
}

func test_store(t *testing.T) (*Handler, *message_db) {
	db, err := sql.Open("sqlite", ":memory:")
	if err != nil {
		t.Fatal(err)
	}
	db.SetMaxOpenConns(1) // one connection: one in-memory database
	handler := &Handler{account: new(PurpleAccount), username: "16170000000@s.whatsapp.net", log: waLog.Noop}
	handler.open_message_store(db, filepath.Join(t.TempDir(), "none.json"))
	store := handler.message_db()
	if store == nil {
		t.Fatal("no store")
	}
	return handler, store
}

func stored_text(t *testing.T, store *message_db, id string) string {
	var parts string
	if err := store.db.QueryRow(`SELECT parts FROM gowhatsapp_messages WHERE account = $1 AND message_id = $2`, store.owner, id).Scan(&parts); err != nil {
		t.Fatal(err)
	}
	data, _ := base64.StdEncoding.DecodeString(parts)
	var message waE2E.Message
	proto.Unmarshal(data, &message)
	return message_text(&message)
}

func TestStoredTextDroppedOnlyWhenLogged(t *testing.T) {
	handler, store := test_store(t)
	chat, _ := types.ParseJID("120363000000000000@g.us")
	path, ends := test_log(t,
		`<span style="color: #A82F2F"><span style="font-size: smaller">(10:00:00)</span> <b>A Z:</b></span> привіт &amp; бувай<!--gowhatsapp-message PLAIN-->`,
		`<span style="color: #A82F2F"><span style="font-size: smaller">(10:00:01)</span> <b>A Z:</b></span> &gt; питання<br>відповідь<!--gowhatsapp-message REPLY-->`,
	)
	for _, c := range []struct{ id, text string }{{"PLAIN", "привіт & бувай"}, {"REPLY", "відповідь"}, {"NOLOG", "без журналу"}} {
		if !handler.store_message(&waE2E.Message{Conversation: proto.String(c.text)}, c.id, chat, chat, types.MessageSource{Chat: chat}, time.Now()) {
			t.Fatalf("%s not kept", c.id)
		}
		if got := stored_text(t, store, c.id); got != c.text {
			t.Errorf("%s: kept %q before it is logged, want %q", c.id, got, c.text)
		}
	}
	gowhatsapp_store_logged_go(handler, "PLAIN", path, ends[0])
	gowhatsapp_store_logged_go(handler, "REPLY", path, ends[1])
	// the log gives it back as it is: dropped, and read back from there
	if got := stored_text(t, store, "PLAIN"); got != "" {
		t.Errorf("PLAIN: text %q kept, the log having it", got)
	}
	if m := handler.stored_message("PLAIN"); m == nil || message_text(&m.Message) != "привіт & бувай" {
		t.Errorf("PLAIN: read back %+v", m)
	}
	// the line has the quote too: the text kept, and given as kept
	if got := stored_text(t, store, "REPLY"); got != "відповідь" {
		t.Errorf("REPLY: kept %q, want the text", got)
	}
	if m := handler.stored_message("REPLY"); m == nil || message_text(&m.Message) != "відповідь" {
		t.Errorf("REPLY: read back %+v", m)
	}
	if got := stored_text(t, store, "NOLOG"); got != "без журналу" {
		t.Errorf("NOLOG: kept %q, want the text", got)
	}
}

func TestDeletionKept(t *testing.T) {
	handler, store := test_store(t)
	deleted := func(id string) int {
		var d int
		store.db.QueryRow(`SELECT deleted FROM gowhatsapp_messages WHERE account = $1 AND message_id = $2`, store.owner, id).Scan(&d)
		return d
	}
	// a message never kept: its deletion is
	handler.store_deletion("GONE", deleted_for_me_only)
	if deleted("GONE") != deleted_for_me_only {
		t.Errorf("a deletion of a message not kept was not kept")
	}
	// deleted for us, then for everyone by its sender: stays taken out
	handler.store_deleted("GONE")
	if deleted("GONE") != deleted_for_me_only {
		t.Errorf("deleted for us became deleted for everyone")
	}
	handler.store_deleted("ALL")
	if deleted("ALL") != deleted_for_all {
		t.Errorf("deleted for everyone not kept")
	}
	// then for itself by the phone, as it does after a deletion for everyone: no news, kept so
	handler.handle_delete_for_me(types.NewJID("120363000000000000", types.GroupServer), "ALL")
	if deleted("ALL") != deleted_for_all {
		t.Errorf("deleted for everyone became deleted for us by the phone's own deletion")
	}
}

func TestEditKept(t *testing.T) {
	handler, store := test_store(t)
	chat, _ := types.ParseJID("120363000000000000@g.us")
	path, ends := test_log(t,
		`<span style="color: #A82F2F"><span style="font-size: smaller">(10:00:00)</span> <b>A Z:</b></span> перше<!--gowhatsapp-message PLAIN-->`,
		`<span style="font-size: smaller">(10:01:00)</span><b> A Z edited the message from 10:00:00: <!--gowhatsapp-text-->друге<!--gowhatsapp-edit PLAIN--></b>`,
	)
	read_back := func(id string) string {
		if m := handler.stored_message(id); m != nil {
			return message_text(&m.Message)
		}
		return "(none)"
	}
	handler.store_message(&waE2E.Message{Conversation: proto.String("перше")}, "PLAIN", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	gowhatsapp_store_logged_go(handler, "PLAIN", path, ends[0])
	if got := stored_text(t, store, "PLAIN"); got != "" {
		t.Fatalf("PLAIN: text %q kept, the log having it", got)
	}
	// edited with no notice logged (logging off since): the new text kept, not the old line's read back
	handler.store_edit("PLAIN", "третє")
	if got := read_back("PLAIN"); got != "третє" {
		t.Errorf("PLAIN edited, no notice: read back %q", got)
	}
	// and known as edited, for the conversation filled from the logs
	if got := handler.edited_text_only("PLAIN"); got != "третє" {
		t.Errorf("PLAIN edited, no notice: edited text %q", got)
	}
	// a strip read before the edit came does not take its text
	gowhatsapp_store_logged_go(handler, "PLAIN", path, ends[0])
	if got := read_back("PLAIN"); got != "третє" {
		t.Errorf("PLAIN edited, the old line logged again: read back %q", got)
	}
	// edited, its notice logged then: dropped again, read back from the notice
	handler.store_edit("PLAIN", "друге")
	gowhatsapp_store_logged_edit_go(handler, "PLAIN", path, ends[1], 1)
	if got := stored_text(t, store, "PLAIN"); got != "" {
		t.Errorf("PLAIN: edited text %q kept, the notice having it", got)
	}
	if got := read_back("PLAIN"); got != "друге" {
		t.Errorf("PLAIN edited, notice logged: read back %q", got)
	}
	if got := handler.edited_text_only("PLAIN"); got != "друге" {
		t.Errorf("PLAIN edited, notice logged: edited text %q", got)
	}
	// its logged text dropped between the edit reading the message and writing it back: made again on that
	race_path, race_ends := test_log(t,
		`<span style="color: #A82F2F"><span style="font-size: smaller">(10:02:00)</span> <b>A Z:</b></span> перше<!--gowhatsapp-message RACE-->`,
	)
	handler.store_message(&waE2E.Message{Conversation: proto.String("перше")}, "RACE", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	store_edit_read = func(id types.MessageID) {
		store_edit_read = nil
		gowhatsapp_store_logged_go(handler, id, race_path, race_ends[0])
	}
	handler.store_edit("RACE", "друге")
	store_edit_read = nil
	if got := read_back("RACE"); got != "друге" {
		t.Errorf("RACE edited, its text dropped meanwhile: read back %q", got)
	}
	if got := handler.edited_text_only("RACE"); got != "друге" {
		t.Errorf("RACE edited, its text dropped meanwhile: edited text %q", got)
	}
	// a reply's line logged between the edit reading it and writing it back: its text not dropped
	// (the line has the quote too), only where the log has it changed, the edit kept all the same
	reply_path, reply_ends := test_log(t,
		`<span style="color: #A82F2F"><span style="font-size: smaller">(10:02:30)</span> <b>A Z:</b></span> &gt; цитата<br>перше<!--gowhatsapp-message REPLY-->`,
	)
	handler.store_message(&waE2E.Message{Conversation: proto.String("перше")}, "REPLY", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	store_edit_read = func(id types.MessageID) {
		store_edit_read = nil
		gowhatsapp_store_logged_go(handler, id, reply_path, reply_ends[0])
	}
	handler.store_edit("REPLY", "друге")
	store_edit_read = nil
	if got := read_back("REPLY"); got != "друге" {
		t.Errorf("REPLY edited, its line logged meanwhile: read back %q", got)
	}
	// a picture without a caption given one
	handler.store_message(&waE2E.Message{ImageMessage: &waE2E.ImageMessage{Mimetype: proto.String("image/png")}}, "IMAGE", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	handler.store_edit("IMAGE", "підпис")
	if got := read_back("IMAGE"); got != "підпис" {
		t.Errorf("IMAGE: caption read back %q", got)
	}
	// edited twice before the first edit's notice is logged: the latest kept, for both readers
	two_path, two_ends := test_log(t,
		`<span style="color: #A82F2F"><span style="font-size: smaller">(10:03:00)</span> <b>A Z:</b></span> раз<!--gowhatsapp-message TWICE-->`,
		`<span style="font-size: smaller">(10:04:00)</span><b> A Z edited the message from 10:03:00: <!--gowhatsapp-text-->два<!--gowhatsapp-edit TWICE--></b>`,
	)
	handler.store_message(&waE2E.Message{Conversation: proto.String("раз")}, "TWICE", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	gowhatsapp_store_logged_go(handler, "TWICE", two_path, two_ends[0])
	handler.store_edit("TWICE", "два")
	handler.store_edit("TWICE", "три")
	gowhatsapp_store_logged_edit_go(handler, "TWICE", two_path, two_ends[1], 1)
	if got := read_back("TWICE"); got != "три" {
		t.Errorf("TWICE: the older notice logged after the latest edit, read back %q", got)
	}
	if got := handler.edited_text_only("TWICE"); got != "три" {
		t.Errorf("TWICE: the older notice logged after the latest edit, edited text %q", got)
	}
	// a caption taken away: known as an edit, to nothing
	handler.store_edit("IMAGE", "")
	if got, known := handler.edited_text("IMAGE"); got != "" || !known {
		t.Errorf("IMAGE: caption taken away, edited text %q, known %v", got, known)
	}
	if _, known := handler.edited_text("NEVER"); known {
		t.Errorf("NEVER: no such message, yet an edit known")
	}
	// a caption edited, then taken away, before the first edit's notice is logged: taken away still
	cap_path, cap_ends := test_log(t,
		`<span style="font-size: smaller">(10:06:00)</span><b> A Z edited the message from 10:05:00: <!--gowhatsapp-text-->перший<!--gowhatsapp-edit CAPTION--></b>`,
	)
	handler.store_message(&waE2E.Message{ImageMessage: &waE2E.ImageMessage{Mimetype: proto.String("image/png"), Caption: proto.String("нульовий")}}, "CAPTION", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	handler.store_edit("CAPTION", "перший")
	handler.store_edit("CAPTION", "")
	gowhatsapp_store_logged_edit_go(handler, "CAPTION", cap_path, cap_ends[0], 1)
	if got, known := handler.edited_text("CAPTION"); got != "" || !known {
		t.Errorf("CAPTION: taken away, the older notice logged after, edited text %q, known %v", got, known)
	}
	if got := read_back("CAPTION"); got != "" {
		t.Errorf("CAPTION: taken away, the older notice logged after, read back %q", got)
	}
	// the original line logged after the edit was kept: still known as edited
	late_path, late_ends := test_log(t,
		`<span style="color: #A82F2F"><span style="font-size: smaller">(10:07:00)</span> <b>A Z:</b></span> старе<!--gowhatsapp-message LATE-->`,
	)
	handler.store_message(&waE2E.Message{Conversation: proto.String("старе")}, "LATE", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	handler.store_edit("LATE", "нове")
	gowhatsapp_store_logged_go(handler, "LATE", late_path, late_ends[0])
	if got, known := handler.edited_text("LATE"); got != "нове" || !known {
		t.Errorf("LATE: its line logged after the edit, edited text %q, known %v", got, known)
	}
	// another edit kept between this one reading the message and writing it back: that one stands
	handler.store_message(&waE2E.Message{Conversation: proto.String("перше")}, "RIVAL", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	store_edit_read = func(id types.MessageID) {
		store_edit_read = nil
		handler.store_edit(id, "пізніше")
	}
	handler.store_edit("RIVAL", "раніше")
	store_edit_read = nil
	if got := read_back("RIVAL"); got != "пізніше" {
		t.Errorf("RIVAL: another edit kept meanwhile, read back %q", got)
	}
	// another edit kept meanwhile which put back the text as first read: that one stands all the same
	handler.store_message(&waE2E.Message{Conversation: proto.String("перше")}, "BACK", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	store_edit_read = func(id types.MessageID) {
		store_edit_read = nil
		handler.store_edit(id, "перше")
	}
	handler.store_edit("BACK", "друге")
	store_edit_read = nil
	if got := read_back("BACK"); got != "перше" {
		t.Errorf("BACK: another edit kept meanwhile, the text as it was, read back %q", got)
	}
	// another edit kept, logged and its text dropped, between this one reading the message and
	// writing it back: the parts are as they were, yet that one stands
	re_path, re_ends := test_log(t,
		`<span style="color: #A82F2F"><span style="font-size: smaller">(10:08:00)</span> <b>A Z:</b></span> перше<!--gowhatsapp-message RESTRIP-->`,
		`<span style="font-size: smaller">(10:09:00)</span><b> A Z edited the message from 10:08:00: <!--gowhatsapp-text-->пізніше<!--gowhatsapp-edit RESTRIP--></b>`,
	)
	handler.store_message(&waE2E.Message{Conversation: proto.String("перше")}, "RESTRIP", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	gowhatsapp_store_logged_go(handler, "RESTRIP", re_path, re_ends[0])
	store_edit_read = func(id types.MessageID) {
		store_edit_read = nil
		handler.store_edit(id, "пізніше")
		gowhatsapp_store_logged_edit_go(handler, id, re_path, re_ends[1], 1)
	}
	handler.store_edit("RESTRIP", "раніше")
	store_edit_read = nil
	if got := handler.edited_text_only("RESTRIP"); got != "пізніше" {
		t.Errorf("RESTRIP: another edit kept, logged and dropped meanwhile, edited text %q", got)
	}
	// a caption taken away, then given again, that logged and dropped: the older notice, of it
	// taken away, logged after does not take it away again
	again_path, again_ends := test_log(t,
		`<span style="font-size: smaller">(10:11:00)</span><b> A Z edited the message from 10:10:00: <!--gowhatsapp-text--><!--gowhatsapp-edit AGAIN--></b>`,
		`<span style="font-size: smaller">(10:12:00)</span><b> A Z edited the message from 10:10:00: <!--gowhatsapp-text-->знову<!--gowhatsapp-edit AGAIN--></b>`,
	)
	handler.store_message(&waE2E.Message{ImageMessage: &waE2E.ImageMessage{Mimetype: proto.String("image/png"), Caption: proto.String("спершу")}}, "AGAIN", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	handler.store_edit("AGAIN", "")
	handler.store_edit("AGAIN", "знову")
	gowhatsapp_store_logged_edit_go(handler, "AGAIN", again_path, again_ends[1], 1)
	if got := stored_text(t, store, "AGAIN"); got != "" {
		t.Errorf("AGAIN: caption %q kept, the notice having it", got)
	}
	gowhatsapp_store_logged_edit_go(handler, "AGAIN", again_path, again_ends[0], 1)
	if got, known := handler.edited_text("AGAIN"); got != "знову" || !known {
		t.Errorf("AGAIN: the older notice logged after, edited text %q, known %v", got, known)
	}
	if got := read_back("AGAIN"); got != "знову" {
		t.Errorf("AGAIN: the older notice logged after, read back %q", got)
	}
	// deleted: nothing written back
	handler.store_message(&waE2E.Message{Conversation: proto.String("було")}, "GONE", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	handler.store_deleted("GONE")
	handler.store_edit("GONE", "стало")
	if got := stored_text(t, store, "GONE"); got != "" {
		t.Errorf("GONE: deleted, yet %q written back", got)
	}
}

// A message deleted, written again as it comes again: kept deleted, its text not back
func TestDeletedStaysDeleted(t *testing.T) {
	handler, store := test_store(t)
	chat, _ := types.ParseJID("120363000000000000@g.us")
	for _, how := range []struct {
		id     string
		delete func(types.MessageID)
	}{{"FOR_ALL", handler.store_deleted}, {"FOR_ME", func(id types.MessageID) { handler.store_deletion(id, deleted_for_me_only) }}} {
		handler.store_message(&waE2E.Message{Conversation: proto.String("було")}, how.id, chat, chat, types.MessageSource{Chat: chat}, time.Now())
		how.delete(how.id)
		handler.store_message(&waE2E.Message{Conversation: proto.String("було")}, how.id, chat, chat, types.MessageSource{Chat: chat}, time.Now())
		if got := stored_text(t, store, how.id); got != "" {
			t.Errorf("%s: deleted, written again, text %q back", how.id, got)
		}
		if handler.stored_message(how.id) != nil {
			t.Errorf("%s: deleted, written again, read back", how.id)
		}
	}
	// deleted before it came at all
	handler.store_deleted("EARLY")
	handler.store_message(&waE2E.Message{Conversation: proto.String("пізно")}, "EARLY", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	if got := stored_text(t, store, "EARLY"); got != "" {
		t.Errorf("EARLY: deleted before it came, text %q kept", got)
	}
}

// edited_text, the text alone
func (handler *Handler) edited_text_only(id string) string {
	text, _ := handler.edited_text(id)
	return text
}

// A cache file read in again (an earlier try failed) has an older copy of a message edited since: neither stored nor looked up
func TestImportRetryKeepsNewer(t *testing.T) {
	handler, store := test_store(t)
	chat, _ := types.ParseJID("120363000000000000@g.us")
	handler.store_message(&waE2E.Message{Conversation: proto.String("старий")}, "OLD", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	handler.store_edit("OLD", "новий")
	file := filepath.Join(t.TempDir(), "cache.json")
	handler.cachedMessages = []CachedMessage{
		{ID: "OLD", Chat: chat, Sender: chat, Message: waE2E.Message{Conversation: proto.String("старий")}},
		{ID: "FRESH", Chat: chat, Sender: chat, Message: waE2E.Message{Conversation: proto.String("свіжий")}},
	}
	handler.SaveCachedMessages(file)
	handler.cachedMessages = nil
	handler.open_message_store(store.db, file)
	for id, want := range map[string]string{"OLD": "новий", "FRESH": "свіжий"} {
		got := "(none)"
		if m := handler.lookup_cached_message_by_id(id); m != nil {
			got = message_text(&m.Message)
		}
		if got != want {
			t.Errorf("%s: looked up %q, not %q", id, got, want)
		}
	}
	// the write itself keeps one stored whole, its lookup notwithstanding (as when that failed)
	handler.keep_message(&waE2E.Message{Conversation: proto.String("старий")}, "OLD", chat, chat, types.MessageSource{Chat: chat}, time.Now(), 1, true)
	if got := handler.edited_text_only("OLD"); got != "новий" {
		t.Errorf("OLD: read in over the store's, edited text %q", got)
	}
	// and fills one known only by its log
	gowhatsapp_store_logged_go(handler, "LOGGED", "/nonexistent.html", 10)
	handler.keep_message(&waE2E.Message{Conversation: proto.String("записаний")}, "LOGGED", chat, chat, types.MessageSource{Chat: chat}, time.Now(), 2, true)
	if got := stored_text(t, store, "LOGGED"); got != "записаний" {
		t.Errorf("LOGGED: read in, text %q", got)
	}
}

// A message heard before the cache was emptied (by a restart) is found by a word in it all the
// same, as the cache read back at login let it be: among as many of the chat's newest as it holds
func TestWordLookupStored(t *testing.T) {
	handler, _ := test_store(t)
	saved := stored_lookup_limit
	defer func() { stored_lookup_limit = saved }()
	limit := 3
	stored_lookup_limit = func(*Handler) int { return limit }
	chat, _ := types.ParseJID("120363000000000000@g.us")
	other, _ := types.ParseJID("120363000000000001@g.us")
	at := time.Now().Add(-time.Hour)
	next := func() time.Time { at = at.Add(time.Minute); return at }
	store := func(id string, message *waE2E.Message, in types.JID) {
		handler.store_message(message, id, in, in, types.MessageSource{Chat: in}, next())
	}
	store("APPLE", &waE2E.Message{Conversation: proto.String("стигле яблуко")}, chat)
	path, ends := test_log(t,
		`<span style="color: #A82F2F"><span style="font-size: smaller">(10:00:00)</span> <b>A Z:</b></span> груша в журналі<!--gowhatsapp-message PEAR-->`,
	)
	store("PEAR", &waE2E.Message{Conversation: proto.String("груша в журналі")}, chat)
	gowhatsapp_store_logged_go(handler, "PEAR", path, ends[0])
	store("POLL", &waE2E.Message{PollCreationMessage: &waE2E.PollCreationMessage{Name: proto.String("Що на обід?")}}, chat)
	store("GONE", &waE2E.Message{Conversation: proto.String("стерта слива")}, chat)
	handler.store_deletion("GONE", deleted_for_all)
	store("ELSE", &waE2E.Message{Conversation: proto.String("чуже яблуко")}, other)
	handler.cachedMessages = nil
	found := func(m *CachedMessage) string {
		if m == nil {
			return "(none)"
		}
		return m.ID
	}
	for _, c := range []struct{ word, want string }{
		{"яблуко", "APPLE"}, // the oldest of the three newest, the deleted not counted
		{"груша", "PEAR"},   // its text dropped once logged: read from the log
		{"слива", "(none)"}, // deleted
	} {
		if got := found(handler.lookup_cached_message_by_substring(chat, c.word)); got != c.want {
			t.Errorf("%q: found %s, not %s", c.word, got, c.want)
		}
	}
	if got := found(handler.lookup_cached_poll(chat, "обід")); got != "POLL" {
		t.Errorf("poll: found %s, not POLL", got)
	}
	if got := found(handler.lookup_cached_message_by_substring(other, "яблуко")); got != "ELSE" {
		t.Errorf("other chat: found %s, not ELSE", got)
	}
	// two in the same second, as WhatsApp's times go: the one that came later found
	same := next()
	handler.store_message(&waE2E.Message{Conversation: proto.String("перша вишня")}, "CHERRY1", chat, chat, types.MessageSource{Chat: chat}, same)
	handler.store_message(&waE2E.Message{Conversation: proto.String("друга вишня")}, "CHERRY2", chat, chat, types.MessageSource{Chat: chat}, same)
	if got := found(handler.lookup_cached_message_by_substring(chat, "вишня")); got != "CHERRY2" {
		t.Errorf("same second: found %s, not CHERRY2", got)
	}
	// beyond as many as the cache holds (the two above among the newest now)
	limit = 4
	if got := found(handler.lookup_cached_message_by_substring(chat, "яблуко")); got != "(none)" {
		t.Errorf("beyond the limit: found %s", got)
	}
	limit = 0
	if got := found(handler.lookup_cached_message_by_substring(chat, "груша")); got != "(none)" {
		t.Errorf("no cache: found %s", got)
	}
}

// A table made before its rows had their order is given it, the rows in it kept
func TestSeqAdded(t *testing.T) {
	db, err := sql.Open("sqlite", ":memory:")
	if err != nil {
		t.Fatal(err)
	}
	db.SetMaxOpenConns(1)
	if _, err := db.Exec(strings.Replace(messages_schema, "\tseq        BIGINT NOT NULL DEFAULT 0,\n", "", 1)); err != nil {
		t.Fatal(err)
	}
	if _, err := db.Exec(`INSERT INTO gowhatsapp_messages (account, message_id, chat) VALUES ('16170000000@s.whatsapp.net', 'OLD', '120363000000000000@g.us')`); err != nil {
		t.Fatal(err)
	}
	handler := &Handler{account: new(PurpleAccount), username: "16170000000@s.whatsapp.net", log: waLog.Noop}
	handler.open_message_store(db, filepath.Join(t.TempDir(), "none.json"))
	if handler.message_db() == nil {
		t.Fatal("no store")
	}
	var seq int64
	if err := db.QueryRow(`SELECT seq FROM gowhatsapp_messages WHERE message_id = 'OLD'`).Scan(&seq); err != nil || seq != 0 {
		t.Errorf("old row: seq %d, %v", seq, err)
	}
	// and opened again, as it is now
	handler.open_message_store(db, filepath.Join(t.TempDir(), "none.json"))
	if handler.message_db() == nil {
		t.Fatal("no store opened again")
	}
}

// The old cache file read in again, one of two messages of the same second read in by the try
// before: ordered as in the file all the same, whether the try before gave it its place in the
// file (the newer one read in then) or, as an earlier revision did, the time it was read in (the
// older one); and looked up after a message kept since, not found in the cache before it
func TestImportOrder(t *testing.T) {
	for name, earlier := range map[string]struct {
		index int
		seq   int64
	}{"FILE": {1, 2}, "TIME": {0, time.Now().UnixNano()}} {
		t.Run(name, func(t *testing.T) {
			handler, store := test_store(t)
			saved := stored_lookup_limit
			defer func() { stored_lookup_limit = saved }()
			stored_lookup_limit = func(*Handler) int { return 10 }
			chat, _ := types.ParseJID("120363000000000000@g.us")
			same := time.Now().Add(-time.Hour).Truncate(time.Second)
			handler.cachedMessages = []CachedMessage{
				{ID: "OLDER", Chat: chat, Sender: chat, Timestamp: same, Message: waE2E.Message{Conversation: proto.String("старша груша")}},
				{ID: "NEWER", Chat: chat, Sender: chat, Timestamp: same, Message: waE2E.Message{Conversation: proto.String("молодша груша")}},
			}
			// read in by the try before, the other one failed
			first := &handler.cachedMessages[earlier.index]
			handler.keep_message(&first.Message, first.ID, chat, chat, types.MessageSource{Chat: chat}, same, earlier.seq, true)
			file := filepath.Join(t.TempDir(), "cache.json")
			handler.SaveCachedMessages(file)
			handler.cachedMessages = nil
			// heard after it, a restart since
			handler.store_message(&waE2E.Message{Conversation: proto.String("нова груша")}, "SINCE", chat, chat, types.MessageSource{Chat: chat}, time.Now())
			handler.open_message_store(store.db, file)
			found := func(needle string) string {
				if m := handler.lookup_cached_message_by_substring(chat, needle); m != nil {
					return m.ID
				}
				return "(none)"
			}
			if got := found("груша"); got != "SINCE" {
				t.Errorf("found %s, not SINCE", got)
			}
			if got := found("ша груша"); got != "NEWER" {
				t.Errorf("found %s, not NEWER", got)
			}
			handler.cachedMessages = nil
			if got := found("ша груша"); got != "NEWER" {
				t.Errorf("the cache emptied: found %s, not NEWER", got)
			}
		})
	}
}

// The same with no word looked up among the messages kept (message-cache-size 0): those of the
// file found in the cache, in its order, the one read in before as the store has it now (edited since)
func TestImportOrderCacheOnly(t *testing.T) {
	handler, store := test_store(t)
	saved := stored_lookup_limit
	defer func() { stored_lookup_limit = saved }()
	stored_lookup_limit = func(*Handler) int { return 0 }
	chat, _ := types.ParseJID("120363000000000000@g.us")
	same := time.Now().Add(-time.Hour).Truncate(time.Second)
	handler.cachedMessages = []CachedMessage{
		{ID: "OLDER", Chat: chat, Sender: chat, Timestamp: same, Message: waE2E.Message{Conversation: proto.String("старша груша")}},
		{ID: "NEWER", Chat: chat, Sender: chat, Timestamp: same, Message: waE2E.Message{Conversation: proto.String("молодша груша")}},
		{ID: "GONE", Chat: chat, Sender: chat, Timestamp: same, Message: waE2E.Message{Conversation: proto.String("зникла груша")}},
		{ID: "BROKEN", Chat: chat, Sender: chat, Timestamp: same, Message: waE2E.Message{Conversation: proto.String("зламана слива")}},
	}
	// read in by the try before, the older one failed; one edited since, one deleted, one not to be read back
	for _, i := range []int{1, 2, 3} {
		first := &handler.cachedMessages[i]
		handler.keep_message(&first.Message, first.ID, chat, chat, types.MessageSource{Chat: chat}, same, int64(i+1), true)
	}
	handler.store_edit("NEWER", "молодша груша, нова")
	handler.store_deleted("GONE")
	if _, err := store.db.Exec(`UPDATE gowhatsapp_messages SET parts = '!' WHERE message_id = 'BROKEN'`); err != nil {
		t.Fatal(err)
	}
	file := filepath.Join(t.TempDir(), "cache.json")
	handler.SaveCachedMessages(file)
	handler.cachedMessages = nil
	handler.open_message_store(store.db, file)
	m := handler.lookup_cached_message_by_substring(chat, "груша")
	if m == nil || m.ID != "NEWER" || message_text(&m.Message) != "молодша груша, нова" {
		got := "(none)"
		if m != nil {
			got = m.ID + " " + message_text(&m.Message)
		}
		t.Errorf("found %s, not NEWER as edited", got)
	}
	if m := handler.lookup_cached_message_by_substring(chat, "старша"); m == nil || m.ID != "OLDER" {
		t.Errorf("OLDER not found")
	}
	if m := handler.lookup_cached_message_by_substring(chat, "зникла"); m != nil {
		t.Errorf("GONE found, deleted")
	}
	// the file's copy of one not read back kept, and the file for another try
	if m := handler.lookup_cached_message_by_substring(chat, "слива"); m == nil || m.ID != "BROKEN" {
		t.Errorf("BROKEN not found")
	}
	if _, err := os.Stat(file); err != nil {
		t.Errorf("the file not kept for another try: %v", err)
	}
}

// One of the old cache file failed to be read into the store: found by a word in its order among
// those kept all the same, before an older one read in, after a newer one, and one kept since
func TestImportPartial(t *testing.T) {
	for _, failing := range []string{"OLDER", "NEWER"} {
		t.Run(failing, func(t *testing.T) {
			handler, store := test_store(t)
			saved := stored_lookup_limit
			defer func() { stored_lookup_limit = saved }()
			stored_lookup_limit = func(*Handler) int { return 10 }
			chat, _ := types.ParseJID("120363000000000000@g.us")
			same := time.Now().Add(-time.Hour).Truncate(time.Second)
			handler.cachedMessages = []CachedMessage{
				{ID: "OLDER", Chat: chat, Sender: chat, Timestamp: same, Message: waE2E.Message{Conversation: proto.String("старша груша")}},
				{ID: "NEWER", Chat: chat, Sender: chat, Timestamp: same, Message: waE2E.Message{Conversation: proto.String("молодша груша")}},
			}
			file := filepath.Join(t.TempDir(), "cache.json")
			handler.SaveCachedMessages(file)
			handler.cachedMessages = nil
			if _, err := store.db.Exec(`CREATE TRIGGER failing BEFORE INSERT ON gowhatsapp_messages WHEN NEW.message_id = '` + failing + `' BEGIN SELECT RAISE(ABORT, 'failing'); END`); err != nil {
				t.Fatal(err)
			}
			handler.open_message_store(store.db, file)
			found := func(needle string) string {
				if m := handler.lookup_cached_message_by_substring(chat, needle); m != nil {
					return m.ID
				}
				return "(none)"
			}
			if got := found("груша"); got != "NEWER" {
				t.Errorf("found %s, not NEWER", got)
			}
			if m := handler.lookup_cached_message_by_id(failing); m == nil {
				t.Errorf("%s not found by its ID", failing)
			}
			if _, err := os.Stat(file); err != nil {
				t.Errorf("the file not kept for another try: %v", err)
			}
			handler.store_message(&waE2E.Message{Conversation: proto.String("нова груша")}, "SINCE", chat, chat, types.MessageSource{Chat: chat}, time.Now())
			handler.cachedMessages = handler.cachedMessages[:1] // SINCE kept, not in the cache (as after a restart)
			if got := found("груша"); got != "SINCE" {
				t.Errorf("found %s, not SINCE", got)
			}
		})
	}
}

// Messages kept looked up by a word in the order they came in, as in the cache, not by when they
// were sent: one that came late, sent before, is the newer
func TestWordLookupArrival(t *testing.T) {
	handler, _ := test_store(t)
	saved := stored_lookup_limit
	defer func() { stored_lookup_limit = saved }()
	stored_lookup_limit = func(*Handler) int { return 1 }
	chat, _ := types.ParseJID("120363000000000000@g.us")
	handler.store_message(&waE2E.Message{Conversation: proto.String("перша слива")}, "FIRST", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	handler.store_message(&waE2E.Message{Conversation: proto.String("пізня слива")}, "LATE", chat, chat, types.MessageSource{Chat: chat}, time.Now().Add(-time.Hour))
	if m := handler.lookup_cached_message_by_substring(chat, "слива"); m == nil || m.ID != "LATE" {
		t.Errorf("not LATE found")
	}
}

// A chat cleared: its messages kept by either of its addresses forgotten
func TestClearedAliases(t *testing.T) {
	handler, store := test_store(t)
	pn, _ := types.ParseJID("16170000001@s.whatsapp.net")
	lid, _ := types.ParseJID("123456789012345@lid")
	other, _ := types.ParseJID("16170000002@s.whatsapp.net")
	for id, chat := range map[string]types.JID{"BY_PN": pn, "BY_LID": lid, "OTHER": other} {
		handler.store_message(&waE2E.Message{Conversation: proto.String(id)}, id, chat, chat, types.MessageSource{Chat: chat}, time.Now())
	}
	if aliases := handler.chat_addresses(pn, pn, lid); len(aliases) != 2 {
		t.Errorf("aliases %v", aliases)
	}
	handler.store_cleared(handler.chat_addresses(pn, lid)...)
	var left []string
	rows, err := store.db.Query(`SELECT message_id FROM gowhatsapp_messages`)
	if err != nil {
		t.Fatal(err)
	}
	for rows.Next() {
		var id string
		rows.Scan(&id)
		left = append(left, id)
	}
	rows.Close()
	if len(left) != 1 || left[0] != "OTHER" {
		t.Errorf("left %v", left)
	}
}

// The order not read as the store was opened (the database failing then): read before a message
// is kept, not ordered before those kept already
func TestSeqFloorLate(t *testing.T) {
	handler, store := test_store(t)
	chat, _ := types.ParseJID("120363000000000000@g.us")
	ahead := time.Now().Add(time.Hour).UnixNano()
	handler.keep_message(&waE2E.Message{Conversation: proto.String("з майбутнього")}, "AHEAD", chat, chat, types.MessageSource{Chat: chat}, time.Now(), ahead, false)
	last_seq.Store(0) // a new process
	store.known = false
	handler.store_message(&waE2E.Message{Conversation: proto.String("тепер")}, "NOW", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	var seq int64
	if err := store.db.QueryRow(`SELECT seq FROM gowhatsapp_messages WHERE message_id = 'NOW'`).Scan(&seq); err != nil || seq <= ahead {
		t.Errorf("NOW: seq %d, not after %d (%v)", seq, ahead, err)
	}
}

// The clock set back before a restart: the order goes on from the latest kept
func TestSeqFloor(t *testing.T) {
	handler, store := test_store(t)
	chat, _ := types.ParseJID("120363000000000000@g.us")
	ahead := time.Now().Add(time.Hour).UnixNano()
	handler.keep_message(&waE2E.Message{Conversation: proto.String("з майбутнього")}, "AHEAD", chat, chat, types.MessageSource{Chat: chat}, time.Now(), ahead, false)
	last_seq.Store(0) // a new process
	handler.open_message_store(store.db, filepath.Join(t.TempDir(), "none.json"))
	if seq := next_seq(); seq <= ahead {
		t.Errorf("next %d, not after %d", seq, ahead)
	}
}

// Rows kept before that cannot be read: one the store fails to look up, maybe deleted since, not
// found till it can be; one it fails to decode found as the file has it, by its ID, and by a word
// only as one not read in, which a message kept since comes before; the file kept for another try.
// Whether or not a word is looked up among those kept.
func TestImportUnreadable(t *testing.T) {
	for _, limit := range []int{10, 0} {
		t.Run(fmt.Sprint(limit), func(t *testing.T) {
			handler, store := test_store(t)
			saved := stored_lookup_limit
			defer func() { stored_lookup_limit = saved }()
			stored_lookup_limit = func(*Handler) int { return limit }
			chat, _ := types.ParseJID("120363000000000000@g.us")
			sent := time.Now().Add(-time.Hour).Truncate(time.Second)
			handler.cachedMessages = []CachedMessage{
				{ID: "UNREAD", Chat: chat, Sender: chat, Timestamp: sent, Message: waE2E.Message{Conversation: proto.String("стара вишня")}},
				{ID: "BROKEN", Chat: chat, Sender: chat, Timestamp: sent, Message: waE2E.Message{Conversation: proto.String("зламана вишня")}},
			}
			file := filepath.Join(t.TempDir(), "cache.json")
			handler.SaveCachedMessages(file)
			handler.cachedMessages = nil
			// a deletion mark that is no number: not to be looked up; parts that are no base64: not to be read back
			if _, err := store.db.Exec(`INSERT INTO gowhatsapp_messages (account, message_id, chat, deleted) VALUES ($1, 'UNREAD', $2, 'x')`, store.owner, chat.String()); err != nil {
				t.Fatal(err)
			}
			if _, err := store.db.Exec(`INSERT INTO gowhatsapp_messages (account, message_id, chat, parts, seq) VALUES ($1, 'BROKEN', $2, '!', 1)`, store.owner, chat.String()); err != nil {
				t.Fatal(err)
			}
			handler.open_message_store(store.db, file)
			if handler.lookup_cached_message_by_id("UNREAD") != nil {
				t.Errorf("UNREAD found by its ID, not known whether deleted")
			}
			if handler.lookup_cached_message_by_substring(chat, "стара вишня") != nil {
				t.Errorf("UNREAD found by a word, not known whether deleted")
			}
			if m := handler.lookup_cached_message_by_id("BROKEN"); m == nil || message_text(&m.Message) != "зламана вишня" {
				t.Errorf("BROKEN not found by its ID")
			}
			if m := handler.lookup_cached_message_by_substring(chat, "вишня"); m == nil || m.ID != "BROKEN" {
				t.Errorf("BROKEN not found by a word")
			}
			if _, err := os.Stat(file); err != nil {
				t.Errorf("the file not kept for another try: %v", err)
			}
			if limit == 0 {
				return
			}
			handler.store_message(&waE2E.Message{Conversation: proto.String("нова вишня")}, "SINCE", chat, chat, types.MessageSource{Chat: chat}, time.Now())
			if m := handler.lookup_cached_message_by_substring(chat, "вишня"); m == nil || m.ID != "SINCE" {
				t.Errorf("not SINCE found")
			}
		})
	}
}

// A chat cleared while the old cache file is kept for another try: its messages taken out of the
// file, not read in again; those of another chat read in as the file is
func TestClearedOldFile(t *testing.T) {
	handler, store := test_store(t)
	cleared, _ := types.ParseJID("120363000000000001@g.us")
	other, _ := types.ParseJID("120363000000000002@g.us")
	sent := time.Now().Add(-time.Hour).Truncate(time.Second)
	handler.cachedMessages = []CachedMessage{
		{ID: "CLEARED_FAILED", Chat: cleared, Sender: cleared, Timestamp: sent, Message: waE2E.Message{Conversation: proto.String("one")}},
		{ID: "CLEARED_READ", Chat: cleared, Sender: cleared, Timestamp: sent, Message: waE2E.Message{Conversation: proto.String("two")}},
		{ID: "OTHER_FAILED", Chat: other, Sender: other, Timestamp: sent, Message: waE2E.Message{Conversation: proto.String("three")}},
	}
	file := filepath.Join(t.TempDir(), "cache.json")
	handler.SaveCachedMessages(file)
	handler.cachedMessages = nil
	if _, err := store.db.Exec(`CREATE TRIGGER failing BEFORE INSERT ON gowhatsapp_messages WHEN NEW.message_id LIKE '%_FAILED' BEGIN SELECT RAISE(ABORT, 'failing'); END`); err != nil {
		t.Fatal(err)
	}
	handler.open_message_store(store.db, file)
	if _, err := os.Stat(file); err != nil {
		t.Fatalf("the file not kept for another try: %v", err)
	}
	handler.store_cleared(cleared)
	if _, err := store.db.Exec(`DROP TRIGGER failing`); err != nil {
		t.Fatal(err)
	}
	handler.cachedMessages = nil
	handler.open_message_store(store.db, file)
	for id, want := range map[string]bool{"CLEARED_FAILED": false, "CLEARED_READ": false, "OTHER_FAILED": true} {
		if got := handler.stored_message(id) != nil; got != want {
			t.Errorf("%s kept: %v", id, got)
		}
	}
	if _, err := os.Stat(file + ".imported"); err != nil {
		t.Errorf("the file not read in whole: %v", err)
	}
}

// Our message looked up by a word among those kept too, not another's that came later
func TestOwnWordLookupStored(t *testing.T) {
	handler, _ := test_store(t)
	saved := stored_lookup_limit
	defer func() { stored_lookup_limit = saved }()
	stored_lookup_limit = func(*Handler) int { return 10 }
	chat, _ := types.ParseJID("120363000000000000@g.us")
	handler.store_message(&waE2E.Message{Conversation: proto.String("моє яблуко")}, "MINE", chat, chat, types.MessageSource{Chat: chat, IsFromMe: true}, time.Now())
	handler.store_message(&waE2E.Message{Conversation: proto.String("чуже яблуко")}, "THEIRS", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	if m := handler.lookup_own_message_by_substring(chat, "яблуко"); m == nil || m.ID != "MINE" {
		t.Errorf("not MINE found")
	}
}

// A message referred to from another chat (a reaction to it, its deletion): not described there
func TestDescribedInItsChat(t *testing.T) {
	handler, _ := test_store(t)
	chat, _ := types.ParseJID("120363000000000001@g.us")
	other, _ := types.ParseJID("120363000000000002@g.us")
	handler.store_message(&waE2E.Message{Conversation: proto.String("таємна груша")}, "SECRET", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	if got := handler.describe_cached_message(chat, "SECRET"); !strings.Contains(got, "таємна груша") {
		t.Errorf("in its chat: %s", got)
	}
	if got := handler.describe_cached_message(other, "SECRET"); strings.Contains(got, "груша") {
		t.Errorf("in another chat: %s", got)
	}
}

// A chat cleared while the old cache file is kept, the file not to be rewritten: the chat noted as
// cleared keeps its messages from being read in; the note gone once the file is read in whole
func TestClearedOldFileUnwritten(t *testing.T) {
	handler, store := test_store(t)
	cleared, _ := types.ParseJID("120363000000000001@g.us")
	other, _ := types.ParseJID("120363000000000002@g.us")
	sent := time.Now().Add(-time.Hour).Truncate(time.Second)
	handler.cachedMessages = []CachedMessage{
		{ID: "CLEARED_FAILED", Chat: cleared, Sender: cleared, Timestamp: sent, Message: waE2E.Message{Conversation: proto.String("one")}},
		{ID: "OTHER_FAILED", Chat: other, Sender: other, Timestamp: sent, Message: waE2E.Message{Conversation: proto.String("two")}},
	}
	file := filepath.Join(t.TempDir(), "cache.json")
	handler.SaveCachedMessages(file)
	handler.cachedMessages = nil
	if _, err := store.db.Exec(`CREATE TRIGGER failing BEFORE INSERT ON gowhatsapp_messages WHEN NEW.message_id LIKE '%_FAILED' BEGIN SELECT RAISE(ABORT, 'failing'); END`); err != nil {
		t.Fatal(err)
	}
	handler.open_message_store(store.db, file)
	// where the new file would be written, a directory: the rewriting fails
	if err := os.Mkdir(file+".new", 0700); err != nil {
		t.Fatal(err)
	}
	handler.store_cleared(cleared)
	if err := handler.message_db().unfile([]types.JID{cleared}); err == nil {
		t.Fatal("the file rewritten")
	}
	if _, err := store.db.Exec(`DROP TRIGGER failing`); err != nil {
		t.Fatal(err)
	}
	handler.cachedMessages = nil
	handler.open_message_store(store.db, file)
	for id, want := range map[string]bool{"CLEARED_FAILED": false, "OTHER_FAILED": true} {
		if got := handler.stored_message(id) != nil; got != want {
			t.Errorf("%s kept: %v", id, got)
		}
	}
	if handler.lookup_cached_message_by_id("CLEARED_FAILED") != nil {
		t.Errorf("CLEARED_FAILED in the cache")
	}
	if _, err := os.Stat(file + ".imported"); err != nil {
		t.Errorf("the file not read in whole: %v", err)
	}
	if left, err := handler.cleared_since(); err != nil || len(left) != 0 {
		t.Errorf("cleared chats still noted: %v %v", left, err)
	}
}

// A chat cleared while the old cache file cannot be looked at (its directory not to be searched):
// the chat noted as cleared all the same, for the file may be read in later
func TestClearedOldFileUnseen(t *testing.T) {
	if os.Geteuid() == 0 {
		t.Skip("permissions not checked for root")
	}
	handler, store := test_store(t)
	cleared, _ := types.ParseJID("120363000000000001@g.us")
	dir := filepath.Join(t.TempDir(), "unseen")
	if err := os.Mkdir(dir, 0700); err != nil {
		t.Fatal(err)
	}
	file := filepath.Join(dir, "cache.json")
	handler.cachedMessages = []CachedMessage{{ID: "CLEARED", Chat: cleared, Sender: cleared, Message: waE2E.Message{Conversation: proto.String("one")}}}
	handler.SaveCachedMessages(file)
	handler.cachedMessages = nil
	handler.message_db().old_file = file
	if err := os.Chmod(dir, 0600); err != nil {
		t.Fatal(err)
	}
	defer os.Chmod(dir, 0700)
	handler.store_cleared(cleared)
	if err := os.Chmod(dir, 0700); err != nil {
		t.Fatal(err)
	}
	if noted, err := handler.cleared_since(); err != nil || len(noted) != 1 {
		t.Errorf("cleared chats noted: %v %v", noted, err)
	}
	handler.open_message_store(store.db, file)
	if handler.stored_message("CLEARED") != nil {
		t.Errorf("CLEARED read in")
	}
}

// The messages of a chat's addresses forgotten and each noted as cleared at once: none if a note
// fails, the old cache file, with a message not read in yet, left as it is too
func TestClearedAtOnce(t *testing.T) {
	handler, store := test_store(t)
	pn, _ := types.ParseJID("16170000001@s.whatsapp.net")
	lid, _ := types.ParseJID("123456789012345@lid")
	file := filepath.Join(t.TempDir(), "cache.json")
	handler.cachedMessages = []CachedMessage{{ID: "FILED", Chat: pn, Sender: pn, Message: waE2E.Message{Conversation: proto.String("one")}}}
	handler.SaveCachedMessages(file)
	handler.cachedMessages = nil
	handler.message_db().old_file = file
	filed := func() bool {
		data, err := os.ReadFile(file)
		if err != nil {
			t.Fatal(err)
		}
		return strings.Contains(string(data), "FILED")
	}
	handler.store_message(&waE2E.Message{Conversation: proto.String("two")}, "BY_PN", pn, pn, types.MessageSource{Chat: pn}, time.Now())
	handler.store_message(&waE2E.Message{Conversation: proto.String("three")}, "BY_LID", lid, lid, types.MessageSource{Chat: lid}, time.Now())
	if _, err := store.db.Exec(`CREATE TRIGGER failing BEFORE INSERT ON gowhatsapp_cleared WHEN NEW.chat LIKE '%@lid' BEGIN SELECT RAISE(ABORT, 'failing'); END`); err != nil {
		t.Fatal(err)
	}
	handler.store_cleared(pn, lid)
	for _, id := range []string{"BY_PN", "BY_LID"} {
		if handler.stored_message(id) == nil {
			t.Errorf("%s forgotten, the clear not noted", id)
		}
	}
	if noted, err := handler.cleared_since(); err != nil || len(noted) != 0 {
		t.Errorf("cleared chats noted: %v %v", noted, err)
	}
	if !filed() {
		t.Errorf("FILED taken out of the file, the clear not noted")
	}
	if _, err := store.db.Exec(`DROP TRIGGER failing`); err != nil {
		t.Fatal(err)
	}
	handler.store_cleared(pn, lid)
	for _, id := range []string{"BY_PN", "BY_LID"} {
		if handler.stored_message(id) != nil {
			t.Errorf("%s not forgotten", id)
		}
	}
	if noted, err := handler.cleared_since(); err != nil || len(noted) != 2 {
		t.Errorf("cleared chats noted: %v %v", noted, err)
	}
	if filed() {
		t.Errorf("FILED not taken out of the file")
	}
}

// A message of the old cache file the store failed to look up as the file was read, once it can
// be: as the store has it, by its ID and by a word, whether or not a word is looked up among those kept
func TestUnreadSettled(t *testing.T) {
	path, ends := test_log(t,
		`<span style="font-size: smaller">(10:01:00)</span><b> A Z edited the message from 10:00:00: <!--gowhatsapp-text-->нова вишня<!--gowhatsapp-edit UNREAD--></b>`,
	)
	chat, _ := types.ParseJID("120363000000000000@g.us")
	data, err := proto.Marshal(&waE2E.Message{Conversation: proto.String("нова вишня")})
	if err != nil {
		t.Fatal(err)
	}
	const no_result = "(none)" // not one found with no text
	const unread = "(unread)"  // found by its ID only, marked so
	for _, limit := range []int{10, 0} {
		for name, state := range map[string]struct {
			mend string
			args []any
			want string // the text found, or no_result
		}{
			"deleted": {`UPDATE gowhatsapp_messages SET deleted = 1`, nil, no_result},
			"for me":  {`UPDATE gowhatsapp_messages SET deleted = 2, chat = ''`, nil, no_result},
			"none":    {`DELETE FROM gowhatsapp_messages`, nil, "стара вишня"},
			"edited":  {`UPDATE gowhatsapp_messages SET deleted = 0, parts = $1`, []any{base64.StdEncoding.EncodeToString(data)}, "нова вишня"},
			"logged":  {`UPDATE gowhatsapp_messages SET deleted = 0, chat = '', log_path = $1, log_end = $2, log_edit = 1`, []any{path, ends[0]}, "нова вишня"},
			// there, but not to be read now: a time that is no number
			"failing": {`UPDATE gowhatsapp_messages SET deleted = 0, sent = 'x'`, nil, no_result},
			// nor its text, kept in a log which is no file
			"no log": {`UPDATE gowhatsapp_messages SET deleted = 0, parts = '', log_path = $1, log_end = 10`, []any{t.TempDir()}, unread},
			// never to be read: the file's text, or that of an edit the log has
			"damaged":        {`UPDATE gowhatsapp_messages SET deleted = 0, parts = '!'`, nil, "стара вишня"},
			"damaged logged": {`UPDATE gowhatsapp_messages SET deleted = 0, parts = '!', log_path = $1, log_end = $2, log_edit = 1`, []any{path, ends[0]}, "нова вишня"},
		} {
			t.Run(fmt.Sprint(name, " ", limit), func(t *testing.T) {
				handler, store := test_store(t)
				saved := stored_lookup_limit
				defer func() { stored_lookup_limit = saved }()
				stored_lookup_limit = func(*Handler) int { return limit }
				handler.cachedMessages = []CachedMessage{{ID: "UNREAD", Chat: chat, Sender: chat, Message: waE2E.Message{Conversation: proto.String("стара вишня")}}}
				file := filepath.Join(t.TempDir(), "cache.json")
				handler.SaveCachedMessages(file)
				handler.cachedMessages = nil
				if _, err := store.db.Exec(`INSERT INTO gowhatsapp_messages (account, message_id, chat, deleted) VALUES ($1, 'UNREAD', $2, 'x')`, store.owner, chat.String()); err != nil {
					t.Fatal(err)
				}
				handler.open_message_store(store.db, file)
				if _, err := store.db.Exec(state.mend, state.args...); err != nil {
					t.Fatal(err)
				}
				for how, m := range map[string]*CachedMessage{
					"a word": handler.lookup_cached_message_by_substring(chat, "вишня"),
					"its ID": handler.lookup_cached_message_by_id("UNREAD"),
				} {
					got := no_result
					if m != nil {
						got = message_text(&m.Message)
						if m.unread && got == "" {
							got = unread
						}
					}
					if state.want == unread && how == "a word" && got == no_result {
						continue
					}
					if got != state.want {
						t.Errorf("by %s: %q, not %q", how, got, state.want)
					}
				}
				// one the store has whole, whatever was found, is asked about again: deleted since, not
				// found; one it has not is settled, deleted from the cache as from the store
				if name == "none" || name == "logged" {
					return
				}
				if _, err := store.db.Exec(`UPDATE gowhatsapp_messages SET deleted = 1`); err != nil {
					t.Fatal(err)
				}
				if handler.lookup_cached_message_by_id("UNREAD") != nil || handler.lookup_cached_message_by_substring(chat, "вишня") != nil {
					t.Errorf("found, deleted since")
				}
			})
		}
	}
}

// A message an earlier try failed to read in, edited since, the edit known by its notice in the log
// only: read in with the edit's text, not the file's; so found too if it fails again
func TestImportLoggedEdit(t *testing.T) {
	path, ends := test_log(t,
		`<span style="font-size: smaller">(10:01:00)</span><b> A Z edited the message from 10:00:00: <!--gowhatsapp-text-->нова слива<!--gowhatsapp-edit EDITED--></b>`,
	)
	chat, _ := types.ParseJID("120363000000000000@g.us")
	for _, limit := range []int{10, 0} {
		for _, failing := range []bool{false, true} {
			t.Run(fmt.Sprint(limit, " ", failing), func(t *testing.T) {
				handler, store := test_store(t)
				saved := stored_lookup_limit
				defer func() { stored_lookup_limit = saved }()
				stored_lookup_limit = func(*Handler) int { return limit }
				handler.cachedMessages = []CachedMessage{{ID: "EDITED", Chat: chat, Sender: chat, Message: waE2E.Message{Conversation: proto.String("стара слива")}}}
				file := filepath.Join(t.TempDir(), "cache.json")
				handler.SaveCachedMessages(file)
				handler.cachedMessages = nil
				gowhatsapp_store_logged_edit_go(handler, "EDITED", path, ends[0], 1)
				if failing {
					if _, err := store.db.Exec(`CREATE TRIGGER failing BEFORE INSERT ON gowhatsapp_messages BEGIN SELECT RAISE(ABORT, 'failing'); END`); err != nil {
						t.Fatal(err)
					}
				}
				handler.open_message_store(store.db, file)
				if _, err := os.Stat(file); (err == nil) != failing {
					t.Errorf("the file kept: %v", err == nil)
				}
				if m := handler.lookup_cached_message_by_id("EDITED"); m == nil || message_text(&m.Message) != "нова слива" {
					t.Errorf("by its ID, not with the edit's text")
				}
				if m := handler.lookup_cached_message_by_substring(chat, "нова слива"); m == nil || m.ID != "EDITED" {
					t.Errorf("not found by a word of the edit's")
				}
				if handler.lookup_cached_message_by_substring(chat, "стара слива") != nil {
					t.Errorf("found by a word of the file's")
				}
				if got := handler.edited_text_only("EDITED"); got != "нова слива" {
					t.Errorf("edited text %q", got)
				}
			})
		}
	}
}

// The same, the log not to be read for now: not read in, nor found, till it can be; then with the
// edit's text, both as looked up and as read in by the next try. A log gone for good leaves the
// file's text
func TestImportLoggedEditUnreadable(t *testing.T) {
	if os.Geteuid() == 0 {
		t.Skip("permissions not checked for root")
	}
	chat, _ := types.ParseJID("120363000000000000@g.us")
	for _, limit := range []int{10, 0} {
		for _, gone := range []bool{false, true} {
			t.Run(fmt.Sprint(limit, " ", gone), func(t *testing.T) {
				path, ends := test_log(t,
					`<span style="font-size: smaller">(10:01:00)</span><b> A Z edited the message from 10:00:00: <!--gowhatsapp-text-->нова слива<!--gowhatsapp-edit EDITED--></b>`,
				)
				handler, store := test_store(t)
				saved := stored_lookup_limit
				defer func() { stored_lookup_limit = saved }()
				stored_lookup_limit = func(*Handler) int { return limit }
				handler.cachedMessages = []CachedMessage{{ID: "EDITED", Chat: chat, Sender: chat, Message: waE2E.Message{Conversation: proto.String("стара слива")}}}
				file := filepath.Join(t.TempDir(), "cache.json")
				handler.SaveCachedMessages(file)
				handler.cachedMessages = nil
				gowhatsapp_store_logged_edit_go(handler, "EDITED", path, ends[0], 1)
				if err := os.Chmod(path, 0); err != nil {
					t.Fatal(err)
				}
				// by its ID, and by a word: the same, but for one unread, found by its ID only
				text := func() string {
					by_id, by_word := "(none)", "(none)"
					if m := handler.lookup_cached_message_by_substring(chat, "слива"); m != nil {
						by_word = message_text(&m.Message)
					}
					if m := handler.lookup_cached_message_by_id("EDITED"); m != nil {
						by_id = message_text(&m.Message)
						if m.unread && by_id == "" && by_word == "(none)" {
							return "(unread)"
						}
					}
					if by_id != by_word {
						t.Errorf("by its ID %q, by a word %q", by_id, by_word)
					}
					return by_id
				}
				handler.open_message_store(store.db, file)
				if _, err := os.Stat(file); err != nil {
					t.Errorf("the file not kept for another try: %v", err)
				}
				if got := text(); got != "(unread)" {
					t.Errorf("with the log not to be read: %q", got)
				}
				want := "нова слива"
				if gone {
					want = "стара слива"
					if err := os.Remove(path); err != nil {
						t.Fatal(err)
					}
				} else if err := os.Chmod(path, 0600); err != nil {
					t.Fatal(err)
				}
				if got := text(); got != want {
					t.Errorf("then: %q, not %q", got, want)
				}
				handler.open_message_store(store.db, file)
				if _, err := os.Stat(file + ".imported"); err != nil {
					t.Errorf("the file not read in: %v", err)
				}
				if got := text(); got != want {
					t.Errorf("read in: %q, not %q", got, want)
				}
			})
		}
	}
}

// The store of an account logged out not kept, and none asked about messages while not open
func TestStoreClosed(t *testing.T) {
	handler, _ := test_store(t)
	if gowhatsapp_go_store_ready(handler.account) != 0 {
		t.Errorf("ready before logged in")
	}
	handlers[handler.account] = handler
	defer delete(handlers, handler.account)
	if gowhatsapp_go_store_ready(handler.account) == 0 {
		t.Errorf("not ready, though open")
	}
	handler.close_message_store()
	if handler.message_db() != nil {
		t.Errorf("the store kept")
	}
	// logged in, but its database not to be used: the same
	if gowhatsapp_go_store_ready(handler.account) != 0 {
		t.Errorf("ready with no store")
	}
}

// One read in whole by an earlier try, its text in a log not to be read now: not put in the cache
// without the text, but tried again with the file
func TestImportTextUnreadable(t *testing.T) {
	chat, _ := types.ParseJID("120363000000000000@g.us")
	handler, store := test_store(t)
	saved := stored_lookup_limit
	defer func() { stored_lookup_limit = saved }()
	stored_lookup_limit = func(*Handler) int { return 0 }
	handler.cachedMessages = []CachedMessage{{ID: "KEPT", Chat: chat, Sender: chat, Message: waE2E.Message{Conversation: proto.String("слива")}}}
	file := filepath.Join(t.TempDir(), "cache.json")
	handler.SaveCachedMessages(file)
	handler.cachedMessages = nil
	if _, err := store.db.Exec(`INSERT INTO gowhatsapp_messages (account, message_id, chat, log_path, log_end) VALUES ($1, 'KEPT', $2, $3, 10)`, store.owner, chat.String(), t.TempDir()); err != nil {
		t.Fatal(err)
	}
	handler.open_message_store(store.db, file)
	if _, err := os.Stat(file); err != nil {
		t.Errorf("the file not kept for another try: %v", err)
	}
	if len(handler.cachedMessages) != 1 || message_text(&handler.cachedMessages[0].Message) != "слива" {
		t.Errorf("in the cache: %v", handler.cachedMessages)
	}
}

// A log not to be read now: a message whose text it has marked unread, and not quoted, till it can
// be; one with no text of its own not affected, none of the log's put into it
func TestStoredTextUnreadable(t *testing.T) {
	chat, _ := types.ParseJID("120363000000000000@g.us")
	secret := &waE2E.MessageContextInfo{MessageSecret: []byte("secret")}
	for name, c := range map[string]struct {
		message *waE2E.Message
		text    bool // whether the log has its text
	}{
		"plain":    {&waE2E.Message{Conversation: proto.String("слива"), MessageContextInfo: secret}, true},
		"extended": {&waE2E.Message{ExtendedTextMessage: &waE2E.ExtendedTextMessage{Text: proto.String("слива")}}, true},
		"image":    {&waE2E.Message{ImageMessage: &waE2E.ImageMessage{Caption: proto.String("слива")}}, true},
		"poll":     {&waE2E.Message{PollCreationMessage: &waE2E.PollCreationMessage{Name: proto.String("слива?")}, MessageContextInfo: secret}, false},
		"location": {&waE2E.Message{LocationMessage: &waE2E.LocationMessage{DegreesLatitude: proto.Float64(1)}}, false},
		"sticker":  {&waE2E.Message{StickerMessage: &waE2E.StickerMessage{}}, false},
		"voice":    {&waE2E.Message{AudioMessage: &waE2E.AudioMessage{}}, false},
	} {
		t.Run(name, func(t *testing.T) {
			path, ends := test_log(t, `<span style="color: #16569E"><span style="font-size: smaller">(10:00:00)</span> <b>A Z:</b></span> слива<!--gowhatsapp-message KEPT-->`)
			handler, store := test_store(t)
			if !handler.store_message(c.message, "KEPT", chat, chat, types.MessageSource{Chat: chat}, time.Now()) {
				t.Fatal("not kept")
			}
			gowhatsapp_store_logged_edit_go(handler, "KEPT", path, ends[0], 0)
			if c.text && stored_text(t, store, "KEPT") != "" {
				t.Fatal("its text not dropped")
			}
			if err := os.Rename(path, path+".away"); err != nil {
				t.Fatal(err)
			}
			// one that is there, but no file
			if err := os.Mkdir(path, 0700); err != nil {
				t.Fatal(err)
			}
			// to be reacted to or deleted, but not quoted without its text
			if m := handler.lookup_cached_message_by_id("KEPT"); m == nil || m.unread != c.text {
				t.Errorf("with the log not to be read: %v", m)
			}
			if is_reply, m, _ := handler.prepare_reply(chat, "?reply KEPT так"); !is_reply || (m == nil) != c.text {
				t.Errorf("the log not to be read, replied to: %v", m != nil)
			}
			if err := os.Remove(path); err != nil {
				t.Fatal(err)
			}
			if err := os.Rename(path+".away", path); err != nil {
				t.Fatal(err)
			}
			if m := handler.lookup_cached_message_by_id("KEPT"); m == nil {
				t.Errorf("not found")
			} else if !proto.Equal(&m.Message, c.message) {
				t.Errorf("found: %v, not %v", &m.Message, c.message)
			}
			if _, m, _ := handler.prepare_reply(chat, "?reply KEPT так"); m == nil {
				t.Errorf("not replied to")
			}
			// in the cache with none of what it is, as add_to_cache has a location or a contact: the store's
			handler.cachedMessages = []CachedMessage{{ID: "KEPT", Chat: chat, Sender: chat}}
			if _, m, _ := handler.prepare_reply(chat, "?reply KEPT так"); m == nil || !proto.Equal(&m.Message, c.message) {
				t.Errorf("not whole in the cache, replied to: %v", m)
			}
			// nor the store's, if of another chat
			other, _ := types.ParseJID("120363000000000001@g.us")
			handler.cachedMessages[0].Chat = other
			if _, m, _ := handler.prepare_reply(other, "?reply KEPT так"); m != nil {
				t.Errorf("one of another chat replied to: %v", m)
			}
			handler.cachedMessages = nil
			// the log deleted: still there to be reacted to, but one that is all text is not quoted with none
			if err := os.Remove(path); err != nil {
				t.Fatal(err)
			}
			if handler.lookup_cached_message_by_id("KEPT") == nil {
				t.Errorf("not found, its log deleted")
			}
			all_text := name == "plain" || name == "extended"
			if is_reply, m, _ := handler.prepare_reply(chat, "?reply KEPT так"); !is_reply || (m == nil) != all_text {
				t.Errorf("its log deleted, replied to: %v", m != nil)
			}
		})
	}
}

// What of ours can be edited, from the menu or by ?edit: not one with its text in a log not to be
// read now, nor one with none, nor an old one
func TestEditRefusal(t *testing.T) {
	chat, _ := types.ParseJID("120363000000000000@g.us")
	handler, _ := test_store(t)
	picture := &waE2E.Message{ImageMessage: &waE2E.ImageMessage{}}
	for name, c := range map[string]struct {
		message *waE2E.Message
		sent    time.Time
		unread  bool
		refused bool
	}{
		"picture": {picture, time.Now(), false, false},
		"unread":  {picture, time.Now(), true, true},
		"old":     {picture, time.Now().Add(-24 * time.Hour), false, true},
		"sticker": {&waE2E.Message{StickerMessage: &waE2E.StickerMessage{}}, time.Now(), false, true},
	} {
		handler.cachedMessages = []CachedMessage{{ID: "OURS", Chat: chat, Sender: chat, Source: types.MessageSource{Chat: chat, IsFromMe: true}, Timestamp: c.sent, unread: c.unread}}
		proto.Merge(&handler.cachedMessages[0].Message, c.message)
		if (handler.lookup_editable_message(chat, "OURS") == nil) != c.refused {
			t.Errorf("%s: from the menu, refused %v", name, !c.refused)
		}
		if reason := edit_refusal(&handler.cachedMessages[0]); (reason != "") != c.refused {
			t.Errorf("%s: %q", name, reason)
		}
	}
}
