#!/usr/bin/env python3
"""Draws the annotated panels and builds beads_manual.pdf from them.

Needs WeasyPrint, and macOS for its fonts (DIN Alternate, Avenir Next) and for
sips, which turns the drawings into the PNG files shown in ../README.md.

    python3 beads/manual/build_manual.py

The positions of the controls come from ../hardware_design/pcb/beads_v51.brd,
the values from the source code. All the lengths are in millimeters.
"""

import math
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))

INK = "#262522"
SOFT = "#6f6b62"
LINE = "#c4bfb3"
PANEL = "#faf8f3"
KNOB = "#e4e0d6"
RED = "#b23a50"
GOLD = "#a8761a"
TEAL = "#00807e"

PANEL_W, PANEL_H = 70.8, 128.5
WIDTH = 186.0
COLUMN = 49.5
PANEL_X = (WIDTH - PANEL_W) / 2

# name: (x, y, radius)
KNOBS = {
    "DENSITY": (35.32, 24.09, 7.6),
    "TIME": (11.5, 38.38, 7.6),
    "PITCH": (59.13, 38.38, 7.6),
    "SIZE": (24.2, 60.6, 6.0),
    "SHAPE": (46.43, 60.6, 6.0),
    "FEEDBACK": (6.74, 60.6, 3.3),
    "DRY/WET": (63.9, 60.6, 3.3),
    "REVERB": (63.9, 76.8, 3.3),
    "TIME CV": (18.17, 80.6, 3.3),
    "SIZE CV": (29.6, 80.6, 3.3),
    "SHAPE CV": (41.03, 80.6, 3.3),
    "PITCH CV": (52.46, 80.6, 3.3),
}
BUTTONS = {
    "FREEZE": (8.65, 17.74, 3.8),
    "SEED": (61.99, 17.74, 3.8),
    "MEDIA": (35.32, 45.05, 2.5),
    "ASSIGN": (6.74, 76.8, 2.5),
}
LEDS = [(29.0, 45.05), (6.74, 69.8), (63.9, 69.8), (63.9, 86.0), (12.46, 104.7)]
JACK_X = [6.74, 18.17, 29.6, 41.03, 52.46, 63.9]
JACKS = {
    "ASSIGN": (JACK_X[0], 96.5), "TIME": (JACK_X[1], 96.5),
    "SIZE": (JACK_X[2], 96.5), "SHAPE": (JACK_X[3], 96.5),
    "PITCH": (JACK_X[4], 96.5), "DENSITY": (JACK_X[5], 96.5),
    "IN L": (JACK_X[0], 111.1), "IN R": (JACK_X[1], 111.1),
    "FREEZE IN": (JACK_X[2], 111.1), "SEED IN": (JACK_X[3], 111.1),
    "OUT L": (JACK_X[4], 111.1), "OUT R": (JACK_X[5], 111.1),
}


def polar(x, y, r, position):
    """Point on a knob, for a position from 0 (left) to 1 (right)."""
    angle = math.radians(-150.0 + 300.0 * position)
    return x + r * math.sin(angle), y - r * math.cos(angle)


def text(x, y, s, size=2.2, color=INK, anchor="middle", family="DIN Alternate",
         weight="bold"):
    return (f'<text x="{x:.2f}" y="{y:.2f}" font-size="{size}" fill="{color}" '
            f'text-anchor="{anchor}" font-family="{family}" '
            f'font-weight="{weight}">{s}</text>')


def circle(x, y, r, fill="none", stroke="none", width=0.25):
    return (f'<circle cx="{x:.2f}" cy="{y:.2f}" r="{r:.2f}" fill="{fill}" '
            f'stroke="{stroke}" stroke-width="{width}"/>')


def line(points, color, width=0.3, dash=None):
    d = "M" + " L".join(f"{x:.2f} {y:.2f}" for x, y in points)
    extra = f' stroke-dasharray="{dash}"' if dash else ""
    return (f'<path d="{d}" fill="none" stroke="{color}" stroke-width="{width}"'
            f' stroke-linejoin="round" stroke-linecap="round"{extra}/>')


def arc(x, y, r, a, b, color, width):
    x0, y0 = polar(x, y, r, a)
    x1, y1 = polar(x, y, r, b)
    large = 1 if (b - a) * 300.0 > 180.0 else 0
    return (f'<path d="M{x0:.2f} {y0:.2f} A{r} {r} 0 {large} 1 {x1:.2f} '
            f'{y1:.2f}" fill="none" stroke="{color}" stroke-width="{width}"/>')


