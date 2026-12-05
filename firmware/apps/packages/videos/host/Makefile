# The player on the PC (host.c). From the package's folder: make -C host, then host/suite.sh.
# JPEGDEC's plain C (NO_SIMD): the FH1 runs the same, but for its colour conversion (jpegdec/s3_simd_420.S).
SRC = host.c $(addprefix ../main/,videos.c fhv.c jpeg.c)
FONT = ../../../../components/fh1_ui/fh1_font8.c
WRAP = -Wl,--wrap=vjpeg_decode,--wrap=fopen,--wrap=opendir,--wrap=fread,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free

host: $(SRC) ../main/*.h ../main/jpegdec/* font.inc
	cc -DPC_HOST -D__LINUX__ -DNO_SIMD -O1 -g -fstack-protector-all -Wall -Wno-unused-function \
	   -Wno-pointer-to-int-cast -Wno-shift-negative-value -Wno-misleading-indentation \
	   -I. -I../main -I../main/jpegdec -I../../../../components/fh1_sdk/include $(WRAP) -o $@ $(SRC) -lm

font.inc: $(FONT)
	sed -n '/static const uint8_t glyph_bitmap/,/^};/p' $(FONT) > $@
