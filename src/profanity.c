/*
 * profanity.c
 * vim: expandtab:ts=4:sts=4:sw=4
 *
 * Copyright (C) 2012 - 2019 James Booth <boothj5@gmail.com>
 * Copyright (C) 2019 - 2026 Michael Vetter <jubalh@iodoru.org>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later WITH OpenSSL-exception
 */
#include "config.h"
#include <unistd.h>

#ifdef HAVE_TRAY
#include "ui/tray.h"
#endif

#include <locale.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

#include <glib.h>
#include <glib-unix.h>

#include "profanity.h"
#include "common.h"
#include "log.h"
#include "chatlog.h"
#include "config/files.h"
#include "config/tlscerts.h"
#include "config/accounts.h"
#include "config/preferences.h"
#include "config/theme.h"
#include "tools/spellcheck.h"
#include "config/tlscerts.h"
#include "command/cmd_defs.h"
#include "plugins/plugins.h"
#include "event/client_events.h"
#include "ui/ui.h"
#include "ui/inputwin.h"
#include "ui/window_list.h"
#include "xmpp/resource.h"
#include "xmpp/session.h"
#include "xmpp/xmpp.h"
#include "xmpp/muc.h"
#include "xmpp/chat_session.h"
#include "xmpp/chat_state.h"
#include "xmpp/contact.h"
#include "xmpp/roster_list.h"

#ifdef HAVE_LIBOTR
#include "otr/otr.h"
#endif

#ifdef HAVE_LIBGPGME
#include "pgp/gpg.h"
#endif

#ifdef HAVE_OMEMO
#include "omemo/omemo.h"
#endif

static unsigned int min_runtime = 5;

static void _init(const gchar* const log_level, const gchar* const config_file, const gchar* const log_file, const gchar* const theme_name);
static void _shutdown(void);
static void _connect_default(const gchar* const account);

pthread_mutex_t lock;
static guint sigwinch_id = 0;
static guint sigterm_id = 0;
static guint sighup_id = 0;

static GMainLoop* main_loop = NULL;
static guint strophe_timer_id = 0;
static gchar** p_startup_commands = NULL;
static guint startup_commands_id = 0;

static gboolean
_session_process_events_cb(gpointer user_data)
{
    if (inp_is_modal()) {
        return G_SOURCE_CONTINUE;
    }

    jabber_conn_status_t conn_status = connection_get_status();
    if (conn_status == JABBER_DISCONNECTED) {
        strophe_timer_id = 0;
        return G_SOURCE_REMOVE;
    }

    session_process_events();
    ui_update();
#ifdef HAVE_TRAY
    tray_update();
#endif
    return G_SOURCE_CONTINUE;
}

static gboolean
_startup_commands_runner(gpointer user_data)
{
    while (p_startup_commands && *p_startup_commands) {
        char* line = *p_startup_commands++;

        if (g_str_has_prefix(line, "/sleep")) {
            int waittime = 0;
            gchar* err_msg = NULL;
            if (strtoi_range(line + 7, &waittime, 0, 300, &err_msg)) {
                min_runtime += waittime;
                startup_commands_id = g_timeout_add_seconds(waittime, _startup_commands_runner, NULL);
            } else {
                log_error(err_msg);
                g_free(err_msg);
            }
            return G_SOURCE_REMOVE;
        }

        ProfWin* window = wins_get_current();
        if (!cmd_process_input(window, line)) {
            prof_set_quit();
            break;
        }
    }

    ui_update();
    p_startup_commands = NULL;
    startup_commands_id = 0;
    return G_SOURCE_REMOVE;
}

void
prof_run(const gchar* const log_level, const gchar* const account_name, const gchar* const config_file, const gchar* const log_file, const gchar* const theme_name, gchar** commands)
{
    _init(log_level, config_file, log_file, theme_name);
    plugins_on_start();
    _connect_default(account_name);

    ui_update();

    log_info("Starting main event loop");

    session_init_activity();

    GTimer* runtime = g_timer_new();

    if (commands && *commands) {
        p_startup_commands = commands;
        startup_commands_id = g_idle_add(_startup_commands_runner, NULL);
    }

    main_loop = g_main_loop_new(NULL, FALSE);

    if (connection_get_status() != JABBER_DISCONNECTED) {
        prof_strophe_timer_start();
    }

    g_main_loop_run(main_loop);
    g_main_loop_unref(main_loop);
    main_loop = NULL;

    prof_strophe_timer_stop();
    if (startup_commands_id != 0) {
        g_source_remove(startup_commands_id);
        startup_commands_id = 0;
    }

    if (commands && *commands) {
        g_timer_elapsed(runtime, NULL) < min_runtime ? sleep(min_runtime) : (void)NULL;
    }
    g_timer_destroy(runtime);
}

