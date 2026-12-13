#ifndef TESTS_TEST_CMD_WRAP_H
#define TESTS_TEST_CMD_WRAP_H

void cmd_wrap__shows__usage_when_width_missing(void** state);
void cmd_wrap__shows__error_when_width_invalid_chars(void** state);
void cmd_wrap__shows__error_when_width_out_of_range(void** state);
void cmd_wrap__sets__width_when_valid(void** state);
void cmd_wrap__disables__width_when_off(void** state);
void cmd_wrap__disables__width_when_none(void** state);
void cmd_wrap__toggles__boolean_preference(void** state);

#endif
