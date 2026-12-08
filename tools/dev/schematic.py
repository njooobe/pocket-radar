#!/usr/bin/env python3
"""Draws the schematic of hardware/wiring.md: four pictures, in English and in
Italian, in hardware/img/.

    tools/dev/schematic.py            writes the pictures
    tools/dev/schematic.py --check    fails if the ones in the repo are not
                                      the ones this script draws

    power   battery, charger, the switch on the middle key, the regulator and
            the battery reading
    board   the ESP32-S3 board and everything wired to it
    pins    the board's two rows of pins and what goes on each
    legs    which leg is which, for the parts that have a direction

The circuit is written here once, as coordinates: change it here and run the
script again, so that the two languages never drift apart. Standard library
only.
"""
import html
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "hardware" / "img"

# What the pictures say in Italian; names of pins and parts stay as they are.
ITALIAN = {
    "Battery": "Batteria",
    "LiPo 3.7 V": "LiPo 3,7 V",
    "with protection": "con protezione",
    "USB-C: charging": "USB-C: ricarica",
    "Charger": "Caricatore",
    "battery voltage, 3.0 to 4.2 V": "tensione della batteria, da 3,0 a 4,2 V",
    "● key": "tasto ●",
    "◀ key": "tasto ◀",
    "▶ key": "tasto ▶",
    "Regulator": "Regolatore",
    "ESP32-S3 board": "Scheda ESP32-S3",
    "1.8 in, 128×160": "1,8 pollici, 128×160",
    "J1 bridged": "J1 chiuso",
    "microSD": "Adattatore",
    "adapter": "microSD",
    "(card reader)": "(lettore)",
    "D2, then the ● key": "D2, poi il tasto ●",
    "D3, keeps the power on": "D3, tiene acceso",
    "battery reading, between R4 and R5": "misura della batteria, tra R4 e R5",
    "3V3 from the regulator": "3V3 dal regolatore",
    "GND, the charger's OUT−": "GND, l'OUT− del caricatore",
    "these five go to the power drawing": "questi cinque vanno al disegno dell'alimentazione",
    "Amplifier": "Amplificatore",
    "optional": "facoltativo",
    "speaker, 8 Ω": "altoparlante, 8 Ω",
    "regulator VOUT; display, card reader, backlight": "VOUT del regolatore; display, lettore, retroilluminazione",
    "the same 3V3": "lo stesso 3V3",
    "● key, through D2": "tasto ●, attraverso D2",
    "backlight transistor, through 1 kΩ": "transistor della retroilluminazione, con 1 kΩ",
    "amplifier BCLK": "BCLK dell'amplificatore",
    "amplifier LRC": "LRC dell'amplificatore",
    "amplifier DIN": "DIN dell'amplificatore",
    "amplifier SD": "SD dell'amplificatore",
    "display RESET": "RESET del display",
    "display A0": "A0 del display",
    "display CS": "CS del display",
    "display SDA": "SDA del display",
    "display SCK": "SCK del display",
    "card MOSI": "MOSI della scheda",
    "card SCK": "SCK della scheda",
    "card MISO": "MISO della scheda",
    "card CS": "CS della scheda",
    "leave free": "lasciare libero",
    "taken by the module's memory": "occupato dalla memoria del modulo",
    "flat face towards you": "lato piatto verso di te",
    "flat": "piatto",
    "the band is the cathode": "la fascia è il catodo",
    "current goes": "la corrente va",
    "towards the band": "verso la fascia",
    "from above, G3P readable": "da sopra, G3P leggibile",
    "unused": "libero",
    "turned over, left and": "capovolto, destra e",
    "right swap": "sinistra si scambiano",
    "Electrolytic": "Elettrolitico",
    "the stripe is the minus": "la striscia è il meno",
    "to GND": "a GND",
    "Card adapter": "Adattatore della scheda",
    "gold contacts towards you": "contatti dorati verso di te",
    "9 is next to the cut corner": "il 9 è accanto all'angolo tagliato",
    # what a reader without the picture is told
    "Power: battery, charger, the switch on the middle key, the 3.3 V regulator and the battery reading":
        "Alimentazione: batteria, caricatore, l'interruttore sul tasto centrale, il regolatore a 3,3 V e la misura della batteria",
    "The ESP32-S3 board with the display, the backlight transistor, the card reader, the keys and the amplifier":
        "La scheda ESP32-S3 con il display, il transistor della retroilluminazione, il lettore della scheda, i tasti e l'amplificatore",
    "The board's two rows of pins, seen from above with the antenna at the top, and what goes on each":
        "Le due file di pin della scheda, viste da sopra con l'antenna in alto, e che cosa va su ciascuno",
    "Which leg is which: the two transistors, the diodes, the regulator chip, an electrolytic capacitor and the card adapter":
        "I piedini: i due transistor, i diodi, il regolatore, un condensatore elettrolitico e l'adattatore della scheda",
}

