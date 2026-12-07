// Gen9 SIMD16. Normalized BTI 1/2/3 Y, U and V share bilinear sampler 0.
// The batch patches the six float constants for the source color matrix.
pln (16|M0) r122.0<1>:f r6.0<0;1,0>:f r2.0<8;8,1>:f
pln (16|M0) r124.0<1>:f r6.4<0;1,0>:f r2.0<8;8,1>:f
send (16|M0) r80:uw r122:f 0x2 0x08840001
send (16|M0) r88:uw r122:f 0x2 0x08840002
send (16|M0) r96:uw r122:f 0x2 0x08840003
add (16|M0) r80.0<1>:f r80.0<8;8,1>:f -0.0627451:f
add (16|M0) r88.0<1>:f r88.0<8;8,1>:f -0.5019608:f
add (16|M0) r96.0<1>:f r96.0<8;8,1>:f -0.5019608:f
mul (16|M0) r80.0<1>:f r80.0<8;8,1>:f 1.1640625:f
mul (16|M0) r113.0<1>:f r96.0<8;8,1>:f 1.79296875:f
mul (16|M0) r115.0<1>:f r88.0<8;8,1>:f -0.21484375:f
mul (16|M0) r117.0<1>:f r88.0<8;8,1>:f 2.11328125:f
mul (16|M0) r100.0<1>:f r96.0<8;8,1>:f -0.53125:f
add (16|M0) r113.0<1>:f r113.0<8;8,1>:f r80.0<8;8,1>:f
add (16|M0) r115.0<1>:f r115.0<8;8,1>:f r100.0<8;8,1>:f
add (16|M0) r117.0<1>:f r117.0<8;8,1>:f r80.0<8;8,1>:f
add (16|M0) r115.0<1>:f r115.0<8;8,1>:f r80.0<8;8,1>:f
mov (16|M0) r119.0<1>:f 1.0:f
send (16|M0) null:uw r113:f 0x5 0x10031000 {EOT}
