/* unit-wolfip-speed.c
 *
 * Unit tests for the wolfIP throughput server in test-app/wolfip_tftp_test.c
 * (WOLFIP_SPEED_TEST): the UDP test lifecycle, late datagrams of finished
 * tests, busy and TCP-during-UDP refusals, 'q' handling and the duration
 * limits. wolfIP is replaced by mocks (wolfip_stub/), and the tests drive
 * the server's handlers directly with a mock clock.
 *
 * Copyright (C) 2026 wolfSSL Inc.
 *
 * This file is part of wolfBoot.
 *
 * wolfBoot is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * wolfBoot is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1335, USA
 */

#define WOLFIP_SPEED_TEST
#define WOLFIP_PORT_MCXE_ENET

#include <check.h>
#include <stdint.h>
#include <string.h>

#include "../../test-app/wolfip_tftp_test.c"

#define MOCK_LISTEN_FD  1
#define MOCK_UDP_FD     2
#define MOCK_CLIENT_FD  3
#define MOCK_FDS        4
#define MOCK_RXQ        8

#define SESSION_A       0x11111111U
#define SESSION_B       0x22222222U

struct mock_dgram {
    uint8_t data[SPEED_HDR_LEN];
    int len;
};

static struct mock_dgram mock_rxq[MOCK_RXQ];
static int mock_rx_head;
static int mock_rx_tail;
static int mock_accept_pending;
static int mock_closed[MOCK_FDS];
static uint64_t mock_now;
static int mock_tx_data;            /* 'd' datagrams the board sent */
static int mock_tx_ctl;             /* other datagrams the board sent */
static uint8_t mock_last_ctl[SPEED_REPLY_LEN];  /* the last of those */
static size_t mock_last_ctl_len;
static uint8_t mock_tcp_in[128];    /* what the TCP client sent */
static size_t mock_tcp_in_len;
static size_t mock_tcp_in_pos;
static int mock_tcp_sends;          /* send() calls on the TCP client */

/* ---- wolfIP and driver mocks ---- */

void wolfIP_init_static(struct wolfIP **s)
{
    *s = NULL;
}

struct wolfIP_ll_dev *wolfIP_getdev(struct wolfIP *s)
{
    (void)s;
    return NULL;
}

int wolfIP_poll(struct wolfIP *s, uint64_t now)
{
    (void)s;
    (void)now;
    return 0;
}

int dhcp_client_init(struct wolfIP *s)
{
    (void)s;
    return -1;
}

int dhcp_bound(struct wolfIP *s)
{
    (void)s;
    return 0;
}

void wolfIP_ipconfig_get(struct wolfIP *s, ip4 *ip, ip4 *mask, ip4 *gw)
{
    (void)s;
    *ip = 0;
    *mask = 0;
    *gw = 0;
}

int wolfIP_sock_socket(struct wolfIP *s, int domain, int type, int protocol)
{
    (void)s;
    (void)domain;
    (void)protocol;
    return (type == IPSTACK_SOCK_STREAM) ? MOCK_LISTEN_FD : MOCK_UDP_FD;
}

int wolfIP_sock_bind(struct wolfIP *s, int sockfd,
                     const struct wolfIP_sockaddr *addr, socklen_t addrlen)
{
    (void)s;
    (void)sockfd;
    (void)addr;
    (void)addrlen;
    return 0;
}

int wolfIP_sock_listen(struct wolfIP *s, int sockfd, int backlog)
{
    (void)s;
    (void)sockfd;
    (void)backlog;
    return 0;
}

int wolfIP_sock_accept(struct wolfIP *s, int sockfd,
                       struct wolfIP_sockaddr *addr, socklen_t *addrlen)
{
    (void)s;
    (void)sockfd;
    (void)addr;
    (void)addrlen;
    if (mock_accept_pending == 0)
        return -1;
    mock_accept_pending = 0;
    return MOCK_CLIENT_FD;
}

int wolfIP_sock_sendto(struct wolfIP *s, int sockfd, const void *buf,
                       size_t len, int flags,
                       const struct wolfIP_sockaddr *dest_addr,
                       socklen_t addrlen)
{
    const uint8_t *p = (const uint8_t *)buf;

    (void)s;
    (void)flags;
    (void)dest_addr;
    (void)addrlen;
    ck_assert_int_eq(sockfd, MOCK_UDP_FD);
    if (p[1] == 'd') {
        mock_tx_data++;
    }
    else {
        mock_tx_ctl++;
        mock_last_ctl_len = len;
        memset(mock_last_ctl, 0, sizeof(mock_last_ctl));
        memcpy(mock_last_ctl, p,
            (len < sizeof(mock_last_ctl)) ? len : sizeof(mock_last_ctl));
    }
    return (int)len;
}

