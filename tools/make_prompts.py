#!/usr/bin/env python3
"""GTA 2 Recompiled - the button / key symbols of the menus (maintainer 2026-12-05).

Makes src/gta2_prompts.h: one PNG atlas (64 x 64 cells, 16 a row) embedded as bytes, and an enum of its cells.
The symbols are Kenney's "Input Prompts" (1.5A, www.kenney.nl), licence CC0 (public domain): download the pack,
unpack it and give its folder:

    python tools/make_prompts.py <unpacked kenney_input-prompts folder>

PlayStation: the classic PS1 look (the four coloured shapes, SELECT / START), as the maintainer chose.
"""
import io
import os
import sys

from PIL import Image

CELL = 64
COLS = 16

X, P, N, K = "Xbox Series", "PlayStation Series", "Nintendo Switch", "Keyboard & Mouse"

# (enum name, folder, file) - per pad kind the same order: SOUTH EAST WEST NORTH, LB RB LT RT, L3 R3, START BACK,
# d-pad UP DOWN LEFT RIGHT, left stick LEFT RIGHT UP DOWN, right stick LEFT RIGHT UP DOWN, right stick (any)
PAD = [
    ("SOUTH", "button_color_a", "button_color_cross", "button_b"),
    ("EAST", "button_color_b", "button_color_circle", "button_a"),
    ("WEST", "button_color_x", "button_color_square", "button_y"),
    ("NORTH", "button_color_y", "button_color_triangle", "button_x"),
    ("LB", "lb", "trigger_l1", "button_l"),
    ("RB", "rb", "trigger_r1", "button_r"),
    ("LT", "lt", "trigger_l2", "button_zl"),
    ("RT", "rt", "trigger_r2", "button_zr"),
    ("L3", "stick_l_press", "button_l3", "stick_l_press"),
    ("R3", "stick_r_press", "button_r3", "stick_r_press"),
    ("START", "button_menu", "#playstation3_button_start", "button_plus"),
    ("BACK", "button_view", "#playstation3_button_select", "button_minus"),
    ("DUP", "dpad_up", "dpad_up", "dpad_up"),
    ("DDOWN", "dpad_down", "dpad_down", "dpad_down"),
    ("DLEFT", "dpad_left", "dpad_left", "dpad_left"),
    ("DRIGHT", "dpad_right", "dpad_right", "dpad_right"),
    ("LSLEFT", "stick_l_left", "stick_l_left", "stick_l_left"),
    ("LSRIGHT", "stick_l_right", "stick_l_right", "stick_l_right"),
    ("LSUP", "stick_l_up", "stick_l_up", "stick_l_up"),
    ("LSDOWN", "stick_l_down", "stick_l_down", "stick_l_down"),
    ("RSLEFT", "stick_r_left", "stick_r_left", "stick_r_left"),
    ("RSRIGHT", "stick_r_right", "stick_r_right", "stick_r_right"),
    ("RSUP", "stick_r_up", "stick_r_up", "stick_r_up"),
    ("RSDOWN", "stick_r_down", "stick_r_down", "stick_r_down"),
    ("RSANY", "stick_r", "stick_r", "stick_r"),
]
PREFIX = {X: "xbox_", P: "playstation_", N: "switch_"}

# keyboard: SDL's key names (upper case, as wr_key_name gives them) -> Kenney's file
KEYS = [("RETURN", "enter"), ("ESCAPE", "escape"), ("DELETE", "delete"), ("HOME", "home"),
        ("BACKSPACE", "backspace"), ("TAB", "tab"), ("SPACE", "space"), ("LEFT SHIFT", "shift"),
        ("RIGHT SHIFT", "shift"), ("LEFT CTRL", "ctrl"), ("RIGHT CTRL", "ctrl"), ("LEFT ALT", "alt"),
        ("RIGHT ALT", "alt"), ("UP", "arrow_up"), ("DOWN", "arrow_down"), ("LEFT", "arrow_left"),
        ("RIGHT", "arrow_right"), ("INSERT", "insert"), ("END", "end"), ("PAGEUP", "page_up"),
        ("PAGEDOWN", "page_down"), ("CAPSLOCK", "capslock"), ("-", "minus"), ("=", "equals"), (",", "comma"),
        (".", "period"), ("/", "slash_forward"), ("\\\\", "slash_back"), (";", "semicolon"), ("'", "apostrophe"),
        ("[", "bracket_open"), ("]", "bracket_close"), ("`", "tilde"), ("KEYPAD ENTER", "numpad_enter"),
        ("KEYPAD +", "numpad_plus")]
