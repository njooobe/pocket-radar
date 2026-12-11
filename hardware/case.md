# Case

**English** · [Italiano](case.it.md)

**Modelled in 3D, at its first test print.** Where the parts sit in a printed
case of **41.2 × 79.4 × 27.9 mm**, drawn to scale from the sizes known so far.
The aim is the shortest case that holds everything: the display and the keys,
nothing below. Some sizes are not measured yet: they carry a * here and in the
pictures, and the case's own sizes move with them.

![The case from outside, a section along its length and two across it, with the sizes](img/case.svg)

The display, the ESP32-S3 board and the battery are stacked one behind the
other, and take the upper 60 mm. The board lies with its USB sockets at the
top and its antenna pointing down, past the end of the display. The three keys
are below the display, and the case ends right after them. Behind the battery
lies a fourth layer: the charger, with its USB-C socket through the right
side, the switch and regulator circuit and the card's adapter. There is no
speaker.

![The inside of the case in four layers: the display and the keys, the ESP32 board, the battery, the charger with the power circuit and the card's adapter](img/case-inside.svg)

The same parts in four layers, each seen from the front: what lies right
behind the front wall, then the board's layer, then the battery's, then what
lies against the back wall. A dashed outline is a part whose size is not known for sure.

Printed at 100% the two pictures are life-size, apart from the two enlarged
sections: the 50 mm bar on each says whether the printer kept the scale. They
are drawn by `tools/dev/case_layout.py`: the sizes are changed there, and both
languages follow.

## The 3D model

[3d/case.scad](3d/case.scad) (OpenSCAD) makes the four parts to print, with
the same sizes as the pictures: when one changes, it changes in both files.

| Part | What it is | How it is printed |
|---|---|---|
| `body` | the shell: the front and the walls | front on the bed, no supports |
| `lid` | the back, with four M2 × 6 self-tapping screws | outer face up |
| `keys` | the three caps, glued on the tips of the stems | flange on the bed |
| `backer` | the plate the switches lie on, held by the lid | plate on the bed |

    openscad -D 'part="body"' -o body.stl hardware/3d/case.scad

The shell has the open window, four pegs for the display's holes, an opening
at the top for the board's two USB-C sockets and the charging socket in the
right side. The screws go into four bosses that stand only in the layer behind
the battery. The switches' stems are cut to 9.5 mm from the switch's body: the
cap rests against the front, the switch on the plate, its legs through the
plate's holes. The plate touches the two side walls and the bottom wall; its
two legs are 3 mm too long and are filed at the tips until the lid closes. The board, the battery and the charger are held with
double-sided tape or hot glue.

## The parts and their sizes

In millimetres. *Maker* means the maker's drawing, datasheet or product card.

| Part | Size | From |
|---|---|---|
| Display's board (lcdwiki MSP1803) | 34.5 × 58.0, 1.6* thick | maker; the thickness is assumed |
| Its four holes | Ø3.2, 3.0 in from the edges: 28.5 × 52.0 apart | maker |
| Its panel | 34.7 × 46.7 × 2.4 | maker |
| The picture | 28.03 × 35.04, 3.0 from the panel's end away from the flat cable | maker |
| ESP32-S3 board (YD-ESP32-S3), without pins | 27.94 × 57.15, 63.39 long with the antenna, 4.8 thick | the board's drawing; the thickness is measured |
| Its rows of pins | 22 pins a side 2.54 apart, the rows 25.4 apart | the board's drawing |
| Its module (ESP32-S3-WROOM-1) | 18.0 × 25.5 | maker |
| Battery (Akyga AKY0638) | cell 35.0 × 50.5 × 6.5 at most, 52.5 long with its protection circuit | maker |
| Charger (TP4056 module with USB-C) | 17.3* × 28.0* × 4.9* | what shops give for this kind of module |
| Card's adapter (microSD to SD) | 24.0 × 32.0 × 2.1 | the size of an SD card |
| Keys | 6 × 6, about 3.5* tall without the plunger | the common kind |
| Switch and regulator circuit | up to 15.7 × 28.0 × 4.0 | the room kept for it; the circuit is built, not measured |

The display's SD slot is not in the list: it is to be unsoldered, and the
adapter takes its place, as [wiring.md](wiring.md#a-microsd-adapter-in-place-of-the-slot)
describes. The pin headers of the display and of the board come off too: the
wires are soldered to the pads.

## Where the case's sizes come from

Every wall is 1.6 mm, and a part keeps 0.5 mm from the walls beside it. In
three places there is more room, for the free-wired circuit and its wires,
which take more than a drawing can tell: beside the battery, in front of the
fourth layer and under the keys.

**Width, 41.2.** The battery is the widest part: 35.0, with 1.5 on each side
for the wires and the two walls.

**Thickness, 27.9.** The stack behind the picture, from the front (section
A–A):

| Layer | Thickness |
|---|---|
| Front wall, with the window over the picture | 1.6 |
| Display's panel | 2.4 |
| Display's board | 1.6* |
| Wires and solder joints between the two boards | 1.5* |
| ESP32-S3 board, its parts towards the display | 4.8 |
| Insulating sheet, so that no solder joint touches the battery | 0.5* |
| Battery | 6.5 |
| Room for the battery to swell | 0.5 |
| Room for the wires and the free-wired circuit | 2.0 |
| Fourth layer: the charger, its thickest part (section B–B) | 4.9* |
| Back wall | 1.6 |

In the fourth layer every part lies across the case, against the back wall.
From the top: the charger (17.3*), the switch and regulator circuit (15.7*)
and the card's adapter (24.0), with 0.5 between them. In section A–A, behind
the battery, there are 4.8 free and then the adapter (2.1).

**Length, 79.4.** The keys are centred at 69.3 from the top; from there half a
cap (3.5), 5.0 of room for the keys' wires and the bottom wall (1.6). The display ends at 60.1
from the top, the board with its antenna at 65.5.

## Why the parts are where they are

- **The antenna points at the keys.** It is the 6.2 mm of the module that
  stick out past the end of the board. Almost nothing of metal lies over it:
  the display's board covers its first 0.9 mm, the battery ends 4.6 mm before
  it and the card's adapter, in the fourth layer, covers its first 0.85 mm.
  Below the antenna there is only the bottom wall. The keys sit just below it, on
  the front. The battery's two wires pass beside it, along a wall.
- **The flat side of the ESP32's board faces the battery.** The module, the
  sockets and the buttons face the display; the joints of the soldered wires
  are filed flat on the battery's side and covered by the sheet.
- **The battery's protection circuit is at the bottom**: its wires run up
  behind the battery to the charger, at the top of the fourth layer.
- **The display has its card pins (J4) at the top and its eight pins (J2) at
  the bottom.** The picture then starts 10.75* mm from the top of the case,
  and the wider margin is below it, towards the keys. If the picture comes
  out upside down, *Picture turned by 180 degrees* in menuconfig turns it.
- **The charger is at the top of the fourth layer, across the case**, with the
  charging socket in the right side: 10.75* from the top, 23.5* from the
  front. So it is not mistaken for the board's two USB-C sockets, at the top.
- **The card's adapter lies across the case, against the back wall**, below
  the charger and the circuit. The card stays inside: to change it the case
  is opened and the adapter lifted on its wires, which need some slack.
- **The display's four holes cannot take screws through the case**: they are
  over the edges of the ESP32's board and over the battery. Pegs on the front
  shell can go in them, to keep the display in place.

## Still to measure

- The display: the thickness of its board, the height of what is left on its
  back without the slot, and where the picture starts from the board's edge
  (10.75 from the top of the case assumes the panel centred on its board).
- The ESP32's board: where its two USB-C sockets are and how far they stick
  out.
- The charger: length, width, height, and where its socket is.
- The keys: their height with the plunger, and the caps.
- The switch and regulator circuit as it was built.
- The battery as it is, lead included: the sizes here are the largest the
  maker allows.

## Still to decide

- Whether to turn the battery round, its protection circuit at the top: the
  wires to the charger would be shorter.
- How the case opens and closes: which wall is the lid, and what holds it.
- An opening at the top for the board's own USB-C sockets, for the console
  and for flashing, or none.
- The window: its edge and whether something clear covers it.
- The keys' caps and how the switches are held.