int wolfIP_sock_send(struct wolfIP *s, int sockfd, const void *buf,
                     size_t len, int flags)
{
    (void)s;
    (void)buf;
    (void)flags;
    ck_assert_int_eq(sockfd, MOCK_CLIENT_FD);
    mock_tcp_sends++;
    return (int)len;
}

int wolfIP_sock_recvfrom(struct wolfIP *s, int sockfd, void *buf, size_t len,
                         int flags, struct wolfIP_sockaddr *src_addr,
                         socklen_t *addrlen)
{
    struct mock_dgram *d;
    struct wolfIP_sockaddr_in *from = (struct wolfIP_sockaddr_in *)src_addr;

    (void)s;
    (void)flags;
    if (sockfd == MOCK_CLIENT_FD) {
        if (mock_tcp_in_pos >= mock_tcp_in_len)
            return -1;
        if (len > mock_tcp_in_len - mock_tcp_in_pos)
            len = mock_tcp_in_len - mock_tcp_in_pos;
        memcpy(buf, mock_tcp_in + mock_tcp_in_pos, len);
        mock_tcp_in_pos += len;
        return (int)len;
    }
    if (sockfd != MOCK_UDP_FD || mock_rx_head == mock_rx_tail)
        return -1;
    d = &mock_rxq[mock_rx_head];
    mock_rx_head = (mock_rx_head + 1) % MOCK_RXQ;
    ck_assert_uint_ge(len, (size_t)d->len);
    memcpy(buf, d->data, (size_t)d->len);
    if (from != NULL) {
        memset(from, 0, sizeof(*from));
        from->sin_family = AF_INET;
        from->sin_addr.s_addr = 0x0A000001U;
        *addrlen = sizeof(*from);
    }
    return d->len;
}

int wolfIP_sock_close(struct wolfIP *s, int sockfd)
{
    (void)s;
    if (sockfd >= 0 && sockfd < MOCK_FDS)
        mock_closed[sockfd]++;
    return 0;
}

void wolfIP_register_callback(struct wolfIP *s, int sock_fd, tsocket_cb cb,
                              void *arg)
{
    (void)s;
    (void)sock_fd;
    (void)cb;
    (void)arg;
}

int nxp_mcxe_enet_init(struct wolfIP_ll_dev *ll, const uint8_t *mac)
{
    (void)ll;
    (void)mac;
    return -1;
}

int nxp_mcxe_enet_phy_addr(void)
{
    return 0;
}

uint16_t nxp_mcxe_enet_phy_read(uint8_t reg)
{
    (void)reg;
    return 0xFFFFU;
}

uint32_t nxp_mcxe_enet_link_up(void)
{
    return 0;
}

static int mock_stops;

void nxp_mcxe_enet_stop(void)
{
    mock_stops++;
}

uint64_t wolfip_test_get_ms(void)
{
    return mock_now;
}

int wolfip_test_abort(void)
{
    return 0;
}

/* ---- helpers ---- */

static void setup(void)
{
    memset(&speed, 0, sizeof(speed));
    memset(speed_ended, 0, sizeof(speed_ended));
    speed_ended_idx = 0;
    speed_listen_fd = MOCK_LISTEN_FD;
    speed_udp_fd = MOCK_UDP_FD;
    speed_client_fd = -1;
    speed_client_closed = 0;
    mock_rx_head = 0;
    mock_rx_tail = 0;
    mock_accept_pending = 0;
    memset(mock_closed, 0, sizeof(mock_closed));
    mock_now = 1000;
    mock_tx_data = 0;
    mock_tx_ctl = 0;
    memset(mock_last_ctl, 0, sizeof(mock_last_ctl));
    mock_tcp_in_len = 0;
    mock_tcp_in_pos = 0;
    mock_tcp_sends = 0;
    speed_in_pass = 0;
    speed_tests = 0;
}

