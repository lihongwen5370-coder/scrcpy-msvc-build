#ifndef SC_CONTROL_TCP_H
#define SC_CONTROL_TCP_H

#include "common.h"

#include <stdbool.h>
#include <stdint.h>

#include "controller.h"
#include "util/net.h"
#include "util/thread.h"

struct sc_control_tcp {
    sc_socket server_socket;
    sc_socket client_socket;
    sc_thread thread;
    bool stopped;
    uint16_t port;
    struct sc_controller *controller;
};

bool
sc_control_tcp_init(struct sc_control_tcp *control_tcp, uint16_t port,
                    struct sc_controller *controller);

bool
sc_control_tcp_start(struct sc_control_tcp *control_tcp);

void
sc_control_tcp_stop(struct sc_control_tcp *control_tcp);

void
sc_control_tcp_join(struct sc_control_tcp *control_tcp);

void
sc_control_tcp_destroy(struct sc_control_tcp *control_tcp);

#endif
