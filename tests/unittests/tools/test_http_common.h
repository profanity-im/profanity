/*
 * test_http_common.h
 *
 * Copyright (C) 2026 Michael Vetter <jubalh@iodoru.org>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TESTS_TEST_HTTP_COMMON_H
#define TESTS_TEST_HTTP_COMMON_H

void http_tls_config_init__null_safe(void** state);
void http_tls_config_init__populates_fields(void** state);
void http_tls_config_apply__null_safe(void** state);
void http_tls_config_apply__applies_options(void** state);
void http_tls_config_clear__resets_and_frees(void** state);

#endif
