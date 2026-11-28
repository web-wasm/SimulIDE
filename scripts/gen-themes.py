#!/usr/bin/env python3
"""
gen-themes.py — render SimulIDE's Qt themes from a single token source.

SimulIDE uses a token-driven design system, but Qt's QSS has no variables.
This script closes that gap: it substitutes the semantic tokens in
resources/themes/tokens.json into resources/themes/theme.qss.template and
writes one resolved stylesheet per theme (light.qss, dark.qss).

    Usage:  python3 scripts/gen-themes.py [--check]

    --check   Verify the committed .qss files are up to date with the
              tokens/template (CI guard) instead of writing them. Exits
              non-zero if regeneration would change anything.

Edit tokens.json or theme.qss.template, never the generated .qss files.
"""

import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
THEMES = os.path.join(ROOT, "resources", "themes")

TOKENS_PATH = os.path.join(THEMES, "tokens.json")
TEMPLATE_PATH = os.path.join(THEMES, "theme.qss.template")

PLACEHOLDER = re.compile(r"@([A-Za-z0-9_]+)@")

# Keys in tokens.json that are documentation, not themes.
META_KEYS = {k for k in ("_about", "_notes")}


def load():
    with open(TOKENS_PATH, encoding="utf-8") as f:
        tokens = json.load(f)
    with open(TEMPLATE_PATH, encoding="utf-8") as f:
        template = f.read()
    return tokens, template


def render(theme_name, palette, template):
    missing = set()

    def sub(match):
        key = match.group(1)
        if key not in palette:
            missing.add(key)
            return match.group(0)
        return palette[key]

    body = PLACEHOLDER.sub(sub, template)
    if missing:
        raise KeyError(
            "theme '%s' is missing token(s): %s"
            % (theme_name, ", ".join(sorted(missing)))
        )

    header = (
        "/* ===================================================================\n"
        " * SimulIDE — %s theme\n"
        " *\n"
        " * GENERATED FILE — DO NOT EDIT BY HAND.\n"
        " * Source : resources/themes/tokens.json + theme.qss.template\n"
        " * Regen  : python3 scripts/gen-themes.py\n"
        " *\n"
        " * Resolved palette:\n"
        "%s"
        " * =================================================================== */\n\n"
    )
    swatches = "".join(
        " *   %-18s %s\n" % (k, v)
        for k, v in palette.items()
    )
    return header % (theme_name, swatches) + body


def outputs(tokens, template):
    result = {}
    for theme_name, palette in tokens.items():
        if theme_name in META_KEYS:
            continue
        out_path = os.path.join(THEMES, theme_name + ".qss")
        result[out_path] = render(theme_name, palette, template)
    return result


def main(argv):
    check = "--check" in argv[1:]
    tokens, template = load()
    rendered = outputs(tokens, template)

    if check:
        stale = []
        for path, content in rendered.items():
            existing = ""
            if os.path.exists(path):
                with open(path, encoding="utf-8") as f:
                    existing = f.read()
            if existing != content:
                stale.append(os.path.relpath(path, ROOT))
        if stale:
            sys.stderr.write(
                "Theme(s) out of date with tokens: %s\n"
                "Run: python3 scripts/gen-themes.py\n" % ", ".join(stale)
            )
            return 1
        print("Themes are up to date.")
        return 0

    for path, content in rendered.items():
        with open(path, "w", encoding="utf-8") as f:
            f.write(content)
        print("wrote %s" % os.path.relpath(path, ROOT))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
