#include "video_stream_sink_tcp.h"

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
# include <winsock2.h>
# include <ws2tcpip.h>
  typedef int socklen_t;
#else
# include <arpa/inet.h>
# include <fcntl.h>
# include <netinet/in.h>
# include <netinet/tcp.h>
# include <sys/socket.h>
# include <sys/types.h>
# include <unistd.h>
#endif

#include "util/binary.h"
#include "util/log.h"

/** Downcast packet_sink to sc_video_stream_sink_tcp */
#define DOWNCAST(SINK) container_of(SINK, struct sc_video_stream_sink_tcp, packet_sink)

// Protocol constants (must match the user-specified protocol)
#define SC_TCP_MAGIC_BE 0x5343 /* 'S''C' */
#define SC_TCP_TYPE_VIDEO_FRAME 0x01
#define SC_TCP_TYPE_META        0x02

#define SC_TCP_FLAG_KEYFRAME     (1u << 0)
#define SC_TCP_FLAG_CONFIG       (1u << 1)
#define SC_TCP_FLAG_DISCONTINUITY (1u << 2)
#define SC_TCP_FLAG_EOS          (1u << 3)

// Header layout:
// | magic(2) | type(1) | flags(1) | pts(8) | length(4) | payload |
#define SC_TCP_HEADER_SIZE 16

static bool
is_annexb_start(const uint8_t *data, uint32_t len) {
    if (len < 3) {
        return false;
    }
    // 00 00 01
    if (data[0] == 0x00 && data[1] == 0x00 && data[2] == 0x01) {
        return true;
    }
    if (len >= 4 && data[0] == 0x00 && data[1] == 0x00 && data[2] == 0x00 && data[3] == 0x01) {
        return true;
    }
    return false;
}

static bool
avcc_to_annexb(const uint8_t *data, uint32_t len, uint8_t **out, uint32_t *out_len) {
    if (len < 4) {
        return false;
    }

    size_t pos = 0;
    size_t total = 0;
    while (pos + 4 <= len) {
        uint32_t n = sc_read32be(&data[pos]);
        pos += 4;
        if (!n || pos + n > len) {
            return false;
        }
        total += 4 + n; // start code + NAL
        pos += n;
    }
    if (pos != len) {
        return false;
    }

    uint8_t *buf = malloc(total);
    if (!buf) {
        return false;
    }

    pos = 0;
    size_t w = 0;
    while (pos + 4 <= len) {
        uint32_t n = sc_read32be(&data[pos]);
        pos += 4;
        // start code
        buf[w++] = 0x00;
        buf[w++] = 0x00;
        buf[w++] = 0x00;
        buf[w++] = 0x01;
        memcpy(&buf[w], &data[pos], n);
        w += n;
        pos += n;
    }

    *out = buf;
    *out_len = (uint32_t) w;
    return true;
}

static bool
ensure_annexb(const uint8_t *data, uint32_t len, const uint8_t **out,
              uint32_t *out_len, uint8_t **owned) {
    *owned = NULL;
    if (is_annexb_start(data, len)) {
        *out = data;
        *out_len = len;
        return true;
    }

    uint8_t *converted = NULL;
    uint32_t converted_len = 0;
    if (avcc_to_annexb(data, len, &converted, &converted_len)) {
        *out = converted;
        *out_len = converted_len;
        *owned = converted;
        return true;
    }

    // Fallback: keep original (format unknown)
    LOGW("tcp-video: failed to convert to Annex-B, sending original payload");
    *out = data;
    *out_len = len;
    return false;
}

struct sc_tcp_video_client {
    sc_raw_socket sock;
    bool waiting_keyframe;
    bool sent_meta;
    bool pending_discontinuity;
};

static inline bool
sc_raw_socket_is_valid(sc_raw_socket sock) {
    return sock != SC_RAW_SOCKET_NONE;
}