def panel(active, accent, pointers=None, hold=None, jacks=()):
    """The module, with the controls in active drawn in the accent color."""
    pointers = pointers or {}
    s = [f'<rect x="0" y="0" width="{PANEL_W}" height="{PANEL_H}" rx="0.8" '
         f'fill="{PANEL}" stroke="{LINE}" stroke-width="0.3"/>']
    for x in (7.5, 63.3):
        for y in (3.0, PANEL_H - 3.0):
            s.append(circle(x, y, 1.6, "#ffffff", LINE))
    s.append(line([(0.2, 8.0), (PANEL_W - 0.2, 8.0)], LINE, 0.4))
    # Which knob goes with which attenuverter and jack.
    for path in ([(11.5, 52.6), (12.2, 66.0), (18.17, 75.0), (18.17, 93.0)],
                 [(59.6, 52.6), (58.4, 66.0), (52.46, 75.0), (52.46, 93.0)],
                 [(29.6, 84.0), (29.6, 93.0)], [(41.03, 84.0), (41.03, 93.0)]):
        s.append(line(path, LINE, 0.35, "0.1 1.0"))
    s.append(f'<rect x="47.6" y="102.3" width="21.4" height="14.8" rx="1" '
             f'fill="#6b6860"/>')
    for x, y in LEDS:
        s.append(circle(x, y, 1.1, "#ffffff", "#9c978b"))
    for name, (x, y, r) in KNOBS.items():
        on = name in active
        s.append(circle(x, y, r, accent if on else KNOB,
                        "none" if on else "#b3aea1"))
        px, py = polar(x, y, r * 0.92, pointers.get(name, 0.5))
        qx, qy = polar(x, y, r * 0.3, pointers.get(name, 0.5))
        s.append(line([(qx, qy), (px, py)], "#ffffff" if on else "#8b867a",
                      0.7 if r > 5 else 0.5))
    for name, (x, y, r) in BUTTONS.items():
        on = name in active or name == hold
        s.append(circle(x, y, r, accent if on else "#ffffff",
                        accent if on else "#9c978b", 0.35))
        s.append(circle(x, y, r * 0.62, "none", "#ffffff" if on else LINE))
    for name, (x, y) in JACKS.items():
        on = name in jacks
        s.append(circle(x, y, 3.0, "#ffffff", accent if on else "#9c978b",
                        0.7 if on else 0.35))
        s.append(circle(x, y, 1.5, accent if on else "#57544c"))
    for x, y, t, size in (
            (8.65, 24.9, "FREEZE", 2.5), (61.99, 24.9, "SEED", 2.5),
            (35.32, 38.2, "DENSITY", 2.6), (11.5, 51.6, "TIME", 2.6),
            (59.6, 51.6, "PITCH", 2.6), (24.2, 71.6, "SIZE", 2.6),
            (46.43, 71.6, "SHAPE", 2.6), (6.74, 55.9, "FEEDBACK", 1.9),
            (63.9, 55.9, "DRY/WET", 1.9), (63.9, 72.9, "REVERB", 1.9),
            (6.74, 73.3, "ASSIGN", 1.9), (6.0, 105.4, "IN L", 2.2),
            (18.9, 105.4, "IN R", 2.2), (29.6, 105.4, "FREEZE", 2.2),
            (41.03, 105.4, "SEED", 2.2)):
        s.append(text(x, y, t, size))
    s.append(text(39.9 if hold else 39.0, 45.8, "MEDIA", 1.9, anchor="start"))
    for i, t in enumerate(("ASSIGN", "TIME", "SIZE", "SHAPE", "PITCH",
                           "DENSITY")):
        s.append(text(JACK_X[i], 101.6, t, 1.7, SOFT))
    s.append(text(52.46, 105.9, "OUT L", 2.2, "#ffffff"))
    s.append(text(63.9, 105.9, "OUT R", 2.2, "#ffffff"))
    if hold:
        x, y, r = BUTTONS[hold]
        s.append(circle(x, y, r + 1.2, "none", accent, 0.5))
        s.append(f'<rect x="{x - 4.2}" y="{y + 4.4}" width="8.4" height="3.6" '
                 f'rx="1.8" fill="{accent}"/>')
        s.append(text(x, y + 7.0, "HOLD", 2.3, "#ffffff"))
    return "".join(s)


class Diagram:
    """The panel in the middle, with notes on both sides."""

    def __init__(self, accent, height=PANEL_H + 1.5, panel_y=0.2):
        self.accent = accent
        self.height = height
        self.panel_y = panel_y
        self.svg = []
        self.notes = []

    def note(self, side, path, y, title, body, knob="", stops=None, tag=None):
        """path: leader from the control to the edge, in panel coordinates."""
        c = self.accent
        points = [(PANEL_X + px, self.panel_y + py) for px, py in path]
        exit_y = points[-1][1]
        if side == "left":
            points += [(PANEL_X - 0.8, exit_y), (COLUMN, y), (0.0, y)]
            x, w = 0.0, COLUMN
        else:
            points += [(PANEL_X + PANEL_W + 0.8, exit_y),
                       (WIDTH - COLUMN, y), (WIDTH, y)]
            # Clear of the leader, which arrives at the left end of the rule.
            x, w = WIDTH - COLUMN + 1.8, COLUMN - 1.8
        self.svg.append(line(points, "#ffffff", 0.9))
        self.svg.append(line(points, c, 0.35))
        self.svg.append(circle(points[0][0], points[0][1], 0.6, c))
        extra = ""
        if stops:
            cells = "".join(
                f'<td style="text-align:{a}">{t}</td>'
                for a, t in zip(("left", "center", "right"), stops))
            marks = "".join(circle(mx, 0.8, 0.8, c)
                            for mx in (0.8, w / 2, w - 0.8))
            extra = (f'<svg class="track" width="{w}mm" height="1.6mm" '
                     f'viewBox="0 0 {w} 1.6">'
                     f'{line([(0.8, 0.8), (w - 0.8, 0.8)], LINE, 0.35)}{marks}'
                     f'</svg><table class="stops"><tr>{cells}</tr></table>')
        if tag:
            tag = f'<span class="tag" style="background:{c}">{tag}</span>'
        self.notes.append(
            f'<div class="note" style="left:{x}mm;top:{y + 0.9}mm;'
            f'width:{w}mm"><div class="knob">{knob}{tag or ""}</div>'
            f'<div class="title" style="color:{c}">{title}</div>{extra}'
            f'<div class="body">{body}</div></div>')

    def html(self, panel_svg):
        return (
            f'<div class="diagram" style="height:{self.height}mm">'
            f'<svg xmlns="http://www.w3.org/2000/svg" width="{WIDTH}mm" '
            f'height="{self.height}mm" viewBox="0 0 {WIDTH} {self.height}">'
            f'<g transform="translate({PANEL_X} {self.panel_y})">{panel_svg}</g>'
            f'{"".join(self.svg)}</svg>{"".join(self.notes)}</div>')


