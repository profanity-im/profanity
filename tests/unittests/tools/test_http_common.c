/*
 * test_http_common.c
 *
 * Copyright (C) 2026 Michael Vetter <jubalh@iodoru.org>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "prof_cmocka.h"
#include <glib.h>
#include <curl/curl.h>

#include "tools/http_common.h"
#include "tools/test_http_common.h"
#include "xmpp/session.h"
#include "config/preferences.h"

void
http_tls_config_init__null_safe(void** state)
{
    http_tls_config_init(NULL);
}

void
http_tls_config_init__populates_fields(void** state)
{
    HTTPTlsConfig config;
    memset(&config, 0, sizeof(config));

    will_return(session_get_account_name, NULL);
    http_tls_config_init(&config);
    // When no account is active, insecure defaults to FALSE
    assert_false(config.insecure);

    http_tls_config_clear(&config);
}

void
http_tls_config_apply__null_safe(void** state)
{
    HTTPTlsConfig config;
    memset(&config, 0, sizeof(config));

    http_tls_config_apply(NULL, NULL);
    http_tls_config_apply(&config, NULL);
}

void
http_tls_config_apply__applies_options(void** state)
{
    HTTPTlsConfig config;
    config.cert_path = g_strdup("/fake/cert/path");
    config.cafile = g_strdup("/fake/cafile.pem");
    config.insecure = TRUE;

    CURL* curl = curl_easy_init();
    assert_non_null(curl);

    http_tls_config_apply(&config, curl);

    curl_easy_cleanup(curl);
    http_tls_config_clear(&config);
}

void
http_tls_config_clear__resets_and_frees(void** state)
{
    HTTPTlsConfig config;
    config.cert_path = g_strdup("/some/path");
    config.cafile = g_strdup("/some/cafile");
    config.insecure = TRUE;

    http_tls_config_clear(&config);

    assert_null(config.cert_path);
    assert_null(config.cafile);
    assert_false(config.insecure);

    // Calling clear again on cleared struct should be safe (idempotent)
    http_tls_config_clear(&config);
    assert_null(config.cert_path);
    assert_null(config.cafile);
    assert_false(config.insecure);
}
