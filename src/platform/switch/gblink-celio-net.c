/* SPDX-License-Identifier: GPL-3.0-only
 * Celio from a ROM: the Switch talks to the Celio server itself (Socket.IO over a secure
 * websocket) and links it to the emulated GB-Link on mGBA's link port.
 */
#include "gblink-celio-net.h"
#include "gblink-celio-emu.h"
#include "gblink-ws.h"
#include "cJSON.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>

#define CELIO_HOST "celio-server.up.railway.app"
#define CELIO_PATH "/socket.io/?EIO=4&transport=websocket"
enum { DATA_LEN = 51, REORDER = 128, BOXSIZE = 512 };

/* a little queue of byte messages between the network thread and the emulator */
struct Item {
	uint8_t kind, length; /* kind: 1 command, 2 data, 3 status */
	uint8_t bytes[DATA_LEN];
};

struct Box {
	struct Item items[BOXSIZE];
	int head, len;
};

static struct {
	Thread thread;
	Mutex lock;
	volatile bool running, stop;
	struct GBLWs* ws;
	GBLCelioStatus status;
	int op, players, mode, variant;
	char joinId[33];
	char clientId[40];
	int ackId, sessionAck;
	volatile int sessionResult;
	volatile bool connected, partyReady, readyChanged, closed;
	uint8_t settings[3]; /* the server's last PlayerSettings */
	bool haveSettings;
	unsigned generation; /* a new session */
	uint32_t sentSequence, expectedSequence;
	uint8_t pending[REORDER][DATA_LEN];
	bool pendingSet[REORDER];
	struct Box toEmu, fromEmu;
} n;

static void boxPush(struct Box* box, int kind, const uint8_t* bytes, size_t length) {
	mutexLock(&n.lock);
	if (box->len < BOXSIZE) {
		struct Item* it = &box->items[(box->head + box->len) % BOXSIZE];
		it->kind = (uint8_t) kind;
		it->length = (uint8_t) (length > DATA_LEN ? DATA_LEN : length);
		memcpy(it->bytes, bytes, it->length);
		++box->len;
	}
	mutexUnlock(&n.lock);
}

static bool boxPop(struct Box* box, struct Item* out) {
	mutexLock(&n.lock);
	const bool any = box->len > 0;
	if (any) {
		*out = box->items[box->head];
		box->head = (box->head + 1) % BOXSIZE;
		--box->len;
	}
	mutexUnlock(&n.lock);
	return any;
}

/* a log of the session on the microSD card (switch/GB-Link/celio-log.txt): what the server and the
 * GB-Link said and what went where, for when a link doesn't start */
static FILE* logFile;
static Mutex logLock;
static void celioLog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void celioLog(const char* fmt, ...) {
	mutexLock(&logLock);
	if (logFile) {
		fprintf(logFile, "%8llu ", (unsigned long long) (armTicksToNs(armGetSystemTick()) / 1000000));
		va_list args;
		va_start(args, fmt);
		vfprintf(logFile, fmt, args);
		va_end(args);
		fputc('\n', logFile);
		fflush(logFile);
	}
	mutexUnlock(&logLock);
}

void gblCelioLog(const char* fmt, ...) {
	mutexLock(&logLock);
	if (logFile) {
		fprintf(logFile, "%8llu ", (unsigned long long) (armTicksToNs(armGetSystemTick()) / 1000000));
		va_list args;
		va_start(args, fmt);
		vfprintf(logFile, fmt, args);
		va_end(args);
		fputc('\n', logFile);
		fflush(logFile);
	}
	mutexUnlock(&logLock);
}

static void setState(int state, const char* message) {
	celioLog("state %d: %s", state, message ? message : "");
	mutexLock(&n.lock);
	n.status.state = (uint8_t) state;
	if (message)
		snprintf(n.status.message, sizeof(n.status.message), "%s", message);
	mutexUnlock(&n.lock);
}

