/*
 * server_events.c
 * vim: expandtab:ts=4:sts=4:sw=4
 *
 * Copyright (C) 2012 - 2019 James Booth <boothj5@gmail.com>
 * Copyright (C) 2019 - 2026 Michael Vetter <jubalh@iodoru.org>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later WITH OpenSSL-exception
 */

#include "config.h"

#include <string.h>
#include <stdlib.h>
#include <assert.h>

#include "config/accounts.h"
#include "profanity.h"
#include "log.h"
#include "chatlog.h"
#include "database/chatlog_db.h"
#include "config/preferences.h"
#include "config/tlscerts.h"
#include "config/account.h"
#include "config/cafile.h"
#include "common.h"
#include "event/client_events.h"
#include "event/server_events.h"
#include "event/common.h"
#include "plugins/plugins.h"
#include "ui/window_list.h"
#include "ui/window.h"
#include "tools/bookmark_ignore.h"
#include "xmpp/xmpp.h"
#include "xmpp/session.h"
#include "xmpp/iq.h"
#include "xmpp/muc.h"
#include "xmpp/chat_session.h"
#include "xmpp/roster_list.h"
#include "xmpp/avatar.h"
#include "xmpp/vcard_funcs.h"
#include "xmpp/bookmark.h"
#include "xmpp/stanza.h"

#ifdef HAVE_LIBOTR
#include "otr/otr.h"
#endif

#ifdef HAVE_LIBGPGME
#include "pgp/gpg.h"
#endif

#ifdef HAVE_OMEMO
#include "omemo/omemo.h"
#endif

#include "ui/ui.h"

static void _clean_incoming_message(ProfMessage* message);
static void _sv_ev_incoming_plain(ProfChatWin* chatwin, gboolean new_win, ProfMessage* message, gboolean logit);

static GDateTime* _session_last_activity = NULL;
static gboolean _session_last_activity_loaded = FALSE;

void
sv_ev_reset_last_activity_cache(void)
{
    g_clear_pointer(&_session_last_activity, g_date_time_unref);
    _session_last_activity_loaded = FALSE;
}

static GDateTime*
_get_session_last_activity(void)
{
    if (!_session_last_activity_loaded) {
        _session_last_activity_loaded = TRUE;
        prof_add_shutdown_routine(sv_ev_reset_last_activity_cache);
        auto_gchar gchar* last_activity = accounts_get_last_activity(session_get_account_name());
        if (last_activity) {
            _session_last_activity = g_date_time_new_from_iso8601(last_activity, NULL);
        }
    }
    return _session_last_activity;
}

void
sv_ev_login_account_success(const gchar* const account_name, gboolean secured)
{
    sv_ev_reset_last_activity_cache();

    ProfAccount* account = accounts_get_account(account_name);
    if (!account) {
        log_error("Could not find account: %s", account_name);
        return;
    }

    bookmark_ignore_on_connect(account->jid);

    roster_create();

#ifdef HAVE_LIBOTR
    otr_on_connect(account);
#endif

#ifdef HAVE_LIBGPGME
    p_gpg_on_connect(account->jid);
#endif

#ifdef HAVE_OMEMO
    omemo_on_connect(account);
#endif

    if (!log_database_init(account)) {
        log_error("Failed to initialize database for account: %s", account->jid);
    }
    vcard_user_refresh();
    avatar_pep_subscribe();

    ui_handle_login_account_success(account, secured);

    // attempt to rejoin all rooms
    GList* rooms = muc_rooms();
    GList* curr = rooms;
    while (curr) {
        char* password = muc_password(curr->data);
        const gchar* const nick = muc_nick(curr->data);
        presence_join_room(curr->data, nick, password);
        curr = g_list_next(curr);
    }
    g_list_free(rooms);

    log_info("%s logged in successfully", account->jid);

    // if we have been connected before
    if (ev_was_connected_already()) {
        cons_show("Connection re-established.");
        wins_reestablished_connection();
    }

    ev_inc_connection_counter();

    account_free(account);
}

void
sv_ev_roster_received(void)
{
    roster_process_pending_presence();

    if (prefs_get_boolean(PREF_ROSTER)) {
        ui_show_roster();
    }

    const gchar* const account_name = session_get_account_name();

#ifdef HAVE_LIBGPGME
    // check pgp key valid if specified
    ProfAccount* account = accounts_get_account(account_name);
    if (account && account->pgp_keyid) {
        auto_char char* err_str = NULL;
        if (!p_gpg_valid_key(account->pgp_keyid, &err_str)) {
            cons_show_error("Invalid PGP key ID specified: %s, %s", account->pgp_keyid, err_str);
        }

        // Redraw the screen after entry of the PGP secret key, but not init
        ProfWin* win = wins_get_current();
        auto_gchar gchar* theme = prefs_get_string(PREF_THEME);
        win_redraw(win);
        theme_init(theme);
        ui_resize();
        ui_show_roster();
    }
    account_free(account);
#endif

    // send initial presence
    resource_presence_t conn_presence = accounts_get_login_presence(account_name);
    session_set_activity_state_for_presence(conn_presence);
    auto_gchar gchar* last_activity_str = accounts_get_last_activity(account_name);
    auto_gchar gchar* status_message = accounts_get_login_status(account_name);
    int diff_secs = 0;

    if (prefs_get_boolean(PREF_LASTACTIVITY) && last_activity_str) {
        GDateTime* nowdt = g_date_time_new_now_utc();
        GDateTime* lastdt = g_date_time_new_from_iso8601(last_activity_str, NULL);

        if (lastdt) {
            GTimeSpan diff_micros = g_date_time_difference(nowdt, lastdt);

            diff_secs = (diff_micros / 1000) / 1000;
            g_date_time_unref(lastdt);
        }
        g_date_time_unref(nowdt);
    }
    connection_set_presence_msg(status_message);
    cl_ev_presence_send(conn_presence, diff_secs);

    plugins_on_connect(account_name, connection_get_fulljid());
}

