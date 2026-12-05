# The player, the .fhv reader, and JPEGDEC (jpegdec/: the decoder in C, its S3 colour conversion in assembly).
idf_component_register(SRCS "videos.c" "fhv.c" "jpeg.c" "jpegdec/s3_simd_420.S" "jpegdec/s3_simd_444.S"
                       INCLUDE_DIRS "." "jpegdec"
                       REQUIRES fh1_sdk)
target_compile_definitions(${COMPONENT_LIB} PRIVATE FH1_S3_SIMD)
# JPEGDEC as it comes: its pointer alignment and bit tricks are fine on the S3, but trip these warnings.
set_source_files_properties(jpeg.c PROPERTIES COMPILE_OPTIONS
                            "-Wno-pointer-to-int-cast;-Wno-shift-negative-value;-Wno-unused-function")