/* Hand the board one header-only datagram and let it read it */
static void udp_in(uint8_t cmd, uint32_t seq, uint32_t dur_ms,
                   uint32_t session)
{
    struct mock_dgram *d = &mock_rxq[mock_rx_tail];

    memset(d, 0, sizeof(*d));
    d->data[0] = SPEED_MAGIC;
    d->data[1] = cmd;
    d->data[2] = (uint8_t)(SPEED_UDP_MAX >> 8);
    d->data[3] = (uint8_t)SPEED_UDP_MAX;
    speed_put32(d->data + 4, seq);
    speed_put32(d->data + 8, dur_ms);
    speed_put32(d->data + 12, session);
    d->len = SPEED_HDR_LEN;
    mock_rx_tail = (mock_rx_tail + 1) % MOCK_RXQ;
    speed_udp_recv(NULL, mock_now);
}

static void udp_open(uint8_t mode, uint32_t dur_ms, uint32_t session)
{
    udp_in('o', mode, dur_ms, session);
}

/* The board's reply to the last control datagram */
static uint8_t last_cmd(void)
{
    return mock_last_ctl[1];
}

static uint32_t last_session(void)
{
    return speed_get32(mock_last_ctl + 12);
}

/* Run a whole UDP rx test of session: open, three datagrams, 'q' */
static void udp_rx_test(uint32_t session)
{
    udp_open('r', 1000, session);
    ck_assert_int_eq(last_cmd(), 'O');
    udp_in('r', 0, 1000, session);
    udp_in('r', 1, 1000, session);
    udp_in('r', 2, 1000, session);
    udp_in('q', 0, 0, session);
    ck_assert_int_eq(last_cmd(), 'S');
    ck_assert_uint_eq(speed.active, 0);
    ck_assert_uint_eq(speed.rx_pkts, 3);
}

/* ---- tests ---- */

START_TEST(test_udp_rx_lifecycle)
{
    setup();
    udp_open('r', 1000, SESSION_A);
    ck_assert_int_eq(last_cmd(), 'O');
    ck_assert_uint_eq(last_session(), SESSION_A);
    ck_assert_uint_eq(speed.active, 1);
    ck_assert_uint_eq(speed.started, 0);    /* window waits for data */

    mock_now += 5;
    udp_in('r', 0, 1000, SESSION_A);
    ck_assert_uint_eq(speed.started, 1);
    ck_assert_uint_eq(speed.start_ms, mock_now);
    udp_in('r', 1, 1000, SESSION_A);
    ck_assert_uint_eq(speed.rx_pkts, 2);

    mock_now += 1000;
    udp_in('q', 0, 0, SESSION_A);
    ck_assert_uint_eq(speed.active, 0);
    ck_assert_int_eq(last_cmd(), 'S');
    /* the layout tools/scripts/wolfip_speed.py decodes */
    ck_assert_int_eq(mock_last_ctl_len, 116);
    ck_assert_uint_eq(mock_last_ctl[2], 2);             /* layout version */
    ck_assert_uint_eq(mock_last_ctl[3], SPEED_PROTO_UDP);
    ck_assert_uint_eq(mock_last_ctl[5], 0);             /* not active */
    ck_assert_uint_eq(speed_get32(mock_last_ctl + 8), 1000);
    ck_assert_uint_eq(speed_get32(mock_last_ctl + 16), 2);  /* rx_pkts */
    ck_assert_uint_eq(speed_get32(mock_last_ctl + 36),      /* rx_bytes */
        (uint32_t)speed.rx_bytes);
    ck_assert_uint_ne(speed.rx_bytes, 0);
    ck_assert_uint_eq(speed_get32(mock_last_ctl + 108), SESSION_A);
    ck_assert_uint_eq(speed_get32(mock_last_ctl + 112), 1);  /* test 1 */
}
END_TEST

/* Each test gets the next number, which the reply carries */
START_TEST(test_reply_test_number)
{
    setup();
    udp_rx_test(SESSION_A);
    udp_open('r', 1000, SESSION_B);
    udp_in('r', 0, 1000, SESSION_B);
    udp_in('q', 0, 0, SESSION_B);
    ck_assert_int_eq(last_cmd(), 'S');
    ck_assert_uint_eq(speed_get32(mock_last_ctl + 108), SESSION_B);
    ck_assert_uint_eq(speed_get32(mock_last_ctl + 112), 2);
}
END_TEST

/* The test stops the MAC on every exit, a failed bring-up too (the
 * mock init fails), before the caller changes the core clock */