def reverb_diagram():
    d = Diagram(RED)
    d.note("left", [(29.8, 18.8), (25.5, 10.0), (0, 10.0)], 1.0, "Diffusion",
           "To the right, attacks blur into a swell and the early reflections "
           "fade out.", "DENSITY", ("Echoes", "Smooth", "Swell"))
    d.note("left", [(3.9, 38.38), (0, 38.38)], 38.58, "Decay",
           "Times for the hall. The room rings for about a third as long, the "
           "spring for almost as long.",
           "TIME", ("0.3 s", "3.3 s", "36 s"))
    d.note("left", [(18.9, 63.4), (15.0, 66.0), (0, 66.0)], 77.0, "Size",
           "Compared with the character&rsquo;s own size, which is at three "
           "quarters of the knob. Turning it bends the pitch of a ringing "
           "tail, like a tape changing speed.",
           "SIZE", ("&times;0.25", "&times;0.63", "&times;1.6"))
    d.note("right", [(65.6, 34.3), (68.5, 30.0), (PANEL_W, 30.0)], 1.0, "Tone",
           "A low-pass, from 2 kHz up. Also sets how much faster the highs die "
           "away than the lows.",
           "PITCH", ("Dark", "6 kHz", "Bright"))
    d.note("right", [(51.7, 63.4), (55.6, 66.0), (PANEL_W, 66.0)], 34.0,
           "Character",
           "Blends all the way. A small flat spot at each of the three makes "
           "it easy to find.",
           "SHAPE", ("Room", "Hall", "Spring"))
    d.note("right", [(67.2, 76.8), (PANEL_W, 76.8)], 67.0, "Ducking",
           "The tail dips while the input is loud, and comes back when it gets "
           "quiet.<br/>Without MEDIA, this knob is the reverb amount.",
           "REVERB", ("Off", "&minus;12 dB", "&minus;24 dB"))
    d.note("right", [(52.46, 83.9), (52.46, 90.2), (PANEL_W, 90.2)], 104.0,
           "Scale of the random pitches",
           "Not the reverb: keeps the grains in tune. Six choices, from off to "
           "major.", "PITCH ATTENUVERTER")
    return d.html(panel(
        {"DENSITY", "TIME", "PITCH", "SIZE", "SHAPE", "REVERB", "PITCH CV"},
        RED, hold="MEDIA"))


