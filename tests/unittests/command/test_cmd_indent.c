#include "prof_cmocka.h"
#include <stdlib.h>
#include <string.h>
#include <glib.h>

#include "common.h"
#include "config/preferences.h"
#include "ui/ui.h"
#include "ui/stub_ui.h"
#include "command/cmd_funcs.h"
#include "command/test_cmd_indent.h"

#define CMD_INDENT "/indent"

void
cmd_indent__shows__usage_when_width_missing(void** state)
{
    gchar* args[] = { "width", NULL };

    expect_string(cons_bad_cmd_usage, cmd, CMD_INDENT);

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);
}

void
cmd_indent__shows__error_when_width_invalid_chars(void** state)
{
    gchar* args[] = { "width", "abc", NULL };

    expect_any_cons_show();

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);
    assert_int_equal(10, prefs_get_indent_width());
}

void
cmd_indent__shows__error_when_width_out_of_range(void** state)
{
    gchar* args[] = { "width", "0", NULL };

    expect_any_cons_show();

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);
    assert_int_equal(10, prefs_get_indent_width());
}

void
cmd_indent__sets__width_when_valid(void** state)
{
    gchar* args[] = { "width", "15", NULL };

    expect_cons_show("Indent width set to: 15");

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);
    assert_int_equal(15, prefs_get_indent_width());
}

void
cmd_indent__toggles__boolean_preference(void** state)
{
    assert_false(prefs_get_boolean(PREF_INDENT));

    gchar* args_on[] = { "on", NULL };
    expect_cons_show("Message indent enabled.");
    gboolean result_on = cmd_indent(NULL, CMD_INDENT, args_on);
    assert_true(result_on);
    assert_true(prefs_get_boolean(PREF_INDENT));

    gchar* args_off[] = { "off", NULL };
    expect_cons_show("Message indent disabled.");
    gboolean result_off = cmd_indent(NULL, CMD_INDENT, args_off);
    assert_true(result_off);
    assert_false(prefs_get_boolean(PREF_INDENT));
}

void
cmd_indent__shows__usage_when_char_missing(void** state)
{
    gchar* args[] = { "char", NULL };

    expect_string(cons_bad_cmd_usage, cmd, CMD_INDENT);

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);
}

void
cmd_indent__sets__char_when_single_character(void** state)
{
    gchar* args[] = { "char", "~", NULL };

    expect_cons_show("Indent separator set to: ~");

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);

    gchar* setting = prefs_get_string(PREF_INDENT_CHAR);
    assert_string_equal("~", setting);
    g_free(setting);
}

void
cmd_indent__removes__char_when_none(void** state)
{
    gchar* args[] = { "char", "none", NULL };

    expect_cons_show("Indent separator removed.");

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);

    gchar* setting = prefs_get_string(PREF_INDENT_CHAR);
    assert_string_equal("", setting);
    g_free(setting);
}

void
cmd_indent__shows__error_when_char_too_long(void** state)
{
    gchar* args[] = { "char", "ab", NULL };

    expect_cons_show("Indent separator must be a single character, or \"none\".");

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);

    gchar* setting = prefs_get_string(PREF_INDENT_CHAR);
    assert_string_equal("|", setting);
    g_free(setting);
}

void
cmd_indent__toggles__elide_preference(void** state)
{
    assert_true(prefs_get_boolean(PREF_INDENT_ELIDE));

    gchar* args_off[] = { "elide", "off", NULL };
    expect_cons_show("Indent name eliding disabled.");
    gboolean result_off = cmd_indent(NULL, CMD_INDENT, args_off);
    assert_true(result_off);
    assert_false(prefs_get_boolean(PREF_INDENT_ELIDE));

    gchar* args_on[] = { "elide", "on", NULL };
    expect_cons_show("Indent name eliding enabled.");
    gboolean result_on = cmd_indent(NULL, CMD_INDENT, args_on);
    assert_true(result_on);
    assert_true(prefs_get_boolean(PREF_INDENT_ELIDE));
}

void
cmd_indent__shows__elide_state_when_value_missing(void** state)
{
    gchar* args[] = { "elide", NULL };

    expect_cons_show("Indent name eliding is enabled.");

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);
}

void
cmd_indent__shows__usage_when_ellipsis_missing(void** state)
{
    gchar* args[] = { "ellipsis", NULL };

    expect_string(cons_bad_cmd_usage, cmd, CMD_INDENT);

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);
}

void
cmd_indent__sets__ellipsis(void** state)
{
    gchar* args[] = { "ellipsis", "~", NULL };

    expect_cons_show("Indent ellipsis set to: ~");

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);

    gchar* setting = prefs_get_string(PREF_INDENT_ELLIPSIS);
    assert_string_equal("~", setting);
    g_free(setting);
}

void
cmd_indent__removes__ellipsis_when_none(void** state)
{
    gchar* args[] = { "ellipsis", "none", NULL };

    expect_cons_show("Indent ellipsis removed.");

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);

    gchar* setting = prefs_get_string(PREF_INDENT_ELLIPSIS);
    assert_string_equal("", setting);
    g_free(setting);
}

void
cmd_indent__toggles__system_preference(void** state)
{
    assert_true(prefs_get_boolean(PREF_INDENT_SYSTEM));

    gchar* args_off[] = { "system", "off", NULL };
    expect_cons_show("Indent system messages disabled.");
    gboolean result_off = cmd_indent(NULL, CMD_INDENT, args_off);
    assert_true(result_off);
    assert_false(prefs_get_boolean(PREF_INDENT_SYSTEM));

    gchar* args_on[] = { "system", "on", NULL };
    expect_cons_show("Indent system messages enabled.");
    gboolean result_on = cmd_indent(NULL, CMD_INDENT, args_on);
    assert_true(result_on);
    assert_true(prefs_get_boolean(PREF_INDENT_SYSTEM));
}

void
cmd_indent__shows__system_state_when_value_missing(void** state)
{
    gchar* args[] = { "system", NULL };

    expect_cons_show("Indent system messages is enabled.");

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);
}

void
cmd_indent__toggles__muc_preference(void** state)
{
    assert_true(prefs_get_boolean(PREF_INDENT_MUC));

    gchar* args_off[] = { "muc", "off", NULL };
    expect_cons_show("Indent chat room continuations disabled.");
    gboolean result_off = cmd_indent(NULL, CMD_INDENT, args_off);
    assert_true(result_off);
    assert_false(prefs_get_boolean(PREF_INDENT_MUC));

    gchar* args_on[] = { "muc", "on", NULL };
    expect_cons_show("Indent chat room continuations enabled.");
    gboolean result_on = cmd_indent(NULL, CMD_INDENT, args_on);
    assert_true(result_on);
    assert_true(prefs_get_boolean(PREF_INDENT_MUC));
}

void
cmd_indent__shows__muc_state_when_value_missing(void** state)
{
    gchar* args[] = { "muc", NULL };

    expect_cons_show("Indent chat room continuations is enabled.");

    gboolean result = cmd_indent(NULL, CMD_INDENT, args);
    assert_true(result);
}
