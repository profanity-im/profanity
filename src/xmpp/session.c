/*
 * session.c
 * vim: expandtab:ts=4:sts=4:sw=4
 *
 * Copyright (C) 2012 - 2019 James Booth <boothj5@gmail.com>
 * Copyright (C) 2019 - 2026 Michael Vetter <jubalh@iodoru.org>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later WITH OpenSSL-exception
 */

#include "config.h"

#include <assert.h>
#include <string.h>
#include <stdlib.h>

#include "profanity.h"
#include "log.h"
#include "common.h"
#include "config/preferences.h"
#include "plugins/plugins.h"
#include "event/server_events.h"
#include "event/client_events.h"
#include "xmpp/bookmark.h"
#include "xmpp/blocking.h"
#include "xmpp/connection.h"
#include "xmpp/capabilities.h"
#include "xmpp/session.h"
#include "xmpp/iq.h"
#include "xmpp/message.h"
#include "xmpp/presence.h"
#include "xmpp/roster.h"
#include "xmpp/stanza.h"
#include "xmpp/xmpp.h"
#include "xmpp/muc.h"
#include "xmpp/chat_session.h"
#include "xmpp/jid.h"

#ifdef HAVE_OMEMO
#include "omemo/omemo.h"
#include "xmpp/omemo.h"
#endif

// for auto reconnect
static struct
{
    gchar* name;
    gchar* passwd;
} saved_account;

static struct session_details
{
    gchar* name;
    gchar* jid;
    gchar* passwd;
    gchar* altdomain;
    int port;
    gchar* tls_policy;
    gchar* auth_policy;
} saved_details;

typedef enum {
    ACTIVITY_ST_ACTIVE,
    ACTIVITY_ST_IDLE,
    ACTIVITY_ST_AWAY,
    ACTIVITY_ST_XA,
} activity_state_t;

static guint reconnect_source_id = 0;
static gboolean is_reconnecting = FALSE;
static activity_state_t activity_state;
static resource_presence_t saved_presence;
static gchar* saved_status;
static GHashTable* last_moods = NULL;

static void _session_free_internals(void);
static void _session_free_saved_details(void);
static void _reconnect_timer_cancel(void);
static void _reconnect_timer_start(void);
static gboolean _session_reconnect_cb(gpointer user_data);

static gchar*
_session_get_resource(void)
{
    const Jid* jid = connection_get_jid();
    if (jid && jid->resourcepart) {
        return g_strdup(jid->resourcepart);
    }

    if (saved_account.name) {
        ProfAccount* account = accounts_get_account(saved_account.name);
        if (account) {
            gchar* res = g_strdup(account->resource);
            if (!res && account->jid) {
                auto_jid Jid* parsed = jid_create(account->jid);
                if (parsed && parsed->resourcepart) {
                    res = g_strdup(parsed->resourcepart);
                }
            }
            account_free(account);
            if (res) {
                return res;
            }
        }
    }

    if (saved_details.jid) {
        auto_jid Jid* parsed = jid_create(saved_details.jid);
        if (parsed && parsed->resourcepart) {
            return g_strdup(parsed->resourcepart);
        }
    }

    return NULL;
}

static gboolean
_session_reconnect_cb(gpointer user_data)
{
    reconnect_source_id = 0;
    session_reconnect_now();
    return G_SOURCE_REMOVE;
}

static void
_reconnect_timer_cancel(void)
{
    is_reconnecting = FALSE;
    if (reconnect_source_id != 0) {
        g_source_remove(reconnect_source_id);
        reconnect_source_id = 0;
    }
}

static void
_reconnect_timer_start(void)
{
    if (reconnect_source_id != 0) {
        g_source_remove(reconnect_source_id);
        reconnect_source_id = 0;
    }
    is_reconnecting = TRUE;
    int reconnect_sec = prefs_get_reconnect();
    if (reconnect_sec > 0) {
        reconnect_source_id = g_timeout_add_seconds(reconnect_sec, _session_reconnect_cb, NULL);
    }
}

static void
_session_shutdown(void)
{
    _reconnect_timer_cancel();
    _session_free_internals();

    chat_sessions_clear();
    presence_sub_requests_destroy();

    connection_shutdown();
    if (saved_status) {
        g_free(saved_status);
    }
}

