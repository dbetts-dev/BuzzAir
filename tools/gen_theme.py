#!/usr/bin/env python3
"""Write design/tokens.css and lib/common/theme.h from design/tokens.json.

  py tools/gen_theme.py
"""
import json
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NOTE = "BuzzAir — generated from tokens.json"


def css(t):
    colors = t["color"]["tokens"]
    light = "".join("  --%s: %s;\n" % (c["name"], c["value"]["light"]) for c in colors)
    dark = "".join("  --%s: %s;\n" % (c["name"], c["value"]["dark"]) for c in colors)
    rest = "".join("  --font-%s: %s;\n" % kv for kv in t["type"]["families"].items())
    rest += "".join("  --%s: %s;\n" % (x["name"], x["value"])
                    for k in ("spacing", "radius") for x in t[k]["tokens"])
    out = "/* %s */\n" % NOTE
    out += ('@import url("https://fonts.googleapis.com/css2?'
            'family=Space+Grotesk:wght@700&family=Inter:wght@400;500;600&display=swap");\n\n')
    out += ':root,\n[data-theme="light"] {\n%s}\n\n' % light
    out += ":root {\n%s}\n\n" % rest
    out += ('@media (prefers-color-scheme: dark) {\n  :root:not([data-theme="light"]) {\n%s  }\n}\n\n'
            % dark.replace("  --", "    --"))
    out += '[data-theme="dark"] {\n%s}\n' % dark
    for g in t["type"]["groups"]:
        for s in g["styles"]:
            out += ("\n.%s { font-family: var(--font-%s); font-size: %s; line-height: %s; font-weight: %s; }"
                    % (s["name"], g["family"], s["fontSize"], s["lineHeight"], s["fontWeight"]))
    return out + "\n"


def rgb565(h):
    r, g, b = (int(h[i:i + 2], 16) for i in (1, 3, 5))
    return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3


def header(t):
    out = "// %s\n// Colors for screens (RGB565).\n#pragma once\n\n#include <stdint.h>\n" % NOTE
    for theme in ("light", "dark"):
        out += "\nnamespace theme_%s {\n" % theme
        for c in t["color"]["tokens"]:
            h = c["value"][theme]
            out += "constexpr uint16_t %s = 0x%04X;  // %s\n" % (
                c["name"].upper().replace("-", "_"), rgb565(h), h)
        out += "}  // namespace theme_%s\n" % theme
    return out


def main():
    with open(os.path.join(ROOT, "design", "tokens.json"), encoding="utf-8") as f:
        tokens = json.load(f)
    for path, text in (("design/tokens.css", css(tokens)), ("lib/common/theme.h", header(tokens))):
        with open(os.path.join(ROOT, path), "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        print("wrote", path)


if __name__ == "__main__":
    main()
