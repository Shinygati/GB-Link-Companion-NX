/* SPDX-License-Identifier: GPL-3.0-only
 * Online link (Celio, celi0.link): the session's state, as gblink-celio-net.c reports it.
 */
#pragma once
#include <stdint.h>

enum { GBL_CELIO_CREATE = 1, GBL_CELIO_JOIN = 2 };

enum {
	GBL_CELIO_IDLE = 0,
	GBL_CELIO_CONNECTING = 1, /* reaching the Celio server */
	GBL_CELIO_WAITING = 2,    /* in a session (id known), waiting for the other players */
	GBL_CELIO_LINKING = 3,    /* everyone's there: putting the link in link mode */
	GBL_CELIO_READY = 4,      /* linked: talk to the Pokemon Center clerk (linkStatus shows the progress) */
	GBL_CELIO_FAILED = 5,     /* message says why */
	GBL_CELIO_ENDED = 6,
};

/* the GB-Link's link mode for the game */
enum { GBL_CELIO_MODE_GBA_LINK = 1, GBL_CELIO_MODE_ADVANCE_WARS = 4 };

typedef struct {
	uint8_t state;       /* GBL_CELIO_* state */
	uint8_t players;
	uint8_t partner;     /* the others are there */
	uint16_t linkStatus; /* the link's last status (0xFF01...) */
	char id[26];         /* session id, NUL-terminated */
	char message[32];    /* why it failed, or a hint */
} GBLCelioStatus;
