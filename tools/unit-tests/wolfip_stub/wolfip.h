/* wolfip.h
 *
 * Minimal stand-in for the wolfIP API used by test-app/wolfip_tftp_test.c,
 * so unit-wolfip-speed can test its throughput server without a wolfIP
 * checkout. The declarations match wolfIP; unit-wolfip-speed.c implements
 * them as mocks.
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
#ifndef UNIT_WOLFIP_STUB_H
#define UNIT_WOLFIP_STUB_H

#include <stdint.h>
#include <stddef.h>

typedef uint32_t ip4;
typedef uint32_t socklen_t;

struct wolfIP;
struct wolfIP_ll_dev;

struct wolfIP_sockaddr_in {
    uint16_t sin_family;
    uint16_t sin_port;
    struct sin_addr { uint32_t s_addr; } sin_addr;
};
struct wolfIP_sockaddr { uint16_t sa_family; };

#define AF_INET                 2
#define IPSTACK_SOCK_STREAM     1
#define IPSTACK_SOCK_DGRAM      2
#define CB_EVENT_READABLE       0x01
#define CB_EVENT_CLOSED         0x10

#define ee16(x) ((uint16_t)(((uint16_t)(x) >> 8) | ((uint16_t)(x) << 8)))

typedef void (*tsocket_cb)(int sock_fd, uint16_t events, void *arg);

void wolfIP_init_static(struct wolfIP **s);
struct wolfIP_ll_dev *wolfIP_getdev(struct wolfIP *s);
int wolfIP_poll(struct wolfIP *s, uint64_t now);
int dhcp_client_init(struct wolfIP *s);
int dhcp_bound(struct wolfIP *s);
void wolfIP_ipconfig_get(struct wolfIP *s, ip4 *ip, ip4 *mask, ip4 *gw);
int wolfIP_sock_socket(struct wolfIP *s, int domain, int type, int protocol);
int wolfIP_sock_bind(struct wolfIP *s, int sockfd,
                     const struct wolfIP_sockaddr *addr, socklen_t addrlen);
int wolfIP_sock_listen(struct wolfIP *s, int sockfd, int backlog);
int wolfIP_sock_accept(struct wolfIP *s, int sockfd,
                       struct wolfIP_sockaddr *addr, socklen_t *addrlen);
int wolfIP_sock_sendto(struct wolfIP *s, int sockfd, const void *buf,
                       size_t len, int flags,
                       const struct wolfIP_sockaddr *dest_addr,
                       socklen_t addrlen);
int wolfIP_sock_send(struct wolfIP *s, int sockfd, const void *buf,
                     size_t len, int flags);
int wolfIP_sock_recvfrom(struct wolfIP *s, int sockfd, void *buf, size_t len,
                         int flags, struct wolfIP_sockaddr *src_addr,
                         socklen_t *addrlen);
int wolfIP_sock_close(struct wolfIP *s, int sockfd);
void wolfIP_register_callback(struct wolfIP *s, int sock_fd, tsocket_cb cb,
                              void *arg);
uint32_t wolfIP_getrandom(void);

#endif /* UNIT_WOLFIP_STUB_H */
