/* SPDX-License-Identifier: GPL-3.0-only
 * An emulated GB-Link in link mode on mGBA's link port (Celio from a ROM). Call everything from the
 * emulation thread.
 */
#ifndef GBLINK_CELIO_EMU_H
#define GBLINK_CELIO_EMU_H

#include <stddef.h>
#include <stdint.h>

struct GBA;

typedef struct {
	void (*status)(void* context, uint16_t status);   /* the adapter's link status (0xFF0x) */
	void (*data)(void* context, const uint8_t data[51]); /* link data for the server */
} GBLCelioEmuOut;

void gblCelioEmuAttach(struct GBA*, const GBLCelioEmuOut*, void* context);
void gblCelioEmuDetach(struct GBA*);
/* from the server: a device command (SetMode, PlayerSettings, handshake...) and link data */
void gblCelioEmuCommand(const uint8_t* bytes, size_t length);
void gblCelioEmuReceive(const uint8_t* data, size_t length);
/* once a frame: timers */
void gblCelioEmuTick(void);

#endif
