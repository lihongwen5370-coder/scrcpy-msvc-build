#include "control_tcp.h"

#include <assert.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "control_msg.h"
#include "hid/hid_event.h"
#include "util/binary.h"
#include "util/log.h"

enum sc_control_msg_parse_result {
    SC_CONTROL_MSG_PARSE_OK,
    SC_CONTROL_MSG_PARSE_INCOMPLETE,
    SC_CONTROL_MSG_PARSE_SKIP,
    SC_CONTROL_MSG_PARSE_ERROR,
};

static float
u16fp_to_float(uint16_t value) {
    return (float) value / 65535.0f;
}

static float
i16fp_to_float(int16_t value) {
    return (float) value / 32768.0f;
}

static enum sc_control_msg_parse_result
parse_control_msg(const uint8_t *buf, size_t len, struct sc_control_msg *msg,
                  size_t *consumed) {
    if (len < 1) {
        return SC_CONTROL_MSG_PARSE_INCOMPLETE;
    }

    uint8_t type = buf[0];
    switch (type) {
        case SC_CONTROL_MSG_TYPE_INJECT_KEYCODE: {
            if (len < 14) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            msg->type = type;
            msg->inject_keycode.action = buf[1];
            msg->inject_keycode.keycode = (int32_t) sc_read32be(&buf[2]);
            msg->inject_keycode.repeat = sc_read32be(&buf[6]);
            msg->inject_keycode.metastate = sc_read32be(&buf[10]);
            *consumed = 14;
            return SC_CONTROL_MSG_PARSE_OK;
        }
        case SC_CONTROL_MSG_TYPE_INJECT_TEXT: {
            if (len < 5) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            uint32_t text_len = sc_read32be(&buf[1]);
            if (text_len > SC_CONTROL_MSG_INJECT_TEXT_MAX_LENGTH) {
                return SC_CONTROL_MSG_PARSE_ERROR;
            }
            if (len < 5 + text_len) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            char *text = malloc(text_len + 1);
            if (!text) {
                LOG_OOM();
                return SC_CONTROL_MSG_PARSE_ERROR;
            }
            memcpy(text, &buf[5], text_len);
            text[text_len] = '\0';
            msg->type = type;
            msg->inject_text.text = text;
            *consumed = 5 + text_len;
            return SC_CONTROL_MSG_PARSE_OK;
        }
        case SC_CONTROL_MSG_TYPE_INJECT_TOUCH_EVENT: {
            if (len < 32) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            msg->type = type;
            msg->inject_touch_event.action = buf[1];
            msg->inject_touch_event.pointer_id = sc_read64be(&buf[2]);
            msg->inject_touch_event.position.point.x =
                (int32_t) sc_read32be(&buf[10]);
            msg->inject_touch_event.position.point.y =
                (int32_t) sc_read32be(&buf[14]);
            msg->inject_touch_event.position.screen_size.width =
                sc_read16be(&buf[18]);
            msg->inject_touch_event.position.screen_size.height =
                sc_read16be(&buf[20]);
            msg->inject_touch_event.pressure =
                u16fp_to_float(sc_read16be(&buf[22]));
            msg->inject_touch_event.action_button = sc_read32be(&buf[24]);
            msg->inject_touch_event.buttons = sc_read32be(&buf[28]);
            *consumed = 32;
            return SC_CONTROL_MSG_PARSE_OK;
        }
        case SC_CONTROL_MSG_TYPE_INJECT_SCROLL_EVENT: {
            if (len < 21) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            msg->type = type;
            msg->inject_scroll_event.position.point.x =
                (int32_t) sc_read32be(&buf[1]);
            msg->inject_scroll_event.position.point.y =
                (int32_t) sc_read32be(&buf[5]);
            msg->inject_scroll_event.position.screen_size.width =
                sc_read16be(&buf[9]);
            msg->inject_scroll_event.position.screen_size.height =
                sc_read16be(&buf[11]);
            int16_t hscroll = (int16_t) sc_read16be(&buf[13]);
            int16_t vscroll = (int16_t) sc_read16be(&buf[15]);
            msg->inject_scroll_event.hscroll = i16fp_to_float(hscroll) * 16;
            msg->inject_scroll_event.vscroll = i16fp_to_float(vscroll) * 16;
            msg->inject_scroll_event.buttons = sc_read32be(&buf[17]);
            *consumed = 21;
            return SC_CONTROL_MSG_PARSE_OK;
        }
        case SC_CONTROL_MSG_TYPE_BACK_OR_SCREEN_ON: {
            if (len < 2) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            msg->type = type;
            msg->back_or_screen_on.action = buf[1];
            *consumed = 2;
            return SC_CONTROL_MSG_PARSE_OK;
        }
        case SC_CONTROL_MSG_TYPE_EXPAND_NOTIFICATION_PANEL:
        case SC_CONTROL_MSG_TYPE_EXPAND_SETTINGS_PANEL:
        case SC_CONTROL_MSG_TYPE_COLLAPSE_PANELS:
        case SC_CONTROL_MSG_TYPE_ROTATE_DEVICE:
        case SC_CONTROL_MSG_TYPE_OPEN_HARD_KEYBOARD_SETTINGS:
        case SC_CONTROL_MSG_TYPE_RESET_VIDEO:
        case SC_CONTROL_MSG_TYPE_REQUEST_KEYFRAME: {
            *consumed = 1;
            msg->type = type;
            return SC_CONTROL_MSG_PARSE_OK;
        }
        case SC_CONTROL_MSG_TYPE_GET_CLIPBOARD: {
            if (len < 2) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            msg->type = type;
            msg->get_clipboard.copy_key = buf[1];
            *consumed = 2;
            return SC_CONTROL_MSG_PARSE_OK;
        }
        case SC_CONTROL_MSG_TYPE_SET_CLIPBOARD: {
            if (len < 14) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            uint32_t text_len = sc_read32be(&buf[10]);
            if (text_len > SC_CONTROL_MSG_CLIPBOARD_TEXT_MAX_LENGTH) {
                return SC_CONTROL_MSG_PARSE_ERROR;
            }
            if (len < 14 + text_len) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            char *text = malloc(text_len + 1);
            if (!text) {
                LOG_OOM();
                return SC_CONTROL_MSG_PARSE_ERROR;
            }
            memcpy(text, &buf[14], text_len);
            text[text_len] = '\0';
            msg->type = type;
            msg->set_clipboard.sequence = sc_read64be(&buf[1]);
            msg->set_clipboard.paste = buf[9] != 0;
            msg->set_clipboard.text = text;
            *consumed = 14 + text_len;
            return SC_CONTROL_MSG_PARSE_OK;
        }
        case SC_CONTROL_MSG_TYPE_SET_DISPLAY_POWER: {
            if (len < 2) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            msg->type = type;
            msg->set_display_power.on = buf[1] != 0;
            *consumed = 2;
            return SC_CONTROL_MSG_PARSE_OK;
        }
        case SC_CONTROL_MSG_TYPE_START_APP: {
            if (len < 2) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            uint8_t name_len = buf[1];
            if (len < 2 + name_len) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            char *name = malloc(name_len + 1);
            if (!name) {
                LOG_OOM();
                return SC_CONTROL_MSG_PARSE_ERROR;
            }
            memcpy(name, &buf[2], name_len);
            name[name_len] = '\0';
            msg->type = type;
            msg->start_app.name = name;
            *consumed = 2 + name_len;
            return SC_CONTROL_MSG_PARSE_OK;
        }
        case SC_CONTROL_MSG_TYPE_UHID_CREATE: {
            if (len < 8) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            uint8_t name_len = buf[7];
            if (len < 8 + name_len + 2) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            uint16_t report_desc_size =
                sc_read16be(&buf[8 + name_len]);
            if (len < 10 + name_len + report_desc_size) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            *consumed = 10 + name_len + report_desc_size;
            return SC_CONTROL_MSG_PARSE_SKIP;
        }
        case SC_CONTROL_MSG_TYPE_UHID_INPUT: {
            if (len < 5) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            uint16_t size = sc_read16be(&buf[3]);
            if (size > SC_HID_MAX_SIZE) {
                return SC_CONTROL_MSG_PARSE_ERROR;
            }
            if (len < 5 + size) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            *consumed = 5 + size;
            return SC_CONTROL_MSG_PARSE_SKIP;
        }
        case SC_CONTROL_MSG_TYPE_UHID_DESTROY: {
            if (len < 3) {
                return SC_CONTROL_MSG_PARSE_INCOMPLETE;
            }
            *consumed = 3;
            return SC_CONTROL_MSG_PARSE_SKIP;
        }
        default:
            return SC_CONTROL_MSG_PARSE_ERROR;
    }
}