START_TEST(test_run_stops_mac_on_failure)
{
    setup();
    mock_stops = 0;
    ck_assert_int_eq(wolfip_tftp_test_run(), -1);
    ck_assert_int_eq(mock_stops, 1);
}
END_TEST

/* A stop inside a loop pass counts that pass; one outside it (Ctrl-C,
 * closing the server) adds nothing */
START_TEST(test_stop_counts_pass_only_inside_one)
{
    setup();
    udp_open('r', 1000, SESSION_A);
    udp_in('r', 0, 1000, SESSION_A);
    ck_assert_uint_eq(speed.started, 1);
    speed.polls = 5;
    speed_in_pass = 0;
    speed_stop(mock_now);
    ck_assert_uint_eq(speed.polls, 5);

    setup();
    udp_open('r', 1000, SESSION_A);
    udp_in('r', 0, 1000, SESSION_A);
    speed.polls = 5;
    speed_in_pass = 1;
    speed_stop(mock_now);
    ck_assert_uint_eq(speed.polls, 6);
}
END_TEST

/* Data and a repeated 'o' of a finished test start nothing */
START_TEST(test_late_datagrams_after_end)
{
    int ctl;

    setup();
    udp_rx_test(SESSION_A);
    udp_in('r', 3, 1000, SESSION_A);
    ck_assert_uint_eq(speed.active, 0);
    ck_assert_uint_eq(speed.rx_pkts, 3);

    ctl = mock_tx_ctl;
    udp_open('r', 1000, SESSION_A);
    ck_assert_uint_eq(speed.active, 0);
    ck_assert_int_eq(mock_tx_ctl, ctl);                 /* no reply */
}
END_TEST

/* UDP A, then B, then late A datagrams: B is not fed, ended or replaced */
START_TEST(test_late_datagrams_during_next_test)
{
    setup();
    udp_rx_test(SESSION_A);
    udp_open('r', 1000, SESSION_B);
    ck_assert_int_eq(last_cmd(), 'O');
    udp_in('r', 0, 1000, SESSION_B);

    udp_in('r', 3, 1000, SESSION_A);
    udp_in('q', 0, 0, SESSION_A);
    udp_open('r', 1000, SESSION_A);
    ck_assert_uint_eq(speed.active, 1);
    ck_assert_uint_eq(speed.session, SESSION_B);
    ck_assert_uint_eq(speed.rx_pkts, 1);
}
END_TEST

/* UDP A, a TCP test, then late A datagrams: the TCP test does not make the
 * server forget A */
START_TEST(test_late_udp_after_tcp)
{
    setup();
    udp_rx_test(SESSION_A);

    mock_accept_pending = 1;
    speed_cb(MOCK_LISTEN_FD, CB_EVENT_READABLE, NULL);
    ck_assert_int_eq(speed_client_fd, MOCK_CLIENT_FD);
    ck_assert_uint_eq(speed.proto, SPEED_PROTO_TCP);
    speed_cb(MOCK_CLIENT_FD, CB_EVENT_CLOSED, NULL);
    speed_tcp_pump(NULL, mock_now);
    ck_assert_uint_eq(speed.active, 0);

    udp_open('r', 1000, SESSION_A);
    udp_in('r', 3, 1000, SESSION_A);
    ck_assert_uint_eq(speed.active, 0);
    ck_assert_uint_eq(speed.proto, SPEED_PROTO_TCP);
}
END_TEST

/* The last SPEED_ENDED_NUM sessions are remembered */
START_TEST(test_ended_sessions_remembered)
{
    uint32_t i;

    setup();
    for (i = 1; i <= SPEED_ENDED_NUM; i++)
        udp_rx_test(i);
    for (i = 1; i <= SPEED_ENDED_NUM; i++) {
        udp_open('r', 1000, i);
        ck_assert_uint_eq(speed.active, 0);
    }
    udp_open('r', 1000, SPEED_ENDED_NUM + 1U);
    ck_assert_uint_eq(speed.active, 1);
}
END_TEST

/* An 'o' of another session while a test runs is refused; a repeated 'o'
 * of the running one is answered again */
START_TEST(test_open_while_busy)
{
    setup();
    udp_open('r', 1000, SESSION_A);
    udp_in('r', 0, 1000, SESSION_A);

    udp_open('t', 1000, SESSION_B);
    ck_assert_int_eq(last_cmd(), 'B');
    ck_assert_uint_eq(last_session(), SESSION_B);
    ck_assert_uint_eq(speed.session, SESSION_A);
    ck_assert_uint_eq(speed.mode, 'r');
    ck_assert_uint_eq(speed.streaming, 0);

    udp_open('r', 1000, SESSION_A);
    ck_assert_int_eq(last_cmd(), 'O');
    ck_assert_uint_eq(speed.rx_pkts, 1);                /* not restarted */
}
END_TEST