void
session_init(void)
{
    log_info("Initialising XMPP");
    prof_add_shutdown_routine(_session_shutdown);
    connection_init();
    presence_sub_requests_init();
    caps_init();
}

jabber_conn_status_t
session_connect_with_account(const ProfAccount* const account)
{
    assert(account != NULL);

    log_info("Connecting using account: %s", account->name);

    _session_free_internals();

    // save account name and password for reconnect
    saved_account.name = g_strdup(account->name);
    saved_account.passwd = g_strdup(account->password);

    auto_gchar gchar* jid = NULL;
    if (account->resource) {
        auto_jid Jid* jidp = jid_create_from_bare_and_resource(account->jid, account->resource);
        jid = g_strdup(jid_fulljid_or_barejid(jidp));
    } else {
        jid = g_strdup(account->jid);
    }

    jabber_conn_status_t result = connection_connect(
        jid,
        account->password,
        account->server,
        account->port,
        account->tls_policy,
        account->auth_policy);

    return result;
}

static jabber_conn_status_t
_session_connect(struct session_details* details)
{
    return connection_connect(
        details->jid,
        details->passwd,
        details->altdomain,
        details->port,
        details->tls_policy,
        details->auth_policy);
}

jabber_conn_status_t
session_connect_with_details(const gchar* const jid, const gchar* const passwd, const gchar* const altdomain,
                             const int port, const gchar* const tls_policy, const gchar* const auth_policy)
{
    assert(jid != NULL);
    assert(passwd != NULL);

    _session_free_internals();

    // save details for reconnect, remember name for account creating on success
    saved_details.name = g_strdup(jid);
    saved_details.passwd = g_strdup(passwd);
    if (altdomain) {
        saved_details.altdomain = g_strdup(altdomain);
    } else {
        saved_details.altdomain = NULL;
    }
    if (port != 0) {
        saved_details.port = port;
    } else {
        saved_details.port = 0;
    }
    if (tls_policy) {
        saved_details.tls_policy = g_strdup(tls_policy);
    } else {
        saved_details.tls_policy = NULL;
    }
    if (auth_policy) {
        saved_details.auth_policy = g_strdup(auth_policy);
    } else {
        saved_details.auth_policy = NULL;
    }

    // use 'profanity' when no resourcepart in provided jid
    auto_jid Jid* jidp = jid_create(jid);
    if (jidp->resourcepart == NULL) {
        auto_gchar gchar* resource = jid_random_resource();
        jid_destroy(jidp);
        jidp = jid_create_from_bare_and_resource(jid, resource);
        saved_details.jid = g_strdup(jidp->fulljid);
    } else {
        saved_details.jid = g_strdup(jid);
    }

    // connect with fulljid
    log_info("Connecting without account, JID: %s", saved_details.jid);

    return _session_connect(&saved_details);
}

void
session_autoping_fail(void)
{
    session_lost_connection(NULL);
}

void
session_disconnect(void)
{
    _reconnect_timer_cancel();

    // if connected, send end stream and wait for response
    if (connection_get_status() == JABBER_CONNECTED) {
        log_info("Closing connection");

        plugins_on_disconnect(session_get_account_name(), connection_get_fulljid());

        accounts_set_last_activity(session_get_account_name());

        iq_handlers_clear();

        connection_disconnect();
        message_handlers_clear();

        connection_clear_data();
        chat_sessions_clear();
        presence_clear_sub_requests();
    }

    connection_set_disconnected();
}

void
session_process_events(void)
{
    jabber_conn_status_t conn_status = connection_get_status();
    switch (conn_status) {
    case JABBER_CONNECTED:
    case JABBER_CONNECTING:
    case JABBER_RAW_CONNECTED:
    case JABBER_RAW_CONNECTING:
    case JABBER_DISCONNECTING:
        connection_check_events();
        break;
    case JABBER_DISCONNECTED:
        break;
    case JABBER_RECONNECT:
        session_reconnect_now();
        break;
    default:
        break;
    }
}

const gchar*
session_get_account_name(void)
{
    return saved_account.name;
}

