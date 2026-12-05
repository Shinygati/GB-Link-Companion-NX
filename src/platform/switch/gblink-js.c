/* SPDX-License-Identifier: GPL-3.0-only
 * The JavaScript host for the online GB games (see gblink-js.h): QuickJS on a thread of its own,
 * an event loop (timers, the GB-Link stream, websockets, buttons) and the natives env.js builds a
 * browser from.
 */
#include "gblink-js.h"
#include "gblink-ws.h"
#include "quickjs.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#ifdef GBLJS_HOST_TEST
#define STORE_PATH "/tmp/gbonline-store.json"
#else
#include <switch.h>
#define STORE_PATH "sdmc:/switch/GB-Link/online-store.json"
#endif
#define LOG_PATH_SUFFIX "online-log.txt"

enum { MAX_WS = 4, VIEW_MAX = 16384 };

struct Event {
	struct Event* next;
	int kind; /* 1 action, 2 websocket opened, 3 websocket failed */
	int id;
	struct GBLWs* ws;
	char text[];
};

struct Socket {
	struct GBLWs* ws;
	bool used, opening, open;
	pthread_t thread;
	char host[128], path[384], origin[128];
	int id;
};

static struct {
	pthread_t thread;
	pthread_mutex_t lock;
	volatile bool running, stop;
	char base[256], main[128], site[128]; /* the scripts' folder, the game's script, the game's folder */
	char* options;
	struct GBLJsLink link;
	struct Event *head, *tail;
	struct Socket sockets[MAX_WS];
	int nextSocketId;
	char view[VIEW_MAX];
	unsigned viewCount;
	JSRuntime* rt;
	JSContext* ctx;
	/* the GB-Link stream, handed to the page a whole frame at a time */
	uint8_t frame[5 + 0x10000];
	size_t have, need;
	FILE* log;
} J;

static double nowMs(void) {
#ifdef GBLJS_HOST_TEST
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double) t.tv_sec * 1000.0 + (double) t.tv_nsec / 1e6;
#else
	return (double) armTicksToNs(armGetSystemTick()) / 1e6;
#endif
}

static void sleepMs(double ms) {
	if (ms <= 0)
		return;
#ifdef GBLJS_HOST_TEST
	usleep((useconds_t) (ms * 1000));
#else
	svcSleepThread((s64) (ms * 1e6));
#endif
}

