/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef DTSX_TOAST_PROTOCOL_H
#define DTSX_TOAST_PROTOCOL_H
/* One pipeline ID in one local SOCK_SEQPACKET record; EOF withdraws the claim. */
#ifndef DTSX_TOAST_DIRECTORY
#define DTSX_TOAST_DIRECTORY "/run/dtsx-toast"
#endif
#define DTSX_TOAST_SOCKET DTSX_TOAST_DIRECTORY "/events.sock"
#define DTSX_TOAST_ID_SIZE 64
#define DTSX_TOAST_ID_CHARS "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-"
#define DTSX_TOAST_PIPELINE_PREFIX "-scom.webos.pipeline."
#endif
