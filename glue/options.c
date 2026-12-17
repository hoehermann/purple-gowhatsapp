#include "gowhatsapp.h"
#include "constants.h"

// from https://github.com/ars3niy/tdlib-purple/blob/master/tdlib-purple.cpp
static GList * add_choice(GList *choices, const char *description, const char *value)
{
    PurpleKeyValuePair *kvp = g_new0(PurpleKeyValuePair, 1); // MEMCHECK: caller takes ownership
    kvp->key = g_strdup(description); // MEMCHECK: according to valgrind, this leaks
    kvp->value = g_strdup(value); // MEMCHECK: according to valgrind, this leaks
    return g_list_append(choices, kvp);
}

GList *
gowhatsapp_add_account_options(GList *account_options)
{
    PurpleAccountOption *option; // MEMCHECK: caller takes ownership
    
    option = purple_account_option_string_new( // MEMCHECK: account_options takes ownership
        "Database address",
        GOWHATSAPP_DATABASE_ADDRESS_OPTION,
        GOWHATSAPP_DATABASE_ADDRESS_DEFAULT
        );
    account_options = g_list_append(account_options, option);
    
    char * device_name = g_strdup_printf(GOWHATSAPP_DEVICE_NAME_DEFAULT,  g_get_host_name());
    option = purple_account_option_string_new( // MEMCHECK: account_options takes ownership
        "Device name",
        GOWHATSAPP_DEVICE_NAME_OPTION,
        device_name
        );
    account_options = g_list_append(account_options, option);
    g_free(device_name);
    
    {
        GList *choices = NULL;
        choices = add_choice(choices, "Immediately", GOWHATSAPP_SEND_RECEIPT_CHOICE_IMMEDIATELY);
        choices = add_choice(choices, "When interacting with conversation", GOWHATSAPP_SEND_RECEIPT_CHOICE_ON_INTERACT);
        choices = add_choice(choices, "When sending a reply", GOWHATSAPP_SEND_RECEIPT_CHOICE_ON_ANSWER);
        choices = add_choice(choices, "Never", GOWHATSAPP_SEND_RECEIPT_CHOICE_NEVER);
        option = purple_account_option_list_new( // MEMCHECK: account_options takes ownership
            "Send receipts",
            GOWHATSAPP_SEND_RECEIPT_OPTION,
            choices
        );
        account_options = g_list_append(account_options, option);
    }
    
    {
        GList *choices = NULL;
        choices = add_choice(choices, "Internal", GOWHATSAPP_ECHO_CHOICE_INTERNAL);
        choices = add_choice(choices, "On success", GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS);
        choices = add_choice(choices, "Immediately", GOWHATSAPP_ECHO_CHOICE_IMMEDIATELY);
        choices = add_choice(choices, "Never", GOWHATSAPP_ECHO_CHOICE_NEVER);
        option = purple_account_option_list_new( // MEMCHECK: account_options takes ownership
            "Echo sent messages",
            GOWHATSAPP_ECHO_OPTION,
            choices
        );
        account_options = g_list_append(account_options, option);
    }
    
    option = purple_account_option_int_new(
                "Message duration in days (0 to disable expiration)",
                GOWHATSAPP_EXPIRATION_OPTION,
                0
                );
    account_options = g_list_append(account_options, option);
    
    option = purple_account_option_int_new(
                "Number of messages to cache",
                GOWHATSAPP_MESSAGE_CACHE_SIZE_OPTION,
                0
                );
    account_options = g_list_append(account_options, option);

    option = purple_account_option_int_new( // MEMCHECK: account_options takes ownership
        "QR code size (pixels)",
        GOWHATSAPP_QRCODE_SIZE_OPTION,
        256
        );
    account_options = g_list_append(account_options, option);
    
    option = purple_account_option_string_new( // MEMCHECK: account_options takes ownership
        "Attachment file path template",
        GOWHATSAPP_ATTACHMENT_PATH_TEMPLATE_OPTION,
        GOWHATSAPP_ATTACHMENT_PATH_TEMPLATE_DEFAULT
        );
    account_options = g_list_append(account_options, option);
    
    option = purple_account_option_string_new( // MEMCHECK: account_options takes ownership
        "Attachment base url",
        GOWHATSAPP_ATTACHMENT_URL_TEMPLATE_OPTION,
        GOWHATSAPP_ATTACHMENT_URL_TEMPLATE_DEFAULT
        );
    account_options = g_list_append(account_options, option);

    #ifndef WIN32
    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Alias attachment directories with symlinks",
        GOWHATSAPP_ATTACHMENT_SYMLINK_OPTION,
        TRUE
        );
    account_options = g_list_append(account_options, option);
    #endif

    option = purple_account_option_int_new(
        "Maximum linked file-size (MB)",
        GOWHATSAPP_EMBED_MAX_FILE_SIZE_OPTION,
        0
        );
    account_options = g_list_append(account_options, option);
    
    option = purple_account_option_string_new( // MEMCHECK: account_options takes ownership
        "Linked file trusted URL regex",
        GOWHATSAPP_TRUSTED_URL_REGEX_OPTION,
        GOWHATSAPP_TRUSTED_URL_REGEX_DEFAULT
        );
    account_options = g_list_append(account_options, option);
        
    {
        GList *choices = NULL;
        choices = add_choice(choices, "no", GOWHATSAPP_ICONS_CHOICE_NO);
        choices = add_choice(choices, "preview", GOWHATSAPP_ICONS_CHOICE_PREVIEW);
        choices = add_choice(choices, "original", GOWHATSAPP_ICONS_CHOICE_ORIGINAL);
        option = purple_account_option_list_new( // MEMCHECK: account_options takes ownership
            "Download user profile pictures",
            GOWHATSAPP_ICONS_OPTION,
            choices
        );
        account_options = g_list_append(account_options, option);
    }

    {
        GList *choices = NULL;
        choices = add_choice(choices, "download to user-defined location and show", GOWHATSAPP_HANDLE_IMAGES_CHOICE_BOTH);
        choices = add_choice(choices, "download to temporary location and show", GOWHATSAPP_HANDLE_IMAGES_CHOICE_INLINE);
        choices = add_choice(choices, "download to user-defined location only", GOWHATSAPP_HANDLE_IMAGES_CHOICE_ATTACHMENT);
        option = purple_account_option_list_new( // MEMCHECK: account_options takes ownership
            "How to handle images",
            GOWHATSAPP_HANDLE_IMAGES_OPTION,
            choices
        );
        account_options = g_list_append(account_options, option);
    }

    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Keep messages deleted for everyone, struck out (else removed; each conversation can override it)",
        GOWHATSAPP_KEEP_DELETED_MESSAGES_OPTION,
        TRUE
        );
    account_options = g_list_append(account_options, option);

    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Wipe my own deleted messages from the logs, and from the phone (each conversation can override it)",
        GOWHATSAPP_WIPE_OWN_DELETED_OPTION,
        TRUE
        );
    account_options = g_list_append(account_options, option);

    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Wipe others' deleted messages from the logs (each conversation can override it)",
        GOWHATSAPP_WIPE_OTHERS_DELETED_OPTION,
        FALSE
        );
    account_options = g_list_append(account_options, option);

    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Discard old messages",
        GOWHATSAPP_DISCARD_OLD_MESSAGES_OPTION,
        FALSE
        );
    account_options = g_list_append(account_options, option);

    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Treat group as the origin of files",
        GOWHATSAPP_GROUP_IS_FILE_ORIGIN_OPTION,
        TRUE
        );
    account_options = g_list_append(account_options, option);

    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Display offline contacts as away",
        GOWHATSAPP_FAKE_ONLINE_OPTION,
        TRUE
        );
    account_options = g_list_append(account_options, option);
    
    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Fetch contacts from main device once after linking",
        GOWHATSAPP_FETCH_CONTACTS_AFTER_LINKING_OPTION,
        TRUE
        );
    account_options = g_list_append(account_options, option);
    
    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Update contacts every time after login",
        GOWHATSAPP_REQUEST_CONTACTS_AFTER_LOGIN_OPTION,
        TRUE
        );
    account_options = g_list_append(account_options, option);
    
    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Update buddy name when receiving a message",
        GOWHATSAPP_UPDATE_BUDDY_ON_MESSAGE_OPTION,
        TRUE
        );
    account_options = g_list_append(account_options, option);

    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Automatically join all chats",
        GOWHATSAPP_AUTO_JOIN_CHAT_OPTION,
        FALSE
        );
    account_options = g_list_append(account_options, option);    
    
    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Ignore status broadcasts",
        GOWHATSAPP_IGNORE_STATUS_BROADCAST_OPTION,
        TRUE
        );
    account_options = g_list_append(account_options, option);
    
    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Ignore channel (newsletter) messages",
        GOWHATSAPP_IGNORE_NEWSLETTERS_OPTION,
        TRUE
        );
    account_options = g_list_append(account_options, option);

    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Protocol bridge compatibility mode",
        GOWHATSAPP_BRIDGE_COMPATIBILITY_OPTION,
        FALSE
        );
    account_options = g_list_append(account_options, option);
    
    // for https://github.com/Juliaria08
    option = purple_account_option_bool_new( // MEMCHECK: account_options takes ownership
        "Display message ID",
        GOWHATSAPP_DISPLAY_MESSAGE_ID_OPTION,
        FALSE
        );
    account_options = g_list_append(account_options, option);

    return account_options;
}
