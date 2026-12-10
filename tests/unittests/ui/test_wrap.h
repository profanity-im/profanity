#ifndef TESTS_TEST_WRAP_H
#define TESTS_TEST_WRAP_H

int wrap_test_setup(void** state);
int wrap_test_teardown(void** state);

void win_print_wrapped__aligns__after_sentence_gap_at_line_edge(void** state);
void win_print_wrapped__aligns__ordinary_wrap(void** state);
void win_print_wrapped__wraps__when_cursor_at_col_zero_and_word_exceeds_line_budget(void** state);
void win_print_wrapped__handles__null_inputs(void** state);
void win_indent_sep__pads__to_absolute_columns(void** state);
void win_indent_sep__handles__wide_separator(void** state);

#endif
