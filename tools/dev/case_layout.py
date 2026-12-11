#!/usr/bin/env python3
"""Draws the case's layout of hardware/case.md: two pictures, in English and
in Italian, in hardware/img/.

    tools/dev/case_layout.py            writes the pictures
    tools/dev/case_layout.py --check    fails if the ones in the repo are not
                                        the ones this script draws

    case         the outside (front and the two ends), a section along the
                 length and two across
    case-inside  what is inside, in three layers seen from the front

The sizes are written here once, in millimetres: the parts' own at the top,
then where each one sits. Change them here and run the script again, so that
the two languages never drift apart. A number followed by * is not measured
yet, and a dashed outline is a part whose size is not known for sure. Printed
at 100% the pictures are life-size, apart from the two enlarged sections: the
50 mm bar on each says whether the printer kept the scale. Standard library
only.
"""
import html
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "hardware" / "img"

# ---- the parts, in millimetres ----------------------------------------
# Display, lcdwiki MSP1803: the maker's drawing and the panel's specification.
DISP_W, DISP_L = 34.5, 58.0
DISP_T = 1.6                        # the board's thickness: not measured
HOLE_D, HOLE_IN = 3.2, 3.0          # four holes, this far in from the edges
HEADER_IN = 2.5                     # J2's pads from the short edge
PANEL_W, PANEL_L, PANEL_T = 34.7, 46.7, 2.4
ACTIVE_W, ACTIVE_L = 28.03, 35.04   # the picture
ACTIVE_IN = 3.0                     # from the panel's end away from the flat cable
# Board, YD-ESP32-S3: measured, without its pins.
BOARD_W, BOARD_L, BOARD_L_ANTENNA, BOARD_T = 27.94, 57.15, 63.39, 4.8
BOARD_ROWS, BOARD_PINS, PITCH = 25.4, 22, 2.54
MODULE_W, MODULE_L = 18.0, 25.5     # ESP32-S3-WROOM-1, from its datasheet
# Battery, Akyga AKY0638: the largest sizes on the maker's product card.
CELL_W, CELL_L, CELL_T = 35.0, 50.5, 6.5
PACK_L = 52.5                       # with the protection circuit at one end
# Charger, a TP4056 module with USB-C: what the shops give, not measured.
CHARGER_W, CHARGER_L, CHARGER_T = 17.3, 28.0, 4.9
USB_W, USB_H = 9.0, 3.4             # the opening for a USB-C socket
# The adapter a microSD is sold with: the size of an SD card.
SD_W, SD_L, SD_T = 24.0, 32.0, 2.1
# Keys: 6 mm tactile switches. Their height is not measured.
KEY, KEY_T, KEY_CAP = 6.0, 3.5, 7.0
# Speaker and amplifier: optional, none chosen yet.
SPEAKER_D, SPEAKER_T = 23.0, 5.0
AMP_W, AMP_L, AMP_T = 17.8, 19.4, 3.0
# The switch and regulator circuit: built, not measured. The room kept for it.
POWER_W, POWER_L, POWER_T = 15.7, 28.0, 4.0

# ---- the case ---------------------------------------------------------
WALL = 1.6      # every wall
PLAY = 0.5      # between a part and a wall
CASE_W = CELL_W + 2 * PLAY + 2 * WALL
CASE_L = 99.0
WIRES = 1.5     # between the display's board and the ESP32's
SHEET = 0.5     # insulation between the ESP32's board and the battery
SWELL = 0.5     # room for the battery
KEY_PITCH = 11.0

# Depths, from the outside of the front: where each layer starts.
Z_PANEL = WALL
Z_DISP = Z_PANEL + PANEL_T
Z_BOARD = Z_DISP + DISP_T + WIRES
Z_CELL = Z_BOARD + BOARD_T + SHEET
CASE_T = Z_CELL + CELL_T + SWELL + WALL
Z_BACK = CASE_T - WALL
# In the bottom end: the speaker, the charger, the amplifier beside the power
# circuit, and the card's adapter against the back.
Z_CHARGER = WALL + SPEAKER_T + 1.0
Z_SD = Z_BACK - SD_T
Z_POWER = Z_SD - 0.3 - POWER_T
Z_AMP = Z_POWER + (POWER_T - AMP_T) / 2

# Along the length, from the top end.
MID = CASE_W / 2
TOP = WALL + PLAY                   # where the display, the board and the battery start
END = CASE_L - WALL                 # the inside of the bottom wall
PANEL_Y = TOP + (DISP_L - PANEL_L) / 2    # the panel centred on its board: not measured
ACTIVE_X = MID - ACTIVE_W / 2
ACTIVE_Y = PANEL_Y + ACTIVE_IN
BOARD_END = TOP + BOARD_L
ANTENNA_END = TOP + BOARD_L_ANTENNA
CHARGER_Y = END - CHARGER_L
SPEAKER_Y = END - PLAY - SPEAKER_D / 2
KEY_Y = 69.3
SD_Y = END - PLAY - SD_W            # the adapter lies across the case
AMP_X, AMP_Y = WALL + 1.0, END - PLAY - AMP_L
POWER_X, POWER_Y = AMP_X + AMP_W + 1.0, END - PLAY - POWER_L
CUT_A, CUT_B = 45.0, SPEAKER_Y      # where the two sections across are taken