static inline void
sc_raw_socket_close(sc_raw_socket sock) {
#ifdef _WIN32
    closesocket(sock);
#else
    close(sock);
#endif
}

static bool
set_nonblocking(sc_raw_socket sock) {
#ifdef _WIN32
    u_long mode = 1;
    return ioctlsocket(sock, FIONBIO, &mode) == 0;
#else
    int flags = fcntl(sock, F_GETFL, 0);
    if (flags == -1) {
        return false;
    }
    return fcntl(sock, F_SETFL, flags | O_NONBLOCK) != -1;
#endif
}

static bool
set_tcp_nodelay(sc_raw_socket sock) {
    int value = 1;
    return setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (const void *) &value,
                      sizeof(value)) == 0;
}

static bool
set_socket_send_buffer(sc_raw_socket sock, int size) {
    // Increase send buffer to handle large keyframes (e.g., 2MB)
    return setsockopt(sock, SOL_SOCKET, SO_SNDBUF, (const void *) &size,
                      sizeof(size)) == 0;
}

static void
set_no_sigpipe(sc_raw_socket sock) {
#ifdef __APPLE__
    int value = 1;
    // Best-effort: if it fails, send() may raise SIGPIPE on a closed socket
    (void) setsockopt(sock, SOL_SOCKET, SO_NOSIGPIPE, &value, sizeof(value));
#else
    (void) sock;
#endif
}

static int
get_last_socket_error(void) {
#ifdef _WIN32
    return WSAGetLastError();
#else
    return errno;
#endif
}

static bool
is_would_block(int err) {
#ifdef _WIN32
    return err == WSAEWOULDBLOCK;
#else
    return err == EAGAIN || err == EWOULDBLOCK;
#endif
}

static const char *
codec_id_to_name(uint32_t codec_id_u32) {
    enum AVCodecID codec_id = (enum AVCodecID) codec_id_u32;
    switch (codec_id) {
        case AV_CODEC_ID_H264:
            return "h264";
        case AV_CODEC_ID_HEVC:
            return "h265";
        case AV_CODEC_ID_AV1:
            return "av1";
        default:
            return "unknown";
    }
}

static bool
tcp_send_all_or_fail(sc_raw_socket sock, const uint8_t *buf, size_t len) {
    if (!len) {
        return true;
    }

    // Non-blocking: retry partial writes, but fail on EAGAIN to avoid blocking
    // the demuxer thread. This allows large keyframes to be sent even if the
    // socket buffer is temporarily full.
#ifdef MSG_NOSIGNAL
    int flags = MSG_NOSIGNAL;
#else
    int flags = 0;
#endif

    size_t sent = 0;
    while (sent < len) {
        ssize_t w = send(sock, (const char *) (buf + sent), len - sent, flags);
        if (w < 0) {
            int err = get_last_socket_error();
            if (is_would_block(err)) {
                // Socket buffer full: treat as failure to avoid blocking
                LOGW("tcp-video: send() would block (sent %zu/%zu bytes)",
                     sent, len);
                return false;
            }
            // Real error
            LOGW("tcp-video: send() error: %d (sent %zu/%zu bytes)", err, sent, len);
            return false;
        }
        sent += (size_t) w;
    }
    return true;
}

static bool
tcp_send_packet(sc_raw_socket sock, uint8_t type, uint8_t flags, uint64_t pts,
                const uint8_t *payload, uint32_t length) {
    uint8_t header[SC_TCP_HEADER_SIZE];
    sc_write16be(header, SC_TCP_MAGIC_BE);
    header[2] = type;
    header[3] = flags;
    sc_write64be(&header[4], pts);
    sc_write32be(&header[12], length);

    if (!tcp_send_all_or_fail(sock, header, sizeof(header))) {
        return false;
    }
    if (length) {
        return tcp_send_all_or_fail(sock, payload, length);
    }
    return true;
}

