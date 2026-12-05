# The game, plus the engine shared by the packaged games (firmware/apps/engine).
set(ENGINE ../../../engine)
idf_component_register(SRCS "plataformas.c" "${ENGINE}/ui.c" "${ENGINE}/arcade.c" "${ENGINE}/tone.c" "${ENGINE}/lowres.c"
                       INCLUDE_DIRS "." "${ENGINE}"
                       REQUIRES fh1_sdk)
