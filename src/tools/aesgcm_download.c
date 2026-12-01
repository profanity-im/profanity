/*
 * aesgcm_download.c
 * vim: expandtab:ts=4:sts=4:sw=4
 *
 * Copyright (C) 2012 - 2019 James Booth <boothj5@gmail.com>
 * Copyright (C) 2020 William Wennerström <william@wstrm.dev>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later WITH OpenSSL-exception
 */

#include "config.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <curl/curl.h>
#include <gio/gio.h>
#include <errno.h>

#include "log.h"
#include "event/client_events.h"
#include "tools/http_common.h"
#include "tools/aesgcm_download.h"
#include "omemo/omemo.h"
#include "config/preferences.h"
#include "ui/ui.h"

struct aesgcm_ui_update_data
{
    ProfWin* window;
    char* id;
    theme_item_t theme;
    int flags;
    char* msg;
};

static gboolean
_aesgcm_ui_update(gpointer user_data)
{
    struct aesgcm_ui_update_data* d = user_data;
    http_print_transfer_update(d->window, d->id, d->theme, d->flags, "%s", d->msg);
    g_free(d->id);
    g_free(d->msg);
    g_slice_free(struct aesgcm_ui_update_data, d);
    ui_update();
    return G_SOURCE_REMOVE;
}

static void
_post_aesgcm_ui_update(ProfWin* window, const char* id, theme_item_t theme, int flags, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    char* msg = g_strdup_vprintf(fmt, args);
    va_end(args);

    struct aesgcm_ui_update_data* d = g_slice_new(struct aesgcm_ui_update_data);
    d->window = window;
    d->id = g_strdup(id);
    d->theme = theme;
    d->flags = flags;
    d->msg = msg;
    g_main_context_invoke(NULL, _aesgcm_ui_update, d);
}

