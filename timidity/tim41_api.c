/*
    TiMidity++ embeddable synthesizer API (libtimidity41)

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif /* HAVE_CONFIG_H */

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>
#include <pthread.h>

#include "timidity.h"
#include "common.h"
#include "controls.h"
#include "instrum.h"
#include "playmidi.h"
#include "readmidi.h"
#include "recache.h"
#include "output.h"
#include "aq.h"
#include "mix.h"
#include "resample.h"

#include "tim41_api.h"

/* timidity.c (compiled with ANOTHER_MAIN) */
extern void timidity_start_initialize(void);
extern int timidity_pre_load_configuration(void);
extern int timidity_post_load_configuration(void);
extern void timidity_init_player(void);
extern void timidity_init_aq_buff(void);
extern int read_config_file(const char *name, int self, int allow_missing_file);
extern void tmdy_free_config(void);
extern int got_a_configuration;
extern char *program_name;

extern int32 current_sample;
extern void reset_midi(int playing);
extern void init_load_soundfont(void);
extern void free_playmidi(void);
extern void free_mix_c(void);
extern void free_voice_pointer(void);
extern void free_effect_buffers(void);
extern void uninitialize_resampler_coeffs(void);
extern void free_drum_effect(int ch);
extern void free_soft_queue(void);
extern void free_audio_bucket(void);
extern void free_soundfonts(void);
extern void free_cache_data(void);
extern void free_freq_data(void);
extern void free_readmidi(void);
#ifdef INT_SYNTH
extern void free_int_synth(void);
#endif

static pthread_mutex_t tim41_lock = PTHREAD_MUTEX_INITIALIZER;
static int tim41_initialized = 0;
static int tim41_verbosity = -1;

/* rendered pcm fifo (int16 interleaved stereo) */
static int16 *fifo = NULL;
static int32 fifo_cap = 0;   /* in frames */
static int32 fifo_len = 0;   /* in frames */

/* sample position events are applied at */
static int32 render_pos = 0;

/* ---- control mode (silent / stderr) ---- */