def grains_diagram():
    d = Diagram(GOLD, height=147.0, panel_y=9.0)
    d.note("left", [(29.8, 18.8), (25.5, 10.0), (0, 10.0)], 0.5,
           "How many grains",
           "No grains at noon. To the left a steady rhythm, to the right a "
           "random one. 32 play at once, and dense clouds with a slow attack "
           "stay loud.", "DENSITY", tag="Changed")
    d.note("left", [(4.9, 17.74), (0, 17.74)], 29.5, "Stop recording",
           "The grains keep playing what is in the buffer.", "FREEZE")
    d.note("left", [(3.9, 38.38), (0, 38.38)], 49.5, "Where they start",
           "Fully left: what just came in. Fully right: the oldest sound in "
           "the buffer.", "TIME")
    d.note("left", [(3.4, 60.6), (0, 60.6)], 70.0, "Feedback",
           "How much of the output is recorded again.", "FEEDBACK")
    d.note("left", [(18.9, 63.4), (15.0, 66.0), (0, 66.0)], 90.0, "How long",
           "Shortest (8 ms) between 10 and 11 o&rsquo;clock. Backwards to its "
           "left, forwards to its right, up to 4 s. Hold it fully right for "
           "1.5 s: delay mode.", "SIZE")
    d.note("left", [(4.2, 76.8), (0, 76.8)], 118.5, "CV for the mix knobs",
           "The ASSIGN jack moves FEEDBACK, DRY/WET or REVERB: press for the "
           "next one. Hold and turn one to set its own amount.", "ASSIGN")

    d.note("right", [(65.8, 17.74), (PANEL_W, 17.74)], 0.5,
           "Play grains by hand",
           "Tap it. Hold it for 4 s and the grains run on their own again.",
           "SEED")
    d.note("right", [(66.7, 38.38), (PANEL_W, 38.38)], 20.5, "Pitch",
           "Two octaves each way, with soft stops at 0, 1, 3, 4, 7, 12 and 24 "
           "semitones.", "PITCH")
    d.note("right", [(67.2, 60.6), (PANEL_W, 60.6)], 44.5, "Input or grains",
           "Left: only the input. Right: only the grains.", "DRY/WET")
    d.note("right", [(51.7, 63.4), (55.6, 66.0), (PANEL_W, 66.0)], 64.5,
           "Envelope of each grain",
           "From left to right: square, sharp attack, bell, slow attack.",
           "SHAPE")
    d.note("right", [(67.2, 76.8), (PANEL_W, 76.8)], 84.5, "Reverb amount",
           "Everything else is under MEDIA. Fully left switches it off.",
           "REVERB", tag="Changed")
    d.note("right", [(52.46, 83.9), (52.46, 90.2), (PANEL_W, 90.2)], 104.5,
           "Randomness and CV",
           "No cable: how random the knob above is. Right spreads evenly, left "
           "stays near the knob.<br/>Cable in: right is the CV amount, left "
           "lets the CV set the randomness.<br/>Random pitches can stay in "
           "tune.", "THE FOUR ATTENUVERTERS", tag="Changed")
    return d.html(panel(
        {"DENSITY", "TIME", "PITCH", "SIZE", "SHAPE", "FEEDBACK", "DRY/WET",
         "REVERB", "PITCH CV", "TIME CV", "SIZE CV", "SHAPE CV", "FREEZE",
         "SEED", "ASSIGN"}, GOLD, pointers={"DENSITY": 0.75, "SIZE": 0.65}))


def delay_diagram():
    d = Diagram(TEAL)
    d.note("left", [(29.8, 18.8), (25.5, 10.0), (0, 10.0)], 1.0, "Pattern",
           "Five zones, from left to right: single, ping-pong, dotted, "
           "triplet, four taps.", "DENSITY", tag="Changed")
    d.note("left", [(4.9, 17.74), (0, 17.74)], 25.0, "Loop a slice",
           "The slice is as long as the delay time. DENSITY picks which one.",
           "FREEZE")
    d.note("left", [(3.9, 38.38), (0, 38.38)], 45.0, "Delay time",
           "5 ms to 2.5 s, then up to the whole buffer. With a clock: a "
           "fraction or multiple of it, 1:1 at noon. Turning it crossfades, "
           "with no pitch bend.", "TIME", tag="Changed")
    d.note("left", [(3.4, 60.6), (0, 60.6)], 72.5, "Repeats",
           "How many you hear.", "FEEDBACK")
    d.note("left", [(29.6, 83.9), (29.6, 90.2), (0, 90.2)], 89.0,
           "Filter",
           "Low-pass to the left, high-pass to the right. It sits in the "
           "feedback too, so every repeat gets darker or thinner.",
           "SIZE ATTENUVERTER", tag="Changed")

    d.note("right", [(65.8, 17.74), (PANEL_W, 17.74)], 1.0, "Tap tempo",
           "Tap in time. The light flashes on every repeat. Hold it for 4 s "
           "and TIME runs free again.", "SEED", tag="Changed")
    d.note("right", [(66.7, 38.38), (PANEL_W, 38.38)], 29.0,
           "Pitch of the repeats",
           "Up to two octaves up or down.", "PITCH")
    d.note("right", [(28.4, 56.4), (31.4, 53.4), (PANEL_W, 53.4)], 49.0,
           "In and out of delay mode",
           "Hold it fully right for 1.5 s. Turn it back to return to the "
           "grains.", "SIZE")
    d.note("right", [(51.7, 63.4), (55.6, 66.0), (PANEL_W, 66.0)], 69.5,
           "Envelope of the repeats",
           "Fully left: none, a plain delay.", "SHAPE")
    d.note("right", [(43.5, 113.0), (47.0, 119.6), (PANEL_W, 119.6)], 90.0,
           "Clock",
           "Patch one here and the delay follows it. TIME then picks the "
           "ratio.", "SEED INPUT")
    return d.html(panel(
        {"DENSITY", "TIME", "PITCH", "SIZE", "SHAPE", "FEEDBACK", "SIZE CV",
         "FREEZE", "SEED"}, TEAL, pointers={"SIZE": 1.0, "SHAPE": 0.0,
                                             "DENSITY": 0.3},
        jacks={"SEED IN"}))


