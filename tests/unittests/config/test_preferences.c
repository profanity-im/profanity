#include "prof_cmocka.h"
#include <stdlib.h>
#include <string.h>
#include <glib.h>

#include "config/preferences.h"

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
