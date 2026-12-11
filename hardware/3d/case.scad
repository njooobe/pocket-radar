// Pocket Radar: the printed case, from the layout of hardware/case.md.
// Sizes in millimetres, the same as tools/dev/case_layout.py: change them
// in both places. A number marked "not measured" is an estimate.
//
//   openscad -D 'part="body"'   -o body.stl   case.scad
//   openscad -D 'part="lid"'    -o lid.stl    case.scad
//   openscad -D 'part="keys"'   -o keys.stl   case.scad
//   openscad -D 'part="backer"' -o backer.stl case.scad
//   openscad -D 'part="all"'    -o all.stl    case.scad   (assembled, to look at)
//
// Axes: x across (left to right, seen from the front), y along the length
// from the top end, z depth from the front face.

part = "all";
$fn = 48;

// ---- the parts -------------------------------------------------------
DISP_W = 34.5;  DISP_L = 58.0;  DISP_T = 1.6;     // display's board (thickness not measured)
HOLE_IN = 3.0;  HOLE_D = 3.2;                     // its four holes
PANEL_L = 46.7; PANEL_T = 2.4;                    // its panel
ACTIVE_W = 28.03; ACTIVE_L = 35.04; ACTIVE_IN = 3.0;
BOARD_W = 27.94; BOARD_T = 4.8;                   // YD-ESP32-S3, without pins
CELL_W = 35.0;  CELL_T = 6.5;                     // battery
CHARGER_L = 28.0; CHARGER_W = 17.3; CHARGER_T = 4.9;   // TP4056: not measured
USB_W = 9.0;    USB_H = 3.4;                      // a USB-C opening
POWER_L = 28.0; POWER_W = 15.7;                   // room for the free-wired circuit
KEY = 6.0;      KEY_BODY = 3.5;                   // 6 x 6 switches
STEM_L = 9.5;   // from the switch's body to the tip of its stem: not measured
STEM_D = 3.5;   // the stem's diameter: not measured

// ---- the case --------------------------------------------------------
WALL = 1.6;  PLAY = 0.5;  GAP = 0.5;
SIDE = 1.5;  REAR_ROOM = 2.0;  KEY_ROOM = 5.0;
WIRES = 1.5; SHEET = 0.5; SWELL = 0.5;
KEY_PITCH = 11.0;  KEY_CAP = 7.0;  KEY_Y = 69.3;
ROUND = 3.0;        // the case's corners
FIT = 0.2;          // clearance between two printed parts

CASE_W = CELL_W + 2 * SIDE + 2 * WALL;
Z_PANEL = WALL;
Z_DISP = Z_PANEL + PANEL_T;
Z_BOARD = Z_DISP + DISP_T + WIRES;
Z_CELL = Z_BOARD + BOARD_T + SHEET;
Z_REAR = Z_CELL + CELL_T + SWELL;
CASE_T = Z_REAR + REAR_ROOM + CHARGER_T + WALL;
Z_BACK = CASE_T - WALL;                          // where the lid starts
Z_CHARGER = Z_BACK - CHARGER_T;
Z_USB = Z_CHARGER + 0.4;
CASE_L = KEY_Y + KEY_CAP / 2 + KEY_ROOM + WALL;
MID = CASE_W / 2;
TOP = WALL + PLAY;
PANEL_Y = TOP + (DISP_L - PANEL_L) / 2;           // panel centred on its board: not measured
ACTIVE_X = MID - ACTIVE_W / 2;
ACTIVE_Y = PANEL_Y + ACTIVE_IN;
USB_Y = TOP + CHARGER_W / 2;
POWER_X = MID - POWER_L / 2;
POWER_Y = TOP + CHARGER_W + GAP;

// Screws: four M2 self-tapping, 6 mm, through the lid into bosses that hang
// from the walls behind the battery.
BOSS_R = 2.4;  PILOT_D = 1.7;  SCREW_D = 2.4;  HEAD_D = 4.2;  HEAD_T = 0.8;
BOSSES = [
    [WALL + BOSS_R, WALL + BOSS_R],                        // top left, beside the charger
    [CASE_W - WALL - BOSS_R, POWER_Y + POWER_W / 2],       // right, beside the circuit
    [WALL + BOSS_R, CASE_L - WALL - BOSS_R],               // bottom left
    [CASE_W - WALL - BOSS_R, CASE_L - WALL - BOSS_R]];     // bottom right

// Keys: a printed cap in each hole, glued on the switch's stem; the
// switches lie on a backer that the lid holds.
CAP_OUT = 1.5;      // how far a cap stands out of the front
FLANGE_D = 9.0;  FLANGE_T = 1.0;  SOCKET = 2.0;
KEYS_X = [MID - KEY_PITCH, MID, MID + KEY_PITCH];
Z_STEM_TIP = WALL + FLANGE_T - SOCKET;
Z_SWITCH_BACK = Z_STEM_TIP + STEM_L + KEY_BODY;
BACKER_T = 2.0;  LEG_W = 3.0;  LEG_H = 6.0;
BACKER_Y = KEY_Y - 3.5;                       // the plate runs from here to the bottom wall
BACKER_L = CASE_L - WALL - FIT - BACKER_Y;
LEG_EXTRA = 3.0;    // the legs are this much too long: file their tips until the lid closes

