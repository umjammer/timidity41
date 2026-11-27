
add_definitions(
    [[-DDEFAULT_PATH="./"]]
)

if("${TIM41_REGENERATE_NEWTON_TABLE}")
    # calcnewton
    add_executable(calcnewton calcnewt.c)

    if(MSVC AND "${CMAKE_C_COMPILER_ID}" MATCHES "Clang")
        target_compile_options(calcnewton PRIVATE /Oi-)
    endif()

    if(MSVC)
        target_compile_options(calcnewton PRIVATE /Od)
    else()
        target_compile_options(calcnewton PRIVATE -O0)
    endif()

    add_custom_command(
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/newton_table.c"
        COMMAND calcnewton "${CMAKE_CURRENT_BINARY_DIR}/newton_table.c"
    )

    set_source_files_properties(resample.c PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/newton_table.c")
    include_directories("${CMAKE_CURRENT_BINARY_DIR}")
endif()

# timidity common

set(
    TIMIDITY_INTERFACE_DEPENDENT_SOURCE

    controls.c
    flac_a.c
    gogo_a.c
    int_synth.c
    lame_a.c
    miditrace.c
    npipe_a.c
    opus_a.c
    output.c
    playmidi.c
    portaudio_a.c
    sndfontini.c
    speex_a.c
    thread.c
    timer2.c
    timidity.c
    vorbis_a.c
    wrdt.c
    
    controls.h
    flac_a.h
    gogo_a.h
    int_synth.h
    LameEnc.h
    miditrace.h
    output.h
    portaudio_a.h
    thread.h
    timer2.h
    timidity.h
    vstwrapper.h
    wrd.h
)

add_definitions(${TIMIDITY_FE_DEFINITIONS})

add_library(
    timidity_common OBJECT

    aiff_a.c
    ao_a.c
    aq.c
    au_a.c
    audio_cnv.c
    common.c
    decode.c
	dls.cpp
	ecw.cpp
    effect.c
    envelope.c
    filter.c
    freq.c
    instrum.c
    midi_a.c
    oscillator.c
    list_a.c
    loadtab.c
    m2m.c
    mfi.c
    mfnode.c
    mix.c
    mod.c
    mod2midi.c
    modmid_a.c
    mt19937ar.c
    myini.c
    optcode.c
    quantity.c
    raw_a.c
    rcp.c
    readmidi.c
    recache.c
    resample.c
    sbkconv.c
    sffile.c
    sfitem.c
    sfz.cpp
    benchmark_a.c
    # smfconv.c
    smplfile.c
    sndfont.c
    tables.c
    version.c
    voice_effect.c
    volumecalc_a.c
    wave_a.c
    wrd_read.c

    aenc.h
    aq.h
    audio_cnv.h
    audriv.h
    common.h
    decode.h
	dls.h
    dlutils.h
	ecw.h
    filter.h
    freq.h
    instrum.h
    oscillator.h
    loadsndfontini.h
    mac_com.h
    mac_main.h
    mfnode.h
    mix.h
    mod.h
    mod2midi.h
    mt19937ar.h
    myini.h
    optcode.h
    playmidi.h
    pragmapack.h
    quantity.h
    readmidi.h
    recache.h
    resample.h
    effect.h
    sffile.h
    sfitem.h
    sflayer.h
    sfz.h
    # smfconv.h
    sndfontini.h
    sysdep.h
    tables.h
    voice_effect.h
    wrd.h

    ../vorbis-tools/vorbiscomment/vcedit.c
    ../vorbis-tools/vorbiscomment/vcedit.h
)

if(WIN32)
    target_sources(timidity_common PRIVATE
        w32_a.c
        w32_gogo.c
        wasapi_a.c
        wdmks_a.c
        w32g_ogg_dll.c
        w32_portaudio_dll.c
        w32_speex_dll.c
        w32g_vorbis_dll.c
        w32g_vorbisenc_dll.c
        w32g_vorbisfile_dll.c
        w32g_opus_dll.c
        w32_libFLAC_dll.c
        w32_libmpg123_dll.c
        w32_libOggFLAC_dll.c

        w32_a.h
        w32_gogo.h
        w32_libFLAC_dll.h
        w32_libFLAC_dll_g.h
        w32_libFLAC_dll_i.h
        w32_libOggFLAC_dll.h
        w32_libOggFLAC_dll_g.h
        w32_libOggFLAC_dll_i.h
        wasapi_a.h
        wdmks_a.h
    )
endif()

set_source_files_properties(version.c PROPERTIES OBJECT_DEPENDS "${PROJECT_BINARY_DIR}/version.h")
add_dependencies(timidity_common UpdateTim41Version)

set(
    TIMIDITY_COMMON_LIBS

    avrt
    comctl32
    setupapi
    shlwapi
    winmm
    ws2_32
)

if(NOT WIN32)
    set(TIMIDITY_COMMON_LIBS PkgConfig::TIM41_DEPS)
    list(REMOVE_ITEM TIMIDITY_INTERFACE_DEPENDENT_SOURCE npipe_a.c)
endif()

# timidity
add_executable(
    timidity

    ${TIMIDITY_INTERFACE_DEPENDENT_SOURCE}
)

target_compile_definitions(timidity PRIVATE -DIA_NCURSES -DIA_VT100)
if(WIN32)
    target_link_libraries(timidity interface libarc libunimod utils timidity_common ${TIMIDITY_COMMON_LIBS} pdcurses)
else()
    target_link_libraries(timidity interface libarc libunimod utils timidity_common ${TIMIDITY_COMMON_LIBS} curses)
endif()
install(TARGETS timidity)

if(NOT WIN32)
# libtimidity41 : embeddable synthesizer library (see tim41_api.h)
add_library(
    timidity41 SHARED

    ${TIMIDITY_INTERFACE_DEPENDENT_SOURCE}
    tim41_api.c
    tim41_api.h
)

target_compile_definitions(timidity41 PRIVATE -DANOTHER_MAIN)
target_link_libraries(timidity41 PRIVATE interface libarc libunimod utils timidity_common ${TIMIDITY_COMMON_LIBS} curses pthread)
set_target_properties(timidity41 PROPERTIES
    PUBLIC_HEADER tim41_api.h
    INSTALL_NAME_DIR "@rpath"
)
install(TARGETS timidity41 LIBRARY DESTINATION lib PUBLIC_HEADER DESTINATION include)
endif()

if(WIN32)
# twsynsrv
add_executable(
    twsynsrv

    ${TIMIDITY_INTERFACE_DEPENDENT_SOURCE}
)

target_compile_definitions(twsynsrv PRIVATE -DIA_WINSYN -DTWSYNSRV -DTWSYNG32INI)
target_link_libraries(twsynsrv interface_synsrv libarc libunimod utils timidity_common ${TIMIDITY_COMMON_LIBS})
install(TARGETS twsynsrv)

# timw32g
add_executable(
    timw32g WIN32

    ${TIMIDITY_INTERFACE_DEPENDENT_SOURCE}
)

target_compile_definitions(timw32g PRIVATE -DIA_W32GUI -D__W32G__)
target_link_libraries(timw32g interface_w32g libarc libunimod utils timidity_common ${TIMIDITY_COMMON_LIBS})
DisableMSManifest(timw32g)
install(TARGETS timw32g)

# twsyng
add_executable(
    twsyng WIN32

    ${TIMIDITY_INTERFACE_DEPENDENT_SOURCE}
)

target_compile_definitions(twsyng PRIVATE -DIA_WINSYN -DIA_W32G_SYN -D__W32G__ -DTWSYNG32 -DTWSYNG32INI)
target_link_libraries(twsyng interface_w32gsyn libarc libunimod utils timidity_common ${TIMIDITY_COMMON_LIBS})
DisableMSManifest(twsyng)
install(TARGETS twsyng)
endif()