STYLE = """
.w{stroke:#17211e;stroke-width:1.6;fill:none;stroke-linecap:round;stroke-linejoin:round}
.bar{stroke-width:2.4}
.vb{stroke:#b23a1c}
.v3{stroke:#0a6c7c}
.blk{fill:#f1f4f0;stroke:#17211e;stroke-width:1.6}
.opt{stroke-dasharray:6 4}
.arr{fill:#17211e;stroke:none}
.dot{fill:#17211e}
.dot.vb{fill:#b23a1c}
.dot.v3{fill:#0a6c7c}
.pin{fill:none;stroke:#17211e;stroke-width:1.4}
.pin.on{fill:#17211e}
.pin.maybe{stroke-dasharray:3 2}
text{fill:#17211e;font:400 12.5px Helvetica,Arial,sans-serif}
.t-b{font-weight:700}
.t-m{fill:#5a6763}
.t-mono{font:400 11.5px Menlo,Consolas,"DejaVu Sans Mono",monospace}
.t-vb{fill:#b23a1c}
.t-v3{fill:#0a6c7c}
""".strip().replace("\n", "")


class Drawing:
    """An SVG picture, with the symbols a schematic is made of."""

    def __init__(self, width: int, height: int, label: str, italian: bool):
        self.width, self.height, self.italian, self.parts = width, height, italian, []
        self.label = self.tr(label)

    def tr(self, text: str) -> str:
        """A sentence of the picture in its language: every one must have its Italian."""
        return ITALIAN[text] if self.italian else (ITALIAN[text] and text)

    def add(self, element: str) -> None:
        self.parts.append(element)

    def line(self, x1, y1, x2, y2, cls=""):
        self.add(f'<line class="w {cls}" x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}"/>')

    def path(self, points, cls=""):
        self.add('<polyline class="w %s" points="%s"/>' % (cls, " ".join(f"{x},{y}" for x, y in points)))

    def dot(self, x, y, cls=""):
        self.add(f'<circle class="dot {cls}" cx="{x}" cy="{y}" r="3.2"/>')

    def box(self, x, y, w, h, cls="blk"):
        self.add(f'<rect class="{cls}" x="{x}" y="{y}" width="{w}" height="{h}" rx="3"/>')

    def text(self, x, y, text, cls="", anchor="start"):
        self.add(f'<text class="{cls}" x="{x}" y="{y}" text-anchor="{anchor}">{html.escape(text)}</text>')

    def named(self, x, y, name, value="", anchor="start"):
        """A part's name with its value under it."""
        self.text(x, y, name, "t-b", anchor)
        if value:
            self.text(x, y + 14, value, "t-m", anchor)

    # ---- symbols -----------------------------------------------------
    def resistor_v(self, x, y1, y2, cls="", cls2=""):
        a, b = (y1 + y2) / 2 - 20, (y1 + y2) / 2 + 20
        self.line(x, y1, x, a, cls)
        self.line(x, b, x, y2, cls2)
        self.add(f'<rect class="w" x="{x - 6}" y="{a}" width="12" height="40"/>')

    def resistor_h(self, x1, x2, y):
        a, b = (x1 + x2) / 2 - 20, (x1 + x2) / 2 + 20
        self.line(x1, y, a, y)
        self.line(b, y, x2, y)
        self.add(f'<rect class="w" x="{a}" y="{y - 6}" width="40" height="12"/>')

    def diode_v(self, x, y1, y2, down=True):
        """Current goes from y1 to y2 when down, from y2 to y1 otherwise."""
        a, b = (y1 + y2) / 2 - 8, (y1 + y2) / 2 + 8
        self.line(x, y1, x, a)
        self.line(x, b, x, y2)
        tip, base = (b, a) if down else (a, b)
        self.add(f'<polygon class="w" points="{x - 8},{base} {x + 8},{base} {x},{tip}"/>')
        self.line(x - 9, tip, x + 9, tip, "bar")

    def diode_h(self, x1, x2, y):
        """Current goes from x1 to x2."""
        a, b = (x1 + x2) / 2 - 8, (x1 + x2) / 2 + 8
        self.line(x1, y, a, y)
        self.line(b, y, x2, y)
        self.add(f'<polygon class="w" points="{a},{y - 8} {a},{y + 8} {b},{y}"/>')
        self.line(b, y - 9, b, y + 9, "bar")

    def capacitor(self, x, y1, y2, polar=False, cls=""):
        a, b = (y1 + y2) / 2 - 4, (y1 + y2) / 2 + 4
        self.line(x, y1, x, a, cls)
        self.line(x, b, x, y2)
        self.line(x - 11, a, x + 11, a, "bar")
        self.line(x - 11, b, x + 11, b, "bar")
        if polar:
            self.text(x - 20, a - 3, "+", "t-b", "middle")

    def ground(self, x, y):
        self.line(x, y, x, y + 8)
        for i, half in enumerate((11, 7, 3)):
            self.line(x - half, y + 8 + i * 5, x + half, y + 8 + i * 5)

    def rail_3v3(self, x, y):
        self.line(x, y, x, y - 14, "v3")
        self.line(x - 9, y - 14, x + 9, y - 14, "v3 bar")
        self.text(x, y - 20, "3V3", "t-b t-v3", "middle")

    def key_v(self, x, y1, y2):
        m = (y1 + y2) / 2
        a, b = m - 11, m + 11
        self.line(x, y1, x, a)
        self.line(x, b, x, y2)
        self.add(f'<circle class="w" cx="{x}" cy="{a}" r="2.6"/><circle class="w" cx="{x}" cy="{b}" r="2.6"/>')
        self.line(x + 8, a - 3, x + 8, b + 3, "bar")
        self.line(x + 8, m, x + 16, m)

    def key_h(self, x1, x2, y):
        m = (x1 + x2) / 2
        a, b = m - 11, m + 11
        self.line(x1, y, a, y)
        self.line(b, y, x2, y)
        self.add(f'<circle class="w" cx="{a}" cy="{y}" r="2.6"/><circle class="w" cx="{b}" cy="{y}" r="2.6"/>')
        self.line(a - 3, y - 8, b + 3, y - 8, "bar")
        self.line(m, y - 8, m, y - 16)

    def pnp(self, bx, by, side=1):
        """A PNP transistor: the base bar at (bx, by), the emitter up and the
        collector down on the given side. Returns where the two leads end."""
        ex, ey, cx, cy = bx + side * 24, by - 22, bx + side * 24, by + 22
        self.add(f'<circle class="w" cx="{bx + side * 9}" cy="{by}" r="27"/>')
        self.line(bx, by - 15, bx, by + 15, "bar")
        self.line(bx, by - 7, ex, ey)
        self.line(bx, by + 7, cx, cy)
        # The arrow sits on the emitter and points at the base.
        ux, uy = bx - ex, (by - 7) - ey
        n = math.hypot(ux, uy)
        ux, uy = ux / n, uy / n
        tx, ty = bx + (ex - bx) * 0.25, (by - 7) + (ey - (by - 7)) * 0.25
        back = [(tx - ux * 10 + s * -uy * 4.5, ty - uy * 10 + s * ux * 4.5) for s in (1, -1)]
        self.add('<polygon class="arr" points="%.1f,%.1f %.1f,%.1f %.1f,%.1f"/>' % (tx, ty, *back[0], *back[1]))
        return (ex, ey), (cx, cy)

    def leaves(self, x, y, text, side="right", cls=""):
        """The end of a wire that goes on in another picture, with its name."""
        colour = " t-v3" if cls == "v3" else ""
        if side == "right":
            self.add(f'<polygon class="w {cls}" points="{x},{y - 5} {x + 8},{y} {x},{y + 5}"/>')
            self.text(x + 14, y + 4, text, "t-b" + colour)
        elif side == "left":
            self.add(f'<polygon class="w {cls}" points="{x},{y - 5} {x - 8},{y} {x},{y + 5}"/>')
            self.text(x - 14, y + 4, text, "t-b" + colour, "end")
        else:
            self.add(f'<polygon class="w {cls}" points="{x - 5},{y} {x},{y + 8} {x + 5},{y}"/>')
            self.text(x, y + 23, text, "t-b", "middle")

    def svg(self) -> str:
        return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {self.width} {self.height}" '
                f'width="{self.width}" height="{self.height}" role="img" aria-label="{html.escape(self.label)}">\n'
                f"<title>{html.escape(self.label)}</title>\n<style>{STYLE}</style>\n"
                f'<rect width="{self.width}" height="{self.height}" fill="#fbfcfa"/>\n'
                + "\n".join(self.parts) + "\n</svg>\n")


