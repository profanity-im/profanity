#include "prof_cmocka.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <glib.h>

#include "common.h"
#include "config/preferences.h"
#include "config/files.h"
#include "config/theme.h"
#include "config/test_preferences.h"

void
prefs_get_string__returns__all_for_console_default(void** state)
{
    gchar* setting = prefs_get_string(PREF_STATUSES_CONSOLE);

    assert_non_null(setting);
    assert_string_equal("all", setting);
    g_free(setting);
}

void
prefs_get_string__returns__none_for_chat_default(void** state)
{
    gchar* setting = prefs_get_string(PREF_STATUSES_CHAT);

    assert_non_null(setting);
    assert_string_equal("none", setting);
    g_free(setting);
}

void
prefs_get_string__returns__none_for_muc_default(void** state)
{
    gchar* setting = prefs_get_string(PREF_STATUSES_MUC);

    assert_non_null(setting);
    assert_string_equal("none", setting);
    g_free(setting);
}

void
prefs_indent__returns__defaults(void** state)
{
    assert_false(prefs_get_boolean(PREF_INDENT));
    assert_int_equal(10, prefs_get_indent_width());
}

void
prefs_indent_width__clamps__values_below_one(void** state)
{
    prefs_set_indent_width(0);
    assert_int_equal(10, prefs_get_indent_width());

    prefs_set_indent_width(-5);
    assert_int_equal(10, prefs_get_indent_width());
}

void
prefs_indent_width__updates__when_set(void** state)
{
    prefs_set_indent_width(25);
    assert_int_equal(25, prefs_get_indent_width());
}

void
prefs_wrap_width__returns__zero_by_default(void** state)
{
    assert_int_equal(0, prefs_get_wrap_width());
}

void
prefs_wrap_width__clamps__values_below_one(void** state)
{
    prefs_set_wrap_width(0);
    assert_int_equal(0, prefs_get_wrap_width());

    prefs_set_wrap_width(-5);
    assert_int_equal(0, prefs_get_wrap_width());
}

void
prefs_wrap_width__updates__when_set(void** state)
{
    prefs_set_wrap_width(80);
    assert_int_equal(80, prefs_get_wrap_width());
}

void
prefs_indent_char__returns__default(void** state)
{
    gchar* setting = prefs_get_string(PREF_INDENT_CHAR);

    assert_non_null(setting);
    assert_string_equal("|", setting);
    g_free(setting);
}

void
prefs_indent_elide__returns__default(void** state)
{
    assert_true(prefs_get_boolean(PREF_INDENT_ELIDE));
}

void
prefs_indent_ellipsis__returns__default(void** state)
{
    gchar* setting = prefs_get_string(PREF_INDENT_ELLIPSIS);

    assert_non_null(setting);
    assert_string_equal("…", setting);
    g_free(setting);
}

void
prefs_indent_system__returns__default(void** state)
{
    assert_true(prefs_get_boolean(PREF_INDENT_SYSTEM));
}

void
prefs_indent_muc__returns__default(void** state)
{
    assert_true(prefs_get_boolean(PREF_INDENT_MUC));
}

void
prefs_encryption_chars__return__defaults(void** state)
{
    assert_string_equal("~", prefs_get_otr_char());
    assert_string_equal("~", prefs_get_pgp_char());
    assert_string_equal("~", prefs_get_omemo_char());
    assert_string_equal("%", prefs_get_ox_char());
}

void
prefs_encryption_chars__update__when_set(void** state)
{
    assert_true(prefs_set_otr_char("#"));
    assert_string_equal("#", prefs_get_otr_char());

    assert_true(prefs_set_pgp_char("@"));
    assert_string_equal("@", prefs_get_pgp_char());

    assert_true(prefs_set_ox_char("^"));
    assert_string_equal("^", prefs_get_ox_char());

    assert_true(prefs_set_omemo_char("&"));
    assert_string_equal("&", prefs_get_omemo_char());
}

void
theme_load__sets_encryption_chars(void** state)
{
    auto_gchar gchar* themes_dir = files_get_config_path(DIR_THEMES);
    assert_true(create_dir(themes_dir));

    auto_gchar gchar* theme_file = g_build_filename(themes_dir, "testtheme", NULL);
    const gchar* content = "[ui]\n"
                           "otr.char=#\n"
                           "pgp.char=@\n"
                           "ox.char=^\n"
                           "omemo.char=&\n";

    GError* error = NULL;
    assert_true(g_file_set_contents(theme_file, content, -1, &error));

    assert_true(theme_load("testtheme", TRUE));

    assert_string_equal("#", prefs_get_otr_char());
    assert_string_equal("@", prefs_get_pgp_char());
    assert_string_equal("^", prefs_get_ox_char());
    assert_string_equal("&", prefs_get_omemo_char());

    remove(theme_file);
    rmdir(themes_dir);
}