void
sv_ev_connection_features_received(void)
{
    iq_feature_retrieval_complete_handler();
#ifdef HAVE_OMEMO
    omemo_publish_crypto_materials();
#endif
    bookmark_request();

    if (prefs_get_boolean(PREF_CARBONS) && connection_supports(STANZA_NS_CARBONS)) {
        iq_enable_carbons();
    }
}

static void
_lost_connection_cleanup(void)
{
#ifdef HAVE_LIBOTR
    GSList* recipients = wins_get_chat_recipients();
    GSList* curr = recipients;
    while (curr) {
        char* barejid = curr->data;
        ProfChatWin* chatwin = wins_get_chat(barejid);
        if (chatwin && otr_is_secure(barejid)) {
            chatwin_otr_unsecured(chatwin, FALSE);
            otr_end_session(barejid);
        }
        curr = g_slist_next(curr);
    }
    if (recipients) {
        g_slist_free(recipients);
    }
#endif

    ev_disconnect_cleanup();
}

void
sv_ev_lost_connection(void)
{
    cons_show_error("Lost connection.");
    _lost_connection_cleanup();
}

static void
_show_conflict_error(const gchar* const resource, const gchar* const text)
{
    gboolean has_text = (text != NULL && text[0] != '\0');
    gboolean has_resource = (resource != NULL && resource[0] != '\0');

    if (has_text && has_resource) {
        if (g_str_has_suffix(text, ".")) {
            cons_show_error("Resource conflict for '%s': %s", resource, text);
        } else {
            cons_show_error("Resource conflict for '%s': %s.", resource, text);
        }
        log_warning("Resource conflict for '%s': %s", resource, text);
    } else if (has_resource) {
        cons_show_error("Resource conflict for '%s'.", resource);
        log_warning("Resource conflict for '%s'", resource);
    } else if (has_text) {
        if (g_str_has_suffix(text, ".")) {
            cons_show_error("Resource conflict: %s", text);
        } else {
            cons_show_error("Resource conflict: %s.", text);
        }
        log_warning("Resource conflict: %s", text);
    } else {
        cons_show_error("Resource conflict.");
        log_warning("Resource conflict");
    }
}

void
sv_ev_lost_connection_conflict(const gchar* const resource, const gchar* const text)
{
    _show_conflict_error(resource, text);
    _lost_connection_cleanup();
}

void
sv_ev_failed_login(void)
{
    cons_show_error("Login failed.");
    log_info("Login failed");
    tlscerts_clear_current();
}

void
sv_ev_failed_login_conflict(const gchar* const resource, const gchar* const text)
{
    _show_conflict_error(resource, text);
    tlscerts_clear_current();
}

void
sv_ev_room_invite(jabber_invite_t invite_type, const gchar* const invitor, const gchar* const room,
                  const gchar* const reason, const gchar* const password)
{
    if (!muc_active(room) && !muc_invites_contain(room)) {
        cons_show_room_invite(invitor, room, reason);
        muc_invites_add(room, password);
    }
}

void
sv_ev_room_broadcast(const gchar* const room_jid, const gchar* const message)
{
    if (muc_roster_complete(room_jid)) {
        ProfMucWin* mucwin = wins_get_muc(room_jid);
        if (mucwin) {
            mucwin_broadcast(mucwin, message);
        }
    } else {
        muc_pending_broadcasts_add(room_jid, message);
    }
}

void
sv_ev_room_subject(const gchar* const room, const gchar* const nick, const gchar* const subject)
{
    muc_set_subject(room, subject);
    ProfMucWin* mucwin = wins_get_muc(room);
    if (mucwin && muc_roster_complete(room) && ev_is_first_connect()) {
        mucwin_subject(mucwin, nick, subject);
    }
}

static gboolean
_message_sent_while_offline(ProfMessage* message)
{
    if (!prefs_get_boolean(PREF_NOTIFY_ROOM_OFFLINE)) {
        return FALSE;
    }

    if (!message->timestamp) {
        return FALSE;
    }

    GDateTime* lastdt = _get_session_last_activity();
    if (!lastdt) {
        return FALSE;
    }

    return g_date_time_difference(message->timestamp, lastdt) > 0;
}

void
sv_ev_room_history(ProfMessage* message)
{
    _clean_incoming_message(message);

    // check if this message was sent while we were offline.
    // if so, treat it as a new message rather than a history event.
    if (_message_sent_while_offline(message)) {
        sv_ev_room_message(message);
        return;
    }

    ProfMucWin* mucwin = wins_get_muc(message->from_jid->barejid);
    if (mucwin) {
        // if this is the first successful connection
        // or for some reason the `last_msg_timestamp` is not initialized
        if (ev_is_first_connect() || !mucwin->last_msg_timestamp) {
            // save timestamp of last received muc message
            // so we dont display, if there was no activity in channel, once we reconnect
            if (mucwin->last_msg_timestamp) {
                g_date_time_unref(mucwin->last_msg_timestamp);
            }
            mucwin->last_msg_timestamp = g_date_time_new_now_local();
        }

        gboolean younger = g_date_time_compare(mucwin->last_msg_timestamp, message->timestamp) < 0 ? TRUE : FALSE;
        if (ev_is_first_connect() || younger) {
            mucwin_history(mucwin, message);
        }
    }
}

static gboolean
_log_muc(ProfMessage* message)
{
    if (message->enc == PROF_MSG_ENC_OMEMO) {
        groupchat_log_omemo_msg_in(message->from_jid->barejid, message->from_jid->resourcepart, message->plain);
    } else {
        groupchat_log_msg_in(message->from_jid->barejid, message->from_jid->resourcepart, message->plain);
    }
    return log_database_add_incoming(message);
}

