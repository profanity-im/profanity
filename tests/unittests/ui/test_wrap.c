#include "prof_cmocka.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glib.h>

#include "config.h"

#include "ui/wrap.h"
#include "ui/test_wrap.h"

// the wrap routines draw into a real curses pad; set one up against a
// headless screen writing to /dev/null so cell contents can be asserted
static SCREEN* scr;
static FILE* term_out;
static FILE* term_in;

int
wrap_test_setup(void** state)
{
    term_out = fopen("/dev/null", "w");
    term_in = fopen("/dev/null", "r");
    if (!term_out || !term_in) {
        return -1;
    }

    const char* candidates[] = { getenv("TERM"), "xterm", "ansi", "dumb" };
    scr = NULL;
    for (guint i = 0; i < G_N_ELEMENTS(candidates) && !scr; i++) {
        if (candidates[i]) {
            scr = newterm(candidates[i], term_out, term_in);
        }
    }
    return scr ? 0 : -1;
}

int
wrap_test_teardown(void** state)
{
    if (scr) {
        endwin();
        delscreen(scr);
        scr = NULL;
    }
    if (term_out) {
        fclose(term_out);
        term_out = NULL;
    }
    if (term_in) {
        fclose(term_in);
        term_in = NULL;
    }
    return 0;
}

static void
_get_row(WINDOW* pad, int row, char* buf, int cols)
{
    for (int i = 0; i < cols; i++) {
        buf[i] = (char)(mvwinch(pad, row, i) & A_CHARTEXT);
    }
    buf[cols] = '\0';
}

// a 40-column pad with the message starting at column 21, the separator
// at column 19 - the same geometry /indent produces with width 10 and a
// "HH:MM:SS - " timestamp prefix
#define PAD_COLS 40
#define MSG_COL  21
#define SEP_COL  19

void
win_print_wrapped__aligns__after_sentence_gap_at_line_edge(void** state)
{
    WINDOW* pad = newpad(10, PAD_COLS);
    assert_non_null(pad);
    wmove(pad, 0, MSG_COL);

    // first word fills the line exactly to the last column and the pad
    // wraps; only the first of the two sentence-gap spaces is consumed,
    // the second lands at column 0 of the next row before the indent runs
    win_print_wrapped(pad, "aaaaaaaaaaaaaaaaaaa  bbb", MSG_COL, 0, SEP_COL, "|", 0, 0);

    char row[PAD_COLS + 1];
    _get_row(pad, 0, row, PAD_COLS);
    assert_memory_equal(&row[MSG_COL], "aaaaaaaaaaaaaaaaaaa", 19);

    _get_row(pad, 1, row, PAD_COLS);
    assert_int_equal('|', row[SEP_COL]);
    assert_memory_equal(&row[MSG_COL], "bbb", 3);
    for (int i = 0; i < SEP_COL; i++) {
        assert_int_equal(' ', row[i]);
    }

    delwin(pad);
}

void
win_print_wrapped__aligns__ordinary_wrap(void** state)
{
    WINDOW* pad = newpad(10, PAD_COLS);
    assert_non_null(pad);
    wmove(pad, 0, MSG_COL);

    win_print_wrapped(pad, "aaaaaaaaaa bbbbbbbbbbbbbbbb", MSG_COL, 0, SEP_COL, "|", 0, 0);

    char row[PAD_COLS + 1];
    _get_row(pad, 0, row, PAD_COLS);
    assert_memory_equal(&row[MSG_COL], "aaaaaaaaaa", 10);

    _get_row(pad, 1, row, PAD_COLS);
    assert_int_equal('|', row[SEP_COL]);
    assert_memory_equal(&row[MSG_COL], "bbbbbbbbbbbbbbbb", 16);

    delwin(pad);
}

void
win_print_wrapped__wraps__when_cursor_at_col_zero_and_word_exceeds_line_budget(void** state)
{
    WINDOW* pad = newpad(10, PAD_COLS);
    assert_non_null(pad);
    wmove(pad, 0, MSG_COL);

    // first word fills row 0 to the margin (19 chars at col 21 = col 40)
    // cursor wraps to row 1 col 0. Second word (25 chars) exceeds linelen (19)
    // and must be split with separators and indents on row 1 and row 2.
    win_print_wrapped(pad, "aaaaaaaaaaaaaaaaaaa bbbbbbbbbbbbbbbbbbbbbbbbb", MSG_COL, 0, SEP_COL, "|", 0, 0);

    char row[PAD_COLS + 1];
    _get_row(pad, 0, row, PAD_COLS);
    assert_memory_equal(&row[MSG_COL], "aaaaaaaaaaaaaaaaaaa", 19);

    _get_row(pad, 1, row, PAD_COLS);
    assert_int_equal('|', row[SEP_COL]);
    assert_memory_equal(&row[MSG_COL], "bbbbbbbbbbbbbbbbbbb", 19);

    _get_row(pad, 2, row, PAD_COLS);
    assert_int_equal('|', row[SEP_COL]);
    assert_memory_equal(&row[MSG_COL], "bbbbbb", 6);

    delwin(pad);
}

void
win_print_wrapped__handles__null_inputs(void** state)
{
    WINDOW* pad = newpad(10, PAD_COLS);
    assert_non_null(pad);

    // NULL message must return safely without crashing or writing
    win_print_wrapped(pad, NULL, MSG_COL, 0, SEP_COL, "|", 0, 0);
    assert_int_equal(0, getcury(pad));
    assert_int_equal(0, getcurx(pad));

    // NULL window must return safely
    win_print_wrapped(NULL, "test message", MSG_COL, 0, SEP_COL, "|", 0, 0);

    delwin(pad);
}

