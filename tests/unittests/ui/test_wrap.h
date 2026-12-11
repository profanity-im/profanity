#ifndef TESTS_TEST_WRAP_H
#define TESTS_TEST_WRAP_H

int wrap_test_setup(void** state);
int wrap_test_teardown(void** state);

void win_print_wrapped__aligns__after_sentence_gap_at_line_edge(void** state);
void win_print_wrapped__aligns__ordinary_wrap(void** state);
void win_print_wrapped__wraps__when_cursor_at_col_zero_and_word_exceeds_line_budget(void** state);
void win_print_wrapped__handles__null_inputs(void** state);
void win_print_wrapped__wraps__at_wrap_width_when_narrower_than_pad(void** state);
void win_print_wrapped__wraps__long_word_at_wrap_width(void** state);
void win_print_wrapped__clamps__wrap_width_to_pad_width(void** state);
void win_print_wrapped__clamps__wrap_width_to_minimum_indent(void** state);
void win_indent_sep__pads__to_absolute_columns(void** state);
void win_indent_sep__handles__wide_separator(void** state);

#endif