void
theme_titlebar_attention__tests(void** state)
{
    theme_init("default");
    auto_gchar gchar* default_val = theme_get_string("titlebar.attention");
    assert_string_equal("white", default_val);

    auto_gchar gchar* themes_dir = files_get_config_path(DIR_THEMES);
    assert_true(create_dir(themes_dir));

    auto_gchar gchar* theme_file = g_build_filename(themes_dir, "testattention", NULL);
    const gchar* content = "[colours]\n"
                           "titlebar.attention=bold_yellow\n";

    GError* error = NULL;
    assert_true(g_file_set_contents(theme_file, content, -1, &error));

    assert_true(theme_load("testattention", FALSE));

    auto_gchar gchar* custom_val = theme_get_string("titlebar.attention");
    assert_string_equal("bold_yellow", custom_val);

    int attrs = theme_attrs(THEME_TITLE_ATTENTION);
    assert_true(attrs != 0);

    remove(theme_file);
    rmdir(themes_dir);
}

void
theme_titlebar_typing__tests(void** state)
{
    theme_init("default");
    auto_gchar gchar* default_val = theme_get_string("titlebar.typing");
    assert_string_equal("white", default_val);

    auto_gchar gchar* themes_dir = files_get_config_path(DIR_THEMES);
    assert_true(create_dir(themes_dir));

    auto_gchar gchar* theme_file = g_build_filename(themes_dir, "testtyping", NULL);
    const gchar* content = "[colours]\n"
                           "titlebar.typing=yellow\n";

    GError* error = NULL;
    assert_true(g_file_set_contents(theme_file, content, -1, &error));

    assert_true(theme_load("testtyping", FALSE));

    auto_gchar gchar* custom_val = theme_get_string("titlebar.typing");
    assert_string_equal("yellow", custom_val);

    int attrs = theme_attrs(THEME_TITLE_TYPING);
    assert_true(attrs != 0);

    remove(theme_file);
    rmdir(themes_dir);
}

void
theme_titlebar_typing_text__tests(void** state)
{
    auto_gchar gchar* default_val = prefs_get_string(PREF_TITLEBAR_TYPING_TEXT);
    assert_string_equal("(typing...)", default_val);

    auto_gchar gchar* themes_dir = files_get_config_path(DIR_THEMES);
    assert_true(create_dir(themes_dir));

    auto_gchar gchar* theme_file = g_build_filename(themes_dir, "testtypingtext", NULL);
    const gchar* content = "[ui]\n"
                           "titlebar.typing.text=✍\n";

    GError* error = NULL;
    assert_true(g_file_set_contents(theme_file, content, -1, &error));

    assert_true(theme_load("testtypingtext", TRUE));

    auto_gchar gchar* custom_val = prefs_get_string(PREF_TITLEBAR_TYPING_TEXT);
    assert_string_equal("✍", custom_val);

    remove(theme_file);
    rmdir(themes_dir);
}

void
theme_trackbar_char__tests(void** state)
{
    auto_gchar gchar* default_val = prefs_get_trackbar_char();
    assert_string_equal("-", default_val);

    prefs_set_trackbar_char("=");
    auto_gchar gchar* val_eq = prefs_get_trackbar_char();
    assert_string_equal("=", val_eq);

    prefs_set_trackbar_char("~");
    auto_gchar gchar* val_tilde = prefs_get_trackbar_char();
    assert_string_equal("~", val_tilde);

    auto_gchar gchar* themes_dir = files_get_config_path(DIR_THEMES);
    assert_true(create_dir(themes_dir));

    auto_gchar gchar* theme_file = g_build_filename(themes_dir, "testtrackbar", NULL);
    const gchar* content = "[ui]\n"
                           "trackbar.char=─\n";

    GError* error = NULL;
    assert_true(g_file_set_contents(theme_file, content, -1, &error));

    assert_true(theme_load("testtrackbar", TRUE));

    auto_gchar gchar* custom_val = prefs_get_trackbar_char();
    assert_string_equal("─", custom_val);

    remove(theme_file);
    rmdir(themes_dir);

    prefs_clear_trackbar_char();
    auto_gchar gchar* reset_val = prefs_get_trackbar_char();
    assert_string_equal("-", reset_val);
}