# What the pictures say in Italian; the names of the parts' pins stay as they are.
ITALIAN = {
    "Front": "Davanti",
    "Section along the length": "Sezione per il lungo",
    "front": "davanti",
    "back": "dietro",
    "Section A–A, through the display, twice the size": "Sezione A–A, attraverso il display, al doppio",
    "Section B–B, through the bottom end, twice the size": "Sezione B–B, attraverso il fondo, al doppio",
    "Bottom end": "Lato inferiore",
    "Top end": "Lato superiore",
    "the picture, 128×160": "l'immagine, 128×160",
    "speaker": "altoparlante",
    "optional": "facoltativo",
    "window": "finestra",
    "display's panel": "pannello del display",
    "display's board": "scheda del display",
    "ESP32-S3 board": "scheda ESP32-S3",
    "antenna": "antenna",
    "battery": "batteria",
    "● key": "tasto ●",
    "charger": "caricatore",
    "USB-C: charging": "USB-C: ricarica",
    "amplifier": "amplificatore",
    "microSD adapter": "adattatore microSD",
    "front wall and window": "parete davanti e finestra",
    "front wall": "parete davanti",
    "back wall": "parete dietro",
    "wires": "fili",
    "insulating sheet": "foglio isolante",
    "room for it to swell": "spazio se si gonfia",
    "speaker (optional)": "altoparlante (facoltativo)",
    "free": "libero",
    "amplifier (optional)": "amplificatore (facoltativo)",
    "switch and regulator": "interruttore e regolatore",
    "the charger's USB-C": "USB-C del caricatore",
    "the board's two USB-C sockets:": "le due prese USB-C della scheda:",
    "an opening here is still to decide": "un'apertura qui è ancora da decidere",
    "The back is a plain wall.": "Il retro è una parete liscia.",
    "Across and at the ends, the front is up.": "Di traverso e ai lati corti, il davanti è in alto.",
    "* not measured yet": "* non ancora misurato",
    "dashed: size not known for sure": "tratteggiato: misura non certa",
    "Sizes in millimetres.": "Misure in millimetri.",
    "50 mm when printed at 100%": "50 mm se stampato al 100%",
    "1 Behind the front wall": "1 Dietro la parete davanti",
    "2 The board's layer": "2 Lo strato della scheda",
    "3 Against the back wall": "3 Contro la parete dietro",
    "Display": "Display",
    "Battery": "Batteria",
    "4 holes Ø3.2,": "4 fori Ø3,2,",
    "3.0 from the edges": "a 3,0 dai bordi",
    "keys, 6 × 6": "tasti, 6 × 6",
    "keep metal": "niente metallo",
    "away from here": "in questa fascia",
    "Charger": "Caricatore",
    "ESP32-S3/board": "Scheda/ESP32-S3",
    "protection circuit": "circuito di protezione",
    "and wires": "e fili",
    "switch and": "interruttore",
    "regulator": "e regolatore",
    "microSD adapter,": "adattatore microSD,",
    "behind the other two": "dietro gli altri due",
    "All three seen from the front.": "Tutti e tre visti da davanti.",
    # what a reader without the picture is told
    "The case from outside, a section along its length and two across it, with the sizes":
        "Il contenitore da fuori, una sezione per il lungo e due di traverso, con le misure",
    "The inside of the case in three layers: the display and the keys, the ESP32 board and the charger, "
    "the battery and the card's adapter":
        "L'interno del contenitore in tre strati: il display e i tasti, la scheda ESP32 e il caricatore, "
        "la batteria e l'adattatore della scheda",
}

STYLE = """
.case{fill:#d3d9d2;stroke:#17211e;stroke-width:1.6}
.room{fill:#fbfcfa;stroke:#17211e;stroke-width:1}
.hole{fill:#fbfcfa;stroke:none}
.part{fill:#f1f4f0;stroke:#17211e;stroke-width:1.4}
.metal{fill:#c3cbc8;stroke:#17211e;stroke-width:1.2}
.glass{fill:#dcecee;stroke:#17211e;stroke-width:1.4}
.pic{fill:#b9dade;stroke:#0a6c7c;stroke-width:1.2}
.cell{fill:#f6e3dc;stroke:#17211e;stroke-width:1.4}
.maybe{fill:#f1f4f0;fill-opacity:.55;stroke:#17211e;stroke-width:1.2;stroke-dasharray:5 3}
.behind{fill:none;stroke:#5a6763;stroke-width:1.2}
.air{fill:#b23a1c;fill-opacity:.13;stroke:none}
.pad{fill:#fbfcfa;stroke:#17211e;stroke-width:.8}
.line{fill:none;stroke:#17211e;stroke-width:1.2}
.open{fill:none;stroke:#17211e;stroke-width:1.2;stroke-dasharray:5 3}
.dim{fill:none;stroke:#5a6763;stroke-width:.9}
.cut{fill:none;stroke:#b23a1c;stroke-width:1.1;stroke-dasharray:12 3 2 3}
.lead{fill:none;stroke:#5a6763;stroke-width:.8}
.dot{fill:#17211e}
.bar{fill:none;stroke:#17211e;stroke-width:2}
text{fill:#17211e;font:400 12px Helvetica,Arial,sans-serif}
.t-b{font-weight:700}
.t-h{font-weight:700;font-size:13.5px}
.t-m{fill:#5a6763}
.t-d{fill:#17211e;font-size:11.5px}
.t-red{fill:#b23a1c}
.t-teal{fill:#0a6c7c}
""".strip().replace("\n", "")