void
sv_ev_room_message(ProfMessage* message)
{
    ProfMucWin* mucwin = wins_get_muc(message->from_jid->barejid);
    if (!mucwin) {
        return;
    }

    _clean_incoming_message(message);

    const gchar* const mynick = muc_nick(mucwin->roomjid);

    gboolean is_duplicate = FALSE;

    // only log message not coming from this client (but maybe same account, different client)
    // our messages are logged when outgoing, and we update them when reflected
    gboolean is_self_reflection = (g_strcmp0(mynick, message->from_jid->resourcepart) == 0 && message_is_sent_by_us(message, TRUE));

    if (is_self_reflection) {
        if (message->id && message->stanzaid) {
            log_database_update_archive_id(PROF_MSG_TYPE_MUC, message->from_jid->barejid, message->id, message->stanzaid);
        }
    } else {
        if (!_log_muc(message)) {
            is_duplicate = TRUE;
        }
    }

    char* old_plain = message->plain;
    auto_gchar gchar* plugin_msg = plugins_pre_room_message_display(message->from_jid->barejid, message->from_jid->resourcepart, message->plain);
    if (plugin_msg)
        message->plain = plugin_msg;

    GSList* mentions = get_mentions(prefs_get_boolean(PREF_NOTIFY_MENTION_WHOLE_WORD), prefs_get_boolean(PREF_NOTIFY_MENTION_CASE_SENSITIVE), message->plain, mynick);
    gboolean mention = g_slist_length(mentions) > 0;
    GList* triggers = prefs_message_get_triggers(message->plain);

    if (is_duplicate) {
        log_debug("Skipping duplicate room message display: JID=%s, message=%s",
                  message->from_jid->barejid, message->plain);
        g_slist_free(mentions);
        if (triggers) {
            g_list_free_full(triggers, g_free);
        }
        message->plain = old_plain;
        return;
    }

    if (message->is_mam) {
        // For MAM, do not print to screen immediately. It is loaded and sorted upon query completion.
        // A MAM request made when (re)joining a room only fetches messages
        // newer than the last one in the local database. If such a message
        // was sent while we were offline, highlight the room as unread
        // (status bar and roster), like delayed private messages.
        if (_message_sent_while_offline(message)
            && !wins_is_current((ProfWin*)mucwin)
            && g_strcmp0(mynick, message->from_jid->resourcepart) != 0) {
            int num = wins_get_num((ProfWin*)mucwin);
            status_bar_new(num, WIN_MUC, mucwin->roomjid);

            mucwin->unread++;

            if (mention) {
                mucwin->unread_mentions = TRUE;
            }
            if (triggers) {
                mucwin->unread_triggers = TRUE;
            }
        }
        g_slist_free(mentions);
        if (triggers) {
            g_list_free_full(triggers, g_free);
        }
        message->plain = old_plain;
        return;
    } else {
        mucwin_incoming_msg(mucwin, message, mentions, triggers, TRUE);

        ProfWin* window = (ProfWin*)mucwin;
        int num = wins_get_num(window);
        gboolean is_current = FALSE;

        // currently in groupchat window
        if (wins_is_current(window)) {
            is_current = TRUE;
            status_bar_active(num, WIN_MUC, mucwin->roomjid);

            if ((g_strcmp0(mynick, message->from_jid->resourcepart) != 0) && (prefs_get_boolean(PREF_BEEP))) {
                ui_beep();
            }

            // not currently on groupchat window
        } else {
            status_bar_new(num, WIN_MUC, mucwin->roomjid);

            if ((g_strcmp0(mynick, message->from_jid->resourcepart) != 0) && (prefs_get_boolean(PREF_FLASH))) {
                ui_flash();
            }

            cons_show_incoming_room_message(message->from_jid->resourcepart, mucwin->roomjid, num, mention, triggers, mucwin->unread, window);

            mucwin->unread++;

            if (mention) {
                mucwin->unread_mentions = TRUE;
            }
            if (triggers) {
                mucwin->unread_triggers = TRUE;
            }
        }

        // save timestamp of last received muc message
        if (mucwin->last_msg_timestamp) {
            g_date_time_unref(mucwin->last_msg_timestamp);
        }
        mucwin->last_msg_timestamp = g_date_time_new_now_local();

        if (prefs_do_room_notify(is_current, mucwin->roomjid, mynick, message->from_jid->resourcepart, message->plain, mention, triggers != NULL)) {
            auto_jid Jid* jidp = jid_create(mucwin->roomjid);
            if (jidp) {
                notify_room_message(message->from_jid->resourcepart, jidp->localpart, num, message->plain);
            }
        }
    }

    g_slist_free(mentions);
    if (triggers) {
        g_list_free_full(triggers, g_free);
    }

    rosterwin_roster();

    plugins_post_room_message_display(message->from_jid->barejid, message->from_jid->resourcepart, message->plain);
    message->plain = old_plain;
}

static void
_sv_ev_private_message(ProfMessage* message)
{
    _clean_incoming_message(message);

    char* old_plain = message->plain;
    auto_gchar gchar* plugin_msg = plugins_pre_priv_message_display(message->from_jid->fulljid, message->plain);
    if (plugin_msg)
        message->plain = plugin_msg;

    ProfPrivateWin* privatewin = wins_get_private(message->from_jid->fulljid);
    if (privatewin == NULL) {
        ProfWin* window = wins_new_private(message->from_jid->fulljid);
        privatewin = (ProfPrivateWin*)window;
    }

    privwin_incoming_msg(privatewin, message);
    // Intentionally skipping log to DB because we can't authenticate the sender
    chat_log_msg_in(message);

    plugins_post_priv_message_display(message->from_jid->fulljid, message->plain);

    message->plain = old_plain;
}

void
sv_ev_incoming_private_message(ProfMessage* message)
{
    _sv_ev_private_message(message);
    // For MAM, do not redraw the roster per stanza; it is redrawn once
    // when the MAM query finishes processing (see iq.c).
    if (!message->is_mam) {
        rosterwin_roster();
    }
}

void
sv_ev_delayed_private_message(ProfMessage* message)
{
    _sv_ev_private_message(message);
}