/* Invalid opens are ignored */
START_TEST(test_open_invalid)
{
    setup();
    udp_open('r', 1000, 0);
    udp_open('x', 1000, SESSION_A);
    ck_assert_uint_eq(speed.active, 0);
    ck_assert_int_eq(mock_tx_ctl, 0);
}
END_TEST

/* Data that does not match the open test is ignored */
START_TEST(test_data_mismatch)
{
    setup();
    udp_in('r', 0, 1000, SESSION_A);                    /* no open */
    ck_assert_uint_eq(speed.active, 0);

    udp_open('r', 1000, SESSION_A);
    udp_in('b', 0, 1000, SESSION_A);                    /* wrong mode */
    udp_in('r', 0, 1000, SESSION_B);                    /* wrong session */
    ck_assert_uint_eq(speed.started, 0);
    ck_assert_uint_eq(speed.rx_pkts, 0);
}
END_TEST

/* 'q' of session 0 or another session only reports */
START_TEST(test_query_other_session)
{
    setup();
    udp_open('r', 1000, SESSION_A);
    udp_in('r', 0, 1000, SESSION_A);

    udp_in('q', 0, 0, 0);
    ck_assert_int_eq(last_cmd(), 'S');
    ck_assert_uint_eq(mock_last_ctl[5], 1);             /* still active */
    udp_in('q', 0, 0, SESSION_B);
    ck_assert_uint_eq(speed.active, 1);
}
END_TEST

/* A TCP client is refused while a UDP test is open */
START_TEST(test_tcp_refused_during_udp)
{
    setup();
    udp_open('r', 1000, SESSION_A);
    mock_accept_pending = 1;
    speed_cb(MOCK_LISTEN_FD, CB_EVENT_READABLE, NULL);
    ck_assert_int_eq(mock_closed[MOCK_CLIENT_FD], 1);
    ck_assert_int_eq(speed_client_fd, -1);
    ck_assert_uint_eq(speed.proto, SPEED_PROTO_UDP);
    ck_assert_uint_eq(speed.active, 1);
}
END_TEST

/* A tx test starts at the 'o', is limited to SPEED_MAX_MS and ends at its
 * duration */
START_TEST(test_tx_duration_clamped)
{
    uint64_t t0;

    setup();
    t0 = mock_now;
    udp_open('t', 0xFFFFFFFFU, SESSION_A);
    ck_assert_int_eq(last_cmd(), 'O');
    ck_assert_uint_eq(speed_get32(mock_last_ctl + 8), SPEED_MAX_MS);
    ck_assert_uint_eq(speed.dur_ms, SPEED_MAX_MS);
    ck_assert_uint_eq(speed.started, 1);
    ck_assert_uint_eq(speed.streaming, 1);

    speed_udp_send(NULL, t0 + 1);
    ck_assert_int_eq(mock_tx_data, SPEED_BURST);
    speed_udp_send(NULL, t0 + SPEED_MAX_MS - 1);
    ck_assert_uint_eq(speed.active, 1);
    speed_udp_send(NULL, t0 + SPEED_MAX_MS);
    ck_assert_uint_eq(speed.active, 0);
    ck_assert_int_eq(mock_tx_data, 2 * SPEED_BURST);
}
END_TEST

/* A bidir test sends from its first data, for its duration from there */
START_TEST(test_bidir_streams_from_first_data)
{
    uint64_t t1;

    setup();
    udp_open('b', 2000, SESSION_A);
    speed_udp_send(NULL, mock_now);
    ck_assert_int_eq(mock_tx_data, 0);

    mock_now += 50;
    t1 = mock_now;
    udp_in('b', 0, 2000, SESSION_A);
    ck_assert_uint_eq(speed.streaming, 1);
    speed_udp_send(NULL, t1 + 1999);
    ck_assert_int_eq(mock_tx_data, SPEED_BURST);
    speed_udp_send(NULL, t1 + 2000);
    ck_assert_uint_eq(speed.active, 0);
}
END_TEST

