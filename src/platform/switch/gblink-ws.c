/* SPDX-License-Identifier: GPL-3.0-only
 * A small secure websocket client (mbedTLS, text frames), for the Celio server.
 */
#include "gblink-ws.h"
#include "gblink-ca-bundle.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <mbedtls/base64.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <fcntl.h>
#ifdef GBLWS_HOST_TEST /* a Linux build for testing, through an HTTP proxy */
#include <time.h>
static void randomGet(void* out, size_t n) { for (size_t i = 0; i < n; ++i) ((unsigned char*) out)[i] = (unsigned char) rand(); }
static uint64_t nowMs(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t) t.tv_sec * 1000 + t.tv_nsec / 1000000; }
#else
#include <switch.h>
static uint64_t nowMs(void) { return armTicksToNs(armGetSystemTick()) / 1000000; }
#endif

struct GBLWs {
	int fd;
	mbedtls_ssl_context ssl;
	mbedtls_ssl_config conf;
	mbedtls_x509_crt ca;
	mbedtls_ctr_drbg_context drbg;
	mbedtls_entropy_context entropy;
	uint8_t* in;      /* bytes read, not yet a whole frame */
	size_t inUsed, inSize;
	char* message;    /* a fragmented message being put together */
	size_t messageUsed, messageSize;
	bool messageBinary;
	bool open;
};

static int entropySource(void* data, unsigned char* output, size_t len, size_t* olen) {
	(void) data;
	randomGet(output, len);
	*olen = len;
	return 0;
}

static int netSend(void* ctx, const unsigned char* buf, size_t len) {
	struct GBLWs* ws = ctx;
	const ssize_t n = send(ws->fd, buf, len, 0);
	if (n < 0)
		return errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_NET_SEND_FAILED;
	return (int) n;
}

static int netRecv(void* ctx, unsigned char* buf, size_t len) {
	struct GBLWs* ws = ctx;
	const ssize_t n = recv(ws->fd, buf, len, 0);
	if (n < 0)
		return errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_NET_RECV_FAILED;
	if (n == 0)
		return MBEDTLS_ERR_NET_CONN_RESET;
	return (int) n;
}

static bool waitSocket(int fd, short events, int ms) {
	struct pollfd p = {.fd = fd, .events = events};
	return poll(&p, 1, ms) > 0;
}

/* writes everything (blocking up to a few seconds) */
static bool writeAll(struct GBLWs* ws, const uint8_t* data, size_t size) {
	while (size) {
		const int n = mbedtls_ssl_write(&ws->ssl, data, size);
		if (n == MBEDTLS_ERR_SSL_WANT_WRITE || n == MBEDTLS_ERR_SSL_WANT_READ) {
			if (!waitSocket(ws->fd, POLLOUT, 3000))
				return false;
			continue;
		}
		if (n <= 0)
			return false;
		data += n;
		size -= (size_t) n;
	}
	return true;
}

void gblWsClose(struct GBLWs* ws) {
	if (!ws)
		return;
	if (ws->open) {
		const uint8_t close[] = {0x88, 0x80, 0, 0, 0, 0};
		writeAll(ws, close, sizeof(close));
		mbedtls_ssl_close_notify(&ws->ssl);
	}
	if (ws->fd >= 0)
		close(ws->fd);
	mbedtls_ssl_free(&ws->ssl);
	mbedtls_ssl_config_free(&ws->conf);
	mbedtls_x509_crt_free(&ws->ca);
	mbedtls_ctr_drbg_free(&ws->drbg);
	mbedtls_entropy_free(&ws->entropy);
	free(ws->in);
	free(ws->message);
	free(ws);
}

static bool stopped(const volatile bool* stop) { return stop && *stop; }

/* waits for the socket in short steps, so a stop request is seen quickly */
static bool waitUntil(int fd, short events, uint64_t deadline, const volatile bool* stop) {
	while (!stopped(stop) && nowMs() < deadline)
		if (waitSocket(fd, events, 100))
			return true;
	return false;
}

/* a TLS step that may want the socket: true when done, false on failure (error set) */
#define TLS_RETRY(call, what)                                                                          \
	for (;;) {                                                                                         \
		rc = (call);                                                                                   \
		if (rc >= 0)                                                                                   \
			break;                                                                                     \
		if (rc != MBEDTLS_ERR_SSL_WANT_READ && rc != MBEDTLS_ERR_SSL_WANT_WRITE) {                     \
			char why[80];                                                                              \
			mbedtls_strerror(rc, why, sizeof(why));                                                    \
			snprintf(error, errorSize, "%s: %s", what, why);                                           \
			goto fail;                                                                                 \
		}                                                                                              \
		if (!waitUntil(ws->fd, rc == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT, deadline, stop)) {  \
			snprintf(error, errorSize, stopped(stop) ? "Stopped" : "%s: timed out", what);             \
			goto fail;                                                                                 \
		}                                                                                              \
	}

