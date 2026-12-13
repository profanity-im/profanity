/*
 * wrap.h
 * vim: expandtab:ts=4:sts=4:sw=4
 *
 * Copyright (C) 2026 stephen <stephen@thatit.be>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later WITH OpenSSL-exception
 */

#ifndef UI_WRAP_H
#define UI_WRAP_H

#include "config.h"

#include <glib.h>

#ifdef HAVE_NCURSESW_NCURSES_H
#include <ncursesw/ncurses.h>
#elif HAVE_NCURSES_H
#include <ncurses.h>
#elif HAVE_CURSES_H
#include <curses.h>
#endif

void win_indent(WINDOW* win, int size);
void win_indent_sep(WINDOW* win, int size, int sep_col, const gchar* sep_char, int sep_colour);
void win_print_wrapped(WINDOW* win, const gchar* const message, size_t indent, int pad_indent, int sep_col, const gchar* sep_char, int sep_colour, size_t wrap_width);

#endif