CHAR = 6.3      # a digit's width in a dimension, to know when one does not fit
SCALE = 4       # pixels to a millimetre: with the picture's width in mm, life-size


class Sheet:
    """An SVG picture that prints life-size, holding views drawn in millimetres."""

    def __init__(self, width: int, height: int, label: str, italian: bool):
        self.width, self.height, self.italian, self.parts = width, height, italian, []
        self.label = self.tr(label)

    def tr(self, text: str) -> str:
        """A sentence of the picture in its language: every one must have its Italian."""
        return ITALIAN[text] if self.italian else (ITALIAN[text] and text)

    def num(self, value: float, unsure: bool = False) -> str:
        """A size as it is written: 58.0, 27.94, with a comma in Italian."""
        text = f"{value:.2f}"
        text = text[:-1] if text.endswith("0") else text
        return (text.replace(".", ",") if self.italian else text) + ("*" if unsure else "")

    def add(self, element: str) -> None:
        self.parts.append(element)

    def text(self, x, y, text, cls="", anchor="start", turned=False):
        turn = f' transform="rotate(-90 {x:.1f} {y:.1f})"' if turned else ""
        self.add(f'<text class="{cls}" x="{x:.1f}" y="{y:.1f}" text-anchor="{anchor}"{turn}>'
                 f"{html.escape(text)}</text>")

    def scale_bar(self, x, y):
        """Fifty millimetres, to check a print against a ruler."""
        end = x + 50 * SCALE
        self.add(f'<path class="bar" d="M{x},{y - 5}V{y + 5}M{x},{y}H{end}M{end},{y - 5}V{y + 5}"/>')
        self.text(end + 10, y + 4, self.tr("50 mm when printed at 100%"), "t-m")

    def svg(self) -> str:
        return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {self.width} {self.height}" '
                f'width="{self.width / SCALE:g}mm" height="{self.height / SCALE:g}mm" role="img" '
                f'aria-label="{html.escape(self.label)}">\n'
                f"<title>{html.escape(self.label)}</title>\n<style>{STYLE}</style>\n"
                f'<rect width="{self.width}" height="{self.height}" fill="#fbfcfa"/>\n'
                + "\n".join(self.parts) + "\n</svg>\n")


class View:
    """One view on a sheet: shapes are given in millimetres from the view's
    corner, and the distances of dimensions and labels from them in pixels."""

    def __init__(self, sheet: Sheet, x: float, y: float, k: float = SCALE):
        self.s, self.x0, self.y0, self.k = sheet, x, y, k

    def px(self, x: float) -> float:
        return self.x0 + x * self.k

    def py(self, y: float) -> float:
        return self.y0 + y * self.k

    def title(self, text: str, width: float, up: float = 44) -> None:
        self.s.text(self.px(width / 2), self.y0 - up, self.s.tr(text), "t-h", "middle")

    def rect(self, x, y, w, h, cls, r=0.0):
        self.s.add(f'<rect class="{cls}" x="{self.px(x):.1f}" y="{self.py(y):.1f}" width="{w * self.k:.1f}" '
                   f'height="{h * self.k:.1f}"' + (f' rx="{r * self.k:.1f}"/>' if r else "/>"))

    def circle(self, x, y, d, cls):
        self.s.add(f'<circle class="{cls}" cx="{self.px(x):.1f}" cy="{self.py(y):.1f}" r="{d / 2 * self.k:.1f}"/>')

    def line(self, x1, y1, x2, y2, cls="line"):
        self.s.add(f'<line class="{cls}" x1="{self.px(x1):.1f}" y1="{self.py(y1):.1f}" '
                   f'x2="{self.px(x2):.1f}" y2="{self.py(y2):.1f}"/>')

    def word(self, x, y, text, cls="", anchor="middle", dx=0.0, dy=0.0, turned=False):
        """A sentence at a place given in millimetres, moved by some pixels."""
        self.s.text(self.px(x) + dx, self.py(y) + dy, self.s.tr(text), cls, anchor, turned)

    def dim_h(self, x1, x2, y, off, unsure=False, put="middle", value=None):
        """A width: from the edge at y, a line `off` pixels away (above when
        negative). `put` moves the number out of a span too short for it."""
        a, b, edge = self.px(x1), self.px(x2), self.py(y)
        at, sign = edge + off, (1 if off > 0 else -1)
        text = self.s.num(abs(x2 - x1) if value is None else value, unsure)
        self.s.add(f'<path class="dim" d="M{a:.1f},{edge + sign * 3:.1f}V{at + sign * 4:.1f}'
                   f'M{b:.1f},{edge + sign * 3:.1f}V{at + sign * 4:.1f}M{a:.1f},{at:.1f}H{b:.1f}'
                   f'M{a - 3:.1f},{at + 3:.1f}l6,-6M{b - 3:.1f},{at + 3:.1f}l6,-6"/>')
        if put == "middle" and len(text) * CHAR + 4 > b - a:
            put = "right"
        if put == "middle":
            self.s.text((a + b) / 2, at - 4, text, "t-d", "middle")
        elif put == "right":
            self.s.text(b + 6, at + 4, text, "t-d")
        else:
            self.s.text(a - 6, at + 4, text, "t-d", "end")

    def dim_v(self, y1, y2, x, off, unsure=False, put="middle", value=None):
        """A height: from the edge at x, a line `off` pixels away (to the left
        when negative), the number turned to read from the right."""
        a, b, edge = self.py(y1), self.py(y2), self.px(x)
        at, sign = edge + off, (1 if off > 0 else -1)
        text = self.s.num(abs(y2 - y1) if value is None else value, unsure)
        self.s.add(f'<path class="dim" d="M{edge + sign * 3:.1f},{a:.1f}H{at + sign * 4:.1f}'
                   f'M{edge + sign * 3:.1f},{b:.1f}H{at + sign * 4:.1f}M{at:.1f},{a:.1f}V{b:.1f}'
                   f'M{at - 3:.1f},{a + 3:.1f}l6,-6M{at - 3:.1f},{b + 3:.1f}l6,-6"/>')
        if put == "middle" and len(text) * CHAR + 4 > b - a:
            put = "above"
        if put == "middle":
            self.s.text(at - 4, (a + b) / 2, text, "t-d", "middle", turned=True)
        elif put == "above":
            self.s.text(at - 4, a - 6, text, "t-d", "start", turned=True)
        else:
            self.s.text(at - 4, b + 6, text, "t-d", "end", turned=True)

    def leader(self, x, y, tx, ty, lines, cls="", anchor="start"):
        """Words beside the view, with a thin line to the place they name;
        (tx, ty) is where the words start, in pixels from the view's corner."""
        ex, ey = self.x0 + tx, self.y0 + ty
        near = ex + (-4 if anchor == "start" else 4)
        self.s.add(f'<circle class="dot" cx="{self.px(x):.1f}" cy="{self.py(y):.1f}" r="1.8"/>')
        self.s.add(f'<path class="lead" d="M{self.px(x):.1f},{self.py(y):.1f}L{near:.1f},{ey - 4:.1f}"/>')
        for i, line in enumerate([lines] if isinstance(lines, str) else lines):
            self.s.text(ex, ey + i * 14, line, cls, anchor)