def power(italian: bool) -> str:
    d = Drawing(1190, 480, "Power: battery, charger, the switch on the middle key, the 3.3 V regulator and the battery reading", italian)
    rail = 80  # the battery's voltage runs along here
    # The battery and its charger.
    d.box(30, 180, 100, 160)
    d.text(42, 204, d.tr("Battery"), "t-b")
    d.text(42, 250, d.tr("LiPo 3.7 V"), "t-m")
    d.text(42, 265, d.tr("with protection"), "t-m")
    d.text(122, 224, "+", "t-b", "end")
    d.text(122, 304, "−", "t-b", "end")
    d.line(130, 220, 190, 220, "vb")
    d.line(130, 300, 190, 300)
    d.box(190, 180, 120, 160)
    d.add('<rect class="w" x="230" y="167" width="40" height="13"/>')
    d.text(250, 156, d.tr("USB-C: charging"), "t-m", "middle")
    d.text(250, 250, d.tr("Charger"), "t-b", "middle")
    d.text(250, 265, "TP4056", "t-m", "middle")
    d.text(250, 330, "R prog 2.4 kΩ", "t-m", "middle")
    d.text(198, 224, "B+", "t-mono")
    d.text(198, 304, "B−", "t-mono")
    d.text(302, 224, "OUT+", "t-mono", "end")
    d.text(302, 304, "OUT−", "t-mono", "end")
    d.path([(310, 220), (350, 220), (350, rail), (930, rail)], "vb")
    d.path([(310, 300), (350, 300), (350, 330)])
    d.ground(350, 330)
    d.text(560, rail - 12, d.tr("battery voltage, 3.0 to 4.2 V"), "t-b t-vb", "middle")
    # The battery reading.
    d.dot(450, rail, "vb")
    d.resistor_v(450, rail, 230, "vb")
    d.dot(450, 230)
    d.resistor_v(450, 230, 370)
    d.ground(450, 370)
    d.named(436, 150, "R4", "1 MΩ", "end")
    d.named(436, 295, "R5", "1 MΩ", "end")
    d.line(450, 230, 570, 230)
    d.dot(520, 230)
    d.capacitor(520, 230, 370)
    d.ground(520, 370)
    d.named(538, 298, "C1", "100 nF")
    d.leaves(570, 230, "GPIO 1")
    # The switch on the middle key.
    d.dot(690, rail, "vb")
    d.resistor_v(690, rail, 200, "vb")
    d.dot(690, 200)
    d.named(676, 136, "R1", "100 kΩ", "end")
    d.line(690, 200, 740, 200)
    (ex, ey), (cx, cy) = d.pnp(740, 200, 1)
    d.line(ex, ey, ex, rail, "vb")
    d.dot(ex, rail, "vb")
    d.line(cx, cy, cx, 300)
    d.dot(cx, 300)
    d.named(790, 196, "Q1", "BC327")
    d.text(ex + 8, 160, "E", "t-m")
    d.text(716, 192, "B", "t-m", "middle")
    d.text(cx + 8, 250, "C", "t-m")
    d.resistor_v(690, 200, 290)
    d.named(676, 240, "R2", "100 kΩ", "end")
    d.diode_v(690, 290, 350, down=True)
    d.named(676, 316, "D1", "", "end")
    d.dot(690, 350)
    d.text(700, 344, "K", "t-b")
    d.line(608, 350, 620, 350)
    d.diode_h(620, 690, 350)
    d.named(655, 334, "D2", "", "middle")
    d.leaves(608, 350, "GPIO 5", "left")
    d.key_v(690, 350, 440)
    d.ground(690, 440)
    d.named(676, 400, d.tr("● key"), "", "end")
    d.resistor_v(cx, 300, 420)
    d.ground(cx, 420)
    d.named(cx + 14, 356, "R3", "100 kΩ")
    d.path([(cx, 300), (900, 300), (900, 200), (930, 200)])
    d.dot(870, 300)
    d.text(818, 292, "EN", "t-b", "middle")
    d.diode_v(870, 300, 372, down=False)
    d.named(886, 336, "D3")
    d.leaves(870, 372, "GPIO 2", "down")
    # The regulator and its two capacitors.
    d.box(930, 50, 110, 180)
    d.text(985, 128, d.tr("Regulator"), "t-b", "middle")
    d.text(985, 143, "AP2112K-3.3", "t-m", "middle")
    d.text(938, 84, "VIN", "t-mono")
    d.text(938, 204, "EN", "t-mono")
    d.text(1032, 84, "VOUT", "t-mono", "end")
    d.text(985, 222, "GND", "t-mono", "middle")
    d.line(985, 230, 985, 250)
    d.ground(985, 250)
    d.dot(870, rail, "vb")
    d.capacitor(870, rail, 150, polar=True, cls="vb")
    d.ground(870, 150)
    d.named(852, 132, "C2", "1 µF", "end")
    d.line(1040, rail, 1130, rail, "v3")
    d.dot(1080, rail, "v3")
    d.capacitor(1080, rail, 150, polar=True, cls="v3")
    d.ground(1080, 150)
    d.named(1098, 122, "C3", "1 µF")
    d.leaves(1130, rail, "3V3", "right", "v3")
    return d.svg()


