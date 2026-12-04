/*
 * Back ring for the 128x64 display: two Waveshare 64x64 P2.5 panels (160 x 160 x 15 mm)
 * side by side.
 *
 * Coordinates are as seen from the BACK of the display (the view in display_back.jpg):
 *   x  across; the seam between the panels is x = 0, the left panel is x < 0
 *   y  up; the display centre is y = 0
 *   z  out of the back; z = 0 is the panel back (top of the brass inserts), the LED face is z = -15
 *
 * The 25 mm ring stands on the panel backs, its outer face just inside the panel edge, so it
 * cannot be seen from the front. It prints as two halves, each shaped like a G: the C follows
 * one panel's top, outer side and bottom edges, and the bar runs along the seam to a panel
 * joiner that clamps the two panels together through the seam inserts. These joiners replace
 * the separate panel-joiner.scad parts. The left half's G-bar is at the top of the seam, the
 * right half's at the bottom (the right half is the left half turned 180 degrees). Between the
 * two joiners the seam stays open for cables. Each G-bar is screwed to the end of the other
 * half's wall with two M2x10 self-tapping screws.
 *
 * The display hangs above a doorway, back against the wall. An ear on each end wall, at the
 * top (mount_ear / mount_screw from Sliding-Door/3D/mounting.scad), takes a countersunk wood
 * screw into the wall. The head trim of the door stands off the wall below the display, so
 * the bottom of the ring is notched across its full width to clear it. Screws under the notch
 * have shallower counterbores (M3x8, not M3x10) so their heads stay clear of the trim, and the
 * bottom half-to-half joint takes one M2 screw instead of two.
 *
 * Beside the ends of the display, facing forward like the LEDs and above the trim notch, the
 * left half holds the speaker and the right half holds the IR receiver in a small pocket,
 * level with the speaker's centre. The speaker has
 * a full-depth indent in each corner with a mounting tab across it, 5 mm in front of the
 * speaker's back face. The speaker sits 10 mm behind the LED face, which puts its tabs behind
 * the panel back. Only the two tabs next to the ring are held: a support from the end wall
 * stands in front of each one, with a spigot that locates in the tab's 6 mm hole. An M2x10
 * self-tapping screw with an M3 washer (it spans the 6 mm hole) goes in from the back through
 * the tab into the support, so no screw head shows from the front. The IR pocket's window is
 * level with the panel back, beside the panel edge. Holes in the end walls pass the speaker
 * wires (beside the speaker's top end, so fit it with the wires leaving upward) and the IR
 * leads into the ring.
 *
 * Both halves come out as modelled: print them panel side on the bed, no supports needed (the
 * ear gussets are 65 degrees from vertical). Printed rim down instead, the notched bottom
 * would hang in the air.
 */

/* [What to render] */
part = "assembly"; // [assembly, left, right, speaker]

/* [Panels] */
panel_w     = 160;
panel_h     = 160;
panel_depth = 15;
edge_inset  = 0.5;   // ring outer face sits this far inside the panel edge

// Brass inserts: symmetric pairs, 7 mm in from every edge, the seam edges included
insert_inset = 7;
insert_pitch = 90;   // between the two inserts on one edge

/* [Ring] */
ring_h   = 25;
wall     = 3;
seam_gap = 0.3;      // between a G-bar and the end of the other half's wall

/* [Screws] */
M3_clear      = 3.2;
M3_head_d     = 6.0;   // Allen head 5.5 plus clearance
M3_head_h     = 3;
screw_len     = 10;    // M3x10 and M2x10
insert_engage = 4;     // thread into the brass insert (inserts are at most 6 deep)
tab_d         = 10;
M2_clear      = 2.4;
M2_pilot      = 1.6;   // M2 self-tapping into PLA
m2_z          = [7, 18];  // heights of the M2 screws in each half-to-half joint
boss          = 8;        // block on the wall end that takes the other half's screws

/* [Wall mounting] */
trim_top   = 125;   // panel top edge down to the top of the door trim
trim_depth = 16.5;  // how far the trim stands off the wall
trim_clear = 1;
ear_size   = 15;    // mount_ear, as in mounting.scad
ear_thick  = 3;

notch_y = panel_h / 2 - trim_top + trim_clear;  // top of the trim notch
notch_z = ring_h - trim_depth - trim_clear;     // ring height left under the notch

