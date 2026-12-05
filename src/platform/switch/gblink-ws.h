/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef GBLINK_WS_H
#define GBLINK_WS_H

#include <stdbool.h>
#include <stddef.h>

struct GBLWs;

/* wss://host/path; NULL and a reason on failure */
struct GBLWs* gblWsOpen(const char* host, const char* path, char* error, size_t errorSize);
/* the same, with an Origin header and a flag that stops it while it's connecting */
struct GBLWs* gblWsOpenEx(const char* host, const char* path, const char* origin, const volatile bool* stop,
                          char* error, size_t errorSize);
void gblWsClose(struct GBLWs*);
bool gblWsSendText(struct GBLWs*, const char* text);
/* waits up to ms for data, then calls onText for each whole text message; -1 when the connection is gone */
int gblWsPoll(struct GBLWs*, int ms, void (*onText)(void* context, const char* text, size_t length), void* context);
/* the same with binary messages too */
int gblWsPollEx(struct GBLWs*, int ms, void (*onMessage)(void* context, const char* data, size_t length, bool binary),
                void* context);
bool gblWsSendBinary(struct GBLWs*, const void* data, size_t size);
bool gblWsIsOpen(const struct GBLWs*);

#endif
