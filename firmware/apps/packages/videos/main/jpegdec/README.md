# JPEGDEC

[JPEGDEC](https://github.com/bitbank2/JPEGDEC) by Larry Bank (BitBank Software), Apache License 2.0 (`LICENSE`),
at commit ff585f2: `JPEGDEC.h`, `jpeg.inl` and the ESP32-S3 colour conversion (`s3_simd_420.S`, `s3_simd_444.S`).

Changed for the FH1: with `FH1_S3_SIMD` defined, `jpeg.inl` calls the S3 colour conversion from C, and the two
`.S` files build without Arduino (the library's own switches are for Arduino and C++ only); with `FH1_JPEGDEC` defined, its C API
(`JPEG_openRAM`, `JPEG_decode`...) builds on any platform, not only the few it lists; `fh1_jpeg_simd` turns the S3
colour conversion off at run time (`vjpeg_simd` in `../jpeg.c`).

The S3 conversion stores with `ee.vst.128`, which ignores an address's low 4 bits: the picture it writes into (the
framebuffer) must be 16-byte aligned, and its width a multiple of 16 pixels.
