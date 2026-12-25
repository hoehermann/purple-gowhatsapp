#include "invitee_chooser.h"
#include "pidgin_edit.h"

// the chooser's own, until Pidgin's list is done with it
typedef struct {
    invitees_chosen_func chosen;
    gpointer data;
    GDestroyNotify destroy;
} choosing;

static void picked(GArray *indices, gpointer data) {
    choosing *asked = data;
    if (indices != NULL && indices->len > 0) {
        asked->chosen(indices, asked->data);
    }
}

static void choosing_done(gpointer data) {
    choosing *asked = data;
    if (asked->destroy != NULL) {
        asked->destroy(asked->data);
    }
    g_free(asked);
}

void choose_invitees(PurpleAccount *account, const char *group, const char *typed, const invitee *found, guint count, gboolean loose,
                     const char *none_found, invitees_chosen_func chosen, invitees_refused_func refused, gpointer data, GDestroyNotify destroy) {
    if (count == 0) {
        refused(none_found, data);
    } else if (count == 1 && !loose) {
        GArray *indices = g_array_new(FALSE, FALSE, sizeof(int));
        int first = 0;
        g_array_append_val(indices, first);
        chosen(indices, data);
        g_array_free(indices, TRUE);
    } else {
        const char **labels = g_new0(const char *, count + 1);
        const char **details = g_new0(const char *, count + 1);
        PurpleAccount **accounts = g_new0(PurpleAccount *, count + 1);
        for (guint i = 0; i < count; i++) {
            labels[i] = found[i].label;
            details[i] = found[i].details;
            accounts[i] = account;
        }
        choosing *asked = g_new0(choosing, 1);
        asked->chosen = chosen;
        asked->data = data;
        asked->destroy = destroy;
        char *title = g_strdup_printf("Add to %s", group);
        // one found by part of a name, or by a name of their own giving, is asked about too: it may not be the one meant
        char *prompt = count > 1 ? g_strdup_printf("More than one person goes by \"%s\": whom to add?", typed)
                                 : g_strdup_printf("No contact is saved as \"%s\" exactly: add this one?", typed);
        gboolean asking = gowhatsapp_pidgin_choose_from_list(title, prompt, labels, details, accounts, count, picked, asked, choosing_done);
        g_free(title);
        g_free(prompt);
        g_free(labels);
        g_free(details);
        g_free(accounts);
        if (asking) {
            return;
        }
        g_free(asked);
        char *reason = count > 1 ? g_strdup_printf("More than one user known with name '%s'", typed)
                                 : g_strdup_printf("No contact is saved with exactly the name '%s'", typed);
        refused(reason, data);
        g_free(reason);
    }
    if (destroy != NULL) {
        destroy(data);
    }
}
