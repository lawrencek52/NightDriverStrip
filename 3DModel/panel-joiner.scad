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


difference(){
    cube([32,16,block_height],center=true);    // the body cube

    // remove the screw holes
    translate([insert_spacing/2,0,-delta]){
        cylinder(block_height+3*delta,  d=M3_clear, center=true, $fn=fine_fn);
    }
    translate([-insert_spacing/2,0,-delta]){
        cylinder(block_height+3*delta,  d=M3_clear, center=true, $fn=fine_fn);
    }
    
    // remove the screw heads
    translate([insert_spacing/2, 0, block_height-M3_AllenHead_height]){
        cylinder(block_height,  d=M3_AllenHead_clear, center=true, $fn=fine_fn);
    }
    translate([-insert_spacing/2,0,block_height-M3_AllenHead_height]){
        cylinder(block_height,  d=M3_AllenHead_clear, center=true, $fn=fine_fn);
    }

}