def board(italian: bool) -> str:
    d = Drawing(1010, 730, "The ESP32-S3 board with the display, the backlight transistor, the card reader, the keys and the amplifier", italian)
    left, right = 430, 590  # the two sides of the board

    def on_left(y, name):
        d.text(left + 8, y + 4, name, "t-mono")

    def on_right(y, name):
        d.text(right - 8, y + 4, name, "t-mono", "end")

    d.box(left, 40, 160, 660)
    d.add('<rect class="w" x="490" y="27" width="40" height="13"/>')
    d.text(510, 17, "USB-C ×2: computer", "t-m", "middle")
    d.text(510, 298, d.tr("ESP32-S3 board"), "t-b", "middle")
    d.text(510, 314, "YD-ESP32-S3", "t-m", "middle")
    # The display.
    d.box(40, 50, 160, 410)
    d.text(52, 200, "Display", "t-b")
    d.text(52, 215, "MSP1803", "t-m")
    d.text(52, 230, d.tr("1.8 in, 128×160"), "t-m")
    d.text(52, 245, d.tr("J1 bridged"), "t-m")
    for y, pin, gpio, cls in ((70, "VCC", "3V3", "v3"), (100, "GND", "GND", ""), (130, "CS", "GPIO 10", ""),
                              (160, "RESET", "GPIO 8", ""), (190, "A0", "GPIO 9", ""), (220, "SDA", "GPIO 11", ""),
                              (250, "SCK", "GPIO 12", "")):
        d.text(192, y + 4, pin, "t-mono", "end")
        on_left(y, gpio)
        d.line(200, y, left, y, cls)
    d.text(192, 434, "LED", "t-mono", "end")
    # The backlight's transistor.
    (ex, ey), (cx, cy) = d.pnp(300, 370, -1)
    d.line(ex, ey, ex, 300, "v3")
    d.rail_3v3(ex, 300)
    d.dot(ex, 300, "v3")
    d.path([(cx, cy), (cx, 430), (200, 430)])
    d.line(300, 370, 345, 370)
    d.dot(345, 370)
    d.path([(ex, 300), (345, 300)], "v3")
    d.resistor_v(345, 300, 370)
    d.resistor_h(345, left, 370)
    on_left(370, "GPIO 7")
    d.named(359, 331, "10 kΩ")
    d.named(387, 393, "1 kΩ", "", "middle")
    d.named(292, 420, "Q2", "BC557")
    d.text(ex - 8, 336, "E", "t-m", "end")
    d.text(cx - 8, 416, "C", "t-m", "end")
    d.text(322, 363, "B", "t-m", "middle")
    # The card reader.
    d.box(40, 490, 160, 200)
    d.text(52, 596, d.tr("microSD"), "t-b")
    d.text(52, 611, d.tr("adapter"), "t-b")
    d.text(52, 626, d.tr("(card reader)"), "t-m")
    for y, pin, gpio in ((520, "1 CS", "GPIO 14"), (550, "7 MISO", "GPIO 13"), (580, "2 MOSI", "GPIO 41"),
                         (610, "5 SCK", "GPIO 40")):
        d.text(192, y + 4, pin, "t-mono", "end")
        d.line(200, y, left, y)
        on_left(y, gpio)
    for y, pin, net, cls in ((640, "4 VDD", "3V3", "v3"),):
        d.text(192, y + 4, pin, "t-mono", "end")
        d.line(200, y, 250, y, cls)
        d.leaves(250, y, net, "right", cls)
    d.text(192, 674, "3 GND", "t-mono", "end")
    d.line(200, 670, 250, 670)
    d.ground(250, 670)
    # The two side keys.
    for y, gpio, key in ((90, "GPIO 15", "◀ key"), (130, "GPIO 6", "▶ key")):
        on_right(y, gpio)
        d.line(right, y, 680, y)
        d.key_h(680, 730, y)
        d.line(730, y, 770, y)
        d.text(790, y + 4, d.tr(key), "t-b")
    d.line(770, 90, 770, 160)
    d.dot(770, 130)
    d.ground(770, 160)
    # The wires that go on in the power drawing.
    for y, pin, where, cls in ((200, "GPIO 5", "D2, then the ● key", ""), (235, "GPIO 2", "D3, keeps the power on", ""),
                               (270, "GPIO 1", "battery reading, between R4 and R5", ""),
                               (350, "3V3", "3V3 from the regulator", "v3"), (385, "GND", "GND, the charger's OUT−", "")):
        on_right(y, pin)
        d.line(right, y, 680, y, cls)
        d.leaves(680, y, d.tr(where), "right", cls)
    d.text(694, 420, d.tr("these five go to the power drawing"), "t-m")
    # The amplifier and its speaker.
    d.add('<rect class="blk opt" x="760" y="440" width="130" height="240" rx="3"/>')
    d.text(882, 600, d.tr("Amplifier"), "t-b", "end")
    d.text(882, 615, "MAX98357A", "t-m", "end")
    d.text(882, 630, d.tr("optional"), "t-m", "end")
    for y, gpio, pin in ((470, "GPIO 16", "BCLK"), (500, "GPIO 17", "LRC"), (530, "GPIO 18", "DIN"), (560, "GPIO 21", "SD")):
        on_right(y, gpio)
        d.line(right, y, 760, y)
        d.text(768, y + 4, pin, "t-mono")
    d.text(768, 614, "VIN", "t-mono")
    d.line(760, 610, 720, 610, "v3")
    d.leaves(720, 610, "3V3", "left", "v3")
    d.text(768, 654, "GND", "t-mono")
    d.line(760, 650, 720, 650)
    d.ground(720, 650)
    d.text(882, 494, "+", "t-mono", "end")
    d.text(882, 524, "−", "t-mono", "end")
    d.line(890, 490, 930, 490)
    d.line(890, 520, 930, 520)
    d.add('<polygon class="w" points="930,484 942,484 942,526 930,526"/>'
          '<polygon class="w" points="942,484 962,466 962,544 942,526"/>')
    d.text(946, 566, d.tr("speaker, 8 Ω"), "t-m", "middle")
    return d.svg()


