// Gen9 SIMD16. r122:r125 carry normalized backdrop and client coordinates.
// BTI 1 / sampler 0 is the bilinear backdrop. BTI 2 / sampler 1 is the
// nearest-filtered premultiplied window surface. Output has opaque alpha.
pln (16|M0) r122.0<1>:f r6.0<0;1,0>:f r2.0<8;8,1>:f
pln (16|M0) r124.0<1>:f r6.4<0;1,0>:f r2.0<8;8,1>:f
send (16|M0) r96:uw r122:f 0x2 0x08840001
// The batch builder specializes these four immediate coordinates for a clipped
// client. It omits the identity transform when the whole client is visible.
mul (16|M0) r122.0<1>:f r122.0<8;8,1>:f 1.0:f
mul (16|M0) r124.0<1>:f r124.0<8;8,1>:f 1.0:f
add (16|M0) r122.0<1>:f r122.0<8;8,1>:f 0.0:f
add (16|M0) r124.0<1>:f r124.0<8;8,1>:f 0.0:f
send (16|M0) r104:uw r122:f 0x2 0x08840102
add (16|M0) r90.0<1>:f -r110.0<8;8,1>:f 1.0:f
mul (16|M0) r113.0<1>:f r96.0<8;8,1>:f r90.0<8;8,1>:f
mul (16|M0) r115.0<1>:f r98.0<8;8,1>:f r90.0<8;8,1>:f
mul (16|M0) r117.0<1>:f r100.0<8;8,1>:f r90.0<8;8,1>:f
add (16|M0) r113.0<1>:f r113.0<8;8,1>:f r104.0<8;8,1>:f
add (16|M0) r115.0<1>:f r115.0<8;8,1>:f r106.0<8;8,1>:f
add (16|M0) r117.0<1>:f r117.0<8;8,1>:f r108.0<8;8,1>:f
mov (16|M0) r119.0<1>:f 1.0:f
send (16|M0) null:uw r113:f 0x5 0x10031000 {EOT}