void
sv_ev_outgoing_carbon(ProfMessage* message)
{
    ProfChatWin* chatwin = wins_get_chat(message->to_jid->barejid);
    if (!chatwin) {
        chatwin = chatwin_new(message->to_jid->barejid);
    }

    chat_state_active(chatwin->state);

    if (message->enc == PROF_MSG_ENC_OMEMO) {
        chatwin_outgoing_carbon(chatwin, message);
    } else if (message->enc == PROF_MSG_ENC_OX) {
        chatwin_outgoing_carbon(chatwin, message);
    } else if (message->encrypted) {
#ifdef HAVE_LIBGPGME
        message->plain = p_gpg_decrypt(message->encrypted);
        if (message->plain) {
            message->enc = PROF_MSG_ENC_PGP;
            chatwin_outgoing_carbon(chatwin, message);
        } else {
            if (!message->body) {
                log_error("Couldn't decrypt GPG message and body was empty");
                return;
            }
            message->enc = PROF_MSG_ENC_NONE;
            message->plain = g_strdup(message->body);
            chatwin_outgoing_carbon(chatwin, message);
        }
#endif
    } else {
        message->enc = PROF_MSG_ENC_NONE;
        message->plain = g_strdup(message->body);
        chatwin_outgoing_carbon(chatwin, message);
    }

    if (message->plain) {
        if (message->type == PROF_MSG_TYPE_MUCPM) {
            // MUC PM, should have resource (nick) in filename
            chat_log_msg_out(message->to_jid->barejid, message->plain, message->from_jid->resourcepart);
        } else {
            chat_log_msg_out(message->to_jid->barejid, message->plain, NULL);
        }
        log_database_add_incoming(message);
    }
    return;
}

static void
_sv_ev_incoming_pgp(ProfChatWin* chatwin, gboolean new_win, ProfMessage* message, gboolean logit)
{
#ifdef HAVE_LIBGPGME
    message->plain = p_gpg_decrypt(message->encrypted);
    if (message->plain) {
        message->enc = PROF_MSG_ENC_PGP;
        _clean_incoming_message(message);
        if (!message->is_mam) {
            chatwin_incoming_msg(chatwin, message, new_win);
        }
        log_database_add_incoming(message);
        if (logit && !message->is_mam) {
            chat_log_pgp_msg_in(message);
        }
        chatwin->pgp_recv = TRUE;
        p_gpg_free_decrypted(message->plain);
        message->plain = NULL;
    } else {
        if (!message->body) {
            log_error("Couldn't decrypt GPG message and body was empty");
            return;
        }
        message->enc = PROF_MSG_ENC_NONE;
        message->plain = g_strdup(message->body);
        _clean_incoming_message(message);
        if (!message->is_mam) {
            chatwin_incoming_msg(chatwin, message, new_win);
        }
        log_database_add_incoming(message);
        if (!message->is_mam) {
            chat_log_msg_in(message);
        }
        chatwin->pgp_recv = FALSE;
    }
#endif
}

static void
_sv_ev_incoming_ox(ProfChatWin* chatwin, gboolean new_win, ProfMessage* message, gboolean logit)
{
#ifdef HAVE_LIBGPGME
    if (message->plain == NULL) {
        if (message->body == NULL) {
            log_error("Couldn't decrypt OX message and body was empty");
            return;
        }
        message->plain = g_strdup(message->body);
    }

    //_clean_incoming_message(message);
    if (!message->is_mam) {
        chatwin_incoming_msg(chatwin, message, new_win);
    }
    log_database_add_incoming(message);
    if (logit && !message->is_mam) {
        chat_log_pgp_msg_in(message);
    }
    chatwin->pgp_recv = TRUE;
    // p_gpg_free_decrypted(message->plain);
    message->plain = NULL;
#endif
}

static void
_sv_ev_incoming_otr(ProfChatWin* chatwin, gboolean new_win, ProfMessage* message)
{
#ifdef HAVE_LIBOTR
    gboolean decrypted = FALSE;
    message->plain = otr_on_message_recv(message->from_jid->barejid, message->from_jid->resourcepart, message->body, &decrypted);
    if (message->plain) {
        if (decrypted) {
            message->enc = PROF_MSG_ENC_OTR;
            chatwin->pgp_send = FALSE;
        } else {
            message->enc = PROF_MSG_ENC_NONE;
        }

        _clean_incoming_message(message);
        if (!message->is_mam) {
            chatwin_incoming_msg(chatwin, message, new_win);
        }
        log_database_add_incoming(message);

        if (!message->is_mam) {
            chat_log_otr_msg_in(message);
        }
        otr_free_message(message->plain);
        message->plain = NULL;
        chatwin->pgp_recv = FALSE;
    }
#else
    _sv_ev_incoming_plain(chatwin, new_win, message, TRUE);
#endif
}

static void
_sv_ev_incoming_omemo(ProfChatWin* chatwin, gboolean new_win, ProfMessage* message, gboolean logit)
{
#ifdef HAVE_OMEMO
    _clean_incoming_message(message);
    if (!message->is_mam) {
        chatwin_incoming_msg(chatwin, message, new_win);
    }
    log_database_add_incoming(message);
    if (logit && !message->is_mam) {
        chat_log_omemo_msg_in(message);
    }
    chatwin->pgp_recv = FALSE;

    wins_omemo_trust_changed(chatwin->barejid);
#endif
}

static void
_sv_ev_incoming_plain(ProfChatWin* chatwin, gboolean new_win, ProfMessage* message, gboolean logit)
{
    if (message->body) {
        message->enc = PROF_MSG_ENC_NONE;
        message->plain = g_strdup(message->body);
        if (message->plain == NULL) {
            return;
        }
        _clean_incoming_message(message);
        if (!message->is_mam) {
            chatwin_incoming_msg(chatwin, message, new_win);
        }
        log_database_add_incoming(message);
        if (logit && !message->is_mam) {
            chat_log_msg_in(message);
        }
        chatwin->pgp_recv = FALSE;
    }
}

