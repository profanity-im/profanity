/*
 * http_upload.h
 * vim: expandtab:ts=4:sts=4:sw=4
 *
 * Copyright (C) 2012 - 2019 James Booth <boothj5@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later WITH OpenSSL-exception
 */

#ifndef TOOLS_HTTP_UPLOAD_H
#define TOOLS_HTTP_UPLOAD_H

#include <curl/curl.h>

#include "ui/win_types.h"
#include "tools/http_common.h"

typedef struct http_upload_t
{
    gchar* filename;
    FILE* filehandle;
    off_t filesize;
    curl_off_t bytes_sent;
    gchar* mime_type;
    gchar* get_url;
    gchar* put_url;
    gchar* alt_scheme;
    gchar* alt_fragment;
    ProfWin* window;
    int cancel;
    int last_perc;
    // Additional headers
    // (NULL if they shouldn't be send in the PUT)
    gchar* authorization;
    gchar* cookie;
    gchar* expires;
    HTTPTlsConfig tls_config;
} HTTPUpload;

void http_upload_start(HTTPUpload* upload);

gchar* file_mime_type(const gchar* const filename);
off_t file_size(int filedes);

void http_upload_cancel_processes(ProfWin* window);
void http_upload_add_upload(HTTPUpload* upload);
void http_upload_free(HTTPUpload* upload);

#endif
