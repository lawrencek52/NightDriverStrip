/*
 * Back ring for the 128x64 display: two Waveshare 64x64 P2.5 panels (192 x 192 x 15 mm)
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
 * The left half also carries, outside the ring above its panel, a pod for the speaker and a
 * pod for the IR receiver, both facing forward like the LEDs. The speaker slides into its
 * sleeve from the back until it stops against a lip at each end; then two M2x10 screws through
 * the sleeve's end walls act as pins behind it.
 *
 * part = "left" / "right" come out in print orientation: back rim on the bed. Every feature
 * runs down to the rim, so nothing needs supports.
 */

/* [What to render] */
part = "assembly"; // [assembly, left, right]

/* [Panels] */
panel_w     = 192;
panel_h     = 192;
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
screw_len     = 10;    // M3x10
insert_engage = 4;     // thread into the brass insert (inserts are at most 6 deep)
tab_d         = 10;
M2_clear      = 2.4;
M2_pilot      = 1.6;   // M2 self-tapping into PLA
m2_z          = [7, 18];  // heights of the two screws in each half-to-half joint
boss          = 8;        // block on the wall end that takes those screws

/* [Panel joiner] */
joiner = [32, 16];   // as panel-joiner.scad

/* [Pods] */
pod_gap = 0.2;   // pods clear the panel edge by this much
pw      = 2;     // pod wall

/* [Speaker] */
spk_size = [100, 45, 21];  // box length (x), width (y), depth (z)
spk_x    = -90;            // speaker centre along the top edge
spk_fit  = 0.2;            // clearance each side
lip      = 2.5;            // lip in front of each end of the speaker face; keep it off the cones
lip_t    = 1.5;
pin_boss = 4;              // outside each end wall, for the retaining screw

/* [IR receiver] */
ir_x    = -170;
ir_body = [5, 7, 5];  // dome face width (x), height along the leads (y), depth (z)
ir_dome = 4;
ir_fit  = 0.3;
ir_skin = 1.2;        // front face of the pod, holed for the dome
ir_bend = 3;          // room for the leads to bend backwards

$fn = 64;
e   = 0.01;

ox = panel_w - edge_inset;            // outer face of a side wall, |x|
oy = panel_h / 2 - edge_inset;        // outer face of the top / bottom wall, |y|
ix = ox - wall;                       // inner faces
iy = oy - wall;
jg = wall / 2 + seam_gap;             // where a wall ends at the other half's G-bar
jy = insert_pitch / 2;                // seam inserts, hence joiner centre, |y|
floor_t = screw_len - insert_engage;  // plastic under an M3 head
zl  = -panel_depth;                   // LED face
py0 = panel_h / 2 + pod_gap;          // inner face of the pods

sp_in  = [spk_size.x, spk_size.y] + [2, 2] * spk_fit;
sp_out = sp_in + [2, 2] * pw;
sp_c   = [spk_x, py0 + sp_out.y / 2];
pin_z  = zl + lip_t + spk_size.z + 1.2;  // M2 pins just behind the speaker
ir_p   = ir_body + [1, 1, 1] * ir_fit;

echo(str("Left half on the bed: ", ox + joiner.x / 2, " x ", oy + py0 + sp_out.y, " mm"));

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
// It runs full height so it prints from the rim; the counterbore leaves floor_t under the head.
module tab(p, a) {
    reach = insert_inset - edge_inset - wall;  // insert centre to wall inner face
    translate(p) rotate(a) difference() {
        linear_extrude(ring_h) hull() {
            circle(d = tab_d);
            rect(-tab_d / 2, 0, tab_d / 2, reach + wall / 2);
        }
        m3_hole();
    }
}

module m3_hole() {
    translate([0, 0, -e]) cylinder(d = M3_clear, h = ring_h + 2 * e);
    translate([0, 0, floor_t]) cylinder(d = M3_head_d, h = ring_h);
}