static int ctl_open(int using_stdin, int using_stdout) { (void) using_stdin; (void) using_stdout; return 0; }
static void ctl_close(void) {}
static int ctl_pass_playing_list(int n, char *args[]) { (void) n; (void) args; return 0; }
static int ctl_read(ptr_size_t *valp) { (void) valp; return RC_NONE; }
static int ctl_write(const uint8 *buf, size_t size) { return (int) fwrite(buf, 1, size, stderr); }
static int ctl_cmsg(int type, int verbosity_level, const char *fmt, ...)
{
    va_list ap;
    if (tim41_verbosity < 0 && type != CMSG_FATAL)
        return 0;
    if ((type == CMSG_TEXT || type == CMSG_INFO || type == CMSG_WARNING) &&
        verbosity_level > tim41_verbosity)
        return 0;
    va_start(ap, fmt);
    fputs("timidity41: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    return 0;
}
static void ctl_event(CtlEvent *e) { (void) e; }

static ControlMode tim41_control_mode = {
    "tim41 api interface", 'F',
    "tim41",
    1, 0, 0,
    0,
    ctl_open,
    ctl_close,
    ctl_pass_playing_list,
    ctl_read,
    ctl_write,
    ctl_cmsg,
    ctl_event
};

/* ---- play mode (memory fifo) ---- */

static int pm_open_output(void) { return 0; }
static void pm_close_output(void) {}

static int fifo_reserve(int32 frames)
{
    if (fifo_cap >= frames)
        return 0;
    int32 cap = fifo_cap ? fifo_cap : 4096;
    while (cap < frames)
        cap *= 2;
    int16 *p = (int16 *) realloc(fifo, (size_t) cap * 2 * sizeof(int16));
    if (p == NULL)
        return -1;
    fifo = p;
    fifo_cap = cap;
    return 0;
}

static int32 pm_output_data(const uint8 *buf, size_t bytes)
{
    int32 frames = (int32) (bytes / (2 * sizeof(int16)));
    if (fifo_reserve(fifo_len + frames) != 0)
        return -1;
    memcpy(fifo + (size_t) fifo_len * 2, buf, (size_t) frames * 2 * sizeof(int16));
    fifo_len += frames;
    return 0;
}

static int pm_acntl(int request, void *arg)
{
    switch (request) {
    case PM_REQ_DISCARD:
    case PM_REQ_FLUSH:
        fifo_len = 0;
        return 0;
    case PM_REQ_PLAY_START:
    case PM_REQ_PLAY_END:
    case PM_REQ_OUTPUT_FINISH:
        return 0;
    case PM_REQ_RATE:
        play_mode->rate = *(int *) arg;
        return 0;
    default:
        return -1;
    }
}

static int pm_detect(void) { return 1; }

static PlayMode tim41_play_mode = {
    DEFAULT_RATE,
    PE_16BIT | PE_SIGNED,
    PF_PCM_STREAM,
    -1,
    {0, 0, 0, 0, 0},
    "tim41 memory output", 'F',
    NULL,
    pm_open_output,
    pm_close_output,
    pm_output_data,
    pm_acntl,
    pm_detect
};

/* ---- helpers ---- */

static void play_at_render_pos(MidiEvent *ev)
{
    int gch = GLOBAL_CHANNEL_EVENT_TYPE(ev->type);
    if (gch || !IS_SET_CHANNELMASK(quietchannels, ev->channel)) {
        ev->time = render_pos;
        play_event(ev);
    }
}

static void server_reset(void)
{
    kill_all_voices();
    readmidi_read_init();
    /* current_file_info is freed by free_readmidi() at tim41_close() */
    current_file_info = get_midi_file_info("TiMidity", 1);
    playmidi_stream_init();
    if (free_instruments_afterwards)
        free_instruments(0);
    change_system_mode(DEFAULT_SYSTEM_MODE);
    reset_midi(0);
    reduce_voice_threshold = 0; /* Disable auto reduction voice */
    reduce_quality_threshold = 0;
    reduce_polyphony_threshold = 0;
    auto_reduce_polyphony = 0;
    current_sample = 0;
    render_pos = 0;
    fifo_len = 0;
}

/* ---- api ---- */

const char *tim41_version(void)
{
    return timidity_version;
}

int tim41_init(const char *cfg_file, const char *cfg_string, int rate)
{
    int err = 0, i, j;

    pthread_mutex_lock(&tim41_lock);
    if (tim41_initialized) {
        pthread_mutex_unlock(&tim41_lock);
        return 0;
    }

    program_name = "timidity41";
    ctl = &tim41_control_mode;
    play_mode = &tim41_play_mode;
    if (rate > 0)
        tim41_play_mode.rate = rate;

    timidity_start_initialize();
    ctl = &tim41_control_mode;
    play_mode = &tim41_play_mode;

    opt_sf_close_each_file = 0;

    if (cfg_file != NULL && *cfg_file) {
        if (read_config_file(cfg_file, 0, 0) == 0)
            got_a_configuration = 1;
        else
            err++;
    }
    if (cfg_string != NULL && *cfg_string) {
        if (read_config_file(cfg_string, 1, 0) == 0)
            got_a_configuration = 1;
        else
            err++;
    }
    if (!got_a_configuration) {
        if (timidity_pre_load_configuration() != 0)
            err++;
    }
    err += timidity_post_load_configuration();
    if (err) {
        ctl->cmsg(CMSG_FATAL, VERB_NORMAL, "configuration error (%d), cfg: %s", err, cfg_file ? cfg_file : "(default)");
        pthread_mutex_unlock(&tim41_lock);
        return -1;
    }

    ctl = &tim41_control_mode;
    play_mode = &tim41_play_mode;
    if (rate > 0)
        play_mode->rate = rate;

    timidity_init_player();

    /* realtime settings, see alsaseq_c.c */
    opt_realtime_playing = 1; /* Enable loading patch while playing */
    allocate_cache_size = 0;  /* Don't use pre-calculated samples */
    current_keysig = (opt_init_keysig == 8) ? 0 : opt_init_keysig;
    note_key_offset = key_adjust;
    i = current_keysig + ((current_keysig < 8) ? 7 : -9), j = 0;
    while (i != 7)
        i += (i < 7) ? 5 : -7, j++;
    j += note_key_offset, j -= floor(j / 12.0) * 12;
    current_freq_table = j;

    ctl->open(0, 0);
    if (play_mode->open_output() < 0) {
        pthread_mutex_unlock(&tim41_lock);
        return -2;
    }
    if (!control_ratio) {
        control_ratio = play_mode->rate / CONTROLS_PER_SECOND;
        if (control_ratio < 1)
            control_ratio = 1;
        else if (control_ratio > MAX_CONTROL_RATIO)
            control_ratio = MAX_CONTROL_RATIO;
    }
    init_load_soundfont();
    aq_setup();
    timidity_init_aq_buff();
    aq_set_soft_queue(0.0, 0.0);
    play_mode->acntl(PM_REQ_PLAY_START, NULL);

    server_reset();

    tim41_initialized = 1;
    pthread_mutex_unlock(&tim41_lock);
    return 0;
}

void tim41_close(void)
{
    int i;

    pthread_mutex_lock(&tim41_lock);
    if (!tim41_initialized) {
        pthread_mutex_unlock(&tim41_lock);
        return;
    }
    tim41_initialized = 0;

    kill_all_voices();
    play_mode->acntl(PM_REQ_PLAY_END, NULL);
    play_mode->close_output();
    ctl->close();

    free_soft_queue();
    free_audio_bucket();
    free_instruments(0);
    free_soundfonts();
    free_cache_data();
    free_freq_data();
    free_readmidi();
    free_playmidi();
    free_mix_c();
    free_global_mblock();
    tmdy_free_config();
    free_effect_buffers();
#ifdef INT_SYNTH
    free_int_synth();
#endif
    free_voice_pointer();
    uninitialize_resampler_coeffs();
    for (i = 0; i < MAX_CHANNELS; i++)
        free_drum_effect(i);

    free(fifo);
    fifo = NULL;
    fifo_cap = fifo_len = 0;
    pthread_mutex_unlock(&tim41_lock);
}

int tim41_get_rate(void)
{
    return play_mode ? play_mode->rate : 0;
}

void tim41_send_short(int32_t message)
{
    MidiEvent ev;
    uint32 msg = (uint32) message;
    int status = msg & 0xff;

    pthread_mutex_lock(&tim41_lock);
    if (!tim41_initialized) {
        pthread_mutex_unlock(&tim41_lock);
        return;
    }

    memset(&ev, 0, sizeof(ev));
    ev.type = ME_NONE;
    ev.channel = status & 0x0f;
    ev.a = (msg >> 8) & 0x7f;
    ev.b = (msg >> 16) & 0x7f;
    switch (status & 0xf0) {
    case 0x80:
        ev.type = ME_NOTEOFF;
        break;
    case 0x90:
        ev.type = ev.b ? ME_NOTEON : ME_NOTEOFF;
        break;
    case 0xa0:
        ev.type = ME_KEYPRESSURE;
        break;
    case 0xb0:
        if (!convert_midi_control_change(ev.channel, ev.a, ev.b, &ev))
            ev.type = ME_NONE;
        break;
    case 0xc0:
        ev.type = ME_PROGRAM;
        break;
    case 0xd0:
        ev.type = ME_CHANNEL_PRESSURE;
        break;
    case 0xe0:
        ev.type = ME_PITCHWHEEL;
        break;
    case 0xf0:
        if (status == 0xff) { /* system reset */
            server_reset();
        }
        break;
    }
    if (ev.type != ME_NONE)
        play_at_render_pos(&ev);
    pthread_mutex_unlock(&tim41_lock);
}

void tim41_send_sysex(const uint8_t *data, int32_t length)
{
    MidiEvent ev;
    MidiEvent evm[260];
    int i, ne;
    uint8 *buf;

    if (data == NULL || length < 2)
        return;
    if (data[0] != 0xf0 && data[0] != 0xf7)
        return;

    pthread_mutex_lock(&tim41_lock);
    if (!tim41_initialized) {
        pthread_mutex_unlock(&tim41_lock);
        return;
    }

    buf = (uint8 *) malloc(length);
    if (buf == NULL) {
        pthread_mutex_unlock(&tim41_lock);
        return;
    }
    memcpy(buf, data, length);

    memset(&ev, 0, sizeof(ev));
    if (parse_sysex_event(buf + 1, length - 1, &ev)) {
        if (ev.type == ME_RESET) {
            int32 pos = render_pos;
            kill_all_voices();
            reset_midi(1);
            render_pos = pos;
        }
        play_at_render_pos(&ev);
    }
    if ((ne = parse_sysex_event_multi(buf + 1, length - 1, evm)) != 0) {
        for (i = 0; i < ne; i++)
            play_at_render_pos(&evm[i]);
    }
    free(buf);
    pthread_mutex_unlock(&tim41_lock);
}

int32_t tim41_render(int16_t *buffer, int32_t frames)
{
    MidiEvent ev;
    int32 step;

    if (buffer == NULL || frames <= 0)
        return 0;

    pthread_mutex_lock(&tim41_lock);
    if (!tim41_initialized) {
        memset(buffer, 0, (size_t) frames * 2 * sizeof(int16));
        pthread_mutex_unlock(&tim41_lock);
        return frames;
    }

    step = compute_buffer_size > 0 ? compute_buffer_size : 256;
    while (fifo_len < frames) {
        int32 before = fifo_len;
        render_pos += step;
        memset(&ev, 0, sizeof(ev));
        ev.type = ME_NONE;
        ev.time = render_pos;
        if (play_event(&ev) == RC_ERROR) {
            pthread_mutex_unlock(&tim41_lock);
            return -1;
        }
        if (fifo_len == before && current_sample < render_pos - step * 4) {
            /* should not happen, avoid infinite loop */
            break;
        }
    }

    if (fifo_len < frames) {
        memcpy(buffer, fifo, (size_t) fifo_len * 2 * sizeof(int16));
        memset(buffer + (size_t) fifo_len * 2, 0, (size_t) (frames - fifo_len) * 2 * sizeof(int16));
        fifo_len = 0;
    } else {
        memcpy(buffer, fifo, (size_t) frames * 2 * sizeof(int16));
        fifo_len -= frames;
        memmove(fifo, fifo + (size_t) frames * 2, (size_t) fifo_len * 2 * sizeof(int16));
    }

    pthread_mutex_unlock(&tim41_lock);
    return frames;
}

void tim41_reset(void)
{
    pthread_mutex_lock(&tim41_lock);
    if (tim41_initialized) {
        int32 pos = render_pos;
        kill_all_voices();
        change_system_mode(DEFAULT_SYSTEM_MODE);
        reset_midi(1);
        render_pos = pos;
    }
    pthread_mutex_unlock(&tim41_lock);
}

void tim41_set_verbosity(int verbosity)
{
    tim41_verbosity = verbosity;
    tim41_control_mode.verbosity = verbosity < 0 ? 0 : verbosity;
}
