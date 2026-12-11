#ifndef TESTS_TEST_PREFERENCES_H
#define TESTS_TEST_PREFERENCES_H

void prefs_get_string__returns__all_for_console_default(void** state);
void prefs_get_string__returns__none_for_chat_default(void** state);
void prefs_get_string__returns__none_for_muc_default(void** state);
void prefs_encryption_chars__return__defaults(void** state);
void prefs_encryption_chars__update__when_set(void** state);
void theme_load__sets_encryption_chars(void** state);
void theme_titlebar_attention__tests(void** state);
void theme_titlebar_typing__tests(void** state);
void theme_titlebar_typing_text__tests(void** state);
void theme_trackbar_char__tests(void** state);
void theme_statusbar_selected_char__tests(void** state);
void theme_roster_resource_and_status__tests(void** state);
void theme_statusbar_prompt__tests(void** state);
void theme_statusbar_show_read__tests(void** state);
void theme_statusbar_tabmode__tests(void** state);

#endif