static void logLine(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void logLine(const char* fmt, ...) {
	va_list args;
	va_start(args, fmt);
#ifdef GBLJS_HOST_TEST
	vfprintf(stderr, fmt, args);
	fputc('\n', stderr);
#else
	if (J.log) {
		vfprintf(J.log, fmt, args);
		fputc('\n', J.log);
		fflush(J.log);
	}
#endif
	va_end(args);
}

static void push(int kind, int id, struct GBLWs* ws, const char* text) {
	const size_t n = text ? strlen(text) : 0;
	struct Event* e = calloc(1, sizeof(*e) + n + 1);
	if (!e)
		return;
	e->kind = kind;
	e->id = id;
	e->ws = ws;
	if (text)
		memcpy(e->text, text, n + 1);
	pthread_mutex_lock(&J.lock);
	if (J.tail)
		J.tail->next = e;
	else
		J.head = e;
	J.tail = e;
	pthread_mutex_unlock(&J.lock);
}

static struct Event* pop(void) {
	pthread_mutex_lock(&J.lock);
	struct Event* e = J.head;
	if (e) {
		J.head = e->next;
		if (!J.head)
			J.tail = NULL;
	}
	pthread_mutex_unlock(&J.lock);
	return e;
}

/* ------------------------------------------------------------------------ files */
/* a file of the scripts' folder (base) */
static char* rootPath(const char* name) {
	while (name[0] == '/')
		++name;
	if (strstr(name, ".."))
		return NULL;
	const size_t size = strlen(J.base) + strlen(name) + 2;
	char* path = malloc(size);
	if (path)
		snprintf(path, size, "%s/%s", J.base, name);
	return path;
}

/* a file the game's page fetches: "/data/x.bin", "data/x.bin" and "./data/x.bin" are all from its folder */
static char* pathFor(const char* name) {
	while (name[0] == '/' || (name[0] == '.' && name[1] == '/'))
		name += name[0] == '/' ? 1 : 2;
	char* q = strchr(name, '?');
	char clean[512];
	snprintf(clean, sizeof(clean), "%.*s", q ? (int) (q - name) : (int) strlen(name), name);
	char full[768];
	snprintf(full, sizeof(full), "%s/%s", J.site, clean);
	return rootPath(full);
}

static uint8_t* readWhole(const char* path, size_t* size) {
	FILE* f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t* data = n >= 0 ? malloc((size_t) n + 1) : NULL;
	if (data && fread(data, 1, (size_t) n, f) != (size_t) n) {
		free(data);
		data = NULL;
	}
	fclose(f);
	if (data) {
		data[n] = 0;
		*size = (size_t) n;
	}
	return data;
}

/* ------------------------------------------------------------------------ modules */
static char* normalize(JSContext* ctx, const char* baseName, const char* name, void* opaque) {
	(void) opaque;
	char clean[512];
	snprintf(clean, sizeof(clean), "%s", name);
	char* q = strchr(clean, '?');
	if (q)
		*q = 0;
	char out[1024];
	if (clean[0] == '.') {
		snprintf(out, sizeof(out), "%s", baseName);
		char* slash = strrchr(out, '/');
		if (slash)
			slash[1] = 0;
		else
			out[0] = 0;
		strncat(out, clean, sizeof(out) - strlen(out) - 1);
	} else {
		snprintf(out, sizeof(out), "%s", clean[0] == '/' ? clean + 1 : clean);
	}
	// fold "./" and "../"
	char* parts[64];
	int count = 0;
	for (char* p = strtok(out, "/"); p && count < 64; p = strtok(NULL, "/")) {
		if (!strcmp(p, "."))
			continue;
		if (!strcmp(p, "..")) {
			if (count)
				--count;
			continue;
		}
		parts[count++] = p;
	}
	char result[1024] = "";
	for (int i = 0; i < count; ++i) {
		if (i)
			strncat(result, "/", sizeof(result) - strlen(result) - 1);
		strncat(result, parts[i], sizeof(result) - strlen(result) - 1);
	}
	return js_strdup(ctx, result);
}

static JSModuleDef* loadModule(JSContext* ctx, const char* name, void* opaque) {
	(void) opaque;
	char* path = rootPath(name);
	size_t size = 0;
	uint8_t* code = path ? readWhole(path, &size) : NULL;
	free(path);
	if (!code) {
		JS_ThrowReferenceError(ctx, "could not load module %s", name);
		return NULL;
	}
	JSValue fn = JS_Eval(ctx, (const char*) code, size, name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
	free(code);
	if (JS_IsException(fn))
		return NULL;
	JSModuleDef* m = JS_VALUE_GET_PTR(fn);
	JSValue meta = JS_GetImportMeta(ctx, m);
	char url[600];
	snprintf(url, sizeof(url), "file:///%s", name);
	JS_SetPropertyStr(ctx, meta, "url", JS_NewString(ctx, url));
	JS_FreeValue(ctx, meta);
	JS_FreeValue(ctx, fn);
	return m;
}

static void dumpException(JSContext* ctx, const char* where) {
	JSValue e = JS_GetException(ctx);
	const char* text = JS_ToCString(ctx, e);
	JSValue stack = JS_GetPropertyStr(ctx, e, "stack");
	const char* trace = JS_IsUndefined(stack) ? NULL : JS_ToCString(ctx, stack);
	logLine("[%s] %s\n%s", where, text ? text : "?", trace ? trace : "");
	if (trace)
		JS_FreeCString(ctx, trace);
	if (text)
		JS_FreeCString(ctx, text);
	JS_FreeValue(ctx, stack);
	JS_FreeValue(ctx, e);
}

/* ------------------------------------------------------------------------ natives */
static JSValue nNow(JSContext* ctx, JSValueConst this, int argc, JSValueConst* argv) {
	(void) this, (void) argc, (void) argv;
	return JS_NewFloat64(ctx, nowMs());
}

static JSValue nLog(JSContext* ctx, JSValueConst this, int argc, JSValueConst* argv) {
	(void) this;
	if (argc) {
		const char* s = JS_ToCString(ctx, argv[0]);
		if (s) {
			logLine("%s", s);
			JS_FreeCString(ctx, s);
		}
	}
	return JS_UNDEFINED;
}

static JSValue nReadFile(JSContext* ctx, JSValueConst this, int argc, JSValueConst* argv) {
	(void) this;
	const char* name = argc ? JS_ToCString(ctx, argv[0]) : NULL;
	if (!name)
		return JS_NULL;
	char* path = pathFor(name);
	JS_FreeCString(ctx, name);
	size_t size = 0;
	uint8_t* data = path ? readWhole(path, &size) : NULL;
	free(path);
	if (!data)
		return JS_NULL;
	JSValue buffer = JS_NewArrayBufferCopy(ctx, data, size);
	free(data);
	return buffer;
}

/* runs one of the game's scripts, as a <script> tag would (its folder's files are the page's) */
static JSValue nInclude(JSContext* ctx, JSValueConst this, int argc, JSValueConst* argv) {
	(void) this;
	const char* name = argc ? JS_ToCString(ctx, argv[0]) : NULL;
	if (!name)
		return JS_EXCEPTION;
	char full[512];
	snprintf(full, sizeof(full), "%s%s%s", J.site, J.site[0] ? "/" : "", name);
	JS_FreeCString(ctx, name);
	char* path = rootPath(full);
	size_t size = 0;
	char* code = path ? (char*) readWhole(path, &size) : NULL;
	free(path);
	if (!code)
		return JS_ThrowReferenceError(ctx, "no script %s", full);
	JSValue r = JS_Eval(ctx, code, size, full, JS_EVAL_TYPE_GLOBAL);
	free(code);
	if (JS_IsException(r))
		return r;
	JS_FreeValue(ctx, r);
	return JS_UNDEFINED;
}

static JSValue nStoreRead(JSContext* ctx, JSValueConst this, int argc, JSValueConst* argv) {
	(void) this, (void) argc, (void) argv;
	size_t size = 0;
	uint8_t* data = readWhole(STORE_PATH, &size);
	if (!data)
		return JS_NULL;
	JSValue s = JS_NewStringLen(ctx, (const char*) data, size);
	free(data);
	return s;
}

static JSValue nStoreWrite(JSContext* ctx, JSValueConst this, int argc, JSValueConst* argv) {
	(void) this;
	size_t n = 0;
	const char* s = argc ? JS_ToCStringLen(ctx, &n, argv[0]) : NULL;
	if (!s)
		return JS_FALSE;
	FILE* f = fopen(STORE_PATH, "wb");
	bool ok = false;
	if (f) {
		ok = fwrite(s, 1, n, f) == n;
		fclose(f);
	}
	JS_FreeCString(ctx, s);
	return JS_NewBool(ctx, ok);
}

static JSValue nSerialWrite(JSContext* ctx, JSValueConst this, int argc, JSValueConst* argv) {
	(void) this;
	size_t size = 0;
	uint8_t* bytes = argc ? JS_GetUint8Array(ctx, &size, argv[0]) : NULL;
	if (!bytes) {
		JS_FreeValue(ctx, JS_GetException(ctx));
		return JS_FALSE;
	}
	if (J.link.kind != GBLJS_LINK_STREAM || !J.link.send)
		return JS_FALSE;
	return JS_NewBool(ctx, J.link.send(J.link.context, bytes, size));
}

static JSValue nLinkInfo(JSContext* ctx, JSValueConst this, int argc, JSValueConst* argv) {
	(void) this, (void) argc, (void) argv;
	JSValue o = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, o, "kind",
	                  JS_NewString(ctx, J.link.kind == GBLJS_LINK_STREAM ? "stream" : "none"));
	JS_SetPropertyStr(ctx, o, "vid", JS_NewInt32(ctx, J.link.vid));
	JS_SetPropertyStr(ctx, o, "pid", JS_NewInt32(ctx, J.link.pid));
	return o;
}

static void* openThread(void* arg) {
	struct Socket* s = arg;
	char error[160];
	struct GBLWs* ws = gblWsOpenEx(s->host, s->path, s->origin, &J.stop, error, sizeof(error));
	if (ws)
		push(2, s->id, ws, NULL);
	else
		push(3, s->id, NULL, error);
	return NULL;
}

static JSValue nWsOpen(JSContext* ctx, JSValueConst this, int argc, JSValueConst* argv) {
	(void) this;
	if (argc < 2)
		return JS_NewInt32(ctx, -1);
	const char* url = JS_ToCString(ctx, argv[0]);
	const char* origin = JS_ToCString(ctx, argv[1]);
	struct Socket* s = NULL;
	for (int i = 0; i < MAX_WS; ++i)
		if (!J.sockets[i].used) {
			s = &J.sockets[i];
			break;
		}
	int id = -1;
	if (s && url && !strncmp(url, "wss://", 6)) {
		memset(s, 0, sizeof(*s));
		const char* host = url + 6;
		const char* slash = strchr(host, '/');
		size_t hostLen = slash ? (size_t) (slash - host) : strlen(host);
		snprintf(s->host, sizeof(s->host), "%.*s", (int) hostLen, host);
		char* colon = strchr(s->host, ':');
		if (colon)
			*colon = 0; // the servers are all on 443
		snprintf(s->path, sizeof(s->path), "%s", slash ? slash : "/");
		snprintf(s->origin, sizeof(s->origin), "%s", origin ? origin : "https://gblink.io");
		s->id = id = ++J.nextSocketId;
		s->used = s->opening = true;
		logLine("websocket %d: %s", id, url);
		if (pthread_create(&s->thread, NULL, openThread, s)) {
			s->used = s->opening = false;
			id = -1;
		}
	}
	if (url)
		JS_FreeCString(ctx, url);
	if (origin)
		JS_FreeCString(ctx, origin);
	return JS_NewInt32(ctx, id);
}

static struct Socket* socketFor(int id) {
	for (int i = 0; i < MAX_WS; ++i)
		if (J.sockets[i].used && J.sockets[i].id == id)
			return &J.sockets[i];
	return NULL;
}

static JSValue nWsSend(JSContext* ctx, JSValueConst this, int argc, JSValueConst* argv) {
	(void) this;
	int id = -1;
	if (argc < 2 || JS_ToInt32(ctx, &id, argv[0]))
		return JS_FALSE;
	struct Socket* s = socketFor(id);
	if (!s || !s->open)
		return JS_FALSE;
	size_t size = 0;
	uint8_t* bytes = JS_GetUint8Array(ctx, &size, argv[1]);
	if (bytes)
		return JS_NewBool(ctx, gblWsSendBinary(s->ws, bytes, size));
	JS_FreeValue(ctx, JS_GetException(ctx));
	const char* text = JS_ToCString(ctx, argv[1]);
	const bool ok = text && gblWsSendText(s->ws, text);
	if (text)
		JS_FreeCString(ctx, text);
	return JS_NewBool(ctx, ok);
}

static void closeSocket(struct Socket* s) {
	if (s->opening) {
		pthread_join(s->thread, NULL);
		s->opening = false;
	}
	gblWsClose(s->ws);
	s->ws = NULL;
	s->open = false;
	s->used = false;
}

static JSValue nWsClose(JSContext* ctx, JSValueConst this, int argc, JSValueConst* argv) {
	(void) this;
	int id = -1;
	if (argc < 1 || JS_ToInt32(ctx, &id, argv[0]))
		return JS_UNDEFINED;
	struct Socket* s = socketFor(id);
	if (s && s->open)
		closeSocket(s); // one still opening is closed when it opens (env.js forgot it)
	return JS_UNDEFINED;
}

static JSValue nSetView(JSContext* ctx, JSValueConst this, int argc, JSValueConst* argv) {
	(void) this;
	size_t n = 0;
	const char* s = argc ? JS_ToCStringLen(ctx, &n, argv[0]) : NULL;
	if (!s)
		return JS_UNDEFINED;
	pthread_mutex_lock(&J.lock);
	if (n >= sizeof(J.view))
		n = sizeof(J.view) - 1;
	memcpy(J.view, s, n);
	J.view[n] = 0;
	++J.viewCount;
	pthread_mutex_unlock(&J.lock);
	JS_FreeCString(ctx, s);
	return JS_UNDEFINED;
}

static const JSCFunctionListEntry natives[] = {
	JS_CFUNC_DEF("now", 0, nNow),
	JS_CFUNC_DEF("log", 1, nLog),
	JS_CFUNC_DEF("readFile", 1, nReadFile),
	JS_CFUNC_DEF("include", 1, nInclude),
	JS_CFUNC_DEF("storeRead", 0, nStoreRead),
	JS_CFUNC_DEF("storeWrite", 1, nStoreWrite),
	JS_CFUNC_DEF("serialWrite", 1, nSerialWrite),
	JS_CFUNC_DEF("linkInfo", 0, nLinkInfo),
	JS_CFUNC_DEF("wsOpen", 2, nWsOpen),
	JS_CFUNC_DEF("wsSend", 2, nWsSend),
	JS_CFUNC_DEF("wsClose", 1, nWsClose),
	JS_CFUNC_DEF("setView", 1, nSetView),
};

/* ------------------------------------------------------------------------ calling into env.js */
static bool callHook(const char* name, int argc, JSValue* argv, double* result) {
	JSValue global = JS_GetGlobalObject(J.ctx);
	JSValue fn = JS_GetPropertyStr(J.ctx, global, name);
	JS_FreeValue(J.ctx, global);
	bool ok = true;
	if (JS_IsFunction(J.ctx, fn)) {
		JSValue r = JS_Call(J.ctx, fn, JS_UNDEFINED, argc, (JSValueConst*) argv);
		if (JS_IsException(r)) {
			dumpException(J.ctx, name);
			ok = false;
		} else if (result) {
			JS_ToFloat64(J.ctx, result, r);
		}
		JS_FreeValue(J.ctx, r);
	}
	JS_FreeValue(J.ctx, fn);
	for (int i = 0; i < argc; ++i)
		JS_FreeValue(J.ctx, argv[i]);
	return ok;
}

static void runJobs(void) {
	JSContext* ctx;
	for (int i = 0; i < 10000; ++i) {
		const int r = JS_ExecutePendingJob(J.rt, &ctx);
		if (r == 0)
			break;
		if (r < 0)
			dumpException(ctx, "job");
	}
}

/* the stream's bytes, in whole frames */
static void streamIn(const uint8_t* data, size_t n) {
	uint8_t out[8192];
	size_t used = 0;
	for (size_t i = 0; i < n; ++i) {
		const uint8_t c = data[i];
		if (J.have < 5) {
			if ((J.have == 0 && c != 'G') || (J.have == 1 && c != 'B')) {
				J.have = c == 'G';
				if (J.have)
					J.frame[0] = c;
				continue;
			}
			J.frame[J.have++] = c;
			if (J.have == 5)
				J.need = J.frame[3] | (size_t) J.frame[4] << 8;
			if (J.have != 5 || J.need)
				continue;
		} else {
			J.frame[J.have++] = c;
		}
		if (J.have != 5 + J.need)
			continue;
		if (used + J.have > sizeof(out)) {
			callHook("__hostSerial", 1, (JSValue[]) {JS_NewUint8ArrayCopy(J.ctx, out, used)}, NULL);
			used = 0;
		}
		memcpy(out + used, J.frame, J.have);
		used += J.have;
		J.have = J.need = 0;
	}
	if (used)
		callHook("__hostSerial", 1, (JSValue[]) {JS_NewUint8ArrayCopy(J.ctx, out, used)}, NULL);
}

static struct Socket* pollingSocket;
static void onWsMessage(void* context, const char* data, size_t length, bool binary) {
	(void) context;
	callHook("__hostWs", 3,
	         (JSValue[]) {JS_NewInt32(J.ctx, pollingSocket->id), JS_NewString(J.ctx, binary ? "binary" : "message"),
	                      binary ? JS_NewArrayBufferCopy(J.ctx, (const uint8_t*) data, length) :
	                               JS_NewStringLen(J.ctx, data, length)},
	         NULL);
}

static void* jsThread(void* arg) {
	(void) arg;
#ifndef GBLJS_HOST_TEST
	J.log = fopen("sdmc:/switch/GB-Link/" LOG_PATH_SUFFIX, "w");
#endif
	J.rt = JS_NewRuntime();
	JS_SetMaxStackSize(J.rt, 900 * 1024);
	JS_SetMemoryLimit(J.rt, 96 * 1024 * 1024);
	J.ctx = JS_NewContext(J.rt);
	JS_SetModuleLoaderFunc(J.rt, normalize, loadModule, NULL);
	JSValue global = JS_GetGlobalObject(J.ctx);
	JSValue native = JS_NewObject(J.ctx);
	JS_SetPropertyFunctionList(J.ctx, native, natives, sizeof(natives) / sizeof(*natives));
	JS_SetPropertyStr(J.ctx, global, "__native", native);
	JS_SetPropertyStr(J.ctx, global, "gblOptions", JS_ParseJSON(J.ctx, J.options, strlen(J.options), "options"));
	JS_FreeValue(J.ctx, global);

	// env.js (the browser), then the game
	bool ok = true;
	const char* scripts[] = {"env.js", J.main};
	for (int i = 0; i < 2 && ok; ++i) {
		char* path = rootPath(scripts[i]);
		size_t size = 0;
		char* code = path ? (char*) readWhole(path, &size) : NULL;
		free(path);
		if (!code) {
			logLine("missing %s", scripts[i]);
			ok = false;
			break;
		}
		const bool module = strstr(code, "\nimport ") || !strncmp(code, "import ", 7) || strstr(code, "\nexport ");
		JSValue r = JS_Eval(J.ctx, code, size, i ? J.main : "env.js",
		                    module ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL);
		free(code);
		if (JS_IsException(r)) {
			dumpException(J.ctx, scripts[i]);
			ok = false;
		}
		JS_FreeValue(J.ctx, r);
		runJobs();
	}
	if (!ok)
		nSetView(J.ctx, JS_UNDEFINED, 1,
		         (JSValue[]) {JS_NewString(J.ctx, "{\"screen\":\"error\",\"status\":\"The game's scripts didn't start\","
		                                          "\"detail\":\"See switch/GB-Link/online-log.txt on the microSD card.\"}")});

	uint8_t buffer[4096];
	while (ok && !J.stop) {
		// buttons and opened websockets
		for (struct Event* e; (e = pop());) {
			if (e->kind == 1) {
				callHook("__hostAction", 1, (JSValue[]) {JS_NewString(J.ctx, e->text)}, NULL);
			} else {
				struct Socket* s = socketFor(e->id);
				if (s && s->opening) {
					pthread_join(s->thread, NULL);
					s->opening = false;
				}
				if (e->kind == 2 && s) {
					s->ws = e->ws;
					s->open = true;
					callHook("__hostWs", 3, (JSValue[]) {JS_NewInt32(J.ctx, e->id), JS_NewString(J.ctx, "open"), JS_NULL},
					         NULL);
				} else {
					if (e->ws)
						gblWsClose(e->ws);
					if (s)
						s->used = false;
					logLine("websocket %d failed: %s", e->id, e->text);
					callHook("__hostWs", 3,
					         (JSValue[]) {JS_NewInt32(J.ctx, e->id), JS_NewString(J.ctx, "error"),
					                      JS_NewString(J.ctx, e->text)},
					         NULL);
				}
			}
			free(e);
			runJobs();
		}
		// websockets
		for (int i = 0; i < MAX_WS; ++i) {
			struct Socket* s = &J.sockets[i];
			if (!s->used || !s->open)
				continue;
			pollingSocket = s;
			if (gblWsPollEx(s->ws, 0, onWsMessage, NULL) < 0) {
				const int id = s->id;
				closeSocket(s);
				callHook("__hostWs", 3, (JSValue[]) {JS_NewInt32(J.ctx, id), JS_NewString(J.ctx, "close"), JS_NULL},
				         NULL);
			}
			runJobs();
		}
		// timers
		double next = -1;
		callHook("__hostTimers", 0, NULL, &next);
		runJobs();
		// the GB-Link stream, waiting on it until the next timer
		double wait = next < 0 ? 4 : next;
		if (wait > 4)
			wait = 4;
		if (J.link.kind == GBLJS_LINK_STREAM && J.link.receive) {
			const int n = J.link.receive(J.link.context, buffer, sizeof(buffer), (unsigned) wait);
			if (n > 0) {
				streamIn(buffer, (size_t) n);
				runJobs();
			} else if (n < 0) {
				callHook("__hostSerialGone", 0, NULL, NULL);
				J.link.kind = GBLJS_LINK_NONE;
			}
		} else {
			sleepMs(wait < 1 ? (wait > 0 ? wait : 0) : wait);
		}
	}

	for (int i = 0; i < MAX_WS; ++i)
		if (J.sockets[i].used)
			closeSocket(&J.sockets[i]);
	JS_FreeContext(J.ctx);
	JS_FreeRuntime(J.rt);
	J.ctx = NULL;
	J.rt = NULL;
	for (struct Event* e; (e = pop());) {
		if (e->ws)
			gblWsClose(e->ws);
		free(e);
	}
	if (J.log)
		fclose(J.log);
	J.log = NULL;
	J.running = false;
	return NULL;
}

bool gblJsStart(const char* base, const char* main, const struct GBLJsLink* link, const char* options) {
	static bool inited;
	if (!inited) {
		pthread_mutex_init(&J.lock, NULL);
		inited = true;
	}
	gblJsStop();
	snprintf(J.base, sizeof(J.base), "%s", base);
	snprintf(J.main, sizeof(J.main), "%s", main);
	snprintf(J.site, sizeof(J.site), "%s", main);
	char* slash = strrchr(J.site, '/');
	if (slash)
		*slash = 0;
	else
		J.site[0] = 0;
	free(J.options);
	J.options = strdup(options && options[0] ? options : "{}");
	J.link = link ? *link : (struct GBLJsLink) {0};
	J.have = J.need = 0;
	J.nextSocketId = 0;
	memset(J.sockets, 0, sizeof(J.sockets));
	snprintf(J.view, sizeof(J.view), "{\"screen\":\"busy\",\"status\":\"Starting...\"}");
	++J.viewCount;
	J.stop = false;
	J.running = true;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 1024 * 1024);
	const bool ok = !pthread_create(&J.thread, &attr, jsThread, NULL);
	pthread_attr_destroy(&attr);
	if (!ok)
		J.running = false;
	return ok;
}

void gblJsStop(void) {
	if (!J.thread)
		return;
	J.stop = true;
	pthread_join(J.thread, NULL);
	J.thread = 0;
}

bool gblJsRunning(void) { return J.running; }

unsigned gblJsView(char* out, size_t size) {
	pthread_mutex_lock(&J.lock);
	snprintf(out, size, "%s", J.view);
	const unsigned count = J.viewCount;
	pthread_mutex_unlock(&J.lock);
	return count;
}

void gblJsAction(const char* json) { push(1, 0, NULL, json); }