static void
tcp_client_remove(struct sc_video_stream_sink_tcp *sink, size_t idx) {
    assert(idx < sink->client_count);
    struct sc_tcp_video_client *clients = sink->clients;
    sc_raw_socket_close(clients[idx].sock);
    if (idx + 1 != sink->client_count) {
        clients[idx] = clients[sink->client_count - 1];
    }
    sink->client_count--;
    if (!sink->client_count) {
        free(sink->clients);
        sink->clients = NULL;
        return;
    }
    // keep capacity as-is (shrinking is unnecessary here)
}

static bool
tcp_client_add(struct sc_video_stream_sink_tcp *sink, sc_raw_socket sock) {
    size_t n = sink->client_count;
    struct sc_tcp_video_client *clients = sink->clients;
    struct sc_tcp_video_client *realloced =
        realloc(clients, (n + 1) * sizeof(*realloced));
    if (!realloced) {
        LOG_OOM();
        return false;
    }
    sink->clients = realloced;
    sink->client_count = n + 1;

    realloced[n] = (struct sc_tcp_video_client) {
        .sock = sock,
        .waiting_keyframe = true,
        .sent_meta = false,
        .pending_discontinuity = true,
    };
    return true;
}

// Forward declarations
static bool
tcp_send_meta_if_needed(struct sc_video_stream_sink_tcp *sink,
                        struct sc_tcp_video_client *client);

static bool
tcp_send_video_frame(struct sc_video_stream_sink_tcp *sink,
                     struct sc_tcp_video_client *client,
                     uint8_t flags, uint64_t pts,
                     const uint8_t *data, uint32_t len);

static void
tcp_accept_new_clients(struct sc_video_stream_sink_tcp *sink) {
    if (!sc_raw_socket_is_valid(sink->listen_sock)) {
        return;
    }

    for (;;) {
        struct sockaddr_in addr;
        socklen_t addrlen = sizeof(addr);
        sc_raw_socket csock = accept(sink->listen_sock,
                                     (struct sockaddr *) &addr, &addrlen);
        if (!sc_raw_socket_is_valid(csock)) {
            int err = get_last_socket_error();
            if (is_would_block(err)) {
                return;
            }
            // Any other error: just stop accepting for now
            return;
        }

        if (!set_nonblocking(csock)) {
            sc_raw_socket_close(csock);
            continue;
        }
        set_no_sigpipe(csock);
        (void) set_tcp_nodelay(csock); // best-effort
        // Increase send buffer to 2MB to handle large keyframes
        (void) set_socket_send_buffer(csock, 2 * 1024 * 1024);

        if (!tcp_client_add(sink, csock)) {
            sc_raw_socket_close(csock);
            continue;
        }

        // If codec info is already available, send META immediately
        // (don't wait for keyframe)
        struct sc_tcp_video_client *new_client =
            &sink->clients[sink->client_count - 1];
        if (sink->codec_id != 0) {
            LOGD("tcp-video: codec info available (codec_id=%" PRIu32
                 "), sending META immediately", sink->codec_id);
            if (!tcp_send_meta_if_needed(sink, new_client)) {
                // Failed to send META: disconnect client
                LOGW("tcp-video: failed to send META to new client, disconnecting");
                tcp_client_remove(sink, sink->client_count - 1);
                continue;
            }
            LOGD("tcp-video: META sent to new client immediately");

            // If config is already available, send it immediately too
            // (client will still wait for keyframe before receiving video frames)
            if (sink->has_config && sink->last_config_size) {
                LOGD("tcp-video: config available, sending config packet to new client (len=%" PRIu32 ")",
                     sink->last_config_size);
                uint8_t f = SC_TCP_FLAG_CONFIG;
                if (new_client->pending_discontinuity) {
                    f |= SC_TCP_FLAG_DISCONTINUITY;
                }
                if (!tcp_send_video_frame(sink, new_client, f, 0,
                                          sink->last_config,
                                          sink->last_config_size)) {
                    LOGW("tcp-video: failed to send config packet to new client, disconnecting");
                    tcp_client_remove(sink, sink->client_count - 1);
                    continue;
                }
                LOGD("tcp-video: config packet sent to new client successfully");
                new_client->pending_discontinuity = false;
            }
        } else {
            LOGD("tcp-video: codec info not available yet (codec_id=0), "
                 "will send META when keyframe arrives");
        }
    }
}

