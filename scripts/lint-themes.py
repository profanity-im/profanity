#!/usr/bin/env python3
"""Linter for themes

Validates:
* No duplicate keys within sections in theme_template or themes/*
* Bidirectional consistency between theme_template and src/config/theme.c
* All keys in shipped themes (themes/*) exist in theme_template
* Valid colour names in [colours] matching src/config/color.c
"""

import os
import re
import sys
from pathlib import Path

# Background colors handled via _theme_prep_bgnd instead of defaults hash table
BG_COLOUR_KEYS = {"titlebar", "statusbar", "bkgnd"}


def parse_ini_sections(filepath: Path):
    """Parse an INI file, returning sections with their keys and values, and a list of errors.

    sections[section_name][key] = (line_num, value)
    """
    errors = []
    sections = {}
    current_section = None

    try:
        with open(filepath, "r", encoding="utf-8") as f:
            lines = f.readlines()
    except Exception as e:
        return {}, [f"{filepath}: Failed to read file: {e}"]

    for line_num, line in enumerate(lines, 1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue

        if line.startswith("[") and line.endswith("]"):
            current_section = line[1:-1].strip()
            if current_section not in sections:
                sections[current_section] = {}
            continue

        if "=" in line:
            parts = line.split("=", 1)
            key = parts[0].strip()
            val = parts[1].strip() if len(parts) > 1 else ""

            if not current_section:
                errors.append(f"{filepath}:{line_num}: Key '{key}' defined outside of any section")
                continue

            if key in sections[current_section]:
                prev_line = sections[current_section][key][0]
                errors.append(
                    f"{filepath}:{line_num}: Duplicate key '{key}' in section '[{current_section}]' "
                    f"(previously defined on line {prev_line})"
                )
            else:
                sections[current_section][key] = (line_num, val)

    return sections, errors


def load_valid_colors(color_c_path: Path):
    """Extract all valid color names from src/config/color.c."""
    if not color_c_path.exists():
        return set()

    with open(color_c_path, "r", encoding="utf-8") as f:
        content = f.read()

    names = {
        name.lower()
        for name in re.findall(
            r'\{\s*\d+,\s*\d+,\s*\d+,\s*"([^"]+)"\s*\}',
            content,
        )
    }
    names.add("default")
    return names


def validate_color_value(value: str, valid_colors: set) -> bool:
    """Check if a color string is valid (case-insensitive, optional bold_ prefix)."""
    val = value.strip().lower()
    if not val:
        return False
    if val.startswith("bold_"):
        val = val[5:]
    return val in valid_colors


def check_theme_c_parity(template_sections: dict, theme_c_path: Path, valid_colors: set):
    """Check that theme_template keys and C defaults match."""
    errors = []
    if not theme_c_path.exists():
        return [f"{theme_c_path}: File not found for parity check"]

    with open(theme_c_path, "r", encoding="utf-8") as f:
        theme_c = f.read()

    # 1. Check [colours]
    template_colours = set(template_sections.get("colours", {}).keys())
    c_defaults = set(
        re.findall(
            r'g_hash_table_insert\s*\(\s*defaults\s*,\s*g_strdup\s*\(\s*"([^"]+)"\s*\)',
            theme_c,
        )
    )

    # Validate default color values in theme.c
    if valid_colors:
        c_default_entries = re.findall(
            r'g_hash_table_insert\s*\(\s*defaults\s*,\s*g_strdup\s*\(\s*"([^"]+)"\s*\)\s*,\s*g_strdup\s*\(\s*"([^"]+)"\s*\)',
            theme_c,
        )
        for key, def_val in c_default_entries:
            if not validate_color_value(def_val, valid_colors):
                errors.append(
                    f"{theme_c_path}: Default colour '{def_val}' for '{key}' in theme_init() is invalid"
                )

    # All defaults in theme.c must be in theme_template [colours]
    missing_in_template = c_defaults - template_colours
    for k in sorted(missing_in_template):
        errors.append(
            f"theme_template: Missing colour key '{k}' (defined as default in {theme_c_path})"
        )

    # All foreground colours in theme_template must be in theme.c defaults
    fg_template_colours = template_colours - BG_COLOUR_KEYS
    missing_in_c = fg_template_colours - c_defaults
    for k in sorted(missing_in_c):
        errors.append(
            f"{theme_c_path}: Missing default in theme_init() for template colour '{k}'"
        )

    # 2. Check [ui]
    template_ui = set(template_sections.get("ui", {}).keys())
    c_ui = set()
    c_ui.update(re.findall(r'_set_boolean_preference\s*\(\s*"([^"]+)"', theme_c))
    c_ui.update(re.findall(r'_set_string_preference\s*\(\s*"([^"]+)"', theme_c))
    c_ui.update(
        re.findall(r'g_key_file_has_key\s*\(\s*theme\s*,\s*"ui"\s*,\s*"([^"]+)"', theme_c)
    )
    c_ui.update(
        re.findall(r'g_key_file_get_string\s*\(\s*theme\s*,\s*"ui"\s*,\s*"([^"]+)"', theme_c)
    )
    c_ui.update(
        re.findall(r'g_key_file_get_integer\s*\(\s*theme\s*,\s*"ui"\s*,\s*"([^"]+)"', theme_c)
    )

    missing_ui_in_template = c_ui - template_ui
    for k in sorted(missing_ui_in_template):
        errors.append(
            f"theme_template: Missing [ui] key '{k}' (loaded in {theme_c_path})"
        )

    missing_ui_in_c = template_ui - c_ui
    for k in sorted(missing_ui_in_c):
        errors.append(
            f"{theme_c_path}: Missing preference loader for template [ui] key '{k}'"
        )

    return errors


def main():
    root_dir = Path(__file__).resolve().parent.parent
    template_path = root_dir / "theme_template"
    themes_dir = root_dir / "themes"
    theme_c_path = root_dir / "src" / "config" / "theme.c"
    color_c_path = root_dir / "src" / "config" / "color.c"

    all_errors = []

    print(f"---> Loading valid colours from {color_c_path.relative_to(root_dir)}...")
    valid_colors = load_valid_colors(color_c_path)
    if not valid_colors:
        all_errors.append(f"{color_c_path}: Failed to load valid colour definitions")
    else:
        print(f"Loaded {len(valid_colors)} valid colour definitions.")

    print(f"---> Checking {template_path.name}...")
    if not template_path.exists():
        print(f"Error: {template_path} not found.")
        sys.exit(1)

    template_sections, template_errors = parse_ini_sections(template_path)
    all_errors.extend(template_errors)

    if "colours" not in template_sections or "ui" not in template_sections:
        all_errors.append(f"{template_path}: Missing [colours] or [ui] section")

    print(f"---> Verifying consistency with {theme_c_path.relative_to(root_dir)}...")
    parity_errors = check_theme_c_parity(template_sections, theme_c_path, valid_colors)
    all_errors.extend(parity_errors)

    print(f"---> Linting themes in {themes_dir.relative_to(root_dir)}/...")
    theme_files = sorted(themes_dir.glob("*"))
    theme_count = 0

    for theme_file in theme_files:
        if not theme_file.is_file():
            continue
        theme_count += 1
        sections, errors = parse_ini_sections(theme_file)
        all_errors.extend(errors)

        # Check for unknown sections or keys not present in template
        for sec_name, keys in sections.items():
            if sec_name not in template_sections:
                all_errors.append(
                    f"{theme_file}: Unknown section '[{sec_name}]' (not in {template_path.name})"
                )
                continue

            valid_keys = template_sections[sec_name]
            for key, (line_num, val) in keys.items():
                if key not in valid_keys:
                    all_errors.append(
                        f"{theme_file}:{line_num}: Unknown key '{key}' in section '[{sec_name}]' "
                        f"(not in {template_path.name})"
                    )

        # Validate colour values under [colours]
        if "colours" in sections and valid_colors:
            for key, (line_num, val) in sections["colours"].items():
                if not val:
                    all_errors.append(
                        f"{theme_file}:{line_num}: Empty colour value for '{key}' in section '[colours]'"
                    )
                elif not validate_color_value(val, valid_colors):
                    all_errors.append(
                        f"{theme_file}:{line_num}: Invalid colour '{val}' for '{key}' in section '[colours]' "
                        f"(must be a recognized curses/X11 colour name or 'default', "
                        f"optionally prefixed with 'bold_')"
                    )

    print(f"Checked {theme_count} theme files.")

    if all_errors:
        print("\nTheme linting errors found:")
        for err in all_errors:
            print(f"  ERROR: {err}")
        sys.exit(1)

    print("All theme checks passed successfully.")
    sys.exit(0)


if __name__ == "__main__":
    main()
