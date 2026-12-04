/*
 * Back ring for the 128x64 display: two Waveshare 64x64 P2.5 panels (192 x 192 x 15 mm)
 * clamped side by side with panel-joiner.scad.
 *
 * Coordinates are as seen from the BACK of the display (the view in display_back.jpg):
 *   x  across; the seam between the panels is x = 0, the left panel is x < 0
 *   y  up; the display centre is y = 0
 *   z  out of the back; z = 0 is the panel back (top of the brass inserts), the LED face is z = -15
 *
 * The 25 mm ring stands on the panel backs, its outer face just inside the panel edge, so it
 * cannot be seen from the front. It prints as two halves. Each half follows one panel's top,
 * outer side and bottom edges and ends at the seam. Each half carries one joiner tongue: the
 * left half's at the top, the right half's at the bottom. A tongue lies against the inside of
 * the other half's wall and is screwed through it. Between the two joints the seam stays
 * open for cables.
 *
 * The left half also carries the speaker posts and the IR receiver pocket.
 *
 * Print each half as modelled (part = "left" / "right"), panel side on the bed: every feature
 * grows up from the bed, so no supports are needed.
 */

/* [What to render] */
part = "assembly"; // [assembly, left, right]

/* [Panels] */
panel_w     = 192;
panel_h     = 192;
panel_depth = 15;   // only used to draw the panels in the assembly
edge_inset  = 0.5;  // ring outer face sits this far inside the panel edge

// Brass inserts: symmetric pairs on every edge
insert_inset = 7;    // panel edge to insert centre
insert_pitch = 90;   // between the two inserts on one edge

/* [Ring] */
ring_h   = 25;
wall     = 3;
seam_gap = 0.3;   // between the two halves at the seam

/* [Screws] */
M3_clear      = 3.2;
M3_pilot      = 2.6;   // self-tapping into PLA; use 4.0 for M3 heat-set inserts
screw_len     = 10;    // M3x10
insert_engage = 4;     // thread into the brass insert (inserts are at most 6 deep)
tab_d         = 10;

/* [Joints] */
joint_len    = 30;      // tongue reaches this far past the seam
tongue_w     = 9;       // inward from the wall
tongue_h     = 9;
joint_screws = [8, 22]; // screw positions from the seam

/* [Speaker] */
spk_size   = [100, 45, 21];  // box length (x), width (y), depth (z)
spk_center = [-96, 60];      // box centre; clear of the top-edge screw tabs
spk_gap    = 1;              // speaker front face above the panel back; at most ring_h - spk_size.z
spk_ear_c  = 108;            // MEASURE: ear-hole centre to centre, along the box length
spk_ear_dy = 0;              // MEASURE: ear-hole offset across the box width from its centreline
spk_ear_z  = 5;              // ears sit this far behind the speaker front face
spk_ear_t  = 2;
spk_hole_d = 6;
post_d     = 7.5;            // must not reach the box body: under 2 * (ear centre beyond box end)

/* [IR receiver] */
ir_x      = -170;            // position along the bottom wall
ir_body   = [7, 5, 5];       // along the wall (leads exit +x), toward the wall (dome side), height
ir_dome_d = 4;
ir_fit    = 0.3;
ir_wall   = 1.6;

$fn = 64;
e   = 0.01;

ox = panel_w - edge_inset;          // outer face of a side wall, |x|
oy = panel_h / 2 - edge_inset;      // outer face of the top / bottom wall, |y|
ix = ox - wall;                     // inner faces
iy = oy - wall;
tab_h  = screw_len - insert_engage; // tab thickness under the screw head
post_h = spk_gap + spk_ear_z;       // the ears rest on the posts
ears   = [for (s = [-1, 1]) spk_center + [s * spk_ear_c / 2, spk_ear_dy]];
irp    = ir_body + [1, 1, 1] * ir_fit;  // IR pocket

assert(spk_gap + spk_size.z <= ring_h, "speaker sticks out past the back rim");

echo(str("Each half on the bed: ", panel_w + joint_len, " x ", 2 * oy, " mm"));

module rect(x0, y0, x1, y1) translate([x0, y0]) square([x1 - x0, y1 - y0]);

// Wall of one half in plan: s = -1 left, +1 right
module wall2d(s) intersection() {
    difference() {
        rect(-ox, -oy, ox, oy);
        rect(-ix, -iy, ix, iy);
    }
    if (s < 0) rect(-ox - e, -oy - e, -seam_gap / 2, oy + e);
    else       rect(seam_gap / 2, -oy - e, ox + e, oy + e);
}