void gblCelioNetStatus(GBLCelioStatus* out) {
	mutexLock(&n.lock);
	*out = n.status;
	mutexUnlock(&n.lock);
}

static void uuid(char* out) {
	uint8_t b[16];
	randomGet(b, sizeof(b));
	b[6] = (b[6] & 0x0F) | 0x40;
	b[8] = (b[8] & 0x3F) | 0x80;
	snprintf(out, 37, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0], b[1], b[2], b[3],
	         b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
}

/* ------------------------------------------------------------------------ Socket.IO */
static int emit(const char* event, const char* args) {
	const int id = ++n.ackId;
	const size_t size = strlen(event) + (args ? strlen(args) : 0) + 32;
	char* text = malloc(size);
	if (!text)
		return -1;
	if (args)
		snprintf(text, size, "42%d[\"%s\",%s]", id, event, args);
	else
		snprintf(text, size, "42%d[\"%s\"]", id, event);
	gblWsSendText(n.ws, text);
	free(text);
	return id;
}

static void onServerData(const cJSON* list) {
	const cJSON* item;
	cJSON_ArrayForEach(item, list) {
		const cJSON* seq = cJSON_GetObjectItem(item, "sequence");
		const cJSON* data = cJSON_GetObjectItem(item, "data");
		if (!cJSON_IsNumber(seq) || !cJSON_IsArray(data) || cJSON_GetArraySize(data) != DATA_LEN)
			continue;
		const uint32_t s = (uint32_t) seq->valuedouble;
		if (s < n.expectedSequence || s - n.expectedSequence >= REORDER)
			continue;
		uint8_t* slot = n.pending[s % REORDER];
		int i = 0;
		const cJSON* v;
		cJSON_ArrayForEach(v, data) slot[i++] = (uint8_t) v->valueint;
		n.pendingSet[s % REORDER] = true;
		while (n.pendingSet[n.expectedSequence % REORDER]) {
			n.pendingSet[n.expectedSequence % REORDER] = false;
			boxPush(&n.toEmu, 2, n.pending[n.expectedSequence % REORDER], DATA_LEN);
			++n.expectedSequence;
		}
	}
}

static void onServerCommand(const cJSON* body) {
	const cJSON* command = cJSON_GetObjectItem(body, "command");
	const cJSON* args = cJSON_GetObjectItem(body, "args");
	if (!cJSON_IsNumber(command))
		return;
	const int cmd = command->valueint;
	if (cmd == 16) {
		const cJSON* count = cJSON_GetObjectItem(args, "playerCount");
		const cJSON* index = cJSON_GetObjectItem(args, "playerIndex");
		const uint8_t bytes[] = {16, (uint8_t) (cJSON_IsNumber(count) ? count->valueint : 2),
		                         (uint8_t) (cJSON_IsNumber(index) ? index->valueint : 0)};
		mutexLock(&n.lock);
		n.status.players = bytes[1];
		mutexUnlock(&n.lock);
		memcpy(n.settings, bytes, sizeof(bytes));
		n.haveSettings = true;
		boxPush(&n.toEmu, 1, bytes, sizeof(bytes));
	} else if (cmd == 18 || cmd == 19) {
		const uint8_t bytes[] = {(uint8_t) cmd};
		boxPush(&n.toEmu, 1, bytes, 1);
	}
}