/* A test the host abandons ends SPEED_GRACE_MS after its duration */
START_TEST(test_abandoned_tests_expire)
{
    uint64_t t0;
    uint64_t t1;

    setup();
    t0 = mock_now;
    udp_open('r', 1000, SESSION_A);                     /* never any data */
    speed_udp_send(NULL, t0 + 1000 + SPEED_GRACE_MS - 1);
    ck_assert_uint_eq(speed.active, 1);
    speed_udp_send(NULL, t0 + 1000 + SPEED_GRACE_MS);
    ck_assert_uint_eq(speed.active, 0);

    /* With data, the deadline counts from the first datagram */
    mock_now = t0 + 10000;
    udp_open('r', 1000, SESSION_B);
    mock_now += 500;
    t1 = mock_now;
    udp_in('r', 0, 1000, SESSION_B);
    speed_udp_send(NULL, t1 + 1000 + SPEED_GRACE_MS - 1);
    ck_assert_uint_eq(speed.active, 1);
    speed_udp_send(NULL, t1 + 1000 + SPEED_GRACE_MS);
    ck_assert_uint_eq(speed.active, 0);
}
END_TEST

/* A TCP client that sends no direction byte gets bidir */
START_TEST(test_tcp_default_bidir)
{
    setup();
    mock_accept_pending = 1;
    speed_cb(MOCK_LISTEN_FD, CB_EVENT_READABLE, NULL);
    ck_assert_uint_eq(speed.mode, 0);
    speed_tcp_pump(NULL, mock_now + SPEED_TCP_MODE_MS);
    ck_assert_uint_eq(speed.mode, 'b');
    ck_assert_uint_eq(speed.tx_bytes, (uint64_t)SPEED_BURST * SPEED_TCP_CHUNK);
}
END_TEST

/* Accept a TCP client that sent first, then len bytes of payload */
static void tcp_client(uint8_t first, size_t len)
{
    size_t i;

    ck_assert_uint_le(len + 1U, sizeof(mock_tcp_in));
    mock_tcp_in[0] = first;
    for (i = 1; i <= len; i++)
        mock_tcp_in[i] = (uint8_t)i;
    mock_tcp_in_len = len + 1U;
    mock_tcp_in_pos = 0;
    mock_accept_pending = 1;
    speed_cb(MOCK_LISTEN_FD, CB_EVENT_READABLE, NULL);
    ck_assert_int_eq(speed_client_fd, MOCK_CLIENT_FD);
    ck_assert_uint_eq(speed.mode, 0);
    speed_tcp_pump(NULL, mock_now);
}

/* 'r': the host sends, the board only receives; the direction byte is not
 * counted */
START_TEST(test_tcp_direction_rx)
{
    setup();
    tcp_client('r', 99);
    ck_assert_uint_eq(speed.mode, 'r');
    ck_assert_uint_eq(speed.rx_bytes, 99);
    ck_assert_int_eq(mock_tcp_sends, 0);
    ck_assert_uint_eq(speed.tx_bytes, 0);
    speed_tcp_pump(NULL, mock_now + SPEED_TCP_MODE_MS);
    ck_assert_uint_eq(speed.mode, 'r');
    ck_assert_int_eq(mock_tcp_sends, 0);
}
END_TEST

/* 't': the board sends */
START_TEST(test_tcp_direction_tx)
{
    setup();
    tcp_client('t', 0);
    ck_assert_uint_eq(speed.mode, 't');
    ck_assert_uint_eq(speed.rx_bytes, 0);
    ck_assert_int_eq(mock_tcp_sends, SPEED_BURST);
    ck_assert_uint_eq(speed.tx_bytes, (uint64_t)SPEED_BURST * SPEED_TCP_CHUNK);
}
END_TEST

/* Any other first byte: bidir, and the byte is data */
START_TEST(test_tcp_first_byte_data)
{
    setup();
    tcp_client('x', 9);
    ck_assert_uint_eq(speed.mode, 'b');
    ck_assert_uint_eq(speed.rx_bytes, 10);
    ck_assert_int_eq(mock_tcp_sends, SPEED_BURST);
}
END_TEST

/* A TCP client that goes away without closing: the test ends after
 * SPEED_TCP_IDLE_MS with no data, timed to its last data, and frees the
 * server for the next test */