void
prof_strophe_timer_start(void)
{
    if (main_loop && strophe_timer_id == 0) {
        strophe_timer_id = g_timeout_add(10, _session_process_events_cb, NULL);
    }
}

void
prof_strophe_timer_stop(void)
{
    if (strophe_timer_id != 0) {
        g_source_remove(strophe_timer_id);
        strophe_timer_id = 0;
    }
}

void
prof_set_quit(void)
{
    inp_quit_modal();
    if (main_loop && g_main_loop_is_running(main_loop)) {
        g_main_loop_quit(main_loop);
    }
}

static void
_connect_default(const gchar* const account)
{
    ProfWin* window = wins_get_current();
    if (account) {
        cmd_execute_connect(window, account);
    } else {
        auto_gchar gchar* pref_connect_account = prefs_get_string(PREF_CONNECT_ACCOUNT);
        if (pref_connect_account) {
            cmd_execute_connect(window, pref_connect_account);
        }
    }
}

static gboolean
_sigwinch_cb(gpointer user_data)
{
    ui_sigwinch_handler(SIGWINCH);
    return G_SOURCE_CONTINUE;
}

static gboolean
_sigterm_cb(gpointer user_data)
{
    log_info("Received termination signal, exiting");
    if (user_data == GINT_TO_POINTER(SIGTERM)) {
        sigterm_id = 0;
    } else if (user_data == GINT_TO_POINTER(SIGHUP)) {
        sighup_id = 0;
    }
    prof_set_quit();
    return G_SOURCE_REMOVE;
}

static guint autoaway_timer_id = 0;
static guint plugins_timer_id = 0;
static guint remind_timer_id = 0;
static guint autoping_timer_id = 0;
static guint chat_state_timer_id = 0;
#ifdef HAVE_LIBOTR
static guint otr_timer_id = 0;
#endif

static gboolean
_session_check_autoaway_cb(gpointer user_data)
{
    session_check_autoaway();
    return G_SOURCE_CONTINUE;
}

static gboolean
_plugins_run_timed_cb(gpointer user_data)
{
    plugins_run_timed();
    return G_SOURCE_CONTINUE;
}

static gboolean
_notify_remind_cb(gpointer user_data)
{
    notify_remind();
    return G_SOURCE_CONTINUE;
}

static gboolean
_iq_autoping_check_cb(gpointer user_data)
{
    iq_autoping_check();
    return G_SOURCE_CONTINUE;
}

static gboolean
_chat_state_idle_cb(gpointer user_data)
{
    chat_state_idle();
    return G_SOURCE_CONTINUE;
}

#ifdef HAVE_LIBOTR
static gboolean
_otr_poll_cb(gpointer user_data)
{
    otr_poll();
    return G_SOURCE_CONTINUE;
}
#endif

static void
_timers_shutdown(void)
{
    if (autoaway_timer_id != 0) {
        g_source_remove(autoaway_timer_id);
        autoaway_timer_id = 0;
    }
    if (plugins_timer_id != 0) {
        g_source_remove(plugins_timer_id);
        plugins_timer_id = 0;
    }
    if (remind_timer_id != 0) {
        g_source_remove(remind_timer_id);
        remind_timer_id = 0;
    }
    if (autoping_timer_id != 0) {
        g_source_remove(autoping_timer_id);
        autoping_timer_id = 0;
    }
    if (chat_state_timer_id != 0) {
        g_source_remove(chat_state_timer_id);
        chat_state_timer_id = 0;
    }
#ifdef HAVE_LIBOTR
    if (otr_timer_id != 0) {
        g_source_remove(otr_timer_id);
        otr_timer_id = 0;
    }
#endif
}

static void
_timers_init(void)
{
    autoaway_timer_id = g_timeout_add_seconds(1, _session_check_autoaway_cb, NULL);
    plugins_timer_id = g_timeout_add_seconds(1, _plugins_run_timed_cb, NULL);
    remind_timer_id = g_timeout_add_seconds(1, _notify_remind_cb, NULL);
    autoping_timer_id = g_timeout_add_seconds(1, _iq_autoping_check_cb, NULL);
    chat_state_timer_id = g_timeout_add_seconds(1, _chat_state_idle_cb, NULL);
#ifdef HAVE_LIBOTR
    otr_timer_id = g_timeout_add_seconds(1, _otr_poll_cb, NULL);
#endif
    prof_add_shutdown_routine(_timers_shutdown);
}