static void onPacket(void* context, const char* text, size_t length) {
	(void) context;
	if (!length)
		return;
	if (text[0] == '0') {
		char connect[96];
		snprintf(connect, sizeof(connect), "40{\"clientId\":\"%s\"}", n.clientId);
		gblWsSendText(n.ws, connect);
		return;
	}
	if (text[0] == '2') {
		gblWsSendText(n.ws, "3");
		return;
	}
	if (text[0] != '4' || length < 2)
		return;
	if (text[1] == '0') {
		n.connected = true;
		return;
	}
	if (text[1] == '4') {
		setState(GBL_CELIO_FAILED, "The Celio server refused us");
		n.stop = true;
		return;
	}
	if (text[1] != '2' && text[1] != '3')
		return;
	const bool isAck = text[1] == '3';
	size_t i = 2;
	int id = -1;
	if (i < length && text[i] >= '0' && text[i] <= '9') {
		id = 0;
		while (i < length && text[i] >= '0' && text[i] <= '9')
			id = id * 10 + (text[i++] - '0');
	}
	cJSON* json = cJSON_ParseWithLength(text + i, length - i);
	if (!cJSON_IsArray(json)) {
		cJSON_Delete(json);
		return;
	}
	if (isAck) {
		if (id == n.sessionAck) {
			const cJSON* result = cJSON_GetArrayItem(json, 0);
			const cJSON* variant = cJSON_GetObjectItem(result, "variant");
			mutexLock(&n.lock);
			if (cJSON_IsString(variant) && !strcmp(variant->valuestring, "Ok")) {
				const cJSON* sid = cJSON_GetObjectItem(cJSON_GetObjectItem(result, "value"), "id");
				if (cJSON_IsString(sid))
					snprintf(n.status.id, sizeof(n.status.id), "%s", sid->valuestring);
				else if (cJSON_IsNumber(sid))
					snprintf(n.status.id, sizeof(n.status.id), "%d", sid->valueint);
				n.sessionResult = 1;
			} else {
				const cJSON* error = cJSON_GetObjectItem(result, "error");
				snprintf(n.status.message, sizeof(n.status.message), "%s",
				         cJSON_IsString(error) ? error->valuestring : "The server said no");
				n.sessionResult = -1;
			}
			mutexUnlock(&n.lock);
		}
		cJSON_Delete(json);
		return;
	}
	if (id >= 0) {
		char ack[24];
		snprintf(ack, sizeof(ack), "43%d[true]", id);
		gblWsSendText(n.ws, ack);
	}
	const cJSON* name = cJSON_GetArrayItem(json, 0);
	const cJSON* body = cJSON_GetArrayItem(json, 1);
	if (cJSON_IsString(name)) {
		const char* event = name->valuestring;
		if (strcmp(event, "deviceData"))
			celioLog("server: %.*s", (int) (length > 300 ? 300 : length), text);
		if (!strcmp(event, "deviceData"))
			onServerData(body);
		else if (!strcmp(event, "deviceCommand"))
			onServerCommand(body);
		else if (!strcmp(event, "partyReady"))
			n.partyReady = true, n.readyChanged = true;
		else if (!strcmp(event, "partyNotReady"))
			n.partyReady = false, n.readyChanged = true;
		else if (!strcmp(event, "sessionClose"))
			n.closed = true;
	}
	cJSON_Delete(json);
}

/* the emulated GB-Link's status and data, to the server */
static void forwardFromEmu(void) {
	struct Item it;
	while (boxPop(&n.fromEmu, &it)) {
		char text[512];
		if (it.kind == 3) {
			const uint16_t status = it.bytes[0] | it.bytes[1] << 8;
			mutexLock(&n.lock);
			n.status.linkStatus = status;
			mutexUnlock(&n.lock);
			celioLog("GB-Link status %04X%s", status,
			         status == 0xFF08 || status == 0xFF09 || status == 0xFFFF ? " (not sent)" : " -> server");
			if (status == 0xFF08 || status == 0xFF09 || status == 0xFFFF)
				continue;
			char id[40];
			uuid(id);
			snprintf(text, sizeof(text), "{\"uuid\":\"%s\",\"linkStatus\":%u}", id, status);
			emit("deviceStatus", text);
		} else if (it.kind == 2) {
			int m = snprintf(text, sizeof(text), "[{\"sequence\":%lu,\"data\":[", (unsigned long) n.sentSequence++);
			for (int i = 0; i < DATA_LEN; ++i)
				m += snprintf(text + m, sizeof(text) - (size_t) m, "%s%u", i ? "," : "", it.bytes[i]);
			snprintf(text + m, sizeof(text) - (size_t) m, "]}]");
			emit("deviceData", text);
		}
	}
}

