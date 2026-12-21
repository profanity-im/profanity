#include "prof_cmocka.h"
#include <stdlib.h>
#include <string.h>
#include <glib.h>

#include "event/server_events.h"
#include "event/test_server_events.h"
#include "xmpp/xmpp.h"
#include "xmpp/roster_list.h"
#include "xmpp/chat_session.h"
#include "config/preferences.h"
#include "ui/ui.h"
#include "ui/stub_ui.h"
#include "xmpp/muc.h"
#include "plugins/plugins.h"
#include "profanity.h"
#include "ui/window_list.h"

void
sv_ev_contact_online__shows__presence_in_console_when_set_online(void** state)
{
    prefs_set_string(PREF_STATUSES_CONSOLE, "online");
    plugins_init();
    roster_create();
    roster_process_pending_presence();
    const gchar* barejid = "test1@server";
    roster_add(barejid, "bob", NULL, "both", FALSE);
    Resource* resource = resource_new("resource", RESOURCE_ONLINE, NULL, 10);

    expect_memory(ui_contact_online, barejid, barejid, sizeof(barejid));
    expect_memory(ui_contact_online, resource, resource, sizeof(resource));
    expect_value(ui_contact_online, last_activity, NULL);

    sv_ev_contact_online(barejid, resource, NULL, NULL);

    roster_destroy();
}

void
sv_ev_contact_online__shows__presence_in_console_when_set_all(void** state)
{
    prefs_set_string(PREF_STATUSES_CONSOLE, "all");
    plugins_init();
    roster_create();
    roster_process_pending_presence();
    const gchar* barejid = "test1@server";
    roster_add(barejid, "bob", NULL, "both", FALSE);
    Resource* resource = resource_new("resource", RESOURCE_ONLINE, NULL, 10);

    expect_memory(ui_contact_online, barejid, barejid, sizeof(barejid));
    expect_memory(ui_contact_online, resource, resource, sizeof(resource));
    expect_value(ui_contact_online, last_activity, NULL);

    sv_ev_contact_online(barejid, resource, NULL, NULL);

    roster_destroy();
}

void
sv_ev_contact_online__shows__dnd_presence_in_console_when_set_all(void** state)
{
    prefs_set_string(PREF_STATUSES_CONSOLE, "all");
    plugins_init();
    roster_create();
    roster_process_pending_presence();
    const gchar* barejid = "test1@server";
    roster_add(barejid, "bob", NULL, "both", FALSE);
    Resource* resource = resource_new("resource", RESOURCE_ONLINE, NULL, 10);

    expect_memory(ui_contact_online, barejid, barejid, sizeof(barejid));
    expect_memory(ui_contact_online, resource, resource, sizeof(resource));
    expect_value(ui_contact_online, last_activity, NULL);

    sv_ev_contact_online(barejid, resource, NULL, NULL);

    roster_destroy();
}

void
sv_ev_contact_offline__updates__removes_chat_session(void** state)
{
    plugins_init();
    roster_create();
    roster_process_pending_presence();
    chat_sessions_init();
    const gchar* barejid = "friend@server.chat.com";
    const gchar* resource = "home";
    roster_add(barejid, "bob", NULL, "both", FALSE);
    Resource* resourcep = resource_new(resource, RESOURCE_ONLINE, NULL, 10);
    roster_update_presence(barejid, resourcep, NULL);
    chat_session_recipient_active(barejid, resource, FALSE);
    ProfConsoleWin* console = g_new0(ProfConsoleWin, 1);
    will_return(win_create_console, &console->window);
    wins_init();
    sv_ev_contact_offline(barejid, resource, NULL);
    ChatSession* session = chat_session_get(barejid);

    assert_null(session);

    roster_destroy();
    chat_sessions_clear();
}

void
sv_ev_lost_connection__updates__clears_chat_sessions(void** state)
{
    roster_create();
    roster_process_pending_presence();
    chat_sessions_init();
    chat_session_recipient_active("bob@server.org", "laptop", FALSE);
    chat_session_recipient_active("steve@server.org", "mobile", FALSE);
    expect_any_cons_show_error();

    sv_ev_lost_connection();

    ChatSession* session1 = chat_session_get("bob@server.org");
    ChatSession* session2 = chat_session_get("steve@server.org");
    assert_null(session1);
    assert_null(session2);
}

