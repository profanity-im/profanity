#ifndef TESTS_TEST_PREFERENCES_H
#define TESTS_TEST_PREFERENCES_H

void prefs_get_string__returns__all_for_console_default(void** state);
void prefs_get_string__returns__none_for_chat_default(void** state);
void prefs_get_string__returns__none_for_muc_default(void** state);
void prefs_indent__returns__defaults(void** state);
void prefs_indent_width__clamps__values_below_one(void** state);
void prefs_indent_width__updates__when_set(void** state);
void prefs_indent_char__returns__default(void** state);
void prefs_indent_elide__returns__default(void** state);
void prefs_indent_ellipsis__returns__default(void** state);
void prefs_indent_system__returns__default(void** state);
void prefs_indent_muc__returns__default(void** state);
void prefs_encryption_chars__return__defaults(void** state);
void prefs_encryption_chars__update__when_set(void** state);

#endif