static bool pollFor(volatile bool* flag, unsigned ms) {
	const u64 end = armTicksToNs(armGetSystemTick()) / 1000000 + ms;
	while (!*flag && !n.stop && armTicksToNs(armGetSystemTick()) / 1000000 < end)
		if (gblWsPoll(n.ws, 20, onPacket, NULL) < 0)
			return false;
	return *flag;
}

static void sessionThread(void* arg) {
	(void) arg;
	char error[128];
	setState(GBL_CELIO_CONNECTING, "Reaching the Celio server");
	n.ws = gblWsOpenEx(CELIO_HOST, CELIO_PATH, "https://celio.gblink.io", &n.stop, error, sizeof(error));
	if (!n.ws) {
		error[31] = '\0';
		setState(GBL_CELIO_FAILED, error);
		goto done;
	}
	if (!pollFor(&n.connected, 15000)) {
		if (!n.stop)
			setState(GBL_CELIO_FAILED, "Couldn't reach the Celio server");
		goto done;
	}
	if (n.op == GBL_CELIO_CREATE) {
		char players[8];
		snprintf(players, sizeof(players), "%d", n.players < 2 || n.players > 4 ? 2 : n.players);
		n.sessionAck = emit("sessionCreate", players);
	} else {
		char id[64];
		snprintf(id, sizeof(id), "\"%s\"", n.joinId);
		n.sessionAck = emit("sessionJoin", id);
	}
	{
		const u64 end = armTicksToNs(armGetSystemTick()) / 1000000 + 10000;
		while (!n.sessionResult && !n.stop && armTicksToNs(armGetSystemTick()) / 1000000 < end)
			if (gblWsPoll(n.ws, 20, onPacket, NULL) < 0)
				break;
	}
	if (n.sessionResult != 1) {
		if (!n.stop)
			setState(GBL_CELIO_FAILED, n.sessionResult < 0 ? NULL : "No answer from the Celio server");
		goto done;
	}
	setState(GBL_CELIO_WAITING, "Waiting for the other players");

	bool linked = false;
	while (!n.stop && !n.closed) {
		if (gblWsPoll(n.ws, 10, onPacket, NULL) < 0)
			break;
		forwardFromEmu();
		if (n.readyChanged) {
			n.readyChanged = false;
			mutexLock(&n.lock);
			n.status.partner = n.partyReady;
			mutexUnlock(&n.lock);
			if (n.partyReady && !linked) {
				// what the GB-Link gets when everyone's there: Cancel, then the link mode
				const uint8_t cancel[] = {1};
				boxPush(&n.toEmu, 1, cancel, 1);
				const uint8_t mode[] = {0, (uint8_t) n.mode, (uint8_t) n.variant};
				boxPush(&n.toEmu, 1, mode, n.mode == GBL_CELIO_MODE_ADVANCE_WARS ? 3 : 2);
				// the server can send PlayerSettings with partyReady, before this: Cancel wipes it, so again
				if (n.haveSettings)
					boxPush(&n.toEmu, 1, n.settings, sizeof(n.settings));
				linked = true;
				setState(GBL_CELIO_READY, "Linked: start the game's link");
			} else if (!n.partyReady) {
				// when they're all back, the link mode goes to the game again
				linked = false;
				setState(GBL_CELIO_WAITING, "A player left: waiting");
			}
		}
	}
	if (n.closed)
		setState(GBL_CELIO_ENDED, "The session has ended");
	else if (!n.stop && n.status.state != GBL_CELIO_FAILED)
		setState(GBL_CELIO_FAILED, "Lost the Celio server");

done:
	if (gblWsIsOpen(n.ws) && !n.closed)
		emit("sessionLeft", NULL);
	gblWsClose(n.ws);
	n.ws = NULL;
	if (n.stop)
		setState(GBL_CELIO_IDLE, NULL);
	const uint8_t cancel[] = {1};
	boxPush(&n.toEmu, 1, cancel, 1);
	n.running = false;
}