void
theme_statusbar_selected_char__tests(void** state)
{
    auto_gchar gchar* default_val = prefs_get_statusbar_selected_char();
    assert_string_equal("-", default_val);

    prefs_set_statusbar_selected_char("*");
    auto_gchar gchar* val_star = prefs_get_statusbar_selected_char();
    assert_string_equal("*", val_star);

    prefs_set_statusbar_selected_char("none");
    auto_gchar gchar* val_none = prefs_get_statusbar_selected_char();
    assert_string_equal("none", val_none);

    auto_gchar gchar* themes_dir = files_get_config_path(DIR_THEMES);
    assert_true(create_dir(themes_dir));

    auto_gchar gchar* theme_file = g_build_filename(themes_dir, "testselected", NULL);
    const gchar* content = "[ui]\n"
                           "statusbar.selected.char=•\n";

    GError* error = NULL;
    assert_true(g_file_set_contents(theme_file, content, -1, &error));

    assert_true(theme_load("testselected", TRUE));

    auto_gchar gchar* custom_val = prefs_get_statusbar_selected_char();
    assert_string_equal("•", custom_val);

    remove(theme_file);
    rmdir(themes_dir);

    prefs_clear_statusbar_selected_char();
    auto_gchar gchar* reset_selected = prefs_get_statusbar_selected_char();
    assert_string_equal("-", reset_selected);
}

void
theme_roster_resource_and_status__tests(void** state)
{
    theme_init("default");
    auto_gchar gchar* def_res = theme_get_string("roster.resource");
    assert_string_equal("green", def_res);
    auto_gchar gchar* def_stat = theme_get_string("roster.status");
    assert_string_equal("green", def_stat);

    auto_gchar gchar* themes_dir = files_get_config_path(DIR_THEMES);
    assert_true(create_dir(themes_dir));

    auto_gchar gchar* theme_file = g_build_filename(themes_dir, "testrosterres", NULL);
    const gchar* content = "[colours]\n"
                           "roster.resource=cyan\n"
                           "roster.status=yellow\n";

    GError* error = NULL;
    assert_true(g_file_set_contents(theme_file, content, -1, &error));

    assert_true(theme_load("testrosterres", FALSE));

    auto_gchar gchar* custom_res = theme_get_string("roster.resource");
    assert_string_equal("cyan", custom_res);
    auto_gchar gchar* custom_stat = theme_get_string("roster.status");
    assert_string_equal("yellow", custom_stat);

    int attrs_res = theme_attrs(THEME_ROSTER_RESOURCE);
    assert_true(attrs_res != 0);

    int attrs_stat = theme_attrs(THEME_ROSTER_STATUS);
    assert_true(attrs_stat != 0);

    remove(theme_file);
    rmdir(themes_dir);
}

void
theme_statusbar_prompt__tests(void** state)
{
    theme_init("default");
    auto_gchar gchar* default_val = theme_get_string("statusbar.prompt");
    assert_string_equal("white", default_val);

    auto_gchar gchar* themes_dir = files_get_config_path(DIR_THEMES);
    assert_true(create_dir(themes_dir));

    auto_gchar gchar* theme_file = g_build_filename(themes_dir, "testprompt", NULL);
    const gchar* content = "[colours]\n"
                           "statusbar.prompt=bold_yellow\n";

    GError* error = NULL;
    assert_true(g_file_set_contents(theme_file, content, -1, &error));

    assert_true(theme_load("testprompt", FALSE));

    auto_gchar gchar* custom_val = theme_get_string("statusbar.prompt");
    assert_string_equal("bold_yellow", custom_val);

    int attrs = theme_attrs(THEME_STATUS_PROMPT);
    assert_true(attrs != 0);

    remove(theme_file);
    rmdir(themes_dir);
}

void
theme_statusbar_show_read__tests(void** state)
{
    assert_true(prefs_get_boolean(PREF_STATUSBAR_SHOW_READ));

    auto_gchar gchar* themes_dir = files_get_config_path(DIR_THEMES);
    assert_true(create_dir(themes_dir));

    auto_gchar gchar* theme_file = g_build_filename(themes_dir, "testshowread", NULL);
    const gchar* content = "[ui]\n"
                           "statusbar.show.read=false\n";

    GError* error = NULL;
    assert_true(g_file_set_contents(theme_file, content, -1, &error));

    assert_true(theme_load("testshowread", TRUE));

    assert_false(prefs_get_boolean(PREF_STATUSBAR_SHOW_READ));

    remove(theme_file);
    rmdir(themes_dir);

    prefs_set_boolean(PREF_STATUSBAR_SHOW_READ, TRUE);
}