/* [Panel joiner] */
joiner_x = [-16, 16];  // block extent across the seam, as panel-joiner.scad
joiner_w = 16;         // along the seam, as panel-joiner.scad

/* [Speaker and IR] */
pod_gap    = 0.2;  // the speaker and IR pocket clear the panel edge by this much
wire_z     = 16;   // height of the IR lead hole through the end wall
spk_wire_z = 4;    // the speaker wire hole sits low, near where the wires leave the speaker

/* [Speaker] */
spk_size   = [100, 45, 21];  // box length (y), width (x), depth (z)
spk_y      = notch_y + spk_size.x / 2;  // speaker centre along the end: as low as the notch allows
spk_recess = 10;             // speaker front face behind the LED face
spk_notch  = 10;    // MEASURE: corner indent, square
spk_hole_c = 4.5;   // MEASURE: tab hole centre from the box's outer edges
spk_hole_d = 6;
spk_tab_od = 8;     // 1 mm of tab around the hole
spk_tab_z  = 5;     // tab back face in front of the speaker back face
spk_tab_t  = 2;
spk_cone_d = 38;    // MEASURE: the two cone surrounds, for the model only
spk_cone_p = 50;    // MEASURE: their centre spacing
spk_wire   = 1;     // end the wires leave from: +1 top (toward the IR receiver), -1 bottom
post_d     = 8;     // support behind each tab: covers the tab ring, so the washer clamps against it
spig_h     = 1.6;   // spigot into the tab hole, a little under the tab thickness

/* [IR receiver] */
ir_y    = spk_y;      // on the right end, level with the speaker on the left
ir_body = [7, 5, 5];  // along the leads (x, leads toward the panel), dome face width (y), depth (z)
ir_dome = 4;
ir_fit  = 0.3;
ir_recess = panel_depth;  // pocket front face behind the LED face: level with the panel back, so the half prints flat
ir_skin = 1.2;        // front face of the pocket, holed for the dome
ir_win  = 5;          // window diameter behind the skin; it opens out at 45 degrees to the front
ir_bend = 6;          // room for the leads to bend backwards
iw      = 2;          // IR pocket wall

$fn = 64;
e   = 0.01;

ox = panel_w - edge_inset;            // outer face of a side wall, |x|
oy = panel_h / 2 - edge_inset;        // outer face of the top / bottom wall, |y|
ix = ox - wall;                       // inner faces
iy = oy - wall;
jg = wall / 2 + seam_gap;             // where a wall ends at the other half's G-bar
jy = insert_pitch / 2;                // seam inserts, hence joiner centre, |y|
floor_t = screw_len - insert_engage;  // plastic under an M3 head
floor_lo = min(floor_t, notch_z - M3_head_h - 0.5);  // under the notch: the head stays below it
m2_lo   = [notch_z / 2];              // the one M2 screw in the joint under the notch
zl  = -panel_depth;                   // LED face
px  = -panel_w - pod_gap;             // the speaker and IR pocket stand this far out
xw  = -ox + wall / 2;                 // behind the panel, they reach into the end wall to here

zs  = zl + spk_recess;                // speaker front face
tf  = zs + spk_size.z - spk_tab_z - spk_tab_t;  // front face of the speaker tabs: top of the supports
hx  = px - spk_hole_c;                // the held tab holes, next to the ring: x
hy  = [for (s = [-1, 1]) spk_y + s * (spk_size.x / 2 - spk_hole_c)];  // and y
ir_p  = ir_body + [1, 1, 1] * ir_fit;
ir_ox = ir_p.x + ir_bend + 2 * iw;    // IR pocket block depth in x

echo(str("Each half on the bed: ", max(ox + ear_size, -px + ir_ox, -px + spk_hole_c + post_d / 2) + joiner_x[1], " x ", 2 * oy, " mm"));
echo(str("Under the trim notch use M3x", floor_lo + insert_engage, " screws"));

module rect(x0, y0, x1, y1) translate([x0, y0]) square([x1 - x0, y1 - y0]);

// Left half in plan: the C, plus the top wall carried across to the G-bar, plus the bar
module g2d() {
    intersection() {
        difference() {
            rect(-ox, -oy, ox, oy);
            rect(-ix, -iy, ix, iy);
        }
        rect(-ox - e, -oy - e, -jg, oy + e);
    }
    rect(-jg - e, iy, wall / 2, oy);
    rect(-wall / 2, jy, wall / 2, iy + e);
}