static void
control_tcp_close_client(struct sc_control_tcp *control_tcp) {
    if (control_tcp->client_socket != SC_SOCKET_NONE) {
        net_close(control_tcp->client_socket);
        control_tcp->client_socket = SC_SOCKET_NONE;
    }
}

static int
run_control_tcp(void *data) {
    struct sc_control_tcp *control_tcp = data;
    uint8_t buffer[SC_CONTROL_MSG_MAX_SIZE];
    size_t buffered = 0;

    while (!control_tcp->stopped) {
        sc_socket client_socket = net_accept(control_tcp->server_socket);
        if (client_socket == SC_SOCKET_NONE) {
            if (control_tcp->stopped) {
                break;
            }
            continue;
        }

        if (control_tcp->client_socket != SC_SOCKET_NONE) {
            LOGI("control-tcp: replacing existing client");
            control_tcp_close_client(control_tcp);
        }

        control_tcp->client_socket = client_socket;
        net_set_tcp_nodelay(client_socket, true);
        LOGI("control-tcp: client connected");
        buffered = 0;

        bool invalid = false;
        for (;;) {
            if (control_tcp->stopped) {
                break;
            }

            ssize_t r = net_recv(client_socket, buffer + buffered,
                                 sizeof(buffer) - buffered);
            if (r <= 0) {
                break;
            }
            buffered += (size_t) r;

            size_t pos = 0;
            while (pos < buffered) {
                struct sc_control_msg msg;
                size_t consumed = 0;
                enum sc_control_msg_parse_result res =
                    parse_control_msg(&buffer[pos], buffered - pos, &msg,
                                      &consumed);
                if (res == SC_CONTROL_MSG_PARSE_INCOMPLETE) {
                    break;
                }
                if (res == SC_CONTROL_MSG_PARSE_ERROR) {
                    LOGW("control-tcp: invalid control message");
                    invalid = true;
                    break;
                }
                if (res == SC_CONTROL_MSG_PARSE_OK) {
                    bool pushed = sc_controller_push_msg(control_tcp->controller,
                                                         &msg);
                    if (!pushed) {
                        sc_control_msg_destroy(&msg);
                    }
                }
                pos += consumed;
            }

            if (pos > 0) {
                memmove(buffer, buffer + pos, buffered - pos);
                buffered -= pos;
            }
            if (pos == buffered) {
                buffered = 0;
            }
        }

        if (invalid) {
            LOGW("control-tcp: client disconnected due to protocol error");
        } else {
            LOGI("control-tcp: client disconnected");
        }
        control_tcp_close_client(control_tcp);
    }

    return 0;
}

