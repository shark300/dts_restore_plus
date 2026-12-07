/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef EARC_MAT_H
#define EARC_MAT_H

#include "earc_decode.h"

/* Observed C4 MAT reference, not generic LG codec enums.
 * Keep HAL and output-block values distinct: equality in this capture does
 * not establish that the two interfaces use the same enum or units. */
enum {
    C4_MAT_HAL_RATE = 192000,
    C4_MAT_HAL_CHANNELS = 8,
    C4_MAT_HAL_ACMOD = 2,
    C4_MAT_HAL_AUDIO_MODE = 6,
    C4_MAT_HAL_CS0 = 0x09000c06,
    C4_MAT_HAL_CS2 = 0,
    C4_MAT_CLOCK_RATE = 192000,
    C4_MAT_OUTPUT_RATE = 192000,
    C4_MAT_OUTPUT_CHANNELS = 8,
    C4_MAT_OUTPUT_ACMOD = 2,
    C4_MAT_OUTPUT_CODEC = 4,
    C4_MAT_SOURCE_PORT = 0x100
};

/* Observed block-info fields, not checked by the instruction decoder.
 * In particular output+72 is checked by ed_earc_on only on the newer
 * clock ABI; its interpretation on C4 is still based on observation. */
enum {
    EARC_RENDERER_HEAD_OFFSET = 44,
    EARC_RENDERER_MAIN_OFFSET = 48,
    EARC_RENDERER_SRCBIN_OFFSET = 52,
    C4_OUTPUT_CODEC_OFFSET = 68,
    C4_OUTPUT_ACMOD_OFFSET = 80
};

/* This module uses a standalone target ABI, not Linux kernel headers.
 * Read the observed little-endian fields without alignment assumptions or
 * introducing a new kernel import. */
static ed_u32 block_read_le32(const ed_u8 *bytes, unsigned int offset) {
    const ed_u8 *p = bytes + offset;
    return (ed_u32)p[0] | ((ed_u32)p[1] << 8) |
        ((ed_u32)p[2] << 16) | ((ed_u32)p[3] << 24);
}

/* A snapshot of known fields, deliberately not a struct overlay of LG memory. */
struct output_state {
    ed_u32 type, codec, channels, rate, acmod, flag;
    ed_u8 enabled;
    int edge;
    void *source;
    ed_u32 port;
};

static int mat_output_matches(const struct output_state *out) {
    return out->type == EARC_OUTPUT_EARC &&
        out->codec == C4_MAT_OUTPUT_CODEC &&
        out->channels == C4_MAT_OUTPUT_CHANNELS &&
        out->rate == C4_MAT_OUTPUT_RATE &&
        out->acmod == C4_MAT_OUTPUT_ACMOD &&
        out->flag == 0 &&
        out->enabled == 1 &&
        out->edge == 1 &&
        out->source &&
        out->port == C4_MAT_SOURCE_PORT;
}

#endif