void
sv_ev_incoming_message(ProfMessage* message)
{
    gboolean is_self_reflection = (message->is_mam && equals_our_barejid(message->from_jid->barejid));

    if (is_self_reflection) {
        gboolean updated = FALSE;
        if (message->id && message->stanzaid && message->to_jid) {
            updated = log_database_update_archive_id(PROF_MSG_TYPE_CHAT, message->to_jid->barejid, message->id, message->stanzaid);
        }
        if (updated) {
            // MAM self-reflection: defer the roster redraw until the
            // MAM query finishes instead of redrawing per stanza.
            return;
        }
    }

    gboolean new_win = FALSE;
    ProfChatWin* chatwin;
    char* looking_for_jid = message->from_jid->barejid;

    if (message->is_mam) {
        if (equals_our_barejid(message->from_jid->barejid)) {
            if (message->to_jid) {
                looking_for_jid = message->to_jid->barejid;
            }
        }
    }

    chatwin = wins_get_chat(looking_for_jid);

    if (!chatwin) {
        chatwin = chatwin_new(looking_for_jid);
        new_win = TRUE;

#ifdef HAVE_OMEMO
        if (!message->is_mam) {
            if (omemo_automatic_start(message->from_jid->barejid)) {
                omemo_start_session(message->from_jid->barejid);
                chatwin->is_omemo = TRUE;
            }
        }
#endif
    }

    if (message->enc == PROF_MSG_ENC_OX) {
        _sv_ev_incoming_ox(chatwin, new_win, message, TRUE);
    } else if (message->enc == PROF_MSG_ENC_OMEMO) {
        _sv_ev_incoming_omemo(chatwin, new_win, message, TRUE);
    } else if (message->encrypted) {
        if (chatwin->is_otr) {
            win_println((ProfWin*)chatwin, THEME_DEFAULT, "-", "PGP encrypted message received whilst in OTR session.");
        } else {
            _sv_ev_incoming_pgp(chatwin, new_win, message, TRUE);
        }
    } else {
        // otr or plain
        _sv_ev_incoming_otr(chatwin, new_win, message);
    }

    // For MAM, do not redraw the roster per stanza; it is redrawn once
    // when the MAM query finishes processing (see iq.c).
    if (!message->is_mam) {
        rosterwin_roster();
    }
    return;
}

void
sv_ev_incoming_carbon(ProfMessage* message)
{
    gboolean new_win = FALSE;
    ProfChatWin* chatwin = wins_get_chat(message->from_jid->barejid);
    if (!chatwin) {
        chatwin = chatwin_new(message->from_jid->barejid);
        new_win = TRUE;

#ifdef HAVE_OMEMO
        if (omemo_automatic_start(message->from_jid->barejid)) {
            omemo_start_session(message->from_jid->barejid);
            chatwin->is_omemo = TRUE;
        }
#endif
    }

    gboolean logit = TRUE;
    if (message->type == PROF_MSG_TYPE_MUCPM) {
        logit = FALSE;
    }

    if (message->enc == PROF_MSG_ENC_OX) {
        _sv_ev_incoming_ox(chatwin, new_win, message, logit);
    } else if (message->encrypted) {
        _sv_ev_incoming_pgp(chatwin, new_win, message, logit);
    } else if (message->enc == PROF_MSG_ENC_OMEMO) {
        _sv_ev_incoming_omemo(chatwin, new_win, message, logit);
    } else {
        _sv_ev_incoming_plain(chatwin, new_win, message, logit);
    }
    rosterwin_roster();
    return;
}

void
sv_ev_message_receipt(const gchar* const barejid, const gchar* const id)
{
    ProfChatWin* chatwin = wins_get_chat(barejid);
    if (!chatwin)
        return;

    chatwin_receipt_received(chatwin, id);
}

void
sv_ev_typing(const gchar* const barejid, const gchar* const resource)
{
    plugins_on_chat_state(barejid, "composing");
    ui_contact_typing(barejid, resource);
    if (wins_chat_exists(barejid)) {
        chat_session_recipient_typing(barejid, resource);
    }
}

void
sv_ev_paused(const gchar* const barejid, const gchar* const resource)
{
    plugins_on_chat_state(barejid, "paused");
    if (wins_chat_exists(barejid)) {
        chat_session_recipient_paused(barejid, resource);
    }
}

void
sv_ev_inactive(const gchar* const barejid, const gchar* const resource)
{
    plugins_on_chat_state(barejid, "inactive");
    if (wins_chat_exists(barejid)) {
        chat_session_recipient_inactive(barejid, resource);
    }
}

void
sv_ev_gone(const gchar* const barejid, const gchar* const resource)
{
    plugins_on_chat_state(barejid, "gone");
    if (barejid && resource) {
        gboolean show_message = TRUE;

        ProfChatWin* chatwin = wins_get_chat(barejid);
        if (chatwin) {
            ChatSession* session = chat_session_get(barejid);
            if (session && g_strcmp0(session->resource, resource) != 0) {
                show_message = FALSE;
            }
            if (show_message) {
                chatwin_recipient_gone(chatwin);
            }
        }
    }

    if (wins_chat_exists(barejid)) {
        chat_session_recipient_gone(barejid, resource);
    }
}

void
sv_ev_activity(const gchar* const barejid, const gchar* const resource, gboolean send_states)
{
    if (send_states) {
        plugins_on_chat_state(barejid, "active");
    }
    if (wins_chat_exists(barejid)) {
        chat_session_recipient_active(barejid, resource, send_states);
    }
}

void
sv_ev_subscription(const char* barejid, jabber_subscr_t type)
{
    switch (type) {
    case PRESENCE_SUBSCRIBE:
        /* TODO: auto-subscribe if needed */
        cons_show("Received authorization request from %s", barejid);
        log_info("Received authorization request from %s", barejid);
        ui_print_system_msg_from_recipient(barejid, "Authorization request, type '/sub allow' to accept or '/sub deny' to reject");
        if (prefs_get_boolean(PREF_NOTIFY_SUB)) {
            notify_subscription(barejid);
        }
        break;
    case PRESENCE_SUBSCRIBED:
        log_info("Subscription received from %s", barejid);
        cons_show("Subscription received from %s", barejid);

        PContact contact = roster_get_contact(barejid);
        if (contact == NULL) {
            ui_print_system_msg_from_recipient(barejid, "Subscribed");
        }
        break;
    case PRESENCE_UNSUBSCRIBED:
        cons_show("%s deleted subscription", barejid);
        log_info("%s deleted subscription", barejid);
        ui_print_system_msg_from_recipient(barejid, "Unsubscribed");
        break;
    default:
        /* unknown type */
        break;
    }
}

