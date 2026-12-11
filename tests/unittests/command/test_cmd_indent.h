#ifndef TESTS_TEST_CMD_INDENT_H
#define TESTS_TEST_CMD_INDENT_H

void cmd_indent__shows__usage_when_width_missing(void** state);
void cmd_indent__shows__error_when_width_invalid_chars(void** state);
void cmd_indent__shows__error_when_width_out_of_range(void** state);
void cmd_indent__sets__width_when_valid(void** state);
void cmd_indent__toggles__boolean_preference(void** state);
void cmd_indent__shows__usage_when_char_missing(void** state);
void cmd_indent__sets__char_when_single_character(void** state);
void cmd_indent__removes__char_when_none(void** state);
void cmd_indent__shows__error_when_char_too_long(void** state);
void cmd_indent__toggles__elide_preference(void** state);
void cmd_indent__shows__elide_state_when_value_missing(void** state);
void cmd_indent__shows__usage_when_ellipsis_missing(void** state);
void cmd_indent__sets__ellipsis(void** state);
void cmd_indent__removes__ellipsis_when_none(void** state);
void cmd_indent__toggles__system_preference(void** state);
void cmd_indent__shows__system_state_when_value_missing(void** state);
void cmd_indent__toggles__muc_preference(void** state);
void cmd_indent__shows__muc_state_when_value_missing(void** state);

#endif