// One ring half, built as the left one; the right one is this turned 180 degrees
module ring_half() difference() {
    union() {
        linear_extrude(ring_h) g2d();
        for (d = [-1, 1]) {
            x = -panel_w / 2 + d * insert_pitch / 2;
            tab([x,  panel_h / 2 - insert_inset], 0);
            tab([x, -panel_h / 2 + insert_inset], 180);
            tab([-panel_w + insert_inset, d * jy], 90);
        }
        // panel joiner at the end of the G-bar, across the seam
        translate([-joiner.x / 2, jy - joiner.y / 2, 0]) cube([joiner.x, joiner.y, ring_h]);
        // bottom wall end, where the other half's G-bar is screwed on
        translate([-jg - boss, -iy - e, 0]) cube([boss, boss + e, ring_h]);
    }
    for (x = [-1, 1]) translate([x * insert_inset, jy, 0]) m3_hole();
    for (z = m2_z) {
        translate([-wall / 2 - e, iy - boss / 2, z]) rotate([0, 90, 0]) cylinder(d = M2_clear, h = wall + 2 * e);
        translate([-jg + e, -iy + boss / 2, z]) rotate([0, -90, 0]) cylinder(d = M2_pilot, h = boss - 1);
    }
}

// Ties a pod spanning x0..x1 to the top wall, behind the panel (z >= 0 only)
module web(x0, x1) translate([x0, oy - wall / 2, 0]) cube([x1 - x0, py0 - oy + wall / 2 + e, ring_h]);

module speaker_pod() difference() {
    union() {
        translate([sp_c.x - sp_out.x / 2, py0, zl]) cube([sp_out.x, sp_out.y, ring_h - zl]);
        web(sp_c.x - sp_out.x / 2, sp_c.x + sp_out.x / 2);
        for (s = [-1, 1])
            translate([sp_c.x + s * (sp_out.x / 2 + pin_boss / 2) - pin_boss / 2, sp_c.y - 4, pin_z - 4])
                cube([pin_boss, 8, ring_h - pin_z + 4]);
    }
    // cavity, open at the back; at the front only the lips remain
    translate([sp_c.x - sp_in.x / 2 + lip, sp_c.y - sp_in.y / 2, zl - e]) cube([sp_in.x - 2 * lip, sp_in.y, lip_t + 2 * e]);
    translate([sp_c.x - sp_in.x / 2, sp_c.y - sp_in.y / 2, zl + lip_t]) cube([sp_in.x, sp_in.y, ring_h - zl]);
    // retaining screws; their tips stand in behind the speaker
    for (s = [-1, 1])
        translate([sp_c.x + s * (sp_in.x / 2 - e), sp_c.y, pin_z]) rotate([0, s * 90, 0]) cylinder(d = M2_pilot, h = pw + pin_boss + 2 * e);
}

// The receiver drops in from the back, dome forward against the front skin; the leads bend
// back in the room left on the panel side of the pocket.
module ir_pod() {
    y0 = py0 + pw;  // pocket's panel-side face
    difference() {
        union() {
            translate([ir_x - ir_p.x / 2 - pw, py0, zl]) cube([ir_p.x + 2 * pw, ir_bend + ir_p.y + 2 * pw, ring_h - zl]);
            web(ir_x - ir_p.x / 2 - pw, ir_x + ir_p.x / 2 + pw);
        }
        translate([ir_x - ir_p.x / 2, y0, zl + ir_skin]) cube([ir_p.x, ir_bend + ir_p.y, ring_h - zl]);
        translate([ir_x, y0 + ir_bend + ir_p.y / 2, zl - e]) cylinder(d = ir_dome + ir_fit, h = ir_skin + 2 * e);
    }
}

// Notches in the rim that take the speaker and IR wires into the ring
module wire_notches()
    for (x = [spk_x, ir_x]) translate([x - 3, iy - e, ring_h - 6]) cube([6, py0 + pw - iy + 2 * e, 6 + e]);

module left_half() difference() {
    union() { ring_half(); speaker_pod(); ir_pod(); }
    wire_notches();
}

module right_half() rotate([0, 0, 180]) ring_half();

module print_pose() translate([0, 0, ring_h]) rotate([180, 0, 0]) children();

if (part == "assembly") {
    color("dimgray") left_half();
    color("slategray") right_half();
    %translate([-panel_w, -panel_h / 2, zl]) cube([2 * panel_w, panel_h, panel_depth]);
    %translate([sp_c.x - spk_size.x / 2, sp_c.y - spk_size.y / 2, zl + lip_t]) cube(spk_size);
}
else if (part == "left")  print_pose() left_half();
else if (part == "right") print_pose() right_half();