void
sv_ev_lost_connection_conflict__updates__clears_chat_sessions(void** state)
{
    roster_create();
    roster_process_pending_presence();
    chat_sessions_init();
    chat_session_recipient_active("bob@server.org", "laptop", FALSE);
    chat_session_recipient_active("steve@server.org", "mobile", FALSE);
    expect_cons_show_error("Resource conflict for 'profanity'.");

    sv_ev_lost_connection_conflict("profanity", NULL);

    ChatSession* session1 = chat_session_get("bob@server.org");
    ChatSession* session2 = chat_session_get("steve@server.org");
    assert_null(session1);
    assert_null(session2);
}

void
sv_ev_lost_connection_conflict__shows__error_message_with_text(void** state)
{
    roster_create();
    roster_process_pending_presence();
    chat_sessions_init();
    expect_cons_show_error("Resource conflict for 'laptop': Replaced by new connection.");

    sv_ev_lost_connection_conflict("laptop", "Replaced by new connection");
}

void
sv_ev_lost_connection_conflict__shows__error_message_without_resource_with_text(void** state)
{
    roster_create();
    roster_process_pending_presence();
    chat_sessions_init();
    expect_cons_show_error("Resource conflict: Replaced by new connection.");

    sv_ev_lost_connection_conflict(NULL, "Replaced by new connection");
}

void
sv_ev_lost_connection_conflict__shows__error_message_without_resource_without_text(void** state)
{
    roster_create();
    roster_process_pending_presence();
    chat_sessions_init();
    expect_cons_show_error("Resource conflict.");

    sv_ev_lost_connection_conflict(NULL, NULL);
}

void
sv_ev_lost_connection_conflict__shows__error_message_with_empty_text(void** state)
{
    roster_create();
    roster_process_pending_presence();
    chat_sessions_init();
    expect_cons_show_error("Resource conflict for 'laptop'.");

    sv_ev_lost_connection_conflict("laptop", "");
}

void
sv_ev_lost_connection_conflict__shows__error_message_with_trailing_period(void** state)
{
    roster_create();
    roster_process_pending_presence();
    chat_sessions_init();
    expect_cons_show_error("Resource conflict for 'laptop': Replaced by new connection.");

    sv_ev_lost_connection_conflict("laptop", "Replaced by new connection.");
}

void
sv_ev_failed_login_conflict__shows__error_message_with_text(void** state)
{
    expect_cons_show_error("Resource conflict for 'laptop': Replaced by new connection.");

    sv_ev_failed_login_conflict("laptop", "Replaced by new connection");
}

void
sv_ev_failed_login_conflict__shows__error_message_without_text(void** state)
{
    expect_cons_show_error("Resource conflict for 'laptop'.");

    sv_ev_failed_login_conflict("laptop", NULL);
}

void
sv_ev_failed_login_conflict__shows__error_message_without_resource_with_text(void** state)
{
    expect_cons_show_error("Resource conflict: Replaced by new connection.");

    sv_ev_failed_login_conflict(NULL, "Replaced by new connection");
}

void
sv_ev_failed_login_conflict__shows__error_message_without_resource_without_text(void** state)
{
    expect_cons_show_error("Resource conflict.");

    sv_ev_failed_login_conflict(NULL, NULL);
}

void
sv_ev_failed_login_conflict__shows__error_message_with_trailing_period(void** state)
{
    expect_cons_show_error("Resource conflict for 'laptop': Replaced by new connection.");

    sv_ev_failed_login_conflict("laptop", "Replaced by new connection.");
}

static ProfMucWin*
_create_mucwin(const gchar* const roomjid, ProfConsoleWin** console_out)
{
    ProfConsoleWin* console = g_new0(ProfConsoleWin, 1);
    console->window.type = WIN_CONSOLE;
    will_return(win_create_console, &console->window);
    wins_init();
    *console_out = console;

    muc_init();
    muc_join(roomjid, "mynick", NULL, FALSE);

    ProfMucWin* mucwin = g_new0(ProfMucWin, 1);
    mucwin->window.type = WIN_MUC;
    mucwin->roomjid = g_strdup(roomjid);
    will_return(win_create_muc, &mucwin->window);
    wins_new_muc(roomjid);

    return mucwin;
}