struct GBLWs* gblWsOpenEx(const char* host, const char* path, const char* origin, const volatile bool* stop,
                          char* error, size_t errorSize) {
	struct GBLWs* ws = calloc(1, sizeof(*ws));
	if (!ws) {
		snprintf(error, errorSize, "Out of memory");
		return NULL;
	}
	const uint64_t deadline = nowMs() + 15000;
	ws->fd = -1;
	mbedtls_ssl_init(&ws->ssl);
	mbedtls_ssl_config_init(&ws->conf);
	mbedtls_x509_crt_init(&ws->ca);
	mbedtls_ctr_drbg_init(&ws->drbg);
	mbedtls_entropy_init(&ws->entropy);
	mbedtls_entropy_add_source(&ws->entropy, entropySource, NULL, 32, MBEDTLS_ENTROPY_SOURCE_STRONG);
	int rc = mbedtls_ctr_drbg_seed(&ws->drbg, mbedtls_entropy_func, &ws->entropy, (const unsigned char*) "gblink", 6);
	if (rc || mbedtls_x509_crt_parse(&ws->ca, (const unsigned char*) gblCaBundle, sizeof(gblCaBundle)) < 0) {
		snprintf(error, errorSize, "TLS setup failed");
		goto fail;
	}

#ifdef GBLWS_HOST_TEST
	if (getenv("GBLWS_EXTRA_CA"))
		mbedtls_x509_crt_parse_file(&ws->ca, getenv("GBLWS_EXTRA_CA"));
#endif
	// connect, without blocking, so B can stop it
	const char* connectHost = host;
	char connectPort[8] = "443";
#ifdef GBLWS_HOST_TEST
	char proxyHost[128] = "";
	const char* proxy = getenv("GBLWS_PROXY"); /* host:port */
	if (proxy) {
		snprintf(proxyHost, sizeof(proxyHost), "%s", proxy);
		char* colon = strrchr(proxyHost, ':');
		*colon = 0;
		snprintf(connectPort, sizeof(connectPort), "%s", colon + 1);
		connectHost = proxyHost;
	}
#endif
	struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
	struct addrinfo* found = NULL;
	if (getaddrinfo(connectHost, connectPort, &hints, &found) || !found) {
		snprintf(error, errorSize, "Couldn't find %s (no internet?)", host);
		goto fail;
	}
	ws->fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (ws->fd < 0) {
		freeaddrinfo(found);
		snprintf(error, errorSize, "No network socket");
		goto fail;
	}
	fcntl(ws->fd, F_SETFL, fcntl(ws->fd, F_GETFL, 0) | O_NONBLOCK);
	rc = connect(ws->fd, found->ai_addr, found->ai_addrlen);
	freeaddrinfo(found);
	if (rc < 0 && errno != EINPROGRESS && errno != EAGAIN) {
		snprintf(error, errorSize, "Couldn't reach %s", host);
		goto fail;
	}
	if (rc < 0) {
		if (!waitUntil(ws->fd, POLLOUT, deadline, stop)) {
			snprintf(error, errorSize, stopped(stop) ? "Stopped" : "Couldn't reach %s", host);
			goto fail;
		}
		int soError = 0;
		socklen_t soLen = sizeof(soError);
		getsockopt(ws->fd, SOL_SOCKET, SO_ERROR, &soError, &soLen);
		if (soError) {
			snprintf(error, errorSize, "Couldn't reach %s (%d)", host, soError);
			goto fail;
		}
	}
	const int yes = 1;
	setsockopt(ws->fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
#ifdef GBLWS_HOST_TEST
	if (proxy) {
		char req[256];
		const int m = snprintf(req, sizeof(req), "CONNECT %s:443 HTTP/1.1\r\nHost: %s:443\r\n\r\n", host, host);
		send(ws->fd, req, (size_t) m, 0);
		char resp[512];
		size_t got = 0;
		while (got + 1 < sizeof(resp) && waitUntil(ws->fd, POLLIN, deadline, stop)) {
			const ssize_t r = recv(ws->fd, resp + got, 1, 0);
			if (r <= 0)
				break;
			++got;
			resp[got] = 0;
			if (got >= 4 && !memcmp(resp + got - 4, "\r\n\r\n", 4))
				break;
		}
		if (!strstr(resp, " 200")) {
			snprintf(error, errorSize, "proxy refused");
			goto fail;
		}
	}
#endif

	// TLS
	mbedtls_ssl_config_defaults(&ws->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
	                            MBEDTLS_SSL_PRESET_DEFAULT);
	mbedtls_ssl_conf_authmode(&ws->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
	mbedtls_ssl_conf_ca_chain(&ws->conf, &ws->ca, NULL);
	mbedtls_ssl_conf_rng(&ws->conf, mbedtls_ctr_drbg_random, &ws->drbg);
	mbedtls_ssl_setup(&ws->ssl, &ws->conf);
	mbedtls_ssl_set_hostname(&ws->ssl, host);
	mbedtls_ssl_set_bio(&ws->ssl, ws, netSend, netRecv, NULL);
	TLS_RETRY(mbedtls_ssl_handshake(&ws->ssl), "Secure connection failed");

	// the websocket upgrade
	{
		uint8_t nonce[16];
		randomGet(nonce, sizeof(nonce));
		unsigned char key[32];
		size_t keyLen = 0;
		mbedtls_base64_encode(key, sizeof(key), &keyLen, nonce, sizeof(nonce));
		key[keyLen] = 0;
		char request[768];
		const int n = snprintf(request, sizeof(request),
		                       "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
		                       "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\nOrigin: %s\r\n"
		                       "User-Agent: Mozilla/5.0 (GB-Link Companion)\r\n\r\n",
		                       path, host, key, origin ? origin : "https://gblink.io");
		size_t sent = 0;
		while (sent < (size_t) n) {
			TLS_RETRY(mbedtls_ssl_write(&ws->ssl, (const unsigned char*) request + sent, (size_t) n - sent),
			          "The server closed the connection");
			sent += (size_t) rc;
		}
	}
	// the response headers, a byte at a time so nothing after them is taken
	{
		char response[2048] = "";
		size_t got = 0;
		while (got + 1 < sizeof(response) && !(got >= 4 && !memcmp(response + got - 4, "\r\n\r\n", 4))) {
			TLS_RETRY(mbedtls_ssl_read(&ws->ssl, (unsigned char*) response + got, 1), "No answer from the server");
			if (rc == 0) {
				snprintf(error, errorSize, "The server closed the connection");
				goto fail;
			}
			got += (size_t) rc;
			response[got] = 0;
		}
		if (strncmp(response, "HTTP/1.1 101", 12)) {
			char line[48];
			snprintf(line, sizeof(line), "%s", response);
			char* cr = strchr(line, '\r');
			if (cr)
				*cr = 0;
			snprintf(error, errorSize, "The server said %s", line[0] ? line : "nothing");
			goto fail;
		}
	}
	ws->open = true;
	return ws;

fail:
	ws->open = false;
	gblWsClose(ws);
	return NULL;
}

struct GBLWs* gblWsOpen(const char* host, const char* path, char* error, size_t errorSize) {
	return gblWsOpenEx(host, path, "https://celio.gblink.io", NULL, error, errorSize);
}

static bool sendFrame(struct GBLWs* ws, uint8_t opcode, const void* data, size_t len);

bool gblWsSendText(struct GBLWs* ws, const char* text) { return sendFrame(ws, 0x81, text, strlen(text)); }

bool gblWsSendBinary(struct GBLWs* ws, const void* data, size_t size) { return sendFrame(ws, 0x82, data, size); }

static bool sendFrame(struct GBLWs* ws, uint8_t opcode, const void* data, size_t len) {
	if (!ws || !ws->open)
		return false;
	const uint8_t* text = data;
	uint8_t header[14];
	size_t h = 0;
	header[h++] = opcode;
	if (len < 126) {
		header[h++] = 0x80 | (uint8_t) len;
	} else if (len < 65536) {
		header[h++] = 0x80 | 126;
		header[h++] = len >> 8;
		header[h++] = len & 0xFF;
	} else {
		header[h++] = 0x80 | 127;
		for (int i = 7; i >= 0; --i)
			header[h++] = (uint8_t) ((uint64_t) len >> (i * 8));
	}
	uint8_t mask[4];
	randomGet(mask, 4);
	memcpy(header + h, mask, 4);
	h += 4;
	uint8_t* frame = malloc(h + len);
	if (!frame)
		return false;
	memcpy(frame, header, h);
	for (size_t i = 0; i < len; ++i)
		frame[h + i] = (uint8_t) text[i] ^ mask[i & 3];
	const bool ok = writeAll(ws, frame, h + len);
	free(frame);
	if (!ok)
		ws->open = false;
	return ok;
}

/* one whole frame from ws->in, if there is one: returns its length, 0 if not yet, -1 broken */
static long takeFrame(struct GBLWs* ws, uint8_t* opcode, bool* fin, size_t* payloadAt, size_t* payloadLen) {
	if (ws->inUsed < 2)
		return 0;
	const uint8_t* b = ws->in;
	*fin = b[0] & 0x80;
	*opcode = b[0] & 0x0F;
	size_t len = b[1] & 0x7F, at = 2;
	if (len == 126) {
		if (ws->inUsed < 4)
			return 0;
		len = (size_t) b[2] << 8 | b[3];
		at = 4;
	} else if (len == 127) {
		if (ws->inUsed < 10)
			return 0;
		len = 0;
		for (int i = 0; i < 8; ++i)
			len = len << 8 | b[2 + i];
		at = 10;
	}
	if (b[1] & 0x80)
		at += 4; // the server never masks, but skip it anyway
	if (len > 16 * 1024 * 1024)
		return -1;
	if (ws->inUsed < at + len)
		return 0;
	*payloadAt = at;
	*payloadLen = len;
	return (long) (at + len);
}

struct TextOnly {
	void (*onText)(void*, const char*, size_t);
	void* context;
};

static void textOnly(void* context, const char* data, size_t length, bool binary) {
	struct TextOnly* t = context;
	if (!binary)
		t->onText(t->context, data, length);
}

int gblWsPoll(struct GBLWs* ws, int ms, void (*onText)(void* context, const char* text, size_t length), void* context) {
	struct TextOnly t = {onText, context};
	return gblWsPollEx(ws, ms, textOnly, &t);
}

int gblWsPollEx(struct GBLWs* ws, int ms, void (*onMessage)(void* context, const char* data, size_t length, bool binary),
                void* context) {
	if (!ws || !ws->open)
		return -1;
	// read what's there
	bool any = false;
	for (;;) {
		if (ws->inSize - ws->inUsed < 4096) {
			const size_t size = ws->inSize ? ws->inSize * 2 : 16384;
			uint8_t* in = realloc(ws->in, size);
			if (!in)
				return -1;
			ws->in = in;
			ws->inSize = size;
		}
		const int r = mbedtls_ssl_read(&ws->ssl, ws->in + ws->inUsed, ws->inSize - ws->inUsed);
		if (r > 0) {
			ws->inUsed += (size_t) r;
			any = true;
			continue;
		}
		if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {
			if (any || mbedtls_ssl_get_bytes_avail(&ws->ssl))
				break;
			if (!waitSocket(ws->fd, POLLIN, ms))
				break;
			ms = 0;
			continue;
		}
		ws->open = false;
		return -1;
	}
	// hand over whole messages
	for (;;) {
		uint8_t opcode;
		bool fin;
		size_t at, len;
		const long size = takeFrame(ws, &opcode, &fin, &at, &len);
		if (size < 0) {
			ws->open = false;
			return -1;
		}
		if (!size)
			break;
		const uint8_t* payload = ws->in + at;
		if (opcode == 0x8) { // close
			ws->open = false;
			return -1;
		}
		if (opcode == 0x9) { // ping -> pong
			uint8_t pong[6 + 125] = {0x8A, 0x80 | (uint8_t) (len > 125 ? 0 : len), 0, 0, 0, 0};
			if (len <= 125)
				memcpy(pong + 6, payload, len);
			writeAll(ws, pong, 6 + (len <= 125 ? len : 0));
		} else if (opcode == 0x1 || opcode == 0x2 || opcode == 0x0) {
			if (opcode)
				ws->messageBinary = opcode == 0x2;
			if (ws->messageUsed + len + 1 > ws->messageSize) {
				const size_t size = ws->messageUsed + len + 1 + 4096;
				char* m = realloc(ws->message, size);
				if (!m)
					return -1;
				ws->message = m;
				ws->messageSize = size;
			}
			memcpy(ws->message + ws->messageUsed, payload, len);
			ws->messageUsed += len;
			if (fin) {
				ws->message[ws->messageUsed] = 0;
				onMessage(context, ws->message, ws->messageUsed, ws->messageBinary);
				ws->messageUsed = 0;
			}
		}
		memmove(ws->in, ws->in + size, ws->inUsed - (size_t) size);
		ws->inUsed -= (size_t) size;
	}
	return 0;
}

bool gblWsIsOpen(const struct GBLWs* ws) { return ws && ws->open; }
