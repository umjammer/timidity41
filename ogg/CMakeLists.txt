
add_library(
    ogg SHARED

    include/ogg/ogg.h
    include/ogg/os_types.h

    src/bitwise.c
    src/framing.c

    src/crctable.h
)

if(WIN32)
    target_sources(ogg PRIVATE win32/ogg.def)
endif()

install(TARGETS ogg)