def decay_table():
    """Decay times at five positions of the knob, from morph_reverb.h."""
    scales = (("Room", 0.35), ("Hall", 1.0), ("Spring", 0.9))
    positions = (0.0, 0.25, 0.5, 0.75, 1.0)

    def show(t):
        return f"{t:.1f} s" if t < 9.95 else f"{t:.0f} s"

    head = ""
    for p in positions:
        x, y = polar(4, 4, 3.0, p)
        head += (f'<th><svg width="8mm" height="8mm" viewBox="0 0 8 8">'
                 f'{circle(4, 4, 3.2, RED)}{line([(4, 4), (x, y)], "#ffffff", 0.6)}'
                 f'</svg></th>')
    rows = ""
    for name, scale in scales:
        cells = "".join(
            f"<td>{show(0.3 * 2 ** (6.907 * p) * scale)}</td>"
            for p in positions)
        rows += f"<tr><th class='row'>{name}</th>{cells}</tr>"
    return (f'<table class="grid center"><tr><th class="row">TIME at</th>'
            f'{head}</tr>{rows}</table>')


SCALES = (
    ("Off", "Light off", None, range(12)),
    ("Octaves", "Blue", "#0000ff", (0,)),
    ("Octaves, fifths", "Light blue", "#00c0ff", (0, 7)),
    ("Minor pentatonic", "Green", "#00d000", (0, 3, 5, 7, 10)),
    ("Minor", "Pink", "#ff00a0", (0, 2, 3, 5, 7, 8, 10)),
    ("Major", "Orange", "#ffa000", (0, 2, 4, 5, 7, 9, 11)),
)


def keyboard(notes, color):
    white = (0, 2, 4, 5, 7, 9, 11)
    black = {1: 0, 3: 1, 6: 3, 8: 4, 10: 5}
    w = 3.7
    s = []
    for i, n in enumerate(white):
        s.append(f'<rect x="{0.2 + i * w:.2f}" y="0.2" width="{w}" height="12" '
                 f'fill="#ffffff" stroke="#8b867a" stroke-width="0.25"/>')
    for n, i in black.items():
        s.append(f'<rect x="{0.2 + (i + 1) * w - 1.15:.2f}" y="0.2" width="2.3"'
                 f' height="7.2" fill="#57544c"/>')
    for n in notes:
        if n in white:
            x, y = 0.2 + (white.index(n) + 0.5) * w, 9.8
        else:
            x, y = 0.2 + (black[n] + 1) * w, 5.4
        s.append(circle(x, y, 0.95, color, "#ffffff", 0.2))
    return (f'<svg width="26.3mm" height="12.4mm" viewBox="0 0 26.3 12.4">'
            f'{"".join(s)}</svg>')


def scales():
    cells = ""
    for i, (name, light, color, notes) in enumerate(SCALES):
        dot = circle(1.5, 1.5, 1.3, color or "#ffffff", "#8b867a", 0.2)
        cells += (
            f'<td><div class="scale">{name}</div>'
            f'{keyboard(notes, color or "#b3aea1")}'
            f'<div class="light"><svg width="3mm" height="3mm" '
            f'viewBox="0 0 3 3">{dot}</svg> '
            f'{light}</div></td>')
    return f'<table class="scales"><tr>{cells}</tr></table>'


def patterns():
    """The taps of each pattern, from delay_controller.cc, at 60% feedback."""
    fb = 0.6
    data = (
        ("Single", [(1, 1, 0, True)]),
        ("Ping-pong", None),
        ("Dotted", [(1, 1, 0, True), (0.75, 0.7, -0.5, False)]),
        ("Triplet", [(1, 1, 0, True), (1 / 3, 0.55, -0.5, False),
                     (2 / 3, 0.7, 0.5, False)]),
        ("Four taps", [(1, 1, 0, True), (0.25, 0.45, -0.6, False),
                       (0.5, 0.6, 0.6, False), (0.75, 0.75, -0.3, False)]),
    )
    x0, step, row = 27.0, 19.0, 11.4
    s = []
    h = row * len(data) + 7.0
    for n in range(5):
        s.append(line([(x0 + n * step, 4.6), (x0 + n * step, h - 1.0)], LINE,
                      0.2, "0.8 0.8"))
        s.append(text(x0 + n * step, 3.2, "Input" if n == 0 else f"{n}&times;",
                      2.5, SOFT, family="Avenir Next", weight="500"))
    for i, (name, taps) in enumerate(data):
        y = 4.6 + row * (i + 0.5)
        s.append(text(0, y + 0.9, name, 3.0, INK, "start"))
        s.append(text(x0 - 3.2, y - 1.7, "L", 2.0, SOFT))
        s.append(text(x0 - 3.2, y + 3.2, "R", 2.0, SOFT))
        s.append(line([(x0, y), (x0 + 4.3 * step, y)], "#8b867a", 0.2))
        s.append(circle(x0, y, 0.9, INK))
        events = []
        if taps is None:
            events = [(n, fb ** (n - 1), -1 if n % 2 else 1, True)
                      for n in range(1, 5)]
        else:
            for ratio, gain, pan, main in taps:
                for n in range(4):
                    events.append((n + ratio, gain * fb ** n, pan, main))
        for t, gain, pan, main in sorted(events):
            if t > 4.2:
                continue
            left = gain * min(1.0, 1.0 - pan)
            right = gain * min(1.0, 1.0 + pan)
            x = x0 + t * step
            width = 1.7 if main else 1.1
            s.append(f'<rect x="{x - width / 2:.2f}" y="{y - 4.6 * left:.2f}" '
                     f'width="{width}" height="{4.6 * (left + right):.2f}" '
                     f'fill="{TEAL if main else "#7fc4c1"}"/>')
    w = x0 + 4.4 * step
    return (f'<svg width="{w}mm" height="{h}mm" viewBox="0 0 {w} {h}">'
            f'{"".join(s)}</svg>')