void
win_indent_sep__pads__to_absolute_columns(void** state)
{
    WINDOW* pad = newpad(10, PAD_COLS);
    assert_non_null(pad);

    // a character already deposited on the line (as the deferred wrap
    // does) must not shift the separator or the fill target
    wmove(pad, 0, 0);
    waddch(pad, ' ');
    win_indent_sep(pad, MSG_COL, SEP_COL, "|", 0);

    assert_int_equal(MSG_COL, getcurx(pad));
    char row[PAD_COLS + 1];
    _get_row(pad, 0, row, PAD_COLS);
    assert_int_equal('|', row[SEP_COL]);

    delwin(pad);
}

void
win_print_wrapped__wraps__at_wrap_width_when_narrower_than_pad(void** state)
{
    WINDOW* pad = newpad(10, 80);
    assert_non_null(pad);
    wmove(pad, 0, MSG_COL);

    // wrap_width is 40. pad width is 80.
    win_print_wrapped(pad, "aaaaaaaaaa bbbbbbbbbbbbbbbb", MSG_COL, 0, SEP_COL, "|", 0, 40);

    char row[80 + 1];
    _get_row(pad, 0, row, 80);
    assert_memory_equal(&row[MSG_COL], "aaaaaaaaaa", 10);
    for (int i = 31; i < 80; i++) {
        assert_int_equal(' ', row[i]);
    }

    _get_row(pad, 1, row, 80);
    assert_int_equal('|', row[SEP_COL]);
    assert_memory_equal(&row[MSG_COL], "bbbbbbbbbbbbbbbb", 16);
    for (int i = 37; i < 80; i++) {
        assert_int_equal(' ', row[i]);
    }

    delwin(pad);
}

void
win_print_wrapped__wraps__long_word_at_wrap_width(void** state)
{
    WINDOW* pad = newpad(10, 80);
    assert_non_null(pad);
    wmove(pad, 0, MSG_COL);

    win_print_wrapped(pad, "aaaaaaaaaaaaaaaaaaa bbbbbbbbbbbbbbbbbbbbbbbbb", MSG_COL, 0, SEP_COL, "|", 0, 40);

    char row[80 + 1];
    _get_row(pad, 0, row, 80);
    assert_memory_equal(&row[MSG_COL], "aaaaaaaaaaaaaaaaaaa", 19);

    _get_row(pad, 1, row, 80);
    assert_int_equal('|', row[SEP_COL]);
    assert_memory_equal(&row[MSG_COL], "bbbbbbbbbbbbbbbbbbb", 19);

    _get_row(pad, 2, row, 80);
    assert_int_equal('|', row[SEP_COL]);
    assert_memory_equal(&row[MSG_COL], "bbbbbb", 6);

    delwin(pad);
}

void
win_print_wrapped__clamps__wrap_width_to_pad_width(void** state)
{
    WINDOW* pad = newpad(10, PAD_COLS);
    assert_non_null(pad);
    wmove(pad, 0, MSG_COL);

    win_print_wrapped(pad, "aaaaaaaaaa bbbbbbbbbbbbbbbb", MSG_COL, 0, SEP_COL, "|", 0, 80);

    char row[PAD_COLS + 1];
    _get_row(pad, 0, row, PAD_COLS);
    assert_memory_equal(&row[MSG_COL], "aaaaaaaaaa", 10);

    _get_row(pad, 1, row, PAD_COLS);
    assert_int_equal('|', row[SEP_COL]);
    assert_memory_equal(&row[MSG_COL], "bbbbbbbbbbbbbbbb", 16);

    delwin(pad);
}

void
win_print_wrapped__clamps__wrap_width_to_minimum_indent(void** state)
{
    WINDOW* pad = newpad(10, PAD_COLS);
    assert_non_null(pad);
    wmove(pad, 0, MSG_COL);

    win_print_wrapped(pad, "hello world", MSG_COL, 0, SEP_COL, "|", 0, 10);

    char row[PAD_COLS + 1];
    _get_row(pad, 0, row, PAD_COLS);
    assert_int_equal('h', row[MSG_COL]);

    _get_row(pad, 1, row, PAD_COLS);
    assert_int_equal('|', row[SEP_COL]);
    assert_int_equal('e', row[MSG_COL]);

    delwin(pad);
}

void
win_indent_sep__handles__wide_separator(void** state)
{
    // NULL window must return safely
    win_indent_sep(NULL, MSG_COL, SEP_COL, "|", 0);

    WINDOW* pad = newpad(10, PAD_COLS);
    assert_non_null(pad);

    // full-width vertical bar (U+FF5C) has display length 2
    const gchar* wide_sep = "\xef\xbd\x9c";

    // overshoots size: sep_col 20 + 2 columns = 22 > 21 (MSG_COL)
    // must fall back to spaces up to size without drawing the separator
    wmove(pad, 0, 0);
    win_indent_sep(pad, MSG_COL, 20, wide_sep, 0);
    assert_int_equal(MSG_COL, getcurx(pad));

    char row[PAD_COLS + 1];
    _get_row(pad, 0, row, PAD_COLS);
    assert_int_equal(' ', row[20]);

    delwin(pad);
}