def shell(v: View, width: float, height: float, round_: float = 3.0) -> None:
    """The case cut through: its walls and the room inside."""
    v.rect(0, 0, width, height, "case", round_)
    v.rect(WALL, WALL, width - 2 * WALL, height - 2 * WALL, "room", max(round_ - WALL, 0))


def case(italian: bool) -> str:
    s = Sheet(1108, 728, "The case from outside, a section along its length and two across it, with the sizes", italian)
    tr, num = s.tr, s.num

    # ---- front --------------------------------------------------------
    v = View(s, 88, 96)
    v.title("Front", CASE_W, 58)
    v.rect(0, 0, CASE_W, CASE_L, "part", 3)
    v.rect(ACTIVE_X, ACTIVE_Y, ACTIVE_W, ACTIVE_L, "pic")
    v.word(MID, ACTIVE_Y + ACTIVE_L / 2, "the picture, 128×160", "t-teal", dy=4, turned=True)
    v.circle(MID, SPEAKER_Y, SPEAKER_D, "maybe")
    v.word(MID, SPEAKER_Y, "speaker", "t-m", dy=-24)
    v.word(MID, SPEAKER_Y, "optional", "t-m", dy=-10)
    for i, sign in enumerate("◀●▶"):
        x = MID + (i - 1) * KEY_PITCH
        v.circle(x, KEY_Y, KEY_CAP, "part")
        s.text(v.px(x), v.py(KEY_Y) + 4, sign, "", "middle")
    v.dim_h(0, CASE_W, 0, -30)
    v.dim_h(ACTIVE_X, ACTIVE_X + ACTIVE_W, 0, -12)
    v.dim_v(0, CASE_L, 0, -52)
    for a, b, unsure in ((0, ACTIVE_Y, True), (ACTIVE_Y, ACTIVE_Y + ACTIVE_L, False),
                         (ACTIVE_Y + ACTIVE_L, KEY_Y, True), (KEY_Y, SPEAKER_Y, False), (SPEAKER_Y, CASE_L, False)):
        v.dim_v(a, b, 0, -22, unsure)
    for name, y in (("A", CUT_A), ("B", CUT_B)):
        v.line(-2.5, y, CASE_W + 4.5, y, "cut")
        s.text(v.px(CASE_W + 4.5) + 4, v.py(y) + 4, name, "t-b t-red")

    # ---- section along the length: the front is on the left -----------
    v = View(s, 304, 96)
    v.title("Section along the length", CASE_T + 18, 58)
    s.text(v.px(0), v.y0 - 26, tr("front"), "t-m", "middle")
    s.text(v.px(CASE_T), v.y0 - 26, tr("back"), "t-m", "middle")
    shell(v, CASE_T, CASE_L, 1.5)
    v.rect(-0.3, ACTIVE_Y, WALL + 0.6, ACTIVE_L, "hole")                          # the window
    v.rect(-0.3, KEY_Y - KEY_CAP / 2 - 0.2, WALL + 0.6, KEY_CAP + 0.4, "hole")    # the key's hole
    v.rect(Z_CHARGER + 0.4, END - 0.3, USB_H, WALL + 0.6, "hole")                 # the charger's socket
    v.rect(Z_PANEL, PANEL_Y, PANEL_T, PANEL_L, "glass")
    v.rect(Z_DISP, TOP, DISP_T, DISP_L, "part")
    z_pcb = Z_BOARD + BOARD_T - 1.6
    v.rect(z_pcb, TOP, 1.6, BOARD_L, "part")
    v.rect(z_pcb - 0.8, ANTENNA_END - MODULE_L, 0.8, MODULE_L, "part")
    v.rect(Z_BOARD, ANTENNA_END - MODULE_L + 1.0, BOARD_T - 2.4, MODULE_L - 7.2, "metal")
    v.rect(Z_BOARD, TOP, BOARD_T - 1.6, 7.3, "maybe")                             # the board's sockets
    v.rect(Z_BOARD - 1.0, BOARD_END, BOARD_T + 2.0, ANTENNA_END - BOARD_END, "air")
    v.rect(Z_CELL, TOP, CELL_T, PACK_L, "cell", 0.8)
    v.line(Z_CELL, TOP + CELL_L, Z_CELL + CELL_T, TOP + CELL_L)
    v.rect(WALL + 0.4, KEY_Y - KEY / 2, KEY_T, KEY, "part")
    v.rect(-0.8, KEY_Y - KEY_CAP / 2, WALL + 1.2, KEY_CAP, "part", 0.5)
    v.rect(WALL, SPEAKER_Y - SPEAKER_D / 2, SPEAKER_T, SPEAKER_D, "maybe")
    v.rect(Z_CHARGER, CHARGER_Y, CHARGER_T, CHARGER_L, "maybe")
    v.rect(Z_CHARGER + 0.4, END - 7.0, USB_H, 7.8, "metal")
    v.rect(Z_AMP, AMP_Y, AMP_T, AMP_L, "maybe")
    v.rect(Z_SD, SD_Y, SD_T, SD_W, "part")
    v.dim_h(0, CASE_T, 0, -12)
    right = CASE_T * SCALE + 24
    for z, y, at, text, unsure in (
            (WALL / 2, ACTIVE_Y + 9, 28, "window", False),
            (Z_PANEL + PANEL_T / 2, PANEL_Y + 16, 58, "display's panel", False),
            (Z_DISP + DISP_T / 2, TOP + 26, 88, "display's board", False),
            (Z_BOARD + 1.2, TOP + 36, 118, "ESP32-S3 board", False),
            (Z_CELL + CELL_T / 2, TOP + 42, 148, "battery", False),
            (z_pcb - 0.4, ANTENNA_END - 2.5, 246, "antenna", False),
            (WALL + 0.4 + KEY_T / 2, KEY_Y, 276, "● key", False),
            (WALL + SPEAKER_T / 2, SPEAKER_Y - 6, 306, "speaker", True),
            (Z_CHARGER + CHARGER_T / 2, SPEAKER_Y - 2, 328, "charger", True),
            (Z_AMP + AMP_T / 2, SPEAKER_Y + 2, 350, "amplifier", True),
            (Z_SD + SD_T / 2, SPEAKER_Y + 6, 372, "microSD adapter", False),
            (Z_CHARGER + 0.4 + USB_H / 2, CASE_L - 0.3, 398, "USB-C: charging", False)):
        v.leader(z, y, right, at, tr(text) + ("*" if unsure else ""), "t-red" if text == "antenna" else "")

    # ---- the two sections across, twice the size: the front is up ------
    def across(y0: float, title: str, up: float) -> View:
        v = View(s, 556, y0, 2 * SCALE)
        v.title(title, CASE_W, up)
        shell(v, CASE_W, CASE_T, 1.5)
        v.dim_h(0, CASE_W, 0, -12)
        v.dim_v(0, CASE_T, 0, -14)
        return v

    def layers(v: View, rows) -> None:
        """What each depth is, beside a section: its thickness and its name."""
        for i, (x, z, thick, text, unsure) in enumerate(rows):
            v.leader(x, z, CASE_W * v.k + 26, 22 + i * 15.5, num(thick, unsure), "t-d")
            s.text(v.px(CASE_W) + 62, v.y0 + 22 + i * 15.5, tr(text))

    v = across(96, "Section A–A, through the display, twice the size", 58)
    v.rect(ACTIVE_X, -0.2, ACTIVE_W, WALL + 0.4, "hole")
    v.rect(MID - PANEL_W / 2, Z_PANEL, PANEL_W, PANEL_T, "glass")
    v.rect(MID - DISP_W / 2, Z_DISP, DISP_W, DISP_T, "part")
    v.rect(MID - BOARD_W / 2, z_pcb, BOARD_W, 1.6, "part")
    v.rect(MID - MODULE_W / 2, z_pcb - 0.8, MODULE_W, 0.8, "part")
    v.rect(MID - MODULE_W / 2 + 1.0, Z_BOARD, MODULE_W - 2.0, BOARD_T - 2.4, "metal")
    v.rect(MID - CELL_W / 2, Z_CELL, CELL_W, CELL_T, "cell", 0.8)
    v.dim_h(ACTIVE_X, ACTIVE_X + ACTIVE_W, CASE_T, 14)
    layers(v, (
        (36.5, WALL / 2, WALL, "front wall and window", False),
        (36.0, Z_PANEL + PANEL_T / 2, PANEL_T, "display's panel", False),
        (35.5, Z_DISP + DISP_T / 2, DISP_T, "display's board", True),
        (31.0, Z_BOARD - WIRES / 2, WIRES, "wires", True),
        (32.0, z_pcb + 0.8, BOARD_T, "ESP32-S3 board", False),
        (34.5, Z_CELL - SHEET / 2, SHEET, "insulating sheet", True),
        (35.5, Z_CELL + CELL_T / 2, CELL_T, "battery", False),
        (34.5, Z_BACK - SWELL / 2, SWELL, "room for it to swell", False),
        (36.0, Z_BACK + WALL / 2, WALL, "back wall", False)))

    v = across(356, "Section B–B, through the bottom end, twice the size", 38)
    v.rect(MID - SPEAKER_D / 2, WALL, SPEAKER_D, SPEAKER_T, "maybe")
    v.rect(MID - CHARGER_W / 2, Z_CHARGER, CHARGER_W, CHARGER_T, "maybe")
    v.rect(AMP_X, Z_AMP, AMP_W, AMP_T, "maybe")
    v.rect(POWER_X, Z_POWER, POWER_W, POWER_T, "maybe")
    v.rect(MID - SD_L / 2, Z_SD, SD_L, SD_T, "part")
    layers(v, (
        (36.0, WALL / 2, WALL, "front wall", False),
        (MID + SPEAKER_D / 2 - 1.0, WALL + SPEAKER_T / 2, SPEAKER_T, "speaker (optional)", True),
        (33.5, Z_CHARGER - 0.5, Z_CHARGER - WALL - SPEAKER_T, "free", False),
        (MID + CHARGER_W / 2 - 1.0, Z_CHARGER + CHARGER_T / 2, CHARGER_T, "charger", True),
        (32.0, (Z_CHARGER + CHARGER_T + Z_POWER) / 2, Z_POWER - Z_CHARGER - CHARGER_T, "free", False),
        (AMP_X + AMP_W - 1.0, Z_AMP + AMP_T / 2, AMP_T, "amplifier (optional)", True),
        (POWER_X + POWER_W - 1.0, Z_POWER + POWER_T / 2 + 0.6, POWER_T, "switch and regulator", True),
        (33.5, (Z_POWER + POWER_T + Z_SD) / 2, Z_SD - Z_POWER - POWER_T, "free", False),
        (MID + SD_L / 2 - 1.0, Z_SD + SD_T / 2, SD_T, "microSD adapter", False),
        (36.0, Z_BACK + WALL / 2, WALL, "back wall", False)))

    # ---- the two ends, seen from outside: the front is up --------------
    v = View(s, 556, 610)
    v.title("Bottom end", CASE_W, 30)
    v.rect(0, 0, CASE_W, CASE_T, "part", 1.5)
    v.rect(MID - USB_W / 2, Z_CHARGER + 0.4, USB_W, USB_H, "room", 1.6)
    v.dim_h(0, MID, 0, -12, True)
    v.dim_v(0, Z_CHARGER + 0.4 + USB_H / 2, 0, -14, True)
    v.line(MID, -0.5, MID, Z_CHARGER + 0.4, "lead")
    v.line(-0.5, Z_CHARGER + 0.4 + USB_H / 2, MID - USB_W / 2, Z_CHARGER + 0.4 + USB_H / 2, "lead")
    s.text(v.px(MID), v.py(CASE_T) + 16, tr("the charger's USB-C") + f", {num(USB_W, True)} × {num(USB_H, True)}",
           "", "middle")

    v = View(s, 826, 610)
    v.title("Top end", CASE_W, 30)
    v.rect(0, 0, CASE_W, CASE_T, "part", 1.5)
    v.rect(MID - 11.5, Z_BOARD, 23.0, BOARD_T - 1.6, "open", 1.2)
    s.text(v.px(MID), v.py(CASE_T) + 16, tr("the board's two USB-C sockets:"), "", "middle")
    s.text(v.px(MID), v.py(CASE_T) + 30, tr("an opening here is still to decide"), "", "middle")

    # ---- what the marks mean ------------------------------------------
    s.scale_bar(88, 592)
    for i, text in enumerate(("Sizes in millimetres.", "* not measured yet", "dashed: size not known for sure",
                              "Across and at the ends, the front is up.", "The back is a plain wall.")):
        s.text(88, 622 + i * 16, tr(text), "t-m")
    return s.svg()