def time_dial():
    ratios = ("1/8", "1/6", "1/4", "1/3", "1/2", "2/3", "3/4", "1", "4/3",
              "3/2", "2", "3", "4", "6", "8")
    times = ((0.0, "5 ms"), (0.25, "30 ms"), (0.5, "0.2 s"), (0.75, "1.2 s"),
             (0.85, "2.5 s"), (1.0, "all"))
    x, y = 35.0, 32.5
    s = [arc(x, y, 22.6, 0, 1, "#d5ebea", 6.4)]
    for i, t in enumerate(ratios):
        px, py = polar(x, y, 22.6, (i + 0.5) / 15)
        s.append(text(px, py + 1.0, t, 3.4 if t == "1" else 2.8, TEAL))
        if i:
            a, b = polar(x, y, 19.4, i / 15), polar(x, y, 25.8, i / 15)
            s.append(line([a, b], "#ffffff", 0.35))
    s.append(circle(x, y, 9.0, TEAL))
    s.append(line([polar(x, y, 3.0, 0.5), polar(x, y, 8.3, 0.5)], "#ffffff",
                  0.9))
    for p, t in times:
        s.append(line([polar(x, y, 9.8, p), polar(x, y, 11.3, p)], INK, 0.3))
        px, py = polar(x, y, 15.4, p)
        s.append(text(px, py + 0.8, t, 2.3, INK, family="Avenir Next",
                      weight="600"))
    for i, t in enumerate(("Outside: ratio to the clock.",
                           "Inside: time without a clock (all: the whole "
                           "buffer).")):
        s.append(text(x, y + 25.0 + 3.6 * i, t, 2.5, SOFT,
                      family="Avenir Next", weight="500"))
    return ('<svg width="70mm" height="63mm" viewBox="0 0 70 63">'
            f'{"".join(s)}</svg>')


def dot(color):
    return ('<svg width="3.2mm" height="3.2mm" viewBox="0 0 3.2 3.2">'
            f'{circle(1.6, 1.6, 1.4, color, "#8b867a", 0.2)}</svg>')


CSS = f"""
@page {{ size: 210mm 297mm; margin: 11mm 12mm 12mm 12mm;
  @bottom-left {{ content: "Beads with a morphing reverb"; font: 500 7.5pt
    "Avenir Next"; color: {SOFT}; }}
  @bottom-right {{ content: counter(page) " / " counter(pages);
    font: 500 7.5pt "Avenir Next"; color: {SOFT}; }} }}
* {{ box-sizing: border-box; }}
body {{ margin: 0; font: 500 8.6pt/1.38 "Avenir Next"; color: {INK}; }}
section {{ break-after: page; }}
section:last-child {{ break-after: auto; }}
h1 {{ font: bold 21pt/1.1 "DIN Alternate"; margin: 0 0 1.2mm; }}
h2 {{ font: bold 12.5pt/1.2 "DIN Alternate"; margin: 0 0 1.4mm; }}
p {{ margin: 0 0 1.6mm; }}
.lead {{ font-size: 9.6pt; margin: 0 0 4.5mm; max-width: 165mm; }}
.diagram {{ position: relative; width: {WIDTH}mm; }}
.diagram > svg {{ position: absolute; left: 0; top: 0; }}
.note {{ position: absolute; }}
.knob {{ font: bold 7.6pt/1.3 "DIN Alternate"; color: {SOFT};
  letter-spacing: .03em; }}
.title {{ font: bold 11.5pt/1.2 "DIN Alternate"; margin-bottom: .5mm; }}
.body {{ font-size: 8.3pt; line-height: 1.34; }}
.tag {{ color: #fff; font: bold 6.6pt/1 "DIN Alternate"; padding: .6mm 1.4mm;
  border-radius: 1.6mm; margin-left: 1.6mm; }}
.track {{ display: block; margin: 1mm 0 .4mm; }}
.stops {{ width: 100%; border-collapse: collapse; margin-bottom: .8mm;
  table-layout: fixed; }}
.stops td {{ padding: 0; font: bold 8.6pt/1.2 "DIN Alternate"; }}
.columns {{ display: flex; gap: 8mm; margin-top: 6mm; }}
.columns > div {{ flex: 1; }}
.grid {{ border-collapse: collapse; width: 100%; }}
.grid th, .grid td {{ border-bottom: .2mm solid {LINE}; padding: 1.1mm 3mm
  1.1mm 0; text-align: left; vertical-align: top; }}
.grid th {{ white-space: nowrap; }}
.grid th {{ font: bold 9pt/1.35 "DIN Alternate"; }}
.grid.center td, .grid.center th {{ text-align: center; padding: .9mm 0;
  vertical-align: middle; }}
.grid.center .row {{ text-align: left; }}
.scales {{ width: 100%; border-collapse: collapse; table-layout: fixed; }}
.scales td {{ padding: 0; vertical-align: top; }}
.scale {{ font: bold 9pt/1.3 "DIN Alternate"; margin-bottom: .8mm; }}
.light {{ font-size: 7.8pt; margin-top: .6mm; }}
.light svg, .grid td svg {{ vertical-align: -0.5mm; }}
.meter {{ height: 2.6mm; border-radius: 1.3mm; margin: .6mm 0 1.6mm;
  background: linear-gradient(to right, #001a00, #00ff00 25%, #ffff00 50%,
  #ff0000); }}
ul {{ margin: 0; padding-left: 3.6mm; }}
li {{ margin-bottom: 1.1mm; }}
.credit {{ color: {SOFT}; font-size: 7.6pt; margin-top: 5mm; }}
"""