void
sv_ev_contact_offline(const gchar* const barejid, const gchar* const resource, const gchar* const status)
{
    gboolean updated = roster_contact_offline(barejid, resource, status);

    if (resource && updated) {
        plugins_on_contact_offline(barejid, resource, status);
        ui_contact_offline(barejid, resource, status);
    }

    rosterwin_roster();
    chat_session_remove(barejid);
}

void
sv_ev_contact_online(const gchar* const barejid, Resource* resource, GDateTime* last_activity, const gchar* const pgpsig)
{
    gboolean updated = roster_update_presence(barejid, resource, last_activity);

    if (updated) {
        plugins_on_contact_presence(barejid, resource->name, string_from_resource_presence(resource->presence),
                                    resource->status, resource->priority);
        ui_contact_online(barejid, resource, last_activity);
    }

#ifdef HAVE_LIBGPGME
    if (pgpsig) {
        p_gpg_verify(barejid, pgpsig);
    }
#endif

    rosterwin_roster();
    chat_session_remove(barejid);
}

void
sv_ev_leave_room(const gchar* const room)
{
    muc_leave(room);
    ui_leave_room(room);
}

void
sv_ev_room_destroy(const gchar* const room)
{
    muc_leave(room);
    ui_room_destroy(room);
}

void
sv_ev_room_destroyed(const gchar* const room, const gchar* const new_jid, const gchar* const password,
                     const gchar* const reason)
{
    muc_leave(room);
    ui_room_destroyed(room, reason, new_jid, password);
}

void
sv_ev_room_kicked(const gchar* const room, const gchar* const actor, const gchar* const reason)
{
    muc_leave(room);
    ui_room_kicked(room, actor, reason);
}

void
sv_ev_room_banned(const gchar* const room, const gchar* const actor, const gchar* const reason)
{
    muc_leave(room);
    ui_room_banned(room, actor, reason);
}

void
sv_ev_room_occupant_offline(const gchar* const room, const gchar* const nick,
                            const gchar* const show, const gchar* const status)
{
    muc_roster_remove(room, nick);
    plugins_on_room_occupant_leave(room, nick, status);

    auto_gchar gchar* muc_status_pref = prefs_get_string(PREF_STATUSES_MUC);
    ProfMucWin* mucwin = wins_get_muc(room);
    if (mucwin && (g_strcmp0(muc_status_pref, "none") != 0)) {
        mucwin_occupant_offline(mucwin, nick);
    }

    auto_jid Jid* jidp = jid_create_from_bare_and_resource(room, nick);
    ProfPrivateWin* privwin = wins_get_private(jidp->fulljid);
    if (privwin != NULL) {
        privwin_occupant_offline(privwin);
    }

    occupantswin_occupants(room);
    rosterwin_roster();
}

void
sv_ev_room_occupent_kicked(const gchar* const room, const gchar* const nick, const gchar* const actor,
                           const gchar* const reason)
{
    muc_roster_remove(room, nick);
    ProfMucWin* mucwin = wins_get_muc(room);
    if (mucwin) {
        mucwin_occupant_kicked(mucwin, nick, actor, reason);
    }

    auto_jid Jid* jidp = jid_create_from_bare_and_resource(room, nick);
    ProfPrivateWin* privwin = wins_get_private(jidp->fulljid);
    if (privwin != NULL) {
        privwin_occupant_kicked(privwin, actor, reason);
    }

    occupantswin_occupants(room);
    rosterwin_roster();
}

void
sv_ev_room_occupent_banned(const gchar* const room, const gchar* const nick, const gchar* const actor,
                           const gchar* const reason)
{
    muc_roster_remove(room, nick);
    ProfMucWin* mucwin = wins_get_muc(room);
    if (mucwin) {
        mucwin_occupant_banned(mucwin, nick, actor, reason);
    }

    auto_jid Jid* jidp = jid_create_from_bare_and_resource(room, nick);

    muc_members_remove(room, jidp->fulljid);
    ProfPrivateWin* privwin = wins_get_private(jidp->fulljid);

    if (privwin != NULL) {
        privwin_occupant_banned(privwin, actor, reason);
    }

    occupantswin_occupants(room);
    rosterwin_roster();
}

void
sv_ev_roster_update(const gchar* const barejid, const gchar* const name,
                    GSList* groups, const gchar* const subscription, gboolean pending_out)
{
    roster_update(barejid, name, groups, subscription, pending_out);
    rosterwin_roster();
}

void
sv_ev_xmpp_stanza(const gchar* const msg)
{
    ProfXMLWin* xmlwin = wins_get_xmlconsole();
    if (xmlwin) {
        xmlwin_show(xmlwin, msg);
    }
}