def inside(italian: bool) -> str:
    s = Sheet(1108, 596, "The inside of the case in three layers: the display and the keys, the ESP32 board and the "
                         "charger, the battery and the card's adapter", italian)
    tr, num = s.tr, s.num

    def layer(x: float, title: str) -> View:
        v = View(s, x, 96)
        v.title(title, CASE_W, 62)
        v.rect(0, 0, CASE_W, CASE_L, "case", 3)
        v.rect(WALL, WALL, CASE_W - 2 * WALL, CASE_L - 2 * WALL, "room", 1.4)
        return v

    # ---- 1: the display, the keys, the speaker ------------------------
    v = layer(104, "1 Behind the front wall")
    left = MID - DISP_W / 2
    v.rect(left, TOP, DISP_W, DISP_L, "part")
    v.rect(MID - PANEL_W / 2, PANEL_Y, PANEL_W, PANEL_L, "glass")
    v.rect(ACTIVE_X, ACTIVE_Y, ACTIVE_W, ACTIVE_L, "pic")
    v.word(MID, ACTIVE_Y + ACTIVE_L / 2, "Display", "t-b t-teal", dy=-4)
    s.text(v.px(MID), v.py(ACTIVE_Y + ACTIVE_L / 2) + 12, "128×160", "t-teal", "middle")
    for x in (left + HOLE_IN, left + DISP_W - HOLE_IN):
        for y in (TOP + HOLE_IN, TOP + DISP_L - HOLE_IN):
            v.circle(x, y, HOLE_D, "pad")
    for i in range(4):      # J4, the card's pins
        v.rect(left + 13.41 + i * PITCH - 0.7, TOP + HOLE_IN - 0.7, 1.4, 1.4, "pad")
    for i in range(8):      # J2, the display's pins
        v.rect(left + 8.37 + i * PITCH - 0.7, TOP + DISP_L - HEADER_IN - 0.7, 1.4, 1.4, "pad")
    s.text(v.px(left + 22.6), v.py(TOP + HOLE_IN) + 4, "J4", "t-m")
    v.circle(MID, SPEAKER_Y, SPEAKER_D, "maybe")
    v.word(MID, SPEAKER_Y, "speaker", "t-m", dy=-2)
    s.text(v.px(MID), v.py(SPEAKER_Y) + 12, "Ø" + num(SPEAKER_D, True), "t-d", "middle")
    for i, sign in enumerate("◀●▶"):
        x = MID + (i - 1) * KEY_PITCH
        v.rect(x - KEY / 2, KEY_Y - KEY / 2, KEY, KEY, "part", 0.4)
        v.circle(x, KEY_Y, 3.4, "pad")
    v.dim_h(left, left + DISP_W, 0, -30)
    v.dim_h(left + HOLE_IN, left + DISP_W - HOLE_IN, 0, -12)
    v.dim_v(0, TOP, 0, -22)
    v.dim_v(TOP, TOP + DISP_L, 0, -22)
    v.dim_v(TOP + DISP_L, KEY_Y, 0, -22)
    v.dim_v(KEY_Y, CASE_L, 0, -22)
    v.dim_v(TOP + HOLE_IN, TOP + DISP_L - HOLE_IN, 0, -52)
    v.dim_v(TOP, PANEL_Y, CASE_W, 22, True)
    v.dim_v(PANEL_Y, PANEL_Y + PANEL_L, CASE_W, 22)
    v.dim_v(PANEL_Y, ACTIVE_Y, CASE_W, 52, put="above")
    v.dim_v(ACTIVE_Y, ACTIVE_Y + ACTIVE_L, CASE_W, 52)
    v.dim_h(MID - KEY_PITCH, MID, KEY_Y - KEY / 2, -9)
    v.dim_h(MID, MID + KEY_PITCH, KEY_Y - KEY / 2, -9)
    v.leader(left + 8.37 + 7 * PITCH, TOP + DISP_L - HEADER_IN, CASE_W * SCALE + 22, 240, "J2")
    v.leader(left + DISP_W - HOLE_IN + 1.2, TOP + DISP_L - HOLE_IN + 1.0, CASE_W * SCALE + 22, 264,
             (tr("4 holes Ø3.2,"), tr("3.0 from the edges")))
    v.leader(MID + KEY_PITCH + KEY / 2, KEY_Y, CASE_W * SCALE + 22, 308, tr("keys, 6 × 6"))

    # ---- 2: the board and the charger ---------------------------------
    v = layer(446, "2 The board's layer")
    left = MID - BOARD_W / 2
    v.rect(WALL, BOARD_END, CASE_W - 2 * WALL, CHARGER_Y - BOARD_END, "air")
    v.rect(left, TOP, BOARD_W, BOARD_L, "part")
    first = TOP + (BOARD_L - (BOARD_PINS - 1) * PITCH) / 2
    for x in (MID - BOARD_ROWS / 2, MID + BOARD_ROWS / 2):
        for i in range(BOARD_PINS):
            v.rect(x - 0.6, first + i * PITCH - 0.6, 1.2, 1.2, "pad")
    for x in (MID - 6.5, MID + 6.5):
        v.rect(x - 4.5, TOP, 9.0, 7.3, "maybe")
    v.rect(MID - MODULE_W / 2, ANTENNA_END - MODULE_L, MODULE_W, MODULE_L, "part")
    v.rect(MID - MODULE_W / 2 + 1.0, ANTENNA_END - MODULE_L + 1.0, MODULE_W - 2.0, MODULE_L - 7.2, "metal")
    for i, line in enumerate(tr("ESP32-S3/board").split("/")):
        s.text(v.px(MID), v.py(TOP + 15) + i * 15, line, "t-b", "middle")
    v.word(MID, ANTENNA_END - 2.2, "antenna", "t-red", dy=4)
    v.rect(MID - CHARGER_W / 2, CHARGER_Y, CHARGER_W, CHARGER_L, "maybe")
    v.rect(MID - USB_W / 2, END - 7.0, USB_W, 7.8, "metal")
    v.word(MID, CHARGER_Y + 9, "Charger", "t-b", dy=4)
    v.dim_h(left, left + BOARD_W, 0, -30)
    v.dim_h(MID - BOARD_ROWS / 2, MID + BOARD_ROWS / 2, 0, -12)
    v.dim_v(TOP, BOARD_END, 0, -22)
    v.dim_v(TOP, ANTENNA_END, 0, -52)
    v.dim_v(ANTENNA_END, CHARGER_Y, 0, -22, True, put="below")
    v.dim_v(CHARGER_Y, END, CASE_W, 22, True)
    v.dim_h(MID - CHARGER_W / 2, MID + CHARGER_W / 2, CASE_L, 16, True)
    v.dim_h(MID - MODULE_W / 2, MID + MODULE_W / 2, ANTENNA_END - MODULE_L, -10)
    v.leader(CASE_W - WALL - 1.5, BOARD_END + 2.5, CASE_W * SCALE + 22, 226,
             (tr("keep metal"), tr("away from here")), "t-red")

    # ---- 3: the battery and what is behind the charger ----------------
    v = layer(788, "3 Against the back wall")
    left = MID - CELL_W / 2
    v.rect(left, TOP, CELL_W, PACK_L, "cell", 1.0)
    v.line(left, TOP + CELL_L, left + CELL_W, TOP + CELL_L)
    v.word(MID, TOP + CELL_L / 2, "Battery", "t-b", dy=4)
    v.rect(MID - SD_L / 2, SD_Y, SD_L, SD_W, "behind")
    v.rect(AMP_X, AMP_Y, AMP_W, AMP_L, "maybe")
    v.rect(POWER_X, POWER_Y, POWER_W, POWER_L, "maybe")
    v.word(AMP_X + AMP_W / 2, AMP_Y + AMP_L / 2, "amplifier", "t-m", dx=-3, turned=True)
    v.word(AMP_X + AMP_W / 2, AMP_Y + AMP_L / 2, "optional", "t-m", dx=11, turned=True)
    v.word(POWER_X + POWER_W / 2, POWER_Y + POWER_L / 2, "switch and", "t-m", dx=-3, turned=True)
    v.word(POWER_X + POWER_W / 2, POWER_Y + POWER_L / 2, "regulator", "t-m", dx=11, turned=True)
    v.dim_h(left, left + CELL_W, 0, -12)
    v.dim_v(TOP, TOP + CELL_L, 0, -22)
    v.dim_v(TOP, TOP + PACK_L, 0, -52)
    v.dim_v(POWER_Y, POWER_Y + POWER_L, CASE_W, 22, True)
    v.dim_v(SD_Y, SD_Y + SD_W, CASE_W, 52)
    v.dim_v(AMP_Y, AMP_Y + AMP_L, 0, -22, True)
    v.dim_h(AMP_X, AMP_X + AMP_W, CASE_L, 16, True)
    v.dim_h(POWER_X, POWER_X + POWER_W, CASE_L, 16, True)
    v.dim_h(MID - SD_L / 2, MID + SD_L / 2, CASE_L, 38)
    v.leader(MID + 9, TOP + CELL_L + 1.0, CASE_W * SCALE + 22, 196, (tr("protection circuit"), tr("and wires")))
    v.leader(MID - SD_L / 2 + 5, SD_Y + 1.6, -16, 252, (tr("microSD adapter,"), tr("behind the other two")),
             anchor="end")

    s.scale_bar(104, 566)
    for i, text in enumerate(("Sizes in millimetres.", "All three seen from the front.", "* not measured yet",
                              "dashed: size not known for sure")):
        s.text(480 + (i // 2) * 250, 562 + (i % 2) * 16, tr(text), "t-m")
    return s.svg()


def pictures() -> dict[Path, str]:
    out = {}
    for name, draw in (("case", case), ("case-inside", inside)):
        out[OUT / f"{name}.svg"] = draw(False)
        out[OUT / f"{name}.it.svg"] = draw(True)
    return out


def main() -> int:
    check = sys.argv[1:] == ["--check"]
    if sys.argv[1:] and not check:
        print(__doc__)
        return 2
    drawn = pictures()
    stale = []
    for path, svg in drawn.items():
        if check:
            if not path.exists() or path.read_text(encoding="utf-8") != svg:
                stale.append(path.relative_to(ROOT))
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(svg, encoding="utf-8")
            print(f"wrote {path.relative_to(ROOT)}")
    for path in stale:
        print(f"{path} is not what tools/dev/case_layout.py draws: run it again")
    if check and not stale:
        print(f"case layout: {len(drawn)} pictures, as the script draws them")
    return 1 if stale else 0


if __name__ == "__main__":
    sys.exit(main())
