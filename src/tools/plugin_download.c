/*
 * plugin_download.c
 * vim: expandtab:ts=4:sts=4:sw=4
 *
 * Copyright (C) 2012 - 2019 James Booth <boothj5@gmail.com>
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

#include "event/client_events.h"
#include "tools/http_common.h"
#include "tools/plugin_download.h"
#include "config/preferences.h"
#include "plugins/plugins.h"
#include "ui/ui.h"
#include "ui/window.h"
#include "common.h"

struct plugin_install_data
{
    char* path;
    char* https_url;
};

static void
_on_plugin_download_complete(GObject* source_object, GAsyncResult* res, gpointer user_data)
{
    struct plugin_install_data* d = (struct plugin_install_data*)user_data;
    if (g_file_test(d->path, G_FILE_TEST_IS_REGULAR)) {
        GString* error_message = g_string_new(NULL);
        auto_gchar gchar* plugin_name = basename_from_url(d->https_url);
        gboolean result = plugins_install(plugin_name, d->path, error_message);
        if (result) {
            cons_show("Plugin installed: %s", plugin_name);
        } else {
            cons_show("Failed to install plugin: %s. %s", plugin_name, error_message->str);
        }
        g_string_free(error_message, TRUE);
    } else {
        cons_show_error("Downloaded file is not a file (?)");
    }

    remove(d->path);
    g_free(d->path);
    g_free(d->https_url);
    g_slice_free(struct plugin_install_data, d);
}

static void
_plugin_download_thread(GTask* task, gpointer source_object, gpointer task_data, GCancellable* cancellable)
{
    HTTPDownload* download = (HTTPDownload*)task_data;
    http_file_get(download);
    g_task_return_boolean(task, TRUE);
}

void
plugin_download_start(HTTPDownload* download)
{
    http_download_add_download(download);
    http_tls_config_init(&download->tls_config);

    struct plugin_install_data* d = g_slice_new(struct plugin_install_data);
    d->path = g_strdup(download->filename);
    d->https_url = g_strdup(download->url);

    GTask* task = g_task_new(NULL, NULL, _on_plugin_download_complete, d);
    g_task_set_task_data(task, download, NULL);
    g_task_run_in_thread(task, _plugin_download_thread);
    g_object_unref(task);
}

void
plugin_download_add_download(HTTPDownload* plugin_dl)
{
    http_download_add_download(plugin_dl);
}
