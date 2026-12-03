/*
 * http_download.c
 * vim: expandtab:ts=4:sts=4:sw=4
 *
 * Copyright (C) 2012 - 2019 James Booth <boothj5@gmail.com>
 * Copyright (C) 2020 William Wennerström <william@wstrm.dev>
 * Copyright (C) 2019 - 2026 Michael Vetter <jubalh@iodoru.org>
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
#include "tools/http_download.h"
#include "config/cafile.h"
#include "config/preferences.h"
#include "ui/ui.h"
#include "ui/window.h"
#include "ui/window_list.h"
#include "common.h"

#ifdef HAVE_OMEMO
#include "omemo/omemo.h"
#endif

GSList* download_processes = NULL;

struct download_ui_update_data
{
    ProfWin* window;
    char* id;
    theme_item_t theme;
    int flags;
    char* msg;
};

static gboolean
_download_ui_update(gpointer user_data)
{
    struct download_ui_update_data* d = user_data;
    if (wins_is_valid(d->window)) {
        http_print_transfer_update(d->window, d->id, d->theme, d->flags, "%s", d->msg);
    }
    g_free(d->id);
    g_free(d->msg);
    g_slice_free(struct download_ui_update_data, d);
    return G_SOURCE_REMOVE;
}

static void
_post_download_ui_update(ProfWin* window, const char* id, theme_item_t theme, int flags, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    char* msg = g_strdup_vprintf(fmt, args);
    va_end(args);

    struct download_ui_update_data* d = g_slice_new(struct download_ui_update_data);
    d->window = window;
    d->id = g_strdup(id);
    d->theme = theme;
    d->flags = flags;
    d->msg = msg;
    g_main_context_invoke(NULL, _download_ui_update, d);
}

static gboolean
_download_ui_print(gpointer user_data)
{
    struct download_ui_update_data* d = user_data;
    if (wins_is_valid(d->window)) {
        http_print_transfer(d->window, d->id, d->theme, "%s", d->msg);
    }
    g_free(d->id);
    g_free(d->msg);
    g_slice_free(struct download_ui_update_data, d);
    return G_SOURCE_REMOVE;
}

static void
_post_download_ui_print(ProfWin* window, const char* id, theme_item_t theme, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    char* msg = g_strdup_vprintf(fmt, args);
    va_end(args);

    struct download_ui_update_data* d = g_slice_new(struct download_ui_update_data);
    d->window = window;
    d->id = g_strdup(id);
    d->theme = theme;
    d->flags = 0;
    d->msg = msg;
    g_main_context_invoke(NULL, _download_ui_print, d);
}

struct mark_received_data
{
    ProfWin* window;
    char* id;
};

static gboolean
_mark_received(gpointer user_data)
{
    struct mark_received_data* d = user_data;
    if (wins_is_valid(d->window)) {
        win_mark_received(d->window, d->id);
    }
    g_free(d->id);
    g_slice_free(struct mark_received_data, d);
    return G_SOURCE_REMOVE;
}

static void
_post_mark_received(ProfWin* window, const char* id)
{
    struct mark_received_data* d = g_slice_new(struct mark_received_data);
    d->window = window;
    d->id = g_strdup(id);
    g_main_context_invoke(NULL, _mark_received, d);
}

static gboolean
_download_cleanup(gpointer user_data)
{
    HTTPDownload* download = user_data;
    download_processes = g_slist_remove(download_processes, download);
    g_free(download->filename);
    g_free(download->url);
    g_free(download->id);
    g_free(download->cmd_template);
    g_free(download);
    return G_SOURCE_REMOVE;
}

static int
_xferinfo(void* userdata, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow)
{
    HTTPDownload* download = (HTTPDownload*)userdata;

    if (g_atomic_int_get(&download->cancel)) {
        return 1;
    }

    if (download->bytes_received == dlnow) {
        return 0;
    } else {
        download->bytes_received = dlnow;
    }

    unsigned int dlperc = 0;
    if (dltotal != 0) {
        dlperc = (100 * dlnow) / dltotal;
    }

    if (!download->silent) {
        if (dlnow == dltotal && dltotal > 0) {
            _post_download_ui_update(download->window, download->id, THEME_ONLINE, ENTRY_COMPLETED,
                                     "Downloading '%s': done", download->url);
        } else if (dlperc != (unsigned int)download->last_perc) {
            download->last_perc = dlperc;
            _post_download_ui_update(download->window, download->id, THEME_DEFAULT, 0,
                                     "Downloading '%s': %d%%", download->url, dlperc);
        }
    }

    return 0;
}

#if LIBCURL_VERSION_NUM < 0x072000
static int
_older_progress(void* p, double dltotal, double dlnow, double ultotal, double ulnow)
{
    return _xferinfo(p, (curl_off_t)dltotal, (curl_off_t)dlnow, (curl_off_t)ultotal, (curl_off_t)ulnow);
}
#endif

void
http_file_get(HTTPDownload* download)
{
    auto_gchar gchar* err = NULL;
    auto_char char* https_url = NULL;
    auto_char char* fragment = NULL;
    auto_gchar gchar* tmpname = NULL;

    CURL* curl;
    CURLcode res;

    if (g_atomic_int_get(&download->cancel)) {
        goto out;
    }

    download->bytes_received = 0;
    download->last_perc = 0;

    if (!download->silent) {
        _post_download_ui_print(download->window, download->id, THEME_DEFAULT,
                                "Downloading '%s': 0%%", download->url);
    }

    gboolean is_aesgcm = g_str_has_prefix(download->url, "aesgcm://");

#ifdef HAVE_OMEMO
    if (is_aesgcm) {
        if (omemo_parse_aesgcm_url(download->url, &https_url, &fragment) != 0) {
            _post_download_ui_update(download->window, download->id, THEME_ERROR, ENTRY_ERROR,
                                     "Download failed: Cannot parse URL '%s'.", download->url);
            goto out;
        }

        auto_gfd gint tmpfd = g_file_open_tmp("profanity.XXXXXX", &tmpname, NULL);
        if (tmpfd == -1) {
            _post_download_ui_update(download->window, download->id, THEME_ERROR, ENTRY_ERROR,
                                     "Downloading '%s' failed: Unable to create "
                                     "temporary ciphertext file for writing (%s).",
                                     download->url, g_strerror(errno));
            goto out;
        }
    }
#else
    if (is_aesgcm) {
        _post_download_ui_update(download->window, download->id, THEME_ERROR, ENTRY_ERROR,
                                 "Downloading '%s' failed: Profanity was built without OMEMO support.",
                                 download->url);
        goto out;
    }
#endif

    const char* write_path = is_aesgcm ? tmpname : download->filename;
    FILE* outfh = fopen(write_path, "wb");
    if (outfh == NULL) {
        _post_download_ui_update(download->window, download->id, THEME_ERROR, ENTRY_ERROR,
                                 "Downloading '%s' failed: Unable to open "
                                 "output file at '%s' for writing (%s).",
                                 download->url, write_path,
                                 g_strerror(errno));
        goto out;
    }

    gchar* cert_path = prefs_get_string(PREF_TLS_CERTPATH);
    gchar* cafile = cafile_get_name();
    ProfAccount* account = accounts_get_account(session_get_account_name());
    gboolean insecure = FALSE;
    if (account) {
        insecure = account->tls_policy && strcmp(account->tls_policy, "trust") == 0;
    }
    account_free(account);

    curl = curl_easy_init();

    const char* fetch_url = is_aesgcm ? https_url : download->url;
    curl_easy_setopt(curl, CURLOPT_URL, fetch_url);

#if LIBCURL_VERSION_NUM >= 0x072000
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, _xferinfo);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, download);
#else
    curl_easy_setopt(curl, CURLOPT_PROGRESSFUNCTION, _older_progress);
    curl_easy_setopt(curl, CURLOPT_PROGRESSDATA, download);
#endif
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);

    curl_easy_setopt(curl, CURLOPT_WRITEDATA, (void*)outfh);

    curl_easy_setopt(curl, CURLOPT_USERAGENT, "profanity");

    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);

    if (cafile) {
        curl_easy_setopt(curl, CURLOPT_CAINFO, cafile);
    }
    if (cert_path) {
        curl_easy_setopt(curl, CURLOPT_CAPATH, cert_path);
    }
    if (insecure) {
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    }

    if ((res = curl_easy_perform(curl)) != CURLE_OK) {
        err = g_strdup(curl_easy_strerror(res));
    }

    if (!err && ftell(outfh) == 0) {
        err = g_strdup("Output file is empty.");
    }

    curl_easy_cleanup(curl);

    if (fclose(outfh) == EOF) {
        if (!err) {
            err = g_strdup(g_strerror(errno));
        }
    }

    g_free(cafile);
    g_free(cert_path);

    if (err || g_atomic_int_get(&download->cancel)) {
        if (is_aesgcm && tmpname) {
            remove(tmpname);
        }
        if (download->filename) {
            remove(download->filename);
        }
        if (g_atomic_int_get(&download->cancel)) {
            log_info("Download '%s' canceled", download->url);
        } else {
            _post_download_ui_update(download->window, download->id, THEME_ERROR, ENTRY_ERROR,
                                     "Downloading '%s' failed: %s",
                                     download->url, err);
        }
        goto out;
    } else {
#ifdef HAVE_OMEMO
        if (is_aesgcm) {
            FILE* tmpfh = fopen(tmpname, "rb");
            if (tmpfh == NULL) {
                _post_download_ui_update(download->window, download->id, THEME_ERROR, ENTRY_ERROR,
                                         "Downloading '%s' failed: Unable to open "
                                         "temporary file at '%s' for reading (%s).",
                                         download->url, tmpname, g_strerror(errno));
                remove(tmpname);
                goto out;
            }

            FILE* destfh = fopen(download->filename, "wb");
            if (destfh == NULL) {
                _post_download_ui_update(download->window, download->id, THEME_ERROR, ENTRY_ERROR,
                                         "Downloading '%s' failed: Unable to open "
                                         "output file at '%s' for writing (%s).",
                                         download->url, download->filename, g_strerror(errno));
                fclose(tmpfh);
                remove(tmpname);
                goto out;
            }

            gcry_error_t crypt_res = omemo_decrypt_file(tmpfh, destfh, download->bytes_received, fragment);
            fclose(tmpfh);
            fclose(destfh);
            remove(tmpname);

            if (crypt_res != GPG_ERR_NO_ERROR) {
                _post_download_ui_update(download->window, download->id, THEME_ERROR, ENTRY_ERROR,
                                         "Downloading '%s' failed: Failed to decrypt file (%s).",
                                         download->url, gcry_strerror(crypt_res));
                log_error("OMEMO: AESGCM download file integrity check failed for '%s': %s",
                          download->url, gcry_strerror(crypt_res));
                remove(download->filename);
                goto out;
            }
        }
#endif
        if (!g_atomic_int_get(&download->cancel)) {
            if (!download->silent) {
                _post_download_ui_update(download->window, download->id, THEME_ONLINE, ENTRY_COMPLETED,
                                         "Downloading '%s': done\nSaved to '%s'",
                                         download->url, download->filename);
                _post_mark_received(download->window, download->id);
            }
        }
    }

    if (!g_atomic_int_get(&download->cancel) && download->cmd_template != NULL) {
        gchar** argv = format_call_external_argv(download->cmd_template,
                                                 download->url,
                                                 download->filename);

        // TODO: Log the error.
        if (!call_external(argv)) {
            _post_download_ui_update(download->window, download->id, THEME_ERROR, ENTRY_ERROR,
                                     "Downloading '%s' failed: Unable to call "
                                     "command '%s' with file at '%s' (%s).",
                                     download->url,
                                     download->cmd_template,
                                     download->filename,
                                     "TODO: Log the error");
        }

        g_strfreev(argv);
        g_clear_pointer(&download->cmd_template, g_free);
    }

out:

    g_main_context_invoke(NULL, _download_cleanup, download);
}

static void
_http_download_thread(GTask* task, gpointer source_object, gpointer task_data, GCancellable* cancellable)
{
    HTTPDownload* download = (HTTPDownload*)task_data;
    http_file_get(download);
    g_task_return_boolean(task, TRUE);
}

void
http_download_start(HTTPDownload* download)
{
    GTask* task = g_task_new(NULL, NULL, NULL, NULL);
    g_task_set_task_data(task, download, NULL);
    g_task_run_in_thread(task, _http_download_thread);
    g_object_unref(task);
}

void
http_download_cancel_processes(ProfWin* window)
{
    GSList* download_process = download_processes;
    while (download_process) {
        HTTPDownload* download = download_process->data;
        if (download->window == window) {
            g_atomic_int_set(&download->cancel, 1);
        }
        download_process = g_slist_next(download_process);
    }
}

void
http_download_add_download(HTTPDownload* download)
{
    download_processes = g_slist_append(download_processes, download);
}
