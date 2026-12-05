# The game, plus the engine shared by the packaged games (firmware/apps/engine).
set(ENGINE ../../../engine)
idf_component_register(SRCS "corrida7.c" "${ENGINE}/ui.c" "${ENGINE}/arcade.c" "${ENGINE}/tone.c" "${ENGINE}/mode7.c"
                       INCLUDE_DIRS "." "${ENGINE}"
                       REQUIRES fh1_sdk)
