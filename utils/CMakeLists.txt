
add_library(
    utils OBJECT

    bitset.c
    fft.c
    fft4g.c
    getopt.c
    mblock.c
    memb.c
    net.c
    nkflib.c
    strtab.c
    support.c
    timer.c

    bitset.h
    fft.h
    mac_readdir.h
    mac_util.h
    mblock.h
    memb.h
    net.h
    nkflib.h
    readdir.h
    strtab.h
    support.h
    timer.h
)

if(WIN32)
    target_sources(utils PRIVATE
        getaddrinfo.c
        readdir_win.c
    )
endif()
