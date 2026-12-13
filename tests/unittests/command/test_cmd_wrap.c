#include "prof_cmocka.h"
#include <stdlib.h>
#include <string.h>
#include <glib.h>

#include "common.h"
#include "config/preferences.h"
#include "ui/ui.h"
#include "ui/stub_ui.h"
#include "command/cmd_funcs.h"
#include "command/test_cmd_wrap.h"

#define CMD_WRAP "/wrap"

void
cmd_wrap__shows__usage_when_width_missing(void** state)
{
    gchar* args[] = { "width", NULL };

    expect_string(cons_bad_cmd_usage, cmd, CMD_WRAP);

    gboolean result = cmd_wrap(NULL, CMD_WRAP, args);
    assert_true(result);
}

void
cmd_wrap__shows__error_when_width_invalid_chars(void** state)
{
    gchar* args[] = { "width", "abc", NULL };

    expect_any_cons_show();

    gboolean result = cmd_wrap(NULL, CMD_WRAP, args);
    assert_true(result);
    assert_int_equal(0, prefs_get_wrap_width());
}

void
cmd_wrap__shows__error_when_width_out_of_range(void** state)
{
    gchar* args[] = { "width", "0", NULL };

    expect_any_cons_show();

    gboolean result = cmd_wrap(NULL, CMD_WRAP, args);
    assert_true(result);
    assert_int_equal(0, prefs_get_wrap_width());
}

void
cmd_wrap__sets__width_when_valid(void** state)
{
    gchar* args[] = { "width", "80", NULL };

    expect_cons_show("Wrap width set to: 80");

    gboolean result = cmd_wrap(NULL, CMD_WRAP, args);
    assert_true(result);
    assert_int_equal(80, prefs_get_wrap_width());
}

void
cmd_wrap__disables__width_when_off(void** state)
{
    prefs_set_wrap_width(80);

    gchar* args[] = { "width", "off", NULL };

    expect_cons_show("Wrap width disabled.");

    gboolean result = cmd_wrap(NULL, CMD_WRAP, args);
    assert_true(result);
    assert_int_equal(0, prefs_get_wrap_width());
}

void
cmd_wrap__disables__width_when_none(void** state)
{
    prefs_set_wrap_width(80);

    gchar* args[] = { "width", "none", NULL };

    expect_cons_show("Wrap width disabled.");

    gboolean result = cmd_wrap(NULL, CMD_WRAP, args);
    assert_true(result);
    assert_int_equal(0, prefs_get_wrap_width());
}

void
cmd_wrap__toggles__boolean_preference(void** state)
{
    assert_true(prefs_get_boolean(PREF_WRAP));

    gchar* args_off[] = { "off", NULL };
    expect_cons_show("Word wrap disabled.");
    gboolean result_off = cmd_wrap(NULL, CMD_WRAP, args_off);
    assert_true(result_off);
    assert_false(prefs_get_boolean(PREF_WRAP));

    gchar* args_on[] = { "on", NULL };
    expect_cons_show("Word wrap enabled.");
    gboolean result_on = cmd_wrap(NULL, CMD_WRAP, args_on);
    assert_true(result_on);
    assert_true(prefs_get_boolean(PREF_WRAP));
}
