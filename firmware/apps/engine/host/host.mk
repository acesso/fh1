# The shared PC host (host.c) for a full-screen game. A package's host/Makefile sets GAME (its sources, from host/)
# and ENGINE (the engine files it uses, by name), then includes this:
#
#   GAME = $(addprefix ../main/,game.c draw.c)
#   ENGINE = ui.c arcade.c tone.c lowres.c
#   include ../../../engine/host/host.mk
#
# make -C host builds host/host; host/host SCRIPT OUTDIR runs it (see host.c). ../../../engine/host/sheet.py OUTDIR
# puts the shots side by side in OUTDIR/sheet.png.
EH := $(dir $(lastword $(MAKEFILE_LIST)))
ENG := $(EH)..
SDK := $(ENG)/../../components/fh1_sdk/include
FONT := $(ENG)/../../components/fh1_ui/fh1_font8.c
SRC = $(EH)host.c $(GAME) $(addprefix $(ENG)/,$(ENGINE))

host: $(SRC) $(wildcard ../main/*.h) $(wildcard $(ENG)/*.h) font.inc
	cc -DPC_HOST -O1 -g -fstack-protector-all -Wall -Wno-unused-function -Werror=implicit-function-declaration \
	   -Werror=missing-field-initializers -I. -I../main -I$(ENG) -I$(SDK) $(HOST_CFLAGS) -o $@ $(SRC) -lm

font.inc: $(FONT)
	sed -n '/static const uint8_t glyph_bitmap/,/^};/p' $(FONT) > $@

.PHONY: clean
clean:
	rm -f host font.inc