bool
sc_control_tcp_init(struct sc_control_tcp *control_tcp, uint16_t port,
                    struct sc_controller *controller) {
    assert(controller);
    control_tcp->server_socket = net_socket();
    if (control_tcp->server_socket == SC_SOCKET_NONE) {
        return false;
    }
    if (!net_listen(control_tcp->server_socket, IPV4_LOCALHOST, port, 1)) {
        net_close(control_tcp->server_socket);
        control_tcp->server_socket = SC_SOCKET_NONE;
        return false;
    }

    control_tcp->client_socket = SC_SOCKET_NONE;
    control_tcp->stopped = false;
    control_tcp->port = port;
    control_tcp->controller = controller;
    LOGI("control-tcp: listening on 127.0.0.1:%" PRIu16, port);
    return true;
}

bool
sc_control_tcp_start(struct sc_control_tcp *control_tcp) {
    return sc_thread_create(&control_tcp->thread, run_control_tcp,
                            "scrcpy-ctl-tcp", control_tcp);
}

void
sc_control_tcp_stop(struct sc_control_tcp *control_tcp) {
    control_tcp->stopped = true;
    if (control_tcp->client_socket != SC_SOCKET_NONE) {
        net_interrupt(control_tcp->client_socket);
    }
    if (control_tcp->server_socket != SC_SOCKET_NONE) {
        net_interrupt(control_tcp->server_socket);
    }
}

void
sc_control_tcp_join(struct sc_control_tcp *control_tcp) {
    sc_thread_join(&control_tcp->thread, NULL);
}

void
sc_control_tcp_destroy(struct sc_control_tcp *control_tcp) {
    control_tcp_close_client(control_tcp);
    if (control_tcp->server_socket != SC_SOCKET_NONE) {
        net_close(control_tcp->server_socket);
        control_tcp->server_socket = SC_SOCKET_NONE;
    }
}