void
theme_statusbar_tabmode__tests(void** state)
{
    auto_gchar gchar* def = prefs_get_string(PREF_STATUSBAR_TABMODE);
    assert_string_equal("default", def);

    auto_gchar gchar* themes_dir = files_get_config_path(DIR_THEMES);
    assert_true(create_dir(themes_dir));

    auto_gchar gchar* theme_file = g_build_filename(themes_dir, "testtabmode", NULL);
    const gchar* content = "[ui]\n"
                           "statusbar.tabmode=actlist\n";

    GError* error = NULL;
    assert_true(g_file_set_contents(theme_file, content, -1, &error));

    assert_true(theme_load("testtabmode", TRUE));

    auto_gchar gchar* val_act = prefs_get_string(PREF_STATUSBAR_TABMODE);
    assert_string_equal("actlist", val_act);

    const gchar* invalid_content = "[ui]\n"
                                   "statusbar.tabmode=invalidmode\n";
    assert_true(g_file_set_contents(theme_file, invalid_content, -1, &error));

    assert_true(theme_load("testtabmode", TRUE));

    auto_gchar gchar* val_still_act = prefs_get_string(PREF_STATUSBAR_TABMODE);
    assert_string_equal("actlist", val_still_act);

    remove(theme_file);
    rmdir(themes_dir);

    prefs_set_string(PREF_STATUSBAR_TABMODE, "default");
}

void
theme_quote_colors__tests(void** state)
{
    theme_init("default");
    auto_gchar gchar* def_me_quote = theme_get_string("main.text.me.quote");
    assert_string_equal("default", def_me_quote);
    auto_gchar gchar* def_them_quote = theme_get_string("main.text.them.quote");
    assert_string_equal("default", def_them_quote);

    assert_int_equal(theme_attrs(THEME_TEXT_ME), theme_attrs(THEME_TEXT_ME_QUOTE));
    assert_int_equal(theme_attrs(THEME_TEXT_THEM), theme_attrs(THEME_TEXT_THEM_QUOTE));

    auto_gchar gchar* themes_dir = files_get_config_path(DIR_THEMES);
    assert_true(create_dir(themes_dir));

    auto_gchar gchar* theme_file = g_build_filename(themes_dir, "testquotecolors", NULL);
    const gchar* content = "[colours]\n"
                           "main.text.me=yellow\n"
                           "main.text.them=bold_green\n";

    GError* error = NULL;
    assert_true(g_file_set_contents(theme_file, content, -1, &error));

    assert_true(theme_load("testquotecolors", FALSE));

    auto_gchar gchar* fallback_me_quote = theme_get_string("main.text.me.quote");
    assert_string_equal("yellow", fallback_me_quote);
    auto_gchar gchar* fallback_them_quote = theme_get_string("main.text.them.quote");
    assert_string_equal("bold_green", fallback_them_quote);

    assert_int_equal(theme_attrs(THEME_TEXT_ME), theme_attrs(THEME_TEXT_ME_QUOTE));
    assert_int_equal(theme_attrs(THEME_TEXT_THEM), theme_attrs(THEME_TEXT_THEM_QUOTE));

    const gchar* override_content = "[colours]\n"
                                    "main.text.me=yellow\n"
                                    "main.text.them=bold_green\n"
                                    "main.text.me.quote=cyan\n"
                                    "main.text.them.quote=bold_magenta\n";
    assert_true(g_file_set_contents(theme_file, override_content, -1, &error));

    assert_true(theme_load("testquotecolors", FALSE));

    auto_gchar gchar* custom_me_quote = theme_get_string("main.text.me.quote");
    assert_string_equal("cyan", custom_me_quote);
    auto_gchar gchar* custom_them_quote = theme_get_string("main.text.them.quote");
    assert_string_equal("bold_magenta", custom_them_quote);

    assert_true(theme_attrs(THEME_TEXT_ME_QUOTE) != theme_attrs(THEME_TEXT_ME));
    assert_true(theme_attrs(THEME_TEXT_THEM_QUOTE) != theme_attrs(THEME_TEXT_THEM));

    remove(theme_file);
    rmdir(themes_dir);
}