module rounded(w, l, h, r) {
    translate([r, r, 0]) linear_extrude(h) offset(r) square([w - 2 * r, l - 2 * r]);
}

module body() {
    difference() {
        union() {
            difference() {
                rounded(CASE_W, CASE_L, Z_BACK, ROUND);
                translate([WALL, WALL, WALL]) rounded(CASE_W - 2 * WALL, CASE_L - 2 * WALL, Z_BACK, ROUND - WALL);
            }
            // pegs for the display's four holes: the panel rests on the wall,
            // its board on the pegs' shoulders
            for (x = [MID - DISP_W / 2 + HOLE_IN, MID + DISP_W / 2 - HOLE_IN],
                 y = [TOP + HOLE_IN, TOP + DISP_L - HOLE_IN]) translate([x, y, WALL - 0.01]) {
                cylinder(d = 5.0, h = PANEL_T + 0.01);
                cylinder(d = HOLE_D - 0.4, h = PANEL_T + DISP_T + 0.4);
            }
            // bosses for the lid's screws, with a 45 degree cone under them
            for (b = BOSSES) translate([b[0], b[1], 0]) {
                translate([0, 0, Z_REAR + BOSS_R]) cylinder(r = BOSS_R, h = Z_BACK - Z_REAR - BOSS_R);
                translate([0, 0, Z_REAR]) cylinder(r1 = 0, r2 = BOSS_R, h = BOSS_R + 0.01);
            }
        }
        for (b = BOSSES) translate([b[0], b[1], Z_REAR + 1.0]) cylinder(d = PILOT_D, h = CASE_T);
        // the window over the picture, widening towards the outside
        translate([ACTIVE_X - 0.3, ACTIVE_Y - 0.3, -0.01]) hull() {
            translate([0, 0, WALL - 0.6]) cube([ACTIVE_W + 0.6, ACTIVE_L + 0.6, 0.62]);
            translate([-0.8, -0.8, 0]) cube([ACTIVE_W + 2.2, ACTIVE_L + 2.2, 0.01]);
        }
        // the three keys' holes
        for (x = KEYS_X) translate([x, KEY_Y, -0.01]) cylinder(d = KEY_CAP + 2 * FIT, h = WALL + 0.02);
        // the board's two USB-C sockets, through the top end
        translate([MID - 12.0, -0.01, Z_BOARD - 0.5]) cube([24.0, WALL + 0.02, BOARD_T - 1.6 + 1.0]);
        // the charger's USB-C, through the right side
        translate([CASE_W - WALL - 0.01, USB_Y - USB_W / 2 - 0.3, Z_USB - 0.3])
            cube([WALL + 0.02, USB_W + 0.6, USB_H + 0.6]);
    }
}

module lid() {
    difference() {
        rounded(CASE_W, CASE_L, WALL, ROUND);
        for (b = BOSSES) translate([b[0], b[1], -0.01]) {
            cylinder(d = SCREW_D, h = WALL + 0.02);
            translate([0, 0, WALL - HEAD_T]) cylinder(d = HEAD_D, h = HEAD_T + 0.02);
        }
    }
}

// a cap, its outer face at z = 0
module cap() {
    difference() {
        union() {
            cylinder(d = KEY_CAP, h = CAP_OUT + WALL);
            translate([0, 0, CAP_OUT + WALL]) cylinder(d = FLANGE_D, h = FLANGE_T);
        }
        translate([0, 0, CAP_OUT + WALL + FLANGE_T - SOCKET]) cylinder(d = STEM_D + 2 * FIT, h = SOCKET + 0.01);
    }
}

// the plate the switches lie on, their legs through its holes. It touches the
// two side walls and the bottom wall; its two legs reach the lid, a little
// too long on purpose. Printed as drawn, the switches' side down.
module backer() {
    w = CASE_W - 2 * WALL - 2 * FIT;
    legs = Z_BACK - FIT - Z_SWITCH_BACK + LEG_EXTRA;
    difference() {
        union() {
            cube([w, BACKER_L, BACKER_T]);
            for (x = [0, w - LEG_W]) translate([x, 0, 0]) cube([LEG_W, LEG_H, legs]);
        }
        for (x = KEYS_X, dx = [-3.25, 3.25], dy = [-2.25, 2.25])
            translate([x - WALL - FIT + dx, KEY_Y - BACKER_Y + dy, -0.01]) cylinder(d = 1.6, h = BACKER_T + 0.02);
    }
}

// the three caps, printed with the flange down
module keys() {
    for (i = [0 : 2]) translate([i * (FLANGE_D + 3), 0, CAP_OUT + WALL + FLANGE_T]) rotate([180, 0, 0]) cap();
}

if (part == "body") body();
else if (part == "lid") lid();
else if (part == "keys") keys();
else if (part == "backer") backer();
else {
    color("Gainsboro") body();
    color("DimGray") translate([0, 0, Z_BACK]) lid();
    for (x = KEYS_X) color("SteelBlue") translate([x, KEY_Y, -CAP_OUT]) cap();
    color("Orange") translate([WALL + FIT, BACKER_Y, Z_SWITCH_BACK]) backer();
}
