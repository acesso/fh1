# The game, plus the engine shared by the packaged games (firmware/apps/engine).
set(ENGINE ../../../engine)
idf_component_register(SRCS "vetorial.c" "${ENGINE}/ui.c" "${ENGINE}/arcade.c" "${ENGINE}/tone.c" "${ENGINE}/lowres.c"
                            "${ENGINE}/w3d.c"
                       INCLUDE_DIRS "." "${ENGINE}"
                       REQUIRES fh1_sdk)