static void
_aesgcm_file_get(AESGCMDownload* aesgcm_dl)
{
    auto_char char* https_url = NULL;
    auto_char char* fragment = NULL;

    // Convert the aesgcm:// URL to a https:// URL and extract the encoded key
    // and tag stored in the URL fragment.
    if (omemo_parse_aesgcm_url(aesgcm_dl->url, &https_url, &fragment) != 0) {
        cons_show_error("Download failed: Cannot parse URL '%s'.", aesgcm_dl->url);
        _post_aesgcm_ui_update(aesgcm_dl->window, aesgcm_dl->id, THEME_ERROR, ENTRY_ERROR,
                               "Download failed: Cannot parse URL '%s'.",
                               aesgcm_dl->url);
        return;
    }

    // Create a temporary file used for storing the ciphertext that is to be
    // retrieved from the https:// URL.
    auto_gchar gchar* tmpname = NULL;
    auto_gfd gint tmpfd = 0;
    if ((tmpfd = g_file_open_tmp("profanity.XXXXXX", &tmpname, NULL)) == -1) {
        _post_aesgcm_ui_update(aesgcm_dl->window, aesgcm_dl->id, THEME_ERROR, ENTRY_ERROR,
                               "Downloading '%s' failed: Unable to create "
                               "temporary ciphertext file for writing "
                               "(%s).",
                               https_url, g_strerror(errno));
        return;
    }

    // Open the target file for storing the cleartext.
    auto_FILE FILE* outfh = fopen(aesgcm_dl->filename, "wb");
    if (outfh == NULL) {
        _post_aesgcm_ui_update(aesgcm_dl->window, aesgcm_dl->id, THEME_ERROR, ENTRY_ERROR,
                               "Downloading '%s' failed: Unable to open "
                               "output file at '%s' for writing (%s).",
                               https_url, aesgcm_dl->filename,
                               g_strerror(errno));
        return;
    }

    // We wrap the HTTPDownload tool and use it for retrieving the ciphertext
    // and storing it in the temporary file previously opened.
    HTTPDownload* http_dl = g_new0(HTTPDownload, 1);
    http_dl->window = aesgcm_dl->window;
    http_dl->id = g_strdup(aesgcm_dl->id);
    http_dl->url = g_strdup(https_url);
    http_dl->display_url = g_strdup(aesgcm_dl->url);
    http_dl->filename = g_strdup(tmpname);
    http_dl->cmd_template = NULL;
    http_dl->silent = FALSE;
    http_dl->silent_done = TRUE;
    http_dl->return_bytes_received = TRUE;
    aesgcm_dl->http_dl = http_dl;

    ssize_t* p_bytes_received = http_file_get(http_dl);
    if (!p_bytes_received) {
        return;
    }
    ssize_t bytes_received = *p_bytes_received;
    g_free(p_bytes_received);

    FILE* tmpfh = fopen(tmpname, "rb");
    if (tmpfh == NULL) {
        _post_aesgcm_ui_update(aesgcm_dl->window, aesgcm_dl->id, THEME_ERROR, ENTRY_ERROR,
                               "Downloading '%s' failed: Unable to open "
                               "temporary file at '%s' for reading (%s).",
                               aesgcm_dl->url, tmpname,
                               g_strerror(errno));
        return;
    }

    gcry_error_t crypt_res;
    crypt_res = omemo_decrypt_file(tmpfh, outfh,
                                   bytes_received, fragment);
    fclose(tmpfh);
    remove(tmpname);

    if (crypt_res != GPG_ERR_NO_ERROR) {
        _post_aesgcm_ui_update(aesgcm_dl->window, aesgcm_dl->id, THEME_ERROR, ENTRY_ERROR,
                               "Downloading '%s' failed: Failed to decrypt "
                               "file (%s).",
                               aesgcm_dl->url, gcry_strerror(crypt_res));
        log_error("OMEMO: AESGCM download file integrity check failed for '%s': %s",
                  aesgcm_dl->url, gcry_strerror(crypt_res));
        remove(aesgcm_dl->filename);
        return;
    }

    _post_aesgcm_ui_update(aesgcm_dl->window, aesgcm_dl->id, THEME_ONLINE, ENTRY_COMPLETED,
                           "Downloading '%s': done\nSaved to '%s'",
                           aesgcm_dl->url, aesgcm_dl->filename);

    if (aesgcm_dl->cmd_template != NULL) {
        gchar** argv = format_call_external_argv(aesgcm_dl->cmd_template,
                                                 aesgcm_dl->url,
                                                 aesgcm_dl->filename);

        // TODO: Log the error.
        if (!call_external(argv)) {
            _post_aesgcm_ui_update(aesgcm_dl->window, aesgcm_dl->id, THEME_ERROR, ENTRY_ERROR,
                                   "Downloading '%s' failed: Unable to call "
                                   "command '%s' with file at '%s' (%s).",
                                   aesgcm_dl->url,
                                   aesgcm_dl->cmd_template,
                                   aesgcm_dl->filename,
                                   "TODO: Log the error");
        }
    }

    if (aesgcm_dl->cmd_template != NULL) {
        g_free(aesgcm_dl->cmd_template);
    }

    g_free(aesgcm_dl->id);
    g_free(aesgcm_dl->filename);
    g_free(aesgcm_dl->url);
    g_free(aesgcm_dl);
}

static void
_aesgcm_download_thread(GTask* task, gpointer source_object, gpointer task_data, GCancellable* cancellable)
{
    AESGCMDownload* download = (AESGCMDownload*)task_data;
    _aesgcm_file_get(download);
    g_task_return_boolean(task, TRUE);
}

void
aesgcm_download_start(AESGCMDownload* download)
{
    GTask* task = g_task_new(NULL, NULL, NULL, NULL);
    g_task_set_task_data(task, download, NULL);
    g_task_run_in_thread(task, _aesgcm_download_thread);
    g_object_unref(task);
}

void
aesgcm_download_add_download(AESGCMDownload* aesgcm_dl)
{
    http_download_add_download(aesgcm_dl->http_dl);
}