static gboolean
_receive_mood(xmpp_stanza_t* const stanza, void* const userdata)
{
    if (!prefs_get_boolean(PREF_MOOD)) {
        return TRUE;
    }

    const char* from = xmpp_stanza_get_from(stanza);
    if (!from) {
        return TRUE;
    }

    auto_jid Jid* jidp = jid_create(from);
    if (!jidp) {
        return TRUE;
    }

    xmpp_stanza_t* event = xmpp_stanza_get_child_by_name_and_ns(stanza, STANZA_NAME_EVENT, STANZA_NS_PUBSUB_EVENT);
    if (event) {
        xmpp_stanza_t* items = xmpp_stanza_get_child_by_name(event, STANZA_NAME_ITEMS);
        if (items) {
            xmpp_stanza_t* item = xmpp_stanza_get_child_by_name(items, STANZA_NAME_ITEM);
            if (item) {
                xmpp_stanza_t* mood = xmpp_stanza_get_child_by_name_and_ns(item, STANZA_NAME_MOOD, STANZA_NS_MOOD);
                if (mood) {
                    xmpp_stanza_t* c = xmpp_stanza_get_children(mood);
                    if (c) {
                        const char* m = xmpp_stanza_get_name(c);
                        xmpp_stanza_t* t = xmpp_stanza_get_child_by_name(mood, STANZA_NAME_TEXT);
                        auto_char char* text = NULL;
                        if (t) {
                            text = xmpp_stanza_get_text(t);
                        }

                        gchar* current_mood = NULL;
                        if (text) {
                            current_mood = g_strdup_printf("%s (%s)", m, text);
                        } else {
                            current_mood = g_strdup(m);
                        }

                        if (last_moods == NULL) {
                            last_moods = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
                        }

                        const char* last_mood = g_hash_table_lookup(last_moods, jidp->barejid);
                        if (g_strcmp0(last_mood, current_mood) == 0) {
                            g_free(current_mood);
                            return TRUE;
                        }

                        g_hash_table_insert(last_moods, g_strdup(jidp->barejid), g_strdup(current_mood));

                        if (text) {
                            cons_show("Mood from %s %s (%s)", from, m, text);
                        } else {
                            cons_show("Mood from %s %s", from, m);
                        }

                        g_free(current_mood);
                    } else {
                        if (last_moods) {
                            g_hash_table_remove(last_moods, jidp->barejid);
                        }
                    }
                }
            }
        }
    }
    return TRUE;
}

void
session_login_success(gboolean secured)
{
    chat_sessions_init();

    message_handlers_init();
    presence_handlers_init();
    iq_handlers_init();

    // logged in with account
    if (saved_account.name) {
        log_debug("Connection handler: logged in with account name: %s", saved_account.name);
        sv_ev_login_account_success(saved_account.name, secured);

        // logged in without account, use details to create new account
    } else {
        log_debug("Connection handler: logged in with jid: %s", saved_details.name);
        accounts_add(saved_details.name, saved_details.altdomain, saved_details.port, saved_details.tls_policy, saved_details.auth_policy);
        accounts_set_jid(saved_details.name, saved_details.jid);

        saved_account.name = g_strdup(saved_details.name);
        saved_account.passwd = g_strdup(saved_details.passwd);

        _session_free_saved_details();
        sv_ev_login_account_success(saved_account.name, secured);
    }

    roster_request();
    blocking_request();

    // items discovery
    connection_request_features();
    const char* domain = connection_get_domain();
    iq_disco_items_request_onconnect(domain);

    _reconnect_timer_cancel();

    message_pubsub_event_handler_add(STANZA_NS_MOOD, _receive_mood, NULL, NULL);
    if (prefs_get_boolean(PREF_MOOD)) {
        caps_add_feature(STANZA_NS_MOOD_NOTIFY);
    }
}

void
session_login_failed(const xmpp_stream_error_t* const stream_error)
{
    gboolean is_conflict = (stream_error != NULL && stream_error->type == XMPP_SE_CONFLICT);

    if (is_conflict) {
        _reconnect_timer_cancel();
        auto_gchar gchar* resource = _session_get_resource();
        sv_ev_failed_login_conflict(resource, stream_error->text);
        _session_free_internals();
    } else if (!is_reconnecting) {
        log_debug("Connection handler: No reconnect timer");
        sv_ev_failed_login();
        _session_free_internals();
    } else {
        log_debug("Connection handler: Restarting reconnect timer");
        _reconnect_timer_start();
    }

    connection_clear_data();
    chat_sessions_clear();
    presence_clear_sub_requests();
}