bool gblCelioNetStart(int op, unsigned players, const char* id, unsigned mode, unsigned variant) {
	static bool inited;
	if (!inited) {
		mutexInit(&n.lock);
		inited = true;
	}
	gblCelioNetStop();
	mutexLock(&n.lock);
	memset(&n.status, 0, sizeof(n.status));
	n.status.state = GBL_CELIO_CONNECTING;
	n.status.players = (uint8_t) players;
	n.toEmu.len = n.fromEmu.len = 0;
	mutexUnlock(&n.lock);
	n.op = op;
	n.players = (int) players;
	n.mode = (int) mode;
	n.variant = (int) variant;
	snprintf(n.joinId, sizeof(n.joinId), "%s", id ? id : "");
	uuid(n.clientId);
	n.ackId = 0;
	n.sessionAck = -1;
	n.sessionResult = 0;
	n.connected = n.partyReady = n.readyChanged = n.closed = false;
	n.haveSettings = false;
	++n.generation;
	static bool logReady;
	if (!logReady) {
		mutexInit(&logLock);
		logReady = true;
	}
	mutexLock(&logLock);
	if (logFile)
		fclose(logFile);
	logFile = fopen("sdmc:/switch/GB-Link/celio-log.txt", "w");
	mutexUnlock(&logLock);
	celioLog("session: op %d, %u players, id '%s', mode %u, variant %u", op, players, id ? id : "", mode, variant);
	n.sentSequence = n.expectedSequence = 0;
	memset(n.pendingSet, 0, sizeof(n.pendingSet));
	n.stop = false;
	n.running = true;
	if (R_FAILED(threadCreate(&n.thread, sessionThread, NULL, NULL, 0x20000, 0x2C, -2)) ||
	    R_FAILED(threadStart(&n.thread))) {
		threadClose(&n.thread);
		n.running = false;
		setState(GBL_CELIO_FAILED, "Couldn't start the session");
		return false;
	}
	return true;
}

void gblCelioNetStop(void) {
	if (!n.thread.handle)
		return;
	n.stop = true;
	threadWaitForExit(&n.thread);
	threadClose(&n.thread);
	memset(&n.thread, 0, sizeof(n.thread));
	celioLog("session stopped");
}

bool gblCelioNetRunning(void) { return n.running; }

/* ------------------------------------------------------------------------ the emulator side */
static void emuStatus(void* context, uint16_t status) {
	(void) context;
	const uint8_t b[2] = {status & 0xFF, status >> 8};
	boxPush(&n.fromEmu, 3, b, 2);
}

static void emuData(void* context, const uint8_t data[51]) {
	(void) context;
	boxPush(&n.fromEmu, 2, data, DATA_LEN);
}

void gblCelioNetAttach(struct GBA* gba) {
	const GBLCelioEmuOut sink = {emuStatus, emuData};
	gblCelioEmuAttach(gba, &sink, NULL);
}

/* the game starts again in the same session: its emulated GB-Link needs the link mode again */
void gblCelioNetRelink(void) {
	if (!n.partyReady)
		return; // it gets them when everyone's there
	const uint8_t cancel[] = {1};
	boxPush(&n.toEmu, 1, cancel, 1);
	const uint8_t mode[] = {0, (uint8_t) n.mode, (uint8_t) n.variant};
	boxPush(&n.toEmu, 1, mode, n.mode == GBL_CELIO_MODE_ADVANCE_WARS ? 3 : 2);
	if (n.haveSettings)
		boxPush(&n.toEmu, 1, n.settings, sizeof(n.settings));
}

void gblCelioNetPump(void) {
	struct Item it;
	while (boxPop(&n.toEmu, &it)) {
		if (it.kind == 1)
			gblCelioEmuCommand(it.bytes, it.length);
		else if (it.kind == 2)
			gblCelioEmuReceive(it.bytes, it.length);
	}
	gblCelioEmuTick();
}