// Screw column from the wall to an insert at p, built with the wall at +y, then turned by a.
// The counterbore leaves floor_t under the head.
module tab(p, a, fl) {
    reach = insert_inset - edge_inset - wall;  // insert centre to wall inner face
    translate(p) rotate(a) difference() {
        linear_extrude(ring_h) hull() {
            circle(d = tab_d);
            rect(-tab_d / 2, 0, tab_d / 2, reach + wall / 2);
        }
        m3_hole(fl);
    }
}

module m3_hole(fl = floor_t) {
    wedge = tan(25)*(M3_head_d-M3_clear);
    translate([0, 0, -e]) cylinder(d = M3_clear, h = ring_h + 2 * e);
    translate([0, 0, fl-wedge]) cylinder(d1 = M3_clear, d2=M3_head_d, h = wedge);
    translate([0, 0, fl]) cylinder(d = M3_head_d, h = ring_h);
}

// Floor under an M3 head at world height y: shallower where the head is under the trim notch
function m3_floor(y) = y - M3_head_d / 2 < notch_y ? floor_lo : floor_t;

// One ring half, built as the left one; the right one is this turned 180 degrees. s is the
// sign of the world y of this half's +y (1 left, -1 right): it says which screws sit under the
// trim notch.
module ring_half(s) difference() {
    union() {
        linear_extrude(ring_h) g2d();
        for (d = [-1, 1]) {
            x  = -panel_w / 2 + d * insert_pitch / 2;
            yt = panel_h / 2 - insert_inset;
            tab([x,  yt], 0, m3_floor(s * yt));
            tab([x, -yt], 180, m3_floor(-s * yt));
            tab([-panel_w + insert_inset, d * jy], 90, m3_floor(s * d * jy));
        }
        // panel joiner at the end of the G-bar, across the seam
        translate([joiner_x[0], jy - joiner_w / 2, 0]) cube([joiner_x[1] - joiner_x[0], joiner_w, ring_h]);
        // bottom wall end, where the other half's G-bar is screwed on
        translate([-jg - boss, -iy - e, 0]) cube([boss, boss + e, ring_h]);
    }
    for (x = [-1, 1]) translate([x * insert_inset, jy, 0]) m3_hole(m3_floor(s * jy));
    m2y = iy - boss / 2;
    for (z = s * m2y < notch_y ? m2_lo : m2_z)
        translate([-wall / 2 - e, m2y, z]) rotate([0, 90, 0]) cylinder(d = M2_clear, h = wall + 2 * e);
    for (z = -s * m2y < notch_y ? m2_lo : m2_z)
        translate([-jg + e, -m2y, z]) rotate([0, -90, 0]) cylinder(d = M2_pilot, h = boss - 1);
}

// Wall ear and its countersunk wood screw, from Sliding-Door/3D/mounting.scad. The plate lies
// on z = 0 (the wall) and its x = ear_size edge joins the case; a 65 degree gusset under the
// plate makes it printable at any angle.
module mount_ear(ear_thick = 3, ear_size = 15)
{
    ear_wedge = [
            [0,ear_size],
            [-tan(25)*ear_size, ear_size],
            [0,0]
        ];
    difference() {
        union() {
            cube([ear_size, ear_size, ear_thick]);
            translate([0, ear_size, ear_thick]) rotate([0,90, -90])
                linear_extrude(height = ear_size) polygon(points=ear_wedge);
        }
        translate([ear_size/2, ear_size/2, ear_thick]) mount_screw();
    }
}
module mount_screw()
{
    head_diam=10;
    body_diam=5;
    translate([0, 0, 10]) rotate([0, 180, 0]) {
        cylinder(h=10, d=head_diam);
        cylinder(h=30, d=body_diam);
        translate([0, 0, 10-e])
            cylinder(d1=head_diam, d2=body_diam, h=tan(25)*(head_diam-body_diam));
    }
}

// The ear on the left end wall, flush with the top, its plate on the wall (the ring's back rim)
module ear() translate([-ox - ear_size + e, oy - ear_size, ring_h]) mirror([0, 0, 1])
    mount_ear(ear_thick, ear_size);

// Clearance for the door trim, across the whole bottom of the back
module trim_notch() translate([-2 * ox - 100, -oy - 100, notch_z]) cube([4 * ox + 200, notch_y + oy + 100, ring_h]);