void
session_lost_connection(const xmpp_stream_error_t* const stream_error)
{
    gboolean is_conflict = (stream_error != NULL && stream_error->type == XMPP_SE_CONFLICT);

    if (is_conflict) {
        _reconnect_timer_cancel();
        auto_gchar gchar* resource = _session_get_resource();
        sv_ev_lost_connection_conflict(resource, stream_error->text);
        _session_free_internals();
    } else {
        /* this callback also clears all cached data */
        sv_ev_lost_connection();
        if (prefs_get_reconnect() != 0) {
            _reconnect_timer_start();
        } else {
            _session_free_internals();
        }
    }
}

void
session_init_activity(void)
{
    activity_state = ACTIVITY_ST_ACTIVE;
    saved_status = NULL;
}

void
session_set_activity_state_for_presence(resource_presence_t presence)
{
    if (presence == RESOURCE_AWAY) {
        activity_state = ACTIVITY_ST_AWAY;
    } else if (presence == RESOURCE_XA) {
        activity_state = ACTIVITY_ST_XA;
    } else {
        activity_state = ACTIVITY_ST_ACTIVE;
    }
}

void
session_check_autoaway(void)
{
    jabber_conn_status_t conn_status = connection_get_status();
    if (conn_status != JABBER_CONNECTED) {
        return;
    }

    auto_gchar gchar* mode = prefs_get_string(PREF_AUTOAWAY_MODE);
    gboolean check = prefs_get_boolean(PREF_AUTOAWAY_CHECK);
    gint away_time = prefs_get_autoaway_time();
    gint xa_time = prefs_get_autoxa_time();
    unsigned long away_time_ms = away_time * 60000;
    unsigned long xa_time_ms = xa_time * 60000;

    const char* account = session_get_account_name();
    resource_presence_t curr_presence = accounts_get_last_presence(account);
    auto_gchar gchar* curr_status = accounts_get_last_status(account);

    unsigned long idle_ms = ui_get_idle_time();

    switch (activity_state) {
    case ACTIVITY_ST_ACTIVE:
        if (idle_ms >= away_time_ms) {
            if (g_strcmp0(mode, "away") == 0) {
                if ((curr_presence == RESOURCE_ONLINE) || (curr_presence == RESOURCE_CHAT) || (curr_presence == RESOURCE_DND)) {
                    activity_state = ACTIVITY_ST_AWAY;

                    // save current presence
                    saved_presence = curr_presence;
                    if (saved_status) {
                        g_free(saved_status);
                    }
                    if (curr_status) {
                        saved_status = g_strdup(curr_status);
                    } else {
                        saved_status = NULL;
                    }

                    // send away presence with last activity
                    auto_gchar gchar* message = prefs_get_string(PREF_AUTOAWAY_MESSAGE);
                    connection_set_presence_msg(message);
                    if (prefs_get_boolean(PREF_LASTACTIVITY)) {
                        cl_ev_presence_send(RESOURCE_AWAY, idle_ms / 1000);
                    } else {
                        cl_ev_presence_send(RESOURCE_AWAY, 0);
                    }

                    int pri = accounts_get_priority_for_presence_type(account, RESOURCE_AWAY);
                    if (message) {
                        cons_show("Idle for %d minutes, status set to away (priority %d), \"%s\".", away_time, pri, message);
                    } else {
                        cons_show("Idle for %d minutes, status set to away (priority %d).", away_time, pri);
                    }

                    title_bar_set_presence(CONTACT_AWAY);
                }
            } else if (g_strcmp0(mode, "idle") == 0) {
                activity_state = ACTIVITY_ST_IDLE;

                // send current presence with last activity
                connection_set_presence_msg(curr_status);
                cl_ev_presence_send(curr_presence, idle_ms / 1000);
            }
        }
        break;
    case ACTIVITY_ST_IDLE:
        if (check && (idle_ms < away_time_ms)) {
            activity_state = ACTIVITY_ST_ACTIVE;

            cons_show("No longer idle.");

            // send current presence without last activity
            connection_set_presence_msg(curr_status);
            cl_ev_presence_send(curr_presence, 0);
        }
        break;
    case ACTIVITY_ST_AWAY:
        if (xa_time_ms > 0 && (idle_ms >= xa_time_ms)) {
            activity_state = ACTIVITY_ST_XA;

            // send extended away presence with last activity
            auto_gchar gchar* message = prefs_get_string(PREF_AUTOXA_MESSAGE);
            connection_set_presence_msg(message);
            if (prefs_get_boolean(PREF_LASTACTIVITY)) {
                cl_ev_presence_send(RESOURCE_XA, idle_ms / 1000);
            } else {
                cl_ev_presence_send(RESOURCE_XA, 0);
            }

            int pri = accounts_get_priority_for_presence_type(account, RESOURCE_XA);
            if (message) {
                cons_show("Idle for %d minutes, status set to xa (priority %d), \"%s\".", xa_time, pri, message);
            } else {
                cons_show("Idle for %d minutes, status set to xa (priority %d).", xa_time, pri);
            }

            title_bar_set_presence(CONTACT_XA);
        } else if (check && (idle_ms < away_time_ms)) {
            activity_state = ACTIVITY_ST_ACTIVE;

            cons_show("No longer idle.");

            // send saved presence without last activity
            connection_set_presence_msg(saved_status);
            cl_ev_presence_send(saved_presence, 0);
            contact_presence_t contact_pres = contact_presence_from_resource_presence(saved_presence);
            title_bar_set_presence(contact_pres);
        }
        break;
    case ACTIVITY_ST_XA:
        if (check && (idle_ms < away_time_ms)) {
            activity_state = ACTIVITY_ST_ACTIVE;

            cons_show("No longer idle.");

            // send saved presence without last activity
            connection_set_presence_msg(saved_status);
            cl_ev_presence_send(saved_presence, 0);
            contact_presence_t contact_pres = contact_presence_from_resource_presence(saved_presence);
            title_bar_set_presence(contact_pres);
        }
        break;
    }
}

