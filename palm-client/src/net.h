#ifndef FUJIREALM_PALM_NET_H
#define FUJIREALM_PALM_NET_H

/* TCP through installed NioLib, using NIO Config's selected transport.
 * Palm unsigned is 16 bits; stream offsets must be unsigned long. */
#include "fujinet-nio.h"

#define NET_RX_CAP 1024
#define NET_ERROR_TEXT_CAP 128

struct net_stream {
    unsigned char open, failed, eof;
    fn_handle_t handle;
    unsigned long rx_offset, tx_offset;
    unsigned char rx[NET_RX_CAP];
    unsigned rx_read, rx_write, rx_count;
    unsigned long rx_total, tx_total, polls;
    unsigned failures;
    unsigned last_error, palm_error, library_impl;
    unsigned char operation;
    unsigned request_size;
    unsigned long request_offset, request_started;
    unsigned cs1_phase, cs1_reason, cs1_guard, cs1_result, cs1_packet;
};

int net_init(void);
void net_done(void);
/* Initialization error text requires 64 bytes. */
void net_init_error_text(char *out);
int net_open(struct net_stream *s, const char *host, unsigned port);
void net_close(struct net_stream *s);
/* Send all bytes; nonzero on failure. A failed stream cannot be reused. */
int net_write(struct net_stream *s, const unsigned char *buf, unsigned len);
/* One read into the ring: byte count, 0 for no data, -1 on EOF/error. */
int net_poll(struct net_stream *s);
int net_get(struct net_stream *s, unsigned char *byte);
/* Output buffer must have NET_ERROR_TEXT_CAP bytes. */
void net_error_text(const struct net_stream *s, char *out);

#endif