START_TEST(test_tcp_idle_client_expires)
{
    uint64_t t_data;

    setup();
    tcp_client('r', 20);
    t_data = mock_now;
    ck_assert_uint_eq(speed.active, 1);
    speed_tcp_pump(NULL, t_data + SPEED_TCP_IDLE_MS - 1U);
    ck_assert_uint_eq(speed.active, 1);
    ck_assert_int_eq(mock_closed[MOCK_CLIENT_FD], 0);
    speed_tcp_pump(NULL, t_data + SPEED_TCP_IDLE_MS);
    ck_assert_uint_eq(speed.active, 0);
    ck_assert_int_eq(speed_client_fd, -1);
    ck_assert_int_eq(mock_closed[MOCK_CLIENT_FD], 1);
    ck_assert_uint_eq(speed.end_ms, t_data);
    ck_assert_uint_eq(speed.rx_bytes, 20);
    /* a late close event for the old socket changes nothing */
    speed_cb(MOCK_CLIENT_FD, CB_EVENT_CLOSED, NULL);
    ck_assert_int_eq(mock_closed[MOCK_CLIENT_FD], 1);

    mock_now = t_data + SPEED_TCP_IDLE_MS + 1U;
    udp_open('r', 1000, SESSION_A);
    ck_assert_int_eq(last_cmd(), 'O');
}
END_TEST

/* A FIN that comes with data: wolfIP raises CLOSED and READABLE together.
 * The queued data is counted before the test ends. */
START_TEST(test_tcp_close_drains_queued_data)
{
    size_t i;

    setup();
    tcp_client('r', 0);
    ck_assert_uint_eq(speed.mode, 'r');
    for (i = 0; i < 50U; i++)
        mock_tcp_in[mock_tcp_in_len + i] = (uint8_t)i;
    mock_tcp_in_len += 50U;
    speed_cb(MOCK_CLIENT_FD, CB_EVENT_CLOSED | CB_EVENT_READABLE, NULL);
    ck_assert_uint_eq(speed.active, 1);
    ck_assert_int_eq(mock_closed[MOCK_CLIENT_FD], 0);
    speed_tcp_pump(NULL, mock_now);
    ck_assert_uint_eq(speed.rx_bytes, 50);
    ck_assert_uint_eq(speed.active, 0);
    ck_assert_int_eq(speed_client_fd, -1);
    ck_assert_int_eq(mock_closed[MOCK_CLIENT_FD], 1);
}
END_TEST

/* Data moving either way keeps a TCP test alive */
START_TEST(test_tcp_active_client_stays)
{
    uint64_t t;

    setup();
    tcp_client('t', 0);
    for (t = 1; t <= 4U; t++)
        speed_tcp_pump(NULL, mock_now + t * (SPEED_TCP_IDLE_MS - 1U));
    ck_assert_uint_eq(speed.active, 1);
    ck_assert_int_eq(mock_closed[MOCK_CLIENT_FD], 0);
}
END_TEST

static Suite *speed_suite(void)
{
    Suite *s = suite_create("wolfIP speed server");
    TCase *tc = tcase_create("udp-tcp");

    tcase_add_test(tc, test_udp_rx_lifecycle);
    tcase_add_test(tc, test_late_datagrams_after_end);
    tcase_add_test(tc, test_late_datagrams_during_next_test);
    tcase_add_test(tc, test_late_udp_after_tcp);
    tcase_add_test(tc, test_ended_sessions_remembered);
    tcase_add_test(tc, test_open_while_busy);
    tcase_add_test(tc, test_open_invalid);
    tcase_add_test(tc, test_data_mismatch);
    tcase_add_test(tc, test_query_other_session);
    tcase_add_test(tc, test_tcp_refused_during_udp);
    tcase_add_test(tc, test_tx_duration_clamped);
    tcase_add_test(tc, test_bidir_streams_from_first_data);
    tcase_add_test(tc, test_abandoned_tests_expire);
    tcase_add_test(tc, test_tcp_default_bidir);
    tcase_add_test(tc, test_tcp_direction_rx);
    tcase_add_test(tc, test_tcp_direction_tx);
    tcase_add_test(tc, test_tcp_first_byte_data);
    tcase_add_test(tc, test_tcp_idle_client_expires);
    tcase_add_test(tc, test_tcp_active_client_stays);
    tcase_add_test(tc, test_tcp_close_drains_queued_data);
    tcase_add_test(tc, test_reply_test_number);
    tcase_add_test(tc, test_stop_counts_pass_only_inside_one);
    tcase_add_test(tc, test_run_stops_mac_on_failure);
    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int fails;
    Suite *s = speed_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
