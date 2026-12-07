/*
 * http_common.c
 * vim: expandtab:ts=4:sts=4:sw=4
 *
 * Copyright (C) 2020 William Wennerström <william@wstrm.dev>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later WITH OpenSSL-exception
 */

#include "config.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <gio/gio.h>

#include "tools/http_common.h"
#include "ui/window.h"
#include "ui/window_list.h"
#include "config/cafile.h"
#include "config/preferences.h"
#include "config/accounts.h"
#include "xmpp/session.h"

#define FALLBACK_MSG ""

void
http_tls_config_init(HTTPTlsConfig* config)
{
    if (!config) {
        return;
    }

    config->cert_path = prefs_get_string(PREF_TLS_CERTPATH);
    config->cafile = cafile_get_name();
    config->insecure = FALSE;

    const gchar* account_name = session_get_account_name();
    if (account_name) {
        ProfAccount* account = accounts_get_account(account_name);
        if (account) {
            config->insecure = account->tls_policy && (strcmp(account->tls_policy, "trust") == 0);
            account_free(account);
        }
    }
}

void
http_tls_config_apply(const HTTPTlsConfig* config, CURL* curl)
{
    if (!config || !curl) {
        return;
    }

    if (config->cafile) {
        curl_easy_setopt(curl, CURLOPT_CAINFO, config->cafile);
    }
    if (config->cert_path) {
        curl_easy_setopt(curl, CURLOPT_CAPATH, config->cert_path);
    }
    if (config->insecure) {
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    }
}

void
http_tls_config_clear(HTTPTlsConfig* config)
{
    if (!config) {
        return;
    }

    g_clear_pointer(&config->cert_path, g_free);
    g_clear_pointer(&config->cafile, g_free);
    config->insecure = FALSE;
}

void
http_print_transfer_update(ProfWin* window, gchar* id, theme_item_t theme_item, int flags, const gchar* fmt, ...)
{
    if (!wins_is_valid(window)) {
        return;
    }

    va_list args;

    va_start(args, fmt);
    GString* msg = g_string_new(FALLBACK_MSG);
    g_string_vprintf(msg, fmt, args);
    va_end(args);

    if (window->type != WIN_CONSOLE) {
        win_update_entry(window, id, msg->str, theme_item, flags);
    } else {
        cons_show("%s", msg->str);
    }

    g_string_free(msg, TRUE);
}

void
http_print_transfer(ProfWin* window, gchar* id, theme_item_t theme_item, const gchar* fmt, ...)
{
    if (!wins_is_valid(window)) {
        return;
    }

    va_list args;

    va_start(args, fmt);
    GString* msg = g_string_new(FALLBACK_MSG);
    g_string_vprintf(msg, fmt, args);
    va_end(args);

    win_print_status_with_id(window, msg->str, id, theme_item, 0);

    g_string_free(msg, TRUE);
}
