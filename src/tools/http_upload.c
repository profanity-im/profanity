/*
 * http_upload.c
 * vim: expandtab:ts=4:sts=4:sw=4
 *
 * Copyright (C) 2012 - 2019 James Booth <boothj5@gmail.com>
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

#include "log.h"
#include "event/client_events.h"
#include "tools/http_upload.h"
#include "config/cafile.h"
#include "config/preferences.h"
#include "ui/ui.h"
#include "ui/window.h"
#include "ui/window_list.h"
#include "common.h"

#define FALLBACK_MIMETYPE           "application/octet-stream"
#define FALLBACK_CONTENTTYPE_HEADER "Content-Type: application/octet-stream"
#define FALLBACK_MSG                ""
#define FILE_HEADER_BYTES           512

struct curl_data_t
{
    gchar* buffer;
    size_t size;
};

GSList* upload_processes = NULL;

struct upload_progress_data
{
    ProfWin* window;
    char* put_url;
    char* msg;
    theme_item_t theme;
    int flags;
};

static gboolean
_upload_progress(gpointer user_data)
{
    struct upload_progress_data* d = user_data;
    if (wins_is_valid(d->window)) {
        win_update_entry(d->window, d->put_url, d->msg, d->theme, d->flags);
    }
    g_free(d->put_url);
    g_free(d->msg);
    g_slice_free(struct upload_progress_data, d);
    return G_SOURCE_REMOVE;
}

static void
_post_upload_progress(ProfWin* window, const char* put_url, const char* msg, theme_item_t theme, int flags)
{
    struct upload_progress_data* d = g_slice_new(struct upload_progress_data);
    d->window = window;
    d->put_url = g_strdup(put_url);
    d->msg = g_strdup(msg);
    d->theme = theme;
    d->flags = flags;
    g_main_context_invoke(NULL, _upload_progress, d);
}

struct upload_initial_print_data
{
    ProfWin* window;
    char* put_url;
    char* msg;
};

static gboolean
_upload_initial_print(gpointer user_data)
{
    struct upload_initial_print_data* d = user_data;
    if (wins_is_valid(d->window)) {
        win_print_status_with_id(d->window, d->msg, d->put_url, THEME_DEFAULT, 0);
    }
    g_free(d->put_url);
    g_free(d->msg);
    g_slice_free(struct upload_initial_print_data, d);
    return G_SOURCE_REMOVE;
}

static void
_post_upload_initial_print(ProfWin* window, const char* put_url, const char* msg)
{
    struct upload_initial_print_data* d = g_slice_new(struct upload_initial_print_data);
    d->window = window;
    d->put_url = g_strdup(put_url);
    d->msg = g_strdup(msg);
    g_main_context_invoke(NULL, _upload_initial_print, d);
}

static int
format_alt_url(char* original_url, char* new_scheme, char* new_fragment, char** new_url)
{
    int ret = 0;
    CURLU* h = curl_url();

    if ((ret = curl_url_set(h, CURLUPART_URL, original_url, 0)) != 0) {
        goto out;
    }

    if (new_scheme != NULL) {
        if ((ret = curl_url_set(h, CURLUPART_SCHEME, new_scheme, CURLU_NON_SUPPORT_SCHEME)) != 0) {
            goto out;
        }
    }

    if (new_fragment != NULL) {
        if ((ret = curl_url_set(h, CURLUPART_FRAGMENT, new_fragment, 0)) != 0) {
            goto out;
        }
    }

    ret = curl_url_get(h, CURLUPART_URL, new_url, 0);

out:
    curl_url_cleanup(h);
    return ret;
}

static void
_handle_upload_finished(HTTPUpload* upload, const char* err)
{
    gboolean win_valid = wins_is_valid(upload->window);
    gboolean canceled = g_atomic_int_get(&upload->cancel);

    if (err) {
        auto_gchar gchar* err_msg = NULL;
        if (canceled) {
            err_msg = g_strdup_printf("Uploading '%s' failed: Upload was canceled", upload->filename);
            if (!err_msg) {
                err_msg = g_strdup(FALLBACK_MSG);
            }
            if (win_valid) {
                win_update_entry(upload->window, upload->put_url, err_msg, THEME_ERROR, ENTRY_ERROR);
            }
        } else {
            err_msg = g_strdup_printf("Uploading '%s' failed: %s", upload->filename, err);
            if (!err_msg) {
                err_msg = g_strdup(FALLBACK_MSG);
            }
            if (win_valid) {
                win_update_entry(upload->window, upload->put_url, err_msg, THEME_ERROR, ENTRY_ERROR);
            }
        }
        cons_show_error(err_msg);
    } else {
        if (!canceled && win_valid) {
            auto_gchar gchar* status_msg = g_strdup_printf("Uploading '%s': done", upload->filename);
            if (!status_msg) {
                status_msg = g_strdup(FALLBACK_MSG);
            }
            win_update_entry(upload->window, upload->put_url, status_msg, THEME_ONLINE, ENTRY_COMPLETED);
            win_mark_received(upload->window, upload->put_url);

            char* url = NULL;
            if (format_alt_url(upload->get_url, upload->alt_scheme, upload->alt_fragment, &url) != 0) {
                auto_gchar gchar* fail_msg = g_strdup_printf("Uploading '%s' failed: Bad URL ('%s')", upload->filename, upload->get_url);
                if (!fail_msg) {
                    fail_msg = g_strdup(FALLBACK_MSG);
                }
                cons_show_error(fail_msg);
            } else {
                switch (upload->window->type) {
                case WIN_CHAT:
                {
                    ProfChatWin* chatwin = (ProfChatWin*)(upload->window);
                    cl_ev_send_msg(chatwin, url, url);
                    break;
                }
                case WIN_PRIVATE:
                {
                    ProfPrivateWin* privatewin = (ProfPrivateWin*)(upload->window);
                    cl_ev_send_priv_msg(privatewin, url, url);
                    break;
                }
                case WIN_MUC:
                {
                    ProfMucWin* mucwin = (ProfMucWin*)(upload->window);
                    cl_ev_send_muc_msg(mucwin, url, url);
                    break;
                }
                default:
                    break;
                }

                curl_free(url);
            }
        }
    }

    upload_processes = g_slist_remove(upload_processes, upload);

    http_upload_free(upload);
}

void
http_upload_free(HTTPUpload* upload)
{
    if (!upload) {
        return;
    }

    if (upload->filehandle) {
        fclose(upload->filehandle);
        upload->filehandle = NULL;
    }

    g_free(upload->filename);
    g_free(upload->mime_type);
    g_free(upload->get_url);
    g_free(upload->put_url);
    g_free(upload->alt_scheme);
    g_free(upload->alt_fragment);
    g_free(upload->authorization);
    g_free(upload->cookie);
    g_free(upload->expires);
    g_free(upload);
}

static void
_on_upload_complete(GObject* source_object, GAsyncResult* res, gpointer user_data)
{
    HTTPUpload* upload = (HTTPUpload*)user_data;
    GTask* task = G_TASK(res);
    char* err = g_task_propagate_pointer(task, NULL);

    _handle_upload_finished(upload, err);
    g_free(err);
}

static int
_xferinfo(void* userdata, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow)
{
    HTTPUpload* upload = (HTTPUpload*)userdata;

    if (g_atomic_int_get(&upload->cancel)) {
        return 1;
    }

    if (upload->bytes_sent == ulnow) {
        return 0;
    } else {
        upload->bytes_sent = ulnow;
    }

    unsigned int ulperc = 0;
    if (ultotal != 0) {
        ulperc = (100 * ulnow) / ultotal;
    }

    if (ulnow == ultotal && ultotal > 0) {
        auto_gchar gchar* msg = g_strdup_printf("Uploading '%s': done", upload->filename);
        if (!msg) {
            msg = g_strdup(FALLBACK_MSG);
        }
        _post_upload_progress(upload->window, upload->put_url, msg, THEME_ONLINE, ENTRY_COMPLETED);
    } else if (ulperc != (unsigned int)upload->last_perc) {
        upload->last_perc = ulperc;
        auto_gchar gchar* msg = g_strdup_printf("Uploading '%s': %d%%", upload->filename, ulperc);
        if (!msg) {
            msg = g_strdup(FALLBACK_MSG);
        }
        _post_upload_progress(upload->window, upload->put_url, msg, THEME_DEFAULT, 0);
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

static size_t
_data_callback(void* ptr, size_t size, size_t nmemb, void* data)
{
    size_t realsize = size * nmemb;
    struct curl_data_t* mem = (struct curl_data_t*)data;
    mem->buffer = g_realloc(mem->buffer, mem->size + realsize + 1);

    if (mem->buffer) {
        memcpy(&(mem->buffer[mem->size]), ptr, realsize);
        mem->size += realsize;
        mem->buffer[mem->size] = 0;
    }

    return realsize;
}

static char*
_http_file_put(HTTPUpload* upload)
{
    char* err = NULL;

    CURL* curl;
    CURLcode res;

    upload->cancel = 0;
    upload->bytes_sent = 0;
    upload->last_perc = 0;

    auto_gchar gchar* msg = g_strdup_printf("Uploading '%s': 0%%", upload->filename);
    if (!msg) {
        msg = g_strdup(FALLBACK_MSG);
    }
    _post_upload_initial_print(upload->window, upload->put_url, msg);

    auto_gchar gchar* cert_path = prefs_get_string(PREF_TLS_CERTPATH);
    auto_gchar gchar* cafile = cafile_get_name();
    gboolean insecure = FALSE;
    ProfAccount* account = accounts_get_account(session_get_account_name());
    if (account) {
        insecure = account->tls_policy && strcmp(account->tls_policy, "trust") == 0;
    }
    account_free(account);

    curl = curl_easy_init();

    curl_easy_setopt(curl, CURLOPT_URL, upload->put_url);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PUT");

    struct curl_slist* headers = NULL;
    auto_gchar gchar* content_type_header = g_strdup_printf("Content-Type: %s", upload->mime_type);
    if (!content_type_header) {
        content_type_header = g_strdup(FALLBACK_CONTENTTYPE_HEADER);
    }
    headers = curl_slist_append(headers, content_type_header);

    if (upload->authorization) {
        auto_gchar gchar* auth_header = g_strdup_printf("Authorization: %s", upload->authorization);
        headers = curl_slist_append(headers, auth_header);
    }

    if (upload->cookie) {
        auto_gchar gchar* cookie_header = g_strdup_printf("Cookie: %s", upload->cookie);
        headers = curl_slist_append(headers, cookie_header);
    }

    if (upload->expires) {
        auto_gchar gchar* expires_header = g_strdup_printf("Expires: %s", upload->expires);
        headers = curl_slist_append(headers, expires_header);
    }

    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    curl_easy_setopt(curl, CURLOPT_UPLOAD, 1L);

    FILE* fh = upload->filehandle;
    if (!fh) {
        fh = fopen(upload->filename, "rb");
        upload->filehandle = fh;
    }
    if (!fh) {
        err = g_strdup(g_strerror(errno));
        log_error("HTTP upload failed to open file '%s': %s", upload->filename, err);
        curl_easy_cleanup(curl);
        curl_slist_free_all(headers);
        return err;
    }
    curl_easy_setopt(curl, CURLOPT_READDATA, fh);
    curl_easy_setopt(curl, CURLOPT_INFILESIZE_LARGE, (curl_off_t)upload->filesize);

#if LIBCURL_VERSION_NUM >= 0x072000
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, _xferinfo);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, upload);
#else
    curl_easy_setopt(curl, CURLOPT_PROGRESSFUNCTION, _older_progress);
    curl_easy_setopt(curl, CURLOPT_PROGRESSDATA, upload);
#endif
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);

    struct curl_data_t output;
    output.buffer = g_malloc(1);
    output.size = 0;
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, _data_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, (void*)&output);

    curl_easy_setopt(curl, CURLOPT_USERAGENT, "profanity");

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

    log_info("Starting HTTP upload for '%s' (%zu bytes) to %s", upload->filename, (size_t)upload->filesize, upload->put_url);

    if ((res = curl_easy_perform(curl)) != CURLE_OK) {
        err = g_strdup(curl_easy_strerror(res));
        log_error("HTTP upload failed for '%s': %s", upload->filename, err);
    } else {
        long http_code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

        // XEP-0363 specifies 201 but prosody returns 200
        if (http_code != 200 && http_code != 201) {
            err = g_strdup_printf("Server returned %lu", http_code);
            log_error("HTTP upload server error for '%s': %s", upload->filename, err);
        } else {
            log_info("HTTP upload succeeded for '%s'", upload->filename);
        }
    }

    curl_easy_cleanup(curl);
    curl_slist_free_all(headers);

    if (upload->filehandle) {
        fclose(upload->filehandle);
        upload->filehandle = NULL;
    }
    g_free(output.buffer);

    return err;
}

static void
_http_upload_thread(GTask* task, gpointer source_object, gpointer task_data, GCancellable* cancellable)
{
    HTTPUpload* upload = (HTTPUpload*)task_data;
    char* err = _http_file_put(upload);
    g_task_return_pointer(task, err, g_free);
}

void
http_upload_start(HTTPUpload* upload)
{
    GTask* task = g_task_new(NULL, NULL, _on_upload_complete, upload);
    g_task_set_task_data(task, upload, NULL);
    g_task_run_in_thread(task, _http_upload_thread);
    g_object_unref(task);
}

gchar*
file_mime_type(const gchar* const filename)
{
    gchar file_header[FILE_HEADER_BYTES];
    FILE* fh = fopen(filename, "rb");
    if (!fh) {
        return g_strdup(FALLBACK_MIMETYPE);
    }

    size_t bytes_read = fread(file_header, 1, FILE_HEADER_BYTES, fh);
    fclose(fh);

    if (bytes_read == 0) {
        return g_strdup(FALLBACK_MIMETYPE);
    }

    gchar* mime_type = g_content_type_guess(filename, (const guchar*)file_header, bytes_read, NULL);
    if (!mime_type) {
        return g_strdup(FALLBACK_MIMETYPE);
    }

    return mime_type;
}

off_t
file_size(int filedes)
{
    struct stat statbuf;
    if (fstat(filedes, &statbuf) != 0) {
        return 0;
    }
    return statbuf.st_size;
}

void
http_upload_cancel_processes(ProfWin* window)
{
    GSList* upload_process = upload_processes;
    while (upload_process) {
        HTTPUpload* upload = upload_process->data;
        if (upload->window == window) {
            g_atomic_int_set(&upload->cancel, 1);
        }
        upload_process = g_slist_next(upload_process);
    }
}

void
http_upload_add_upload(HTTPUpload* upload)
{
    upload_processes = g_slist_append(upload_processes, upload);
}
