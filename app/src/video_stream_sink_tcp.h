#ifndef SC_VIDEO_STREAM_SINK_TCP_H
#define SC_VIDEO_STREAM_SINK_TCP_H

#include "common.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "trait/packet_sink.h"
#include "util/net.h"

/**
 * TCP video stream sink.
 *
 * It exposes the encoded video packets (AVPacket) over TCP using a framed
 * protocol (length-prefixed) suitable for Electron/Node.js consumption.
 *
 * This module is intentionally self-contained and only hooks into the existing
 * packet_sink fan-out mechanism (no change to adb/server/encoder behavior).
 */
struct sc_video_stream_sink_tcp {
    struct sc_packet_sink packet_sink;

    // listening socket (raw socket, managed here for non-blocking I/O)
    sc_raw_socket listen_sock;

    // cached codec/video info (from AVCodecContext passed to open())
    uint32_t codec_id; // AVCodecID stored as uint32_t to avoid exposing FFmpeg types
    uint32_t width;
    uint32_t height;

    // last config packet (SPS/PPS for H.264), as received from scrcpy demuxer
    uint8_t *last_config;
    uint32_t last_config_size;
    bool has_config;

    // internal client list (opaque here)
    void *clients;
    size_t client_count;

    uint16_t port;
};

void
sc_video_stream_sink_tcp_init(struct sc_video_stream_sink_tcp *sink,
                              uint16_t port);

#endif