# The two rows of pins, from the antenna to the USB sockets: the name printed
# on the board, what goes there, and whether it is used (1), only with the
# amplifier (2) or not (0).
ROW_LEFT = [("3V3", "regulator VOUT; display, card reader, backlight", 1), ("3V3", "the same 3V3", 0), ("RST", "", 0),
            ("4", "", 0), ("5", "● key, through D2", 1), ("6", "▶ key", 1), ("7", "backlight transistor, through 1 kΩ", 1),
            ("15", "◀ key", 1), ("16", "amplifier BCLK", 2), ("17", "amplifier LRC", 2), ("18", "amplifier DIN", 2),
            ("8", "display RESET", 1), ("3", "", 0), ("46", "", 0), ("9", "display A0", 1), ("10", "display CS", 1),
            ("11", "display SDA", 1), ("12", "display SCK", 1), ("13", "card MISO", 1),
            ("14", "card CS", 1), ("5V", "leave free", 0), ("G", "GND", 1)]
ROW_RIGHT = [("G", "GND", 1), ("TX", "", 0), ("RX", "", 0), ("1", "battery reading, between R4 and R5", 1),
             ("2", "D3, keeps the power on", 1), ("42", "", 0), ("41", "card MOSI", 1), ("40", "card SCK", 1), ("39", "", 0), ("38", "", 0),
             ("37", "taken by the module's memory", 0), ("36", "taken by the module's memory", 0),
             ("35", "taken by the module's memory", 0), ("0", "", 0), ("45", "", 0), ("48", "", 0), ("47", "", 0),
             ("21", "amplifier SD", 2), ("20", "USB", 0), ("19", "USB", 0), ("G", "GND", 1), ("G", "GND", 1)]