// The speaker, front face on z = 0 facing -z, its corner at the origin. Used to check the fit.
module speaker() {
    W = spk_size.y; L = spk_size.x; D = spk_size.z; n = spk_notch; c = spk_hole_c;
    color("black") difference() {
        cube([W, L, D]);
        for (x = [0, W - n], y = [0, L - n]) translate([x, y, -e]) cube([n, n, D + 2 * e]);
        for (y = [-1, 1]) translate([W / 2, L / 2 + y * spk_cone_p / 2, -e]) cylinder(d = spk_cone_d, h = 1.5);
    }
    // corner tabs: a ring round the hole, joined to the box across the indent
    for (mx = [0, 1], my = [0, 1]) translate([mx * W, my * L, D - spk_tab_z - spk_tab_t]) scale([1 - 2 * mx, 1 - 2 * my, 1])
        color("black") linear_extrude(spk_tab_t) difference() {
            hull() {
                translate([c, c]) circle(d = spk_tab_od);
                translate([c, c]) square(n - c + e);
            }
            translate([c, c]) circle(d = spk_hole_d);
        }
    // the wires leave the end
    for (i = [0, 1]) color(i ? "red" : "black")
        translate([W / 2 + (i - 0.5) * 2.5, spk_wire < 0 ? 0 : L, D / 2]) rotate([spk_wire * -90, 0, 0]) cylinder(d = 1.8, h = 12);
}

// Supports in front of the two speaker tabs next to the ring, tied to the end wall. The tabs'
// indents run the full depth of the speaker, so the supports clear the speaker body.
module speaker_mount()
    for (y = hy) difference() {
        union() {
            linear_extrude(tf) hull() {
                translate([hx, y]) circle(d = post_d);
                rect(hx, y - post_d / 2, xw, y + post_d / 2);
            }
            translate([hx, y, tf - e]) cylinder(d = spk_hole_d - 0.4, h = spig_h + e);
        }
        translate([hx, y, -e]) cylinder(d = M2_pilot, h = tf + spig_h + 2 * e);
    }

// Built at the left end like the speaker; the right half takes it mirrored.
// The receiver drops in from the back, dome forward against the skin; the leads bend back in
// the room left on the panel side of the pocket.
module ir_pod() {
    z0 = zl + ir_recess;  // pocket front face
    y0 = ir_y - ir_p.y / 2 - iw;
    difference() {
        union() {
            translate([px - ir_ox, y0, z0]) cube([ir_ox, ir_p.y + 2 * iw, ring_h - z0]);
            translate([px - e, y0, 0]) cube([xw - px + e, ir_p.y + 2 * iw, ring_h]);  // behind the panel only
        }
        translate([px - iw - ir_bend - ir_p.x, ir_y - ir_p.y / 2, z0 + ir_skin]) cube([ir_bend + ir_p.x, ir_p.y, ring_h - z0]);
        translate([px - iw - ir_bend - ir_p.x / 2, ir_y, z0 - e])
            cylinder(d1 = ir_win + 2 * ir_skin, d2 = ir_win, h = ir_skin + 2 * e);
    }
}

// Speaker wires through the end wall, beside the end they leave from
module spk_wire_hole()
    translate([-ox - e, spk_y + spk_wire * (spk_size.x / 2 + 4), spk_wire_z]) rotate([0, 90, 0]) cylinder(d = 6, h = wall + 2 * e);

// IR leads through the pocket's inner wall and the end wall
module ir_lead_hole()
    translate([px - iw - e, ir_y, wire_z]) rotate([0, 90, 0]) cylinder(d = 4, h = -ix - px + iw + 2 * e);

module left_half() difference() {
    union() {
        ring_half(1);
        speaker_mount();
        ear();
    }
    spk_wire_hole();
    trim_notch();
}

module right_half() difference() {
    union() {
        rotate([0, 0, 180]) ring_half(-1);
        mirror([1, 0, 0]) {
            ir_pod();
            ear();
        }
    }
    mirror([1, 0, 0]) ir_lead_hole();
    trim_notch();
}

if (part == "assembly") {
    color("dimgray") left_half();
    color("slategray") right_half();
    %translate([-panel_w, -panel_h / 2, zl]) cube([2 * panel_w, panel_h, panel_depth]);
    translate([px - spk_size.y, spk_y - spk_size.x / 2, zs]) speaker();
}
else if (part == "left")  left_half();
else if (part == "right") right_half();
else if (part == "speaker") speaker();