static struct
{
    gchar* altdomain;
    unsigned short altport;
} reconnect;

/* This takes ownership of `altdomain`, i.e. the caller must not
 * free the value after calling this function.
 */
void
session_reconnect(gchar* altdomain, unsigned short altport)
{
    reconnect.altdomain = altdomain;
    reconnect.altport = altport;
}

void
session_reconnect_now(void)
{
    if (reconnect_source_id != 0) {
        g_source_remove(reconnect_source_id);
        reconnect_source_id = 0;
    }
    is_reconnecting = TRUE;

    // reconnect with account.
    if (saved_account.name) {
        ProfAccount* account = accounts_get_account(saved_account.name);
        if (account == NULL) {
            log_error("Unable to reconnect, account no longer exists: %s", saved_account.name);
            return;
        }

        auto_gchar gchar* jid = NULL;
        if (account->resource) {
            jid = create_fulljid(account->jid, account->resource);
        } else {
            jid = g_strdup(account->jid);
        }
        const char* server;
        unsigned short port;
        if (reconnect.altdomain) {
            server = reconnect.altdomain;
            port = reconnect.altport;
        } else {
            server = account->server;
            port = account->port;
        }

        log_debug("Attempting reconnect with account %s", account->name);
        jabber_conn_status_t status = connection_connect(jid, saved_account.passwd, server, port, account->tls_policy, account->auth_policy);
        if (status == JABBER_DISCONNECTED) {
            _reconnect_timer_start();
        }
        account_free(account);
    } else {
        jabber_conn_status_t status = _session_connect(&saved_details);
        if (status == JABBER_DISCONNECTED) {
            _reconnect_timer_start();
        }
    }
}

static void
_session_free_internals(void)
{
    g_clear_pointer(&saved_account.name, g_free);
    prof_wipe_string(saved_account.passwd);
    g_clear_pointer(&saved_account.passwd, g_free);
    g_clear_pointer(&reconnect.altdomain, g_free);
    g_clear_pointer(&last_moods, g_hash_table_destroy);
    _session_free_saved_details();
}

static void
_session_free_saved_details(void)
{
    g_clear_pointer(&saved_details.name, g_free);
    g_clear_pointer(&saved_details.jid, g_free);
    prof_wipe_string(saved_details.passwd);
    g_clear_pointer(&saved_details.passwd, g_free);
    g_clear_pointer(&saved_details.altdomain, g_free);
    g_clear_pointer(&saved_details.tls_policy, g_free);
    g_clear_pointer(&saved_details.auth_policy, g_free);
}