def pins(italian: bool) -> str:
    d = Drawing(900, 640, "The board's two rows of pins, seen from above with the antenna at the top, and what goes on each", italian)
    top, step, xl, xr = 96, 22, 386, 514
    d.box(xl - 16, 60, xr - xl + 32, 22 * step + 82)
    d.add(f'<rect class="w opt" x="{(xl + xr) // 2 - 38}" y="24" width="76" height="52" rx="3"/>')
    d.text((xl + xr) // 2, 54, "antenna", "t-m", "middle")
    for x in ((xl + xr) // 2 - 42, (xl + xr) // 2 + 8):
        d.add(f'<rect class="w" x="{x}" y="612" width="34" height="12"/>')
    d.text((xl + xr) // 2, 598, "USB-C ×2", "t-m", "middle")
    for row, x, inside, outside in ((ROW_LEFT, xl, "start", "end"), (ROW_RIGHT, xr, "end", "start")):
        way = 1 if row is ROW_LEFT else -1
        for i, (name, job, used) in enumerate(row):
            y = top + i * step
            d.add(f'<rect class="pin{" on" if used == 1 else " maybe" if used == 2 else ""}" '
                  f'x="{x - 6}" y="{y - 6}" width="12" height="12" rx="2"/>')
            d.text(x + way * 14, y + 4, name, "t-mono", inside)
            if job:
                d.text(x - way * 26, y + 4, job if job in ("GND", "USB") else d.tr(job), "" if used else "t-m", outside)
    return d.svg()


def legs(italian: bool) -> str:
    d = Drawing(1010, 250, "Which leg is which: the two transistors, the diodes, the regulator chip, an electrolytic capacitor and the card adapter", italian)
    # The two transistors, in their TO-92 case.
    d.text(20, 22, "BC327, BC557", "t-b")
    d.text(20, 38, d.tr("flat face towards you"), "t-m")
    d.add('<path class="w" d="M40,70 h70 v46 h-70 z"/>')
    d.text(75, 98, d.tr("flat"), "t-m", "middle")
    for x, leg in ((52, "C"), (75, "B"), (98, "E")):
        d.line(x, 116, x, 170)
        d.text(x, 190, leg, "t-b", "middle")
    # A diode.
    d.text(200, 22, "1N4148", "t-b")
    d.text(200, 38, d.tr("the band is the cathode"), "t-m")
    d.line(200, 100, 235, 100)
    d.line(305, 100, 340, 100)
    d.add('<rect class="w" x="235" y="88" width="70" height="24" rx="6"/><rect class="arr" x="288" y="88" width="9" height="24"/>')
    d.add('<polygon class="arr" points="254,140 286,140 286,134 298,143 286,152 286,146 254,146"/>')
    d.text(270, 172, d.tr("current goes"), "t-m", "middle")
    d.text(270, 187, d.tr("towards the band"), "t-m", "middle")
    # The regulator, in its SOT25 case.
    d.text(420, 22, "AP2112K-3.3", "t-b")
    d.text(420, 38, d.tr("from above, G3P readable"), "t-m")
    d.add('<rect class="w" x="440" y="90" width="110" height="56" rx="3"/>')
    d.text(495, 123, "G3P", "t-mono", "middle")
    for x, leg in ((458, "VIN"), (495, "GND"), (532, "EN")):
        d.add(f'<rect class="w" x="{x - 7}" y="146" width="14" height="16"/>')
        d.text(x, 182, leg, "t-b", "middle")
    d.add('<rect class="w" x="451" y="74" width="14" height="16"/><rect class="w" x="525" y="74" width="14" height="16"/>')
    d.text(458, 66, "VOUT", "t-b", "middle")
    d.text(532, 66, d.tr("unused"), "t-m", "middle")
    d.text(495, 204, d.tr("turned over, left and"), "t-m", "middle")
    d.text(495, 219, d.tr("right swap"), "t-m", "middle")
    # An electrolytic capacitor.
    d.text(640, 22, d.tr("Electrolytic"), "t-b")
    d.text(640, 38, d.tr("the stripe is the minus"), "t-m")
    d.add('<rect class="w" x="660" y="64" width="56" height="78" rx="5"/><rect class="arr" x="700" y="64" width="10" height="78"/>')
    d.line(676, 142, 676, 196)
    d.line(705, 142, 705, 178)
    d.text(676, 214, "+", "t-b", "middle")
    d.text(700, 196, "−", "t-b")
    d.text(714, 196, d.tr("to GND"), "t-m")
    # The card adapter's contacts.
    d.text(790, 22, d.tr("Card adapter"), "t-b")
    d.text(790, 38, d.tr("gold contacts towards you"), "t-m")
    d.add('<path class="w" d="M822,60 h168 v170 h-190 v-148 z"/>')
    for i, contact in enumerate("912345678"):
        x = 816 + i * 19.5
        d.add(f'<rect class="pin{" on" if contact in "123457" else ""}" x="{x - 6}" '
              f'y="{82 if contact == "9" else 72}" width="12" height="30" rx="2"/>')
        d.text(x, 122, contact, "t-mono", "middle")
    for i, (one, other) in enumerate((("1 CS", "2 MOSI"), ("3 GND", "4 3V3"), ("5 SCK", "7 MISO"))):
        d.text(820, 156 + i * 17, one, "t-mono")
        d.text(880, 156 + i * 17, other, "t-mono")
    d.text(820, 214, d.tr("9 is next to the cut corner"), "t-m")
    return d.svg()


def pictures() -> dict[Path, str]:
    out = {}
    for name, draw in (("power", power), ("board", board), ("pins", pins), ("legs", legs)):
        out[OUT / f"{name}.svg"] = draw(False)
        out[OUT / f"{name}.it.svg"] = draw(True)
    return out


def main() -> int:
    check = sys.argv[1:] == ["--check"]
    if sys.argv[1:] and not check:
        print(__doc__)
        return 2
    stale = []
    for path, svg in pictures().items():
        if check:
            if not path.exists() or path.read_text(encoding="utf-8") != svg:
                stale.append(path.relative_to(ROOT))
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(svg, encoding="utf-8")
            print(f"wrote {path.relative_to(ROOT)}")
    for path in stale:
        print(f"{path} is not what tools/dev/schematic.py draws: run it again")
    if check and not stale:
        print("schematic: 8 pictures, as the script draws them")
    return 1 if stale else 0


if __name__ == "__main__":
    sys.exit(main())