static bool
tcp_send_meta_if_needed(struct sc_video_stream_sink_tcp *sink,
                        struct sc_tcp_video_client *client) {
    if (client->sent_meta) {
        return true;
    }

    if (sink->codec_id == 0) {
        // Codec info not available yet
        LOGD("tcp-video: cannot send META yet, codec_id=0");
        return false;
    }

    const char *codec = codec_id_to_name(sink->codec_id);
    char json[256];
    int n = snprintf(json, sizeof(json),
                     "{\"version\":1,\"codec\":\"%s\",\"format\":\"annexb\","
                     "\"width\":%" PRIu32 ",\"height\":%" PRIu32 ",\"scrcpy\":\"%s\"}",
                     codec, sink->width, sink->height, SCRCPY_VERSION);
    if (n < 0) {
        return false;
    }
    uint32_t len;
    if (n >= (int) sizeof(json)) {
        // Truncated, but still valid JSON prefix; keep the buffer content
        len = (uint32_t) (sizeof(json) - 1);
    } else {
        len = (uint32_t) n;
    }

    LOGD("tcp-video: sending META packet (len=%" PRIu32 "): %.*s", len, (int)len, json);
    bool ok = tcp_send_packet(client->sock, SC_TCP_TYPE_META, 0, 0,
                              (const uint8_t *) json, len);
    if (!ok) {
        LOGW("tcp-video: failed to send META packet");
        return false;
    }

    client->sent_meta = true;
    LOGD("tcp-video: META packet sent successfully");
    return true;
}

static bool
tcp_send_video_frame(struct sc_video_stream_sink_tcp *sink,
                     struct sc_tcp_video_client *client,
                     uint8_t flags, uint64_t pts,
                     const uint8_t *data, uint32_t len) {
    (void) sink;
    return tcp_send_packet(client->sock, SC_TCP_TYPE_VIDEO_FRAME, flags, pts,
                           data, len);
}

static bool
sc_tcp_video_sink_open(struct sc_packet_sink *packet_sink, AVCodecContext *ctx) {
    struct sc_video_stream_sink_tcp *sink = DOWNCAST(packet_sink);

    sink->codec_id = (uint32_t) ctx->codec_id;
    sink->width = (uint32_t) ctx->width;
    sink->height = (uint32_t) ctx->height;

    sink->last_config = NULL;
    sink->last_config_size = 0;
    sink->has_config = false;
    sink->clients = NULL;
    sink->client_count = 0;

    // Create a TCP server socket (listen on localhost)
    sc_raw_socket lsock = socket(AF_INET, SOCK_STREAM, 0);
    if (!sc_raw_socket_is_valid(lsock)) {
        LOGE("tcp-video: could not create socket");
        sink->listen_sock = SC_RAW_SOCKET_NONE;
        return false;
    }

    int reuse = 1;
    (void) setsockopt(lsock, SOL_SOCKET, SO_REUSEADDR, (const void *) &reuse,
                      sizeof(reuse));

    struct sockaddr_in sin;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_addr.s_addr = htonl(IPV4_LOCALHOST);
    sin.sin_port = htons(sink->port);

    if (bind(lsock, (struct sockaddr *) &sin, sizeof(sin)) < 0) {
        LOGE("tcp-video: could not bind to 127.0.0.1:%" PRIu16, sink->port);
        sc_raw_socket_close(lsock);
        sink->listen_sock = SC_RAW_SOCKET_NONE;
        return false;
    }

    if (listen(lsock, 16) < 0) {
        LOGE("tcp-video: listen() failed");
        sc_raw_socket_close(lsock);
        sink->listen_sock = SC_RAW_SOCKET_NONE;
        return false;
    }

    if (!set_nonblocking(lsock)) {
        LOGE("tcp-video: could not set non-blocking mode");
        sc_raw_socket_close(lsock);
        sink->listen_sock = SC_RAW_SOCKET_NONE;
        return false;
    }

    sink->listen_sock = lsock;

    LOGI("tcp-video: listening on 127.0.0.1:%" PRIu16, sink->port);
    return true;
}