KEYS += [(c, c.lower()) for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"]
KEYS += [("F%d" % i, "f%d" % i) for i in range(1, 13)]


def load(root, folder, name):
    path = os.path.join(root, folder, "Double", name + ".png")
    im = Image.open(path).convert("RGBA")
    if folder == P and name.startswith("playstation_button_color_"):
        im = ps1(im, name[len("playstation_button_color_"):])
    return im.resize((CELL, CELL), Image.LANCZOS)


# the PS1 pad: grey buttons, the shapes in their colours (Kenney's coloured ones are the other way round)
PS1 = {"triangle": (40, 190, 140), "circle": (225, 50, 60), "cross": (70, 120, 225), "square": (220, 100, 185)}


def ps1(im, shape):
    # Kenney's shape is a hole cut into the coloured disc: the disc grey, the hole filled with the shape's colour
    col, grey = PS1[shape], (200, 200, 206)
    px = im.load()
    x0, y0, x1, y1 = im.getbbox()
    cx, cy, rad = (x0 + x1) / 2.0, (y0 + y1) / 2.0, (x1 - x0) / 2.0 - 1.5
    for y in range(im.size[1]):
        for x in range(im.size[0]):
            r, g, b, a = px[x, y]
            inside = (x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2 <= rad * rad
            if inside:   # a = the disc, 1 - a = the shape
                w = a / 255.0
                px[x, y] = tuple(int(grey[i] * w + col[i] * (1 - w)) for i in range(3)) + (255,)
            elif a:
                px[x, y] = grey + (a,)
    return im


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    root = sys.argv[1]
    cells, names = [], []
    for kind, tag in ((X, "X"), (P, "P"), (N, "N")):
        for row in PAD:
            f = row[{X: 1, P: 2, N: 3}[kind]]
            f = f[1:] if f.startswith("#") else PREFIX[kind] + f
            cells.append(load(root, kind, f))
            names.append("PR_%s_%s" % (tag, row[0]))
    for i, (_, f) in enumerate(KEYS):
        cells.append(load(root, K, "keyboard_" + f))
        names.append("PR_K_%d" % i)
    rows = (len(cells) + COLS - 1) // COLS
    atlas = Image.new("RGBA", (COLS * CELL, rows * CELL), (0, 0, 0, 0))
    for i, c in enumerate(cells):
        atlas.paste(c, ((i % COLS) * CELL, (i // COLS) * CELL))
    buf = io.BytesIO()
    atlas.save(buf, "PNG", optimize=True)
    data = buf.getvalue()
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(here, "..", "src", "gta2_prompts.h")
    with open(out, "w", newline="\n") as h:
        h.write("/* GENERATED by tools/make_prompts.py - the menus' button / key symbols: Kenney's \"Input Prompts\" 1.5A\n"
                " * (www.kenney.nl), licence CC0 (public domain). PlayStation in the PS1 look. Do not edit. */\n")
        h.write("#ifndef GTA2_PROMPTS_H\n#define GTA2_PROMPTS_H\n\n#include <stdint.h>\n\n")
        h.write("#define PR_CELL %d\n#define PR_COLS %d\n#define PR_ROWS %d\n#define PR_PAD_N %d   /* cells per pad kind */\n"
                % (CELL, COLS, rows, len(PAD)))
        h.write("enum { %s, PR_N };\n\n" % ", ".join(n if i else n + " = 0" for i, n in enumerate(names)))
        h.write("/* the keyboard's cells PR_K_0.. by SDL's key name */\n")
        h.write("static const char *const k_pr_key_name[%d] = {\n" % len(KEYS))
        for i in range(0, len(KEYS), 8):
            h.write("    " + ", ".join('"%s"' % k for k, _ in KEYS[i:i + 8]) + ",\n")
        h.write("};\n\n")
        h.write("static const uint8_t k_pr_png[%d] = {\n" % len(data))
        for i in range(0, len(data), 24):
            h.write("    " + ",".join(str(b) for b in data[i:i + 24]) + ",\n")
        h.write("};\n\n#endif\n")
    print("%s: %d cells, atlas %dx%d, png %d bytes" % (out, len(cells), COLS * CELL, rows * CELL, len(data)))


if __name__ == "__main__":
    main()
