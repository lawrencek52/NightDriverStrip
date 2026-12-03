/*
 * panel joiner for Waveshare 64x64 LED panels with 2.5mm pitch
 *
 * attach with two allen head M3 screws 10mm long
 *
 */
delta=0.02;
fine_fn=100;

M3_clear = 3.2;             // millimeter
M3_AllenHead_height = 3.1;
M3_AllenHead_clear  = 5.75; 
M3_AllenHead_length = 10.0; // this is the thread length, the overall is near 13mm

// Note: the the depth of the threaded inserts in the display frame is max 6mm
// The spacing between threaded inserts is 15mm exactly
insert_spacing = 14.0;
block_height    = 9.0; 
wedge = tan(25)*(M3_AllenHead_clear-M3_clear);
head_offset = M3_AllenHead_length-3;

difference(){
    translate([-16,-8,0]) {
        cube([32,16,block_height]);    // the body cube
    }

    translate([insert_spacing/2,0,-delta]){
        // remove the screw holes
        cylinder(block_height+2*delta,  d=M3_clear, $fn=fine_fn);
        // a place for the screw_head
        translate([0, 0, head_offset]) {
            cylinder(block_height,  d=M3_AllenHead_clear, $fn=fine_fn);
        }
        // and a cone so it will print in any orientation
        translate([0, 0, head_offset-wedge]) {
            cylinder(wedge+delta,  d2=M3_AllenHead_clear, d1=M3_clear, $fn=fine_fn);
        }
    }
    translate([-insert_spacing/2,0,-delta]){
        // remove the screw holes
        cylinder(block_height+2*delta,  d=M3_clear, $fn=fine_fn);
        // a place for the screw_head
        translate([0, 0, head_offset]) {
            cylinder(block_height,  d=M3_AllenHead_clear, $fn=fine_fn);
        }
        // and a cone so it will print in any orientation
        translate([0, 0, head_offset-wedge]) {
            cylinder(wedge+delta,  d2=M3_AllenHead_clear, d1=M3_clear, $fn=fine_fn);
        }
    }
}