static void
_free_mucwin(ProfMucWin* mucwin, ProfConsoleWin* console)
{
    // Leave the room and tear down the MUC subsystem (registered by
    // muc_init()) while mucwin->roomjid is still valid, before
    // destroying the window list.
    muc_leave(mucwin->roomjid);
    prof_shutdown();
    wins_destroy();
    g_free(mucwin->roomjid);
    autocomplete_free(mucwin->window.quotes_ac);
    g_free(mucwin);
    g_free(console);
}

static ProfMessage*
_create_mam_message(const gchar* const roomjid, const gchar* const plain, const gchar* const timestamp)
{
    ProfMessage* message = g_new0(ProfMessage, 1);

    gchar* fulljid = g_strdup_printf("%s/somenick", roomjid);
    message->from_jid = jid_create(fulljid);
    g_free(fulljid);
    message->plain = g_strdup(plain);
    message->timestamp = g_date_time_new_from_iso8601(timestamp, NULL);
    message->enc = PROF_MSG_ENC_NONE;
    message->type = PROF_MSG_TYPE_MUC;
    message->is_mam = TRUE;

    return message;
}

static void
_free_message(ProfMessage* message)
{
    jid_destroy(message->from_jid);
    g_free(message->plain);
    g_clear_pointer(&message->timestamp, g_date_time_unref);
    g_free(message);
}

void
sv_ev_room_message__mam_after_last_activity__marks_room_unread(void** state)
{
    const gchar* roomjid = "room@conf.server";
    ProfConsoleWin* console = NULL;
    ProfMucWin* mucwin = _create_mucwin(roomjid, &console);

    will_return(session_get_account_name, "testaccount");
    will_return(accounts_get_last_activity, g_strdup("2024-01-01T12:00:00Z"));

    ProfMessage* message = _create_mam_message(roomjid, "hello mynick", "2024-01-01T13:00:00Z");
    assert_non_null(message->timestamp);

    sv_ev_room_message(message);

    assert_int_equal(mucwin->unread, 1);
    assert_true(mucwin->unread_mentions);

    _free_message(message);
    _free_mucwin(mucwin, console);
}

void
sv_ev_room_message__mam_before_last_activity__does_not_mark_room_unread(void** state)
{
    const gchar* roomjid = "room@conf.server";
    ProfConsoleWin* console = NULL;
    ProfMucWin* mucwin = _create_mucwin(roomjid, &console);

    will_return(session_get_account_name, "testaccount");
    will_return(accounts_get_last_activity, g_strdup("2024-01-01T12:00:00Z"));

    ProfMessage* message = _create_mam_message(roomjid, "hello", "2024-01-01T11:00:00Z");
    assert_non_null(message->timestamp);

    sv_ev_room_message(message);

    assert_int_equal(mucwin->unread, 0);
    assert_false(mucwin->unread_mentions);

    _free_message(message);
    _free_mucwin(mucwin, console);
}

void
sv_ev_room_message__mam_caches_last_activity_across_messages(void** state)
{
    const gchar* roomjid = "room@conf.server";
    ProfConsoleWin* console = NULL;
    ProfMucWin* mucwin = _create_mucwin(roomjid, &console);

    // Only one lookup should occur across multiple MAM messages in the session.
    will_return(session_get_account_name, "testaccount");
    will_return(accounts_get_last_activity, g_strdup("2024-01-01T12:00:00Z"));

    ProfMessage* first = _create_mam_message(roomjid, "first offline msg", "2024-01-01T13:00:00Z");
    ProfMessage* second = _create_mam_message(roomjid, "second offline msg", "2024-01-01T13:05:00Z");
    assert_non_null(first->timestamp);
    assert_non_null(second->timestamp);

    sv_ev_room_message(first);
    sv_ev_room_message(second);

    assert_int_equal(mucwin->unread, 2);

    _free_message(second);
    _free_message(first);
    _free_mucwin(mucwin, console);
}