def reverb_page():
    return f"""<section>
<h1>Reverb: hold MEDIA and turn a knob</h1>
<p class="lead">REVERB alone sets the amount. With MEDIA held, the red knobs set
the rest.</p>
{reverb_diagram()}
<div class="columns">
<div><h2>The three characters</h2>
<table class="grid">
<tr><th>Room</th><td>Strong early reflections, almost no pre-delay, short
tail.</td></tr>
<tr><th>Hall</th><td>28 ms of pre-delay at its own size, softer early
reflections, a slow drift in the tail.</td></tr>
<tr><th>Spring</th><td>Chirps on attacks. Thin and dark, with a faster wobble
and no early reflections.</td></tr>
</table>
<h2 style="margin-top:4mm">How long it rings</h2>
{decay_table()}</div>
<div><h2>While you edit</h2>
<p>The MEDIA light shows the value, from low to high:</p>
<div class="meter"></div>
<ul>
<li>Let go of MEDIA to save.</li>
<li>The knob you turned stays frozen for its normal job, so the patch
doesn&rsquo;t jump. The MEDIA light pulses, faster when more knobs are frozen.</li>
<li>Turn the knob back through its old position. The light flashes white and
the knob works normally again.</li>
<li>Pressing MEDIA without turning anything changes the quality instead.</li>
<li>It starts as a hall with 3.3 s of decay and no ducking.</li>
</ul></div>
</div>
</section>"""


def grains_page():
    return f"""<section>
<h1>Grains</h1>
<p class="lead">Beads as you know it. <span class="tag" style="background:{GOLD};
margin-left:0">Changed</span> marks what differs from the original firmware.</p>
{grains_diagram()}
<div style="margin-top:6mm"><h2>Random pitches in tune</h2>
<p>Hold MEDIA and turn the PITCH attenuverter. The six choices are spread evenly
from left to right, drawn here with C as the root.</p>
{scales()}
</div>
<div class="columns" style="margin-top:3.5mm"><div><ul>
<li>The PITCH knob is the root, and still moves freely.</li>
<li>Then turn the attenuverter on its own: the further from noon, the more notes
come in, up to two octaves away.</li>
</ul></div><div><ul>
<li>With a cable in PITCH, only the left half of the attenuverter is random, and
so only there do notes snap.</li>
<li>The choice is saved. It does nothing in delay mode.</li>
</ul></div></div>
</section>"""


def delay_page():
    return f"""<section>
<h1>Delay mode: SIZE fully right</h1>
<p class="lead">Hold it there for a second and a half. DRY/WET, REVERB and ASSIGN
work as they do with the grains.</p>
{delay_diagram()}
<div class="columns">
<div style="flex:0 0 108mm"><h2>Patterns</h2>
{patterns()}
<p style="margin-top:1mm">In multiples of the delay time. Only the dark taps feed
back; the light ones play once per repeat, a little to one side.</p></div>
<div><h2>TIME</h2>
{time_dial()}</div>
</div>
</section>"""