void
sv_ev_muc_self_online(const gchar* const room, const gchar* const nick, gboolean config_required,
                      const gchar* const role, const gchar* const affiliation, const gchar* const actor, const gchar* const reason,
                      const gchar* const jid, const gchar* const show, const gchar* const status)
{
    muc_roster_add(room, nick, jid, role, affiliation, show, status);
    char* old_role = muc_role_str(room);
    char* old_affiliation = muc_affiliation_str(room);
    muc_set_role(room, role);
    muc_set_affiliation(room, affiliation);

    // handle self nick change
    if (muc_nick_change_pending(room)) {
        muc_nick_change_complete(room, nick);
        ProfMucWin* mucwin = wins_get_muc(room);
        if (mucwin) {
            mucwin_nick_change(mucwin, nick);
        }

        // handle roster complete
    } else if (!muc_roster_complete(room)) {
        if (muc_autojoin(room)) {
            ui_room_join(room, FALSE);
        } else {
            ui_room_join(room, TRUE);
        }

        auto_jid Jid* jidp = jid_create(room);
        if (jidp && jidp->domainpart) {
            muc_confserver_add(jidp->domainpart);
        }

        iq_room_info_request(room, FALSE);

        if (muc_invites_contain(room)) {
            if (prefs_get_boolean(PREF_BOOKMARK_INVITE) && !bookmark_exists(room)) {
                bookmark_add(room, nick, muc_invite_password(room), "on", NULL);
            }
            muc_invites_remove(room);
        }

        muc_roster_set_complete(room);

        // show roster if occupants list disabled by default
        ProfMucWin* mucwin = wins_get_muc(room);
        if (mucwin && !prefs_get_boolean(PREF_OCCUPANTS)) {
            GList* occupants = muc_roster(room);
            mucwin_roster(mucwin, occupants, NULL);
            g_list_free(occupants);
        }

        char* subject = muc_subject(room);
        if (mucwin && subject) {
            mucwin_subject(mucwin, NULL, subject);
        }

        GList* pending_broadcasts = muc_pending_broadcasts(room);
        if (mucwin && pending_broadcasts) {
            GList* curr = pending_broadcasts;
            while (curr) {
                mucwin_broadcast(mucwin, curr->data);
                curr = g_list_next(curr);
            }
        }

        // room configuration required
        if (config_required) {
            muc_set_requires_config(room, TRUE);
            if (mucwin) {
                mucwin_requires_config(mucwin);
            }
        }

        rosterwin_roster();

        // check for change in role/affiliation
    } else {
        ProfMucWin* mucwin = wins_get_muc(room);
        if (mucwin && prefs_get_boolean(PREF_MUC_PRIVILEGES)) {
            // both changed
            if ((g_strcmp0(role, old_role) != 0) && (g_strcmp0(affiliation, old_affiliation) != 0)) {
                mucwin_role_and_affiliation_change(mucwin, role, affiliation, actor, reason);

                // role changed
            } else if (g_strcmp0(role, old_role) != 0) {
                mucwin_role_change(mucwin, role, actor, reason);

                // affiliation changed
            } else if (g_strcmp0(affiliation, old_affiliation) != 0) {
                mucwin_affiliation_change(mucwin, affiliation, actor, reason);
            }
        }
    }

    occupantswin_occupants(room);
}

void
sv_ev_muc_occupant_online(const gchar* const room, const gchar* const nick, const gchar* const jid,
                          const gchar* const role, const gchar* const affiliation, const gchar* const actor, const gchar* const reason,
                          const gchar* const show, const gchar* const status)
{
    Occupant* occupant = muc_roster_item(room, nick);

    const char* old_role = NULL;
    const char* old_affiliation = NULL;
    if (occupant) {
        old_role = muc_occupant_role_str(occupant);
        old_affiliation = muc_occupant_affiliation_str(occupant);
    }

    gboolean updated = muc_roster_add(room, nick, jid, role, affiliation, show, status);

    if (jid != NULL && affiliation != NULL) {
        muc_members_update(room, jid, affiliation);
    }

    // not yet finished joining room
    if (!muc_roster_complete(room)) {
        return;
    }

    // handle nickname change
    auto_char char* old_nick = muc_roster_nick_change_complete(room, nick);
    if (old_nick) {
        ProfMucWin* mucwin = wins_get_muc(room);
        if (mucwin) {
            mucwin_occupant_nick_change(mucwin, old_nick, nick);
            wins_private_nick_change(mucwin->roomjid, old_nick, nick);
        }

        occupantswin_occupants(room);
        rosterwin_roster();
        return;
    }

    // joined room
    if (!occupant) {
        plugins_on_room_occupant_join(room, nick);
        auto_gchar gchar* muc_status_pref = prefs_get_string(PREF_STATUSES_MUC);
        ProfMucWin* mucwin = wins_get_muc(room);
        if (mucwin && g_strcmp0(muc_status_pref, "none") != 0) {
            mucwin_occupant_online(mucwin, nick, role, affiliation, show, status);
        }

        if (mucwin) {
            auto_jid Jid* jidp = jid_create_from_bare_and_resource(mucwin->roomjid, nick);
            ProfPrivateWin* privwin = wins_get_private(jidp->fulljid);
            if (privwin) {
                privwin_occupant_online(privwin);
            }
        }

        occupantswin_occupants(room);
        rosterwin_roster();
        return;
    }

    // presence updated
    if (updated) {
        auto_gchar gchar* muc_status_pref = prefs_get_string(PREF_STATUSES_MUC);
        ProfMucWin* mucwin = wins_get_muc(room);
        if (mucwin && (g_strcmp0(muc_status_pref, "all") == 0)) {
            mucwin_occupant_presence(mucwin, nick, show, status);
        }
        occupantswin_occupants(room);

        // presence unchanged, check for role/affiliation change
    } else {
        ProfMucWin* mucwin = wins_get_muc(room);
        if (mucwin && prefs_get_boolean(PREF_MUC_PRIVILEGES)) {
            // both changed
            if ((g_strcmp0(role, old_role) != 0) && (g_strcmp0(affiliation, old_affiliation) != 0)) {
                mucwin_occupant_role_and_affiliation_change(mucwin, nick, role, affiliation, actor, reason);

                // role changed
            } else if (g_strcmp0(role, old_role) != 0) {
                mucwin_occupant_role_change(mucwin, nick, role, actor, reason);

                // affiliation changed
            } else if (g_strcmp0(affiliation, old_affiliation) != 0) {
                mucwin_occupant_affiliation_change(mucwin, nick, affiliation, actor, reason);
            }
        }
        occupantswin_occupants(room);
    }

    rosterwin_roster();
}

