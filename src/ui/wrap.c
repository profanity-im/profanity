/*
 * wrap.c
 * vim: expandtab:ts=4:sts=4:sw=4
 *
 * Copyright (C) 2026 stephen <stephen@thatit.be>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later WITH OpenSSL-exception
 */

#include "config.h"

#include <string.h>
#include <wchar.h>

#include <glib.h>

#include "common.h"
#include "ui/wrap.h"

void
win_indent(WINDOW* win, int size)
{
    for (int i = 0; i < size; i++) {
        waddch(win, ' ');
    }
}

// like win_indent, but drops the indent separator character in at sep_col
// (if reachable) instead of a space - used to repeat the separator down
// every continuation line of a wrapped message. This has to happen inline,
// in the same left-to-right pass that fills the rest of the indent, rather
// than as a retroactive overlay written after the fact: writing to the same
// row in two separate passes (fill the line, then go back and poke one
// column) only updates part of what changed on that line on the next
// physical screen refresh, silently dropping content drawn by the first pass.
void
win_indent_sep(WINDOW* win, int size, int sep_col, const gchar* sep_char, int sep_colour)
{
    if (!win) {
        return;
    }

    // size and sep_col are absolute columns, filled from wherever the
    // cursor is - when a word ends exactly in the last column the pad
    // wraps immediately and the caller consumes only the first following
    // space, so any further space (a double-spaced sentence gap) lands at
    // column 0 of the continuation line before the indent runs; counting
    // columns from the cursor would then shift the whole line right
    int curx = getcurx(win);
    gboolean has_sep = sep_char && sep_char[0] != '\0';
    int sep_len = has_sep ? utf8_display_len(sep_char) : 0;

    if (!has_sep || sep_col < curx || sep_col + sep_len > size) {
        win_indent(win, size - curx);
        return;
    }

    win_indent(win, sep_col - curx);
    wattron(win, sep_colour);
    waddstr(win, sep_char);
    wattroff(win, sep_colour);
    win_indent(win, size - sep_col - sep_len);
}

void
win_print_wrapped(WINDOW* win, const gchar* const message, size_t indent, int pad_indent, int sep_col, const gchar* sep_char, int sep_colour, size_t wrap_width)
{
    if (!win || !message) {
        return;
    }

    int starty = getcury(win);
    int wordi = 0;
    auto_gchar gchar* word = g_malloc(strlen(message) + 1);

    size_t pad_maxx = (size_t)getmaxx(win);
    size_t maxx = pad_maxx;
    if (wrap_width > 0 && wrap_width < pad_maxx) {
        maxx = wrap_width;
        if (maxx <= indent + pad_indent && pad_maxx > indent + pad_indent) {
            maxx = indent + pad_indent + 1;
        }
    }

    gchar* curr_ch = g_utf8_offset_to_pointer(message, 0);

    while (*curr_ch != '\0') {

        // handle space
        if (*curr_ch == ' ') {
            if ((size_t)getcurx(win) < maxx) {
                waddch(win, ' ');
            }
            curr_ch = g_utf8_next_char(curr_ch);

            // handle newline
        } else if (*curr_ch == '\n') {
            waddch(win, '\n');
            win_indent_sep(win, indent + pad_indent, sep_col, sep_char, sep_colour);
            curr_ch = g_utf8_next_char(curr_ch);

            // handle word
        } else {
            wordi = 0;
            int wordlen = 0;
            while (*curr_ch != ' ' && *curr_ch != '\n' && *curr_ch != '\0') {
                size_t ch_len = mbrlen(curr_ch, MB_CUR_MAX, NULL);
                if ((ch_len == (size_t)-2) || (ch_len == (size_t)-1)) {
                    curr_ch++;
                    continue;
                }
                size_t offset = 0;
                while (offset < ch_len) {
                    word[wordi++] = curr_ch[offset++];
                }
                curr_ch = g_utf8_next_char(curr_ch);
            }
            word[wordi] = '\0';
            wordlen = utf8_display_len(word);

            size_t curx = (size_t)getcurx(win);
            int cury = getcury(win);
            gboolean firstline = (cury == starty);
            size_t min_x = firstline ? indent : (indent + pad_indent);
            size_t effective_curx = (curx < min_x) ? min_x : curx;

            // wrap required
            if (effective_curx + wordlen > maxx) {
                int linelen = maxx - (indent + pad_indent);

                // word larger than line
                if (wordlen > linelen) {
                    gchar* word_ch = g_utf8_offset_to_pointer(word, 0);
                    while (*word_ch != '\0') {
                        curx = (size_t)getcurx(win);
                        gchar* next = g_utf8_next_char(word_ch);
                        gchar ch_buf[8] = { 0 };
                        int ch_bytes = (int)(next - word_ch);
                        if (ch_bytes > 0 && ch_bytes < 8) {
                            memcpy(ch_buf, word_ch, ch_bytes);
                        }
                        int ch_disp = utf8_display_len(ch_buf);
                        if (ch_disp <= 0) {
                            ch_disp = 1;
                        }

                        if (curx + ch_disp > maxx) {
                            waddch(win, '\n');
                        }

                        curx = (size_t)getcurx(win);
                        cury = getcury(win);
                        gboolean firstline = cury == starty;

                        if (firstline && curx < indent) {
                            win_indent(win, indent);
                        }
                        if (!firstline && curx < (indent + pad_indent)) {
                            win_indent_sep(win, indent + pad_indent, sep_col, sep_char, sep_colour);
                        }

                        waddnstr(win, word_ch, ch_bytes);
                        word_ch = next;
                    }

                    // newline and print word
                } else {
                    waddch(win, '\n');
                    curx = (size_t)getcurx(win);
                    cury = getcury(win);
                    gboolean firstline = cury == starty;

                    if (firstline && curx < indent) {
                        win_indent(win, indent);
                    }
                    if (!firstline && curx < (indent + pad_indent)) {
                        win_indent_sep(win, indent + pad_indent, sep_col, sep_char, sep_colour);
                    }
                    waddstr(win, word);
                }

                // no wrap required
            } else {
                curx = (size_t)getcurx(win);
                cury = getcury(win);
                gboolean firstline = cury == starty;

                if (firstline && curx < indent) {
                    win_indent(win, indent);
                }
                if (!firstline && curx < (indent + pad_indent)) {
                    win_indent_sep(win, indent + pad_indent, sep_col, sep_char, sep_colour);
                }
                waddstr(win, word);
            }
        }

        // consume first space of next line
        int curx = getcurx(win);
        int cury = getcury(win);
        gboolean firstline = (cury == starty);

        if (!firstline && curx == 0 && *curr_ch == ' ') {
            curr_ch = g_utf8_next_char(curr_ch);
        }
    }
}