// Screw tab from the wall to an insert at p. Built with the wall at +y, then turned by a.
// The screw head sits on top; tab_h of plastic under it leaves insert_engage of thread in the insert.
module tab(p, a) {
    reach = insert_inset - edge_inset - wall;  // insert centre to wall inner face
    translate(p) rotate(a) difference() {
        linear_extrude(tab_h) hull() {
            circle(d = tab_d);
            rect(-tab_d / 2, 0, tab_d / 2, reach + wall / 2);
        }
        translate([0, 0, -e]) cylinder(d = M3_clear, h = tab_h + 2 * e);
    }
}

module tabs(s) {
    for (d = [-1, 1]) {
        x = s * (panel_w / 2 + d * insert_pitch / 2);   // along the top and bottom edges
        tab([x,  panel_h / 2 - insert_inset], 0);
        tab([x, -panel_h / 2 + insert_inset], 180);
        tab([s * (panel_w - insert_inset), d * insert_pitch / 2], s < 0 ? 90 : -90);
    }
}

// Joint geometry is built for the top joint; the bottom joint is its mirror image.
module at_joint(yd) if (yd > 0) children(); else mirror([0, 1, 0]) children();

module tongue() translate([-joint_len, iy - tongue_w, 0]) cube([2 * joint_len, tongue_w + e, tongue_h]);

// Horizontal screw holes on side r of the seam, along +y from y0
module joint_holes(r, d, y0, h)
    for (x = joint_screws)
        translate([r * x, y0, tongue_h / 2]) rotate([-90, 0, 0]) cylinder(d = d, h = h);

// The speaker hangs cones-forward with its ears on these posts. Each post is tied to the top
// wall; a short spigot locates the 6 mm ear hole, and an M3 screw with a washer clamps the ear.
module speaker_posts()
    for (p = ears) {
        linear_extrude(post_h) hull() {
            translate(p) circle(d = post_d);
            rect(p.x - post_d / 2, iy, p.x + post_d / 2, iy + wall / 2);
        }
        translate([p.x, p.y, post_h]) cylinder(d = spk_hole_d - 0.3, h = spk_ear_t - 0.5);
    }

module speaker_holes()
    for (p = ears) translate([p.x, p.y, -e]) cylinder(d = M3_pilot, h = post_h + spk_ear_t);

// The receiver lies on the panel back against the bottom wall, dome looking down through
// the wall. The pocket is open top and bottom so it drops in from the back; the leads leave
// through a slot in the +x end.
module ir_block() translate([ir_x - irp.x / 2 - ir_wall, -iy - e, 0])
    cube([irp.x + 2 * ir_wall, irp.y + ir_wall + e, irp.z + ir_wall]);

module ir_pocket() {
    translate([ir_x - irp.x / 2, -iy - e, -e]) cube([irp.x, irp.y + e, irp.z + ir_wall + 2 * e]);
    translate([ir_x, -iy - wall - e, irp.z / 2]) rotate([-90, 0, 0]) cylinder(d = ir_dome_d + ir_fit, h = wall + 2 * e);
    translate([ir_x + irp.x / 2 - e, -iy + 1, 1]) cube([ir_wall + 2 * e, irp.y - 2, irp.z + ir_wall]);
}

module half(s) {
    own = s < 0 ? 1 : -1;  // the joint whose tongue this half carries: left owns the top, right the bottom
    difference() {
        union() {
            linear_extrude(ring_h) wall2d(s);
            tabs(s);
            at_joint(own) tongue();
            if (s < 0) { speaker_posts(); ir_block(); }
        }
        // pilot holes in this half's tongue, where it lies inside the other half
        at_joint(own) joint_holes(-s, M3_pilot, iy - tongue_w + 1.5, tongue_w - 1.5 + e);
        // clearance holes through this half's wall for the other half's tongue
        at_joint(-own) joint_holes(s, M3_clear, iy - e, wall + 2 * e);
        if (s < 0) { speaker_holes(); ir_pocket(); }
    }
}

if (part == "assembly") {
    color("dimgray") half(-1);
    color("slategray") half(1);
    %translate([-panel_w, -panel_h / 2, -panel_depth]) cube([2 * panel_w, panel_h, panel_depth]);
    %translate([spk_center.x - spk_size.x / 2, spk_center.y - spk_size.y / 2, spk_gap]) cube(spk_size);
}
else if (part == "left")        half(-1);
else if (part == "right")       half(1);