int
sv_ev_certfail(const gchar* const errormsg, const TLSCertificate* cert)
{
    // check profanity trusted certs
    if (tlscerts_exists(cert)) {
        cafile_add(cert);
        return 1;
    }

    // check current cert
    if (tlscerts_current_fingerprint_equals(cert)) {
        return 1;
    }

    cons_show("");
    cons_show_error("TLS certificate verification failed: %s", errormsg);
    cons_show_tlscert(cert);
    cons_show("");
    cons_show("Use '/tls allow' to accept this certificate.");
    cons_show("Use '/tls always' to accept this certificate permanently.");
    cons_show("Use '/tls deny' to reject this certificate.");
    cons_show("");
    ui_update();

    auto_char char* cmd = ui_get_line();

    while ((g_strcmp0(cmd, "/tls allow") != 0)
           && (g_strcmp0(cmd, "/tls always") != 0)
           && (g_strcmp0(cmd, "/tls deny") != 0)
           && (g_strcmp0(cmd, "/quit") != 0)) {
        cons_show("Use '/tls allow' to accept this certificate.");
        cons_show("Use '/tls always' to accept this certificate permanently.");
        cons_show("Use '/tls deny' to reject this certificate.");
        cons_show("");
        ui_update();
        free(cmd);
        cmd = ui_get_line();
    }

    if (g_strcmp0(cmd, "/tls allow") == 0) {
        cons_show("Continuing with connection.");
        tlscerts_set_current(cert);
        return 1;
    } else if (g_strcmp0(cmd, "/tls always") == 0) {
        cons_show("Adding %s to trusted certificates.", cert->fingerprint);
        if (!tlscerts_exists(cert)) {
            tlscerts_add(cert);
            cafile_add(cert);
        }
        return 1;
    } else if (g_strcmp0(cmd, "/quit") == 0) {
        prof_set_quit();
        return 0;
    }

    cons_show("Aborting connection.");
    return 0;
}

void
sv_ev_lastactivity_response(const gchar* const from, const int seconds, const gchar* const msg)
{
    auto_jid Jid* jidp = jid_create(from);

    if (!jidp) {
        return;
    }

    GDateTime* now = g_date_time_new_now_local();
    GDateTime* active = g_date_time_add_seconds(now, 0 - seconds);

    auto_gchar gchar* date_fmt = NULL;
    auto_gchar gchar* time_pref = prefs_get_string(PREF_TIME_LASTACTIVITY);
    date_fmt = g_date_time_format(active, time_pref);
    assert(date_fmt != NULL);

    // full jid - last activity
    if (jidp->resourcepart) {
        if (seconds == 0) {
            if (msg) {
                cons_show("%s currently active, status: %s", from, msg);
            } else {
                cons_show("%s currently active", from);
            }
        } else {
            if (msg) {
                cons_show("%s last active %s, status: %s", from, date_fmt, msg);
            } else {
                cons_show("%s last active %s", from, date_fmt);
            }
        }

        // barejid - last logged in
    } else if (jidp->localpart) {
        if (seconds == 0) {
            if (msg) {
                cons_show("%s currently logged in, status: %s", from, msg);
            } else {
                cons_show("%s currently logged in", from);
            }
        } else {
            if (msg) {
                cons_show("%s last logged in %s, status: %s", from, date_fmt, msg);
            } else {
                cons_show("%s last logged in %s", from, date_fmt);
            }
        }

        // domain only - uptime
    } else {
        int left = seconds;
        int days = seconds / 86400;
        left = left - days * 86400;
        int hours = left / 3600;
        left = left - hours * 3600;
        int minutes = left / 60;
        left = left - minutes * 60;
        int seconds = left;

        cons_show("%s up since %s, uptime %d days, %d hrs, %d mins, %d secs", from, date_fmt, days, hours, minutes, seconds);
    }

    g_date_time_unref(now);
    g_date_time_unref(active);
}

typedef struct
{
    gchar* barejid;
    gchar* nick;
    gchar* password;
} AutojoinItem;

static GQueue* autojoin_queue = NULL;
static guint autojoin_timeout_id = 0;

static void
_free_autojoin_item(AutojoinItem* item)
{
    if (item) {
        g_free(item->barejid);
        g_free(item->nick);
        g_free(item->password);
        g_free(item);
    }
}

void
autojoin_queue_clear(void)
{
    if (autojoin_timeout_id != 0) {
        g_source_remove(autojoin_timeout_id);
        autojoin_timeout_id = 0;
    }
    if (autojoin_queue) {
        while (!g_queue_is_empty(autojoin_queue)) {
            AutojoinItem* item = g_queue_pop_head(autojoin_queue);
            _free_autojoin_item(item);
        }
        g_queue_free(autojoin_queue);
        autojoin_queue = NULL;
    }
}

static gboolean
_autojoin_timeout_cb(gpointer user_data)
{
    if (!autojoin_queue || g_queue_is_empty(autojoin_queue)) {
        autojoin_timeout_id = 0;
        return G_SOURCE_REMOVE;
    }

    AutojoinItem* item = g_queue_pop_head(autojoin_queue);
    if (item) {
        log_debug("Autojoin processing staggered item: %s with nick=%s", item->barejid, item->nick);
        if (!muc_active(item->barejid)) {
            muc_join(item->barejid, item->nick, item->password, TRUE);
            presence_join_room(item->barejid, item->nick, item->password);
            iq_room_affiliation_list(item->barejid, "member", FALSE);
            iq_room_affiliation_list(item->barejid, "admin", FALSE);
            iq_room_affiliation_list(item->barejid, "owner", FALSE);
        }
        _free_autojoin_item(item);
    }

    if (g_queue_is_empty(autojoin_queue)) {
        autojoin_timeout_id = 0;
        return G_SOURCE_REMOVE;
    }

    return G_SOURCE_CONTINUE;
}

void
sv_ev_bookmark_autojoin(Bookmark* bookmark)
{
    if (bookmark_ignored(bookmark)) {
        return;
    }

    if (!autojoin_queue) {
        autojoin_queue = g_queue_new();
    }

    auto_gchar gchar* nick = NULL;

    if (bookmark->nick) {
        nick = g_strdup(bookmark->nick);
    } else {
        ProfAccount* account = accounts_get_account(session_get_account_name());
        nick = g_strdup(account->muc_nick);
        account_free(account);
    }

    AutojoinItem* item = g_new0(AutojoinItem, 1);
    item->barejid = g_strdup(bookmark->barejid);
    item->nick = g_strdup(nick);
    item->password = bookmark->password ? g_strdup(bookmark->password) : NULL;

    g_queue_push_tail(autojoin_queue, item);

    if (autojoin_timeout_id == 0) {
        autojoin_timeout_id = g_timeout_add(200, _autojoin_timeout_cb, NULL);
    }
}

static void
_clean_incoming_message(ProfMessage* message)
{
    if (message == NULL || message->plain == NULL) {
        return;
    }

    str_clean_terminal_control_chars(message->plain);
    str_clean_directional_chars(message->plain);
}
