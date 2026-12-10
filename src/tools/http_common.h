/*
 * http_common.h
 * vim: expandtab:ts=4:sts=4:sw=4
 *
 * Copyright (C) 2020 William Wennerström <william@wstrm.dev>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later WITH OpenSSL-exception
 */

#ifndef TOOLS_HTTP_COMMON_H
#define TOOLS_HTTP_COMMON_H

#include <curl/curl.h>
#include <glib.h>

#include "ui/win_types.h"
#include "config/theme.h"

typedef struct http_tls_config_t
{
    gchar* cert_path;
    gchar* cafile;
    gboolean insecure;
} HTTPTlsConfig;

void http_tls_config_init(HTTPTlsConfig* config);
void http_tls_config_apply(const HTTPTlsConfig* config, CURL* curl);
void http_tls_config_clear(HTTPTlsConfig* config);

void http_print_transfer(ProfWin* window, gchar* id, theme_item_t theme_item, const gchar* fmt, ...);
void http_print_transfer_update(ProfWin* window, gchar* id, theme_item_t theme_item, int flags, const gchar* fmt, ...);

#endif
