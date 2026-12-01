/*
 * stub_http_upload.c
 *
 * Copyright (C) 2017 James Booth <boothj5@gmail.com>
 * Copyright (C) 2020 - 2026 Michael Vetter <jubalh@iodoru.org>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef TOOLS_HTTP_UPLOAD_H
#define TOOLS_HTTP_UPLOAD_H

#include <glib.h>
#include <curl/curl.h>

// forward -> ui/win_types.h
typedef struct prof_win_t ProfWin;

typedef struct http_upload_t
{
    gchar* filename;
    off_t filesize;
    curl_off_t bytes_sent;
    gchar* mime_type;
    gchar* get_url;
    gchar* put_url;
    ProfWin* window;
    int cancel;
    int last_perc;
} HTTPUpload;

void http_upload_start(HTTPUpload* upload) {};

gchar*
file_mime_type(const gchar* const file_name)
{
    return NULL;
}

off_t
file_size(int filedes)
{
    return 0;
}

void http_upload_cancel_processes(ProfWin* window) {};
void http_upload_add_upload(HTTPUpload* upload) {};
void http_upload_free(HTTPUpload* upload) {};

#endif