static void
sc_tcp_video_sink_close(struct sc_packet_sink *packet_sink) {
    struct sc_video_stream_sink_tcp *sink = DOWNCAST(packet_sink);

    // Best-effort EOS for all clients
    struct sc_tcp_video_client *clients = sink->clients;
    for (size_t i = 0; i < sink->client_count; ++i) {
        (void) tcp_send_packet(clients[i].sock, SC_TCP_TYPE_VIDEO_FRAME,
                               SC_TCP_FLAG_EOS, 0, NULL, 0);
        sc_raw_socket_close(clients[i].sock);
    }
    free(sink->clients);
    sink->clients = NULL;
    sink->client_count = 0;

    free(sink->last_config);
    sink->last_config = NULL;
    sink->last_config_size = 0;
    sink->has_config = false;

    if (sc_raw_socket_is_valid(sink->listen_sock)) {
        sc_raw_socket_close(sink->listen_sock);
        sink->listen_sock = SC_RAW_SOCKET_NONE;
    }
}

static void
sc_tcp_video_sink_disable(struct sc_packet_sink *packet_sink) {
    // If called, open()/close()/push() will never be called.
    // Still close resources defensively (in case of future changes).
    sc_tcp_video_sink_close(packet_sink);
}

static bool
sc_tcp_video_sink_push(struct sc_packet_sink *packet_sink,
                       const AVPacket *packet) {
    struct sc_video_stream_sink_tcp *sink = DOWNCAST(packet_sink);

    tcp_accept_new_clients(sink);

    bool is_config = packet->pts == AV_NOPTS_VALUE;
    if (sink->client_count > 0) {
        LOGD("tcp-video: packet received: config=%d, keyframe=%d, size=%d, "
             "clients=%zu", is_config,
             !is_config && (packet->flags & AV_PKT_FLAG_KEY) != 0,
             (int) packet->size, sink->client_count);
    }
    if (is_config) {
        // Cache last config packet for future clients.
        free(sink->last_config);
        sink->last_config = NULL;
        sink->last_config_size = 0;
        sink->has_config = false;

        if (packet->size > 0 && packet->size <= INT32_MAX) {
            const uint8_t *payload = NULL;
            uint32_t payload_len = 0;
            uint8_t *owned = NULL;
            (void) ensure_annexb(packet->data, (uint32_t) packet->size,
                                 &payload, &payload_len, &owned);

            sink->last_config = malloc(payload_len);
            if (!sink->last_config) {
                free(owned);
                LOG_OOM();
                return false;
            }
            memcpy(sink->last_config, payload, payload_len);
            sink->last_config_size = payload_len;
            sink->has_config = true;
            free(owned);
        }

        // New encoding session / configuration: force all clients to wait for
        // the next keyframe and mark discontinuity.
        struct sc_tcp_video_client *clients = sink->clients;
        for (size_t i = 0; i < sink->client_count; ++i) {
            clients[i].waiting_keyframe = true;
            clients[i].pending_discontinuity = true;
            clients[i].sent_meta = false;
        }
        return true;
    }

    bool is_keyframe = packet->flags & AV_PKT_FLAG_KEY;
    uint64_t pts = (uint64_t) packet->pts;

    // If the payload does not fit in uint32_t, drop it (should not happen in practice)
    if (packet->size < 0 || (uint64_t) packet->size > UINT32_MAX) {
        return true;
    }
    uint32_t payload_len = (uint32_t) packet->size;

    struct sc_tcp_video_client *clients = sink->clients;
    for (size_t i = 0; i < sink->client_count; /* increment inside */) {
        struct sc_tcp_video_client *client = &clients[i];

        if (client->waiting_keyframe && !is_keyframe) {
            LOGD("tcp-video: client waiting for keyframe, skipping non-keyframe");
            ++i;
            continue;
        }

        if (client->waiting_keyframe) {
            LOGD("tcp-video: keyframe arrived, starting stream for client");
            if (!tcp_send_meta_if_needed(sink, client)) {
                LOGW("tcp-video: failed to send META to client, disconnecting");
                tcp_client_remove(sink, i);
                clients = sink->clients;
                continue;
            }
            LOGD("tcp-video: META sent to client");
        }

        // Always send config before keyframe if available (extra safety)
        if (is_keyframe && sink->has_config && sink->last_config_size) {
            uint8_t f = SC_TCP_FLAG_CONFIG;
            if (client->pending_discontinuity) {
                f |= SC_TCP_FLAG_DISCONTINUITY;
            }
            LOGD("tcp-video: sending config packet (len=%" PRIu32 ") to client",
                 sink->last_config_size);
            if (!tcp_send_video_frame(sink, client, f, pts,
                                      sink->last_config,
                                      sink->last_config_size)) {
                LOGW("tcp-video: failed to send config packet (len=%" PRIu32
                     "), disconnecting client", sink->last_config_size);
                tcp_client_remove(sink, i);
                clients = sink->clients;
                continue;
            }
            LOGD("tcp-video: config packet sent successfully");
            client->pending_discontinuity = false;
        }

        if (client->waiting_keyframe) {
            client->waiting_keyframe = false;
            LOGD("tcp-video: client no longer waiting for keyframe, will send keyframe");
        }

        uint8_t flags = 0;
        if (is_keyframe) {
            flags |= SC_TCP_FLAG_KEYFRAME;
        }
        if (client->pending_discontinuity) {
            flags |= SC_TCP_FLAG_DISCONTINUITY;
            client->pending_discontinuity = false;
        }

        const uint8_t *payload = NULL;
        uint32_t payload_len = 0;
        uint8_t *owned = NULL;
        (void) ensure_annexb(packet->data, (uint32_t) packet->size,
                             &payload, &payload_len, &owned);

        LOGD("tcp-video: sending frame (type=%s, len=%" PRIu32 ") to client",
             is_keyframe ? "keyframe" : "frame", payload_len);
        if (!tcp_send_video_frame(sink, client, flags, pts,
                                  payload, payload_len)) {
            LOGW("tcp-video: failed to send frame (type=%s, len=%" PRIu32
                 "), disconnecting client",
                 is_keyframe ? "keyframe" : "frame", payload_len);
            free(owned);
            tcp_client_remove(sink, i);
            clients = sink->clients;
            continue;
        }
        free(owned);
        LOGD("tcp-video: frame sent successfully");

        ++i;
    }

    return true;
}

void
sc_video_stream_sink_tcp_init(struct sc_video_stream_sink_tcp *sink,
                              uint16_t port) {
    sink->port = port;
    sink->listen_sock = SC_RAW_SOCKET_NONE;
    sink->codec_id = 0;  // Will be set in open() when codec context is available
    sink->width = 0;
    sink->height = 0;
    sink->clients = NULL;
    sink->client_count = 0;
    sink->last_config = NULL;
    sink->last_config_size = 0;
    sink->has_config = false;

    static const struct sc_packet_sink_ops ops = {
        .open = sc_tcp_video_sink_open,
        .close = sc_tcp_video_sink_close,
        .push = sc_tcp_video_sink_push,
        .disable = sc_tcp_video_sink_disable,
    };
    sink->packet_sink.ops = &ops;
}