static void
_init(const gchar* const log_level, const gchar* const config_file, const gchar* const log_file, const gchar* const theme_name)
{
    setlocale(LC_ALL, "");
    // ignore SIGPIPE
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN);
    sigwinch_id = g_unix_signal_add(SIGWINCH, _sigwinch_cb, NULL);
    sigterm_id = g_unix_signal_add(SIGTERM, _sigterm_cb, GINT_TO_POINTER(SIGTERM));
    sighup_id = g_unix_signal_add(SIGHUP, _sigterm_cb, GINT_TO_POINTER(SIGHUP));
    _timers_init();
    if (pthread_mutex_init(&lock, NULL) != 0) {
        log_error("Mutex init failed");
        exit(1);
    }

    pthread_mutex_lock(&lock);
    files_create_directories();
    log_level_t prof_log_level;
    log_level_from_string(log_level, &prof_log_level);
    prefs_load(config_file);
    log_init(prof_log_level, log_file);
    log_stderr_init(PROF_LEVEL_ERROR);

    auto_gchar gchar* prof_version = prof_get_version();
    log_info("Starting Profanity (%s)…", prof_version);

    chatlog_init();
    accounts_load();

    if (theme_name) {
        theme_init(theme_name);
    } else {
        auto_gchar gchar* theme = prefs_get_string(PREF_THEME);
        theme_init(theme);
    }

    ui_init();
    if (prof_log_level == PROF_LEVEL_DEBUG) {
        ProfWin* console = wins_get_console();
        win_println(console, THEME_DEFAULT, "-", "Debug mode enabled! Logging to: ");
        win_println(console, THEME_DEFAULT, "-", get_log_file_location());
    }
    session_init();
    cmd_init();
    log_info("Initialising contact list");
    muc_init();
    tlscerts_init();
#ifdef HAVE_LIBOTR
    otr_init();
#endif
#ifdef HAVE_LIBGPGME
    p_gpg_init();
#endif
#ifdef HAVE_OMEMO
    omemo_init();
#endif
    spellcheck_init();
    atexit(_shutdown);
    plugins_init();
#ifdef HAVE_TRAY
    tray_init();
#endif
    ui_resize();
}

static GList* shutdown_routines = NULL;

/* We have to encapsulate the function pointer, since the C standard does not guarantee
 * that a void* can be converted to a function* and vice-versa.
 */
struct shutdown_routine
{
    void (*routine)(void);
};

static gint
_cmp_shutdown_routine(const struct shutdown_routine* a, const struct shutdown_routine* b)
{
    return a->routine != b->routine;
}

void
prof_add_shutdown_routine(void (*routine)(void))
{
    struct shutdown_routine this = { .routine = routine };
    if (g_list_find_custom(shutdown_routines, &this, (GCompareFunc)_cmp_shutdown_routine)) {
        return;
    }
    struct shutdown_routine* r = g_new(struct shutdown_routine, 1);
    r->routine = routine;
    shutdown_routines = g_list_prepend(shutdown_routines, r);
}

static void
_call_and_free_shutdown_routine(struct shutdown_routine* r)
{
    r->routine();
    g_free(r);
}

void
prof_shutdown(void)
{
    if (shutdown_routines) {
        g_list_free_full(shutdown_routines, (GDestroyNotify)_call_and_free_shutdown_routine);
        shutdown_routines = NULL;
    }
}

static void
_shutdown(void)
{
    if (prefs_get_boolean(PREF_WINTITLE_SHOW)) {
        if (prefs_get_boolean(PREF_WINTITLE_GOODBYE)) {
            ui_goodbye_title();
        } else {
            ui_clear_win_title();
        }
    }

    jabber_conn_status_t conn_status = connection_get_status();
    if (conn_status == JABBER_CONNECTED) {
        cl_ev_disconnect();
    }
    if (sigwinch_id != 0) {
        g_source_remove(sigwinch_id);
        sigwinch_id = 0;
    }
    if (sigterm_id != 0) {
        g_source_remove(sigterm_id);
        sigterm_id = 0;
    }
    if (sighup_id != 0) {
        g_source_remove(sighup_id);
        sighup_id = 0;
    }
    prof_shutdown();
    /* Prefs and logs have to be closed in swapped order, so they're no using the automatic
     * shutdown mechanism. */
    prefs_close();
    log_close();
}
