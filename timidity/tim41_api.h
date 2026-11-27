/*
    TiMidity++ embeddable synthesizer API (libtimidity41)

    A small pull-model API intended to be called through FFI
    (e.g. Java Foreign Function & Memory API, JEP 454).

    - events are applied at the current render position
    - PCM is pulled by the caller as signed 16bit little-endian interleaved stereo

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef TIM41_API_H
#define TIM41_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#define TIM41_API __declspec(dllexport)
#else
#define TIM41_API __attribute__((visibility("default")))
#endif

/** returns library version string */
TIM41_API const char *tim41_version(void);

/**
 * initializes the synthesizer.
 * @param cfg_file timidity.cfg path, may be NULL (default config search is used)
 * @param cfg_string configuration text (e.g. "soundfont /path/to.sf2"), may be NULL
 * @param rate output sample rate (e.g. 44100)
 * @return 0 on success
 */
TIM41_API int tim41_init(const char *cfg_file, const char *cfg_string, int rate);

/** releases the synthesizer */
TIM41_API void tim41_close(void);

/** output sample rate, valid after init */
TIM41_API int tim41_get_rate(void);

/** sends a short midi message: status | data1 << 8 | data2 << 16 */
TIM41_API void tim41_send_short(int32_t message);

/** sends a sysex message, data includes leading 0xf0 (or 0xf7) */
TIM41_API void tim41_send_sysex(const uint8_t *data, int32_t length);

/**
 * renders pcm.
 * @param buffer destination, signed 16bit interleaved stereo
 * @param frames number of frames to render
 * @return number of frames written (== frames), negative on error
 */
TIM41_API int32_t tim41_render(int16_t *buffer, int32_t frames);

/** all notes off, reset controllers */
TIM41_API void tim41_reset(void);

/** sets verbosity of the message output to stderr (-1: silent, 0: normal ...) */
TIM41_API void tim41_set_verbosity(int verbosity);

#ifdef __cplusplus
}
#endif

#endif /* TIM41_API_H */