def reference_page():
    qualities = (
        ("#f4f4f8", "White", "Clean, 48 kHz", "4 s", "8 s", "Full"),
        ("#00e0b0", "Turquoise", "32 kHz, 12-bit", "8 s", "16 s", "Lighter"),
        ("#ff9000", "Orange", "Tape", "11 s", "21 s", "Lighter"),
        ("#a00040", "Red", "Lo-fi tape", "16 s", "32 s", "Lighter"),
    )
    rows = "".join(
        f"<tr><td>{dot(c)} {n}</td><td>{q}</td><td>{s}</td><td>{m}</td>"
        f"<td>{r}</td></tr>" for c, n, q, s, m, r in qualities)
    return f"""<section>
<h1>Buttons, lights and updates</h1>
<div class="columns" style="margin-top:5mm">
<div><h2>Buttons</h2>
<table class="grid">
<tr><th>MEDIA</th><td>Press: next quality.<br/>Hold and turn a knob: reverb, or
scale of the random pitches.<br/>Hold and turn FEEDBACK: input gain by hand.<br/>
Hold for 1.5 s without turning: automatic input gain.</td></tr>
<tr><th>SEED</th><td>Tap: play grains, or tap the delay&rsquo;s tempo.<br/>Hold
for 4 s, or hold it and press FREEZE: run on its own.</td></tr>
<tr><th>ASSIGN</th><td>Press: the ASSIGN jack moves the next of FEEDBACK, DRY/WET
and REVERB.<br/>Hold and turn one of them: its own CV amount.</td></tr>
<tr><th>ASSIGN + SEED</th><td>OUT R becomes a trigger for every grain or
repeat, and OUT L carries both sides. Same again to go back.</td></tr>
<tr><th>ASSIGN + FREEZE</th><td>Saving of the frozen buffer on or
off.</td></tr>
<tr><th>ASSIGN + MEDIA</th><td><b>Avoid on stage:</b> starts the
calibration.</td></tr>
</table>
<p style="margin-top:1.4mm">With a +, hold the first button and press the
second.</p></div>
<div><h2>MEDIA light</h2>
<table class="grid">
<tr><th>Steady</th><td>The quality, in the colours below.</td></tr>
<tr><th>Green to red</th><td>The value you are setting with MEDIA held.</td></tr>
<tr><th>Pulsing</th><td>One or more knobs are frozen after an edit.</td></tr>
<tr><th>White flash</th><td>A knob is back at its old position and works
again.</td></tr>
</table>
<h2 style="margin-top:4.5mm">SEED light</h2>
<table class="grid">
<tr><th>Breathing</th><td>Grains run on their own.</td></tr>
<tr><th>Flashing</th><td>Delay mode: one flash per repeat.</td></tr>
<tr><th>Dim between</th><td>Delay mode: TIME runs free, no clock or
taps.</td></tr>
</table></div>
</div>
<div style="margin-top:7mm"><h2>Qualities</h2>
<table class="grid">
<tr><th>MEDIA light</th><th>Sound</th><th>Buffer, stereo</th><th>Buffer,
mono</th><th>Reverb</th></tr>
{rows}
</table>
<p style="margin-top:1.6mm">In the order you get by pressing MEDIA. All four play
32 grains. The lighter reverb has the same settings and decay times, with fewer
reflections and less top end.</p></div>
<div class="columns" style="margin-top:7mm">
<div><h2>Installing by audio</h2>
<ol style="margin:0;padding-left:4.5mm">
<li>Patch the computer into IN L and turn TIME fully left.</li>
<li>Hold FREEZE and power on. FREEZE and SEED blink in turn. Don&rsquo;t hold
ASSIGN as well: that erases the firmware.</li>
<li>Mute notifications and play the .wav file, about 2 min 35 s.</li>
<li>Aim for a yellow or orange MEDIA light. If it stays dim green, turn TIME
up.</li>
<li>The module restarts by itself. If all the lights blink slowly, press FREEZE
and play the file from the start.</li>
</ol></div>
<div><h2>Good to know</h2>
<ul>
<li>Calibration, settings and the saved buffer survive an update.</li>
<li>To go back to the original firmware, play beads_stock.wav from the release
page in the same way.</li>
<li>The built-in synth, which played when nothing was patched into the inputs, was
removed to make room for the reverb.</li>
<li>Test builds with &ldquo;meter&rdquo; in their name use the ASSIGN lights for
the processor load. Perform with one that doesn&rsquo;t.</li>
</ul></div>
</div>
<p class="credit">This guide describes the source code as of 27 December 2026,
which is newer than the version 2 release. Files and source:
github.com/naturarum/eurorack. Beads was designed by &Eacute;milie Gillet, and the
panel drawings follow the layout of the original hardware files (cc-by-sa 3.0).
Unofficial firmware, not affiliated with or endorsed by Mutable
Instruments.</p>
</section>"""


def main():
    from weasyprint import HTML

    def page(body, css=CSS):
        return HTML(string=f'<html lang="en"><head><title>Beads with a morphing '
                    f'reverb: panel guide</title><style>{css}</style></head>'
                    f'<body>{body}</body></html>')

    page(reverb_page() + grains_page() + delay_page() + reference_page()
         ).write_pdf(os.path.join(HERE, "beads_manual.pdf"))

    margin = 4.0
    for name, diagram, height in (
            ("reverb", reverb_diagram(), PANEL_H + 1.5),
            ("grains", grains_diagram(), 147.0),
            ("delay", delay_diagram(), PANEL_H + 1.5)):
        size = f"{WIDTH + 2 * margin}mm {height + 2 * margin}mm"
        css = CSS + (f"@page {{ size: {size}; margin: {margin}mm; "
                     "background: #fff; @bottom-left { content: none } "
                     "@bottom-right { content: none } }")
        with tempfile.TemporaryDirectory() as directory:
            pdf = os.path.join(directory, name + ".pdf")
            page(diagram, css).write_pdf(pdf)
            subprocess.run(
                ["sips", "-s", "format", "png", "-Z", "1760", pdf, "--out",
                 os.path.join(HERE, name + ".png")],
                check=True, stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    sys.exit(main())
