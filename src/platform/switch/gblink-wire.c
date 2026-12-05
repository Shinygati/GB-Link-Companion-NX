/* SPDX-License-Identifier: GPL-3.0-only
 * Protocol adapted from Shinygati/GB-Link-Companion-Android (Wire.java).
 */
#include "gblink-wire.h"

#include <stdlib.h>
#include <string.h>

#define POLL UINT32_C(0x504F4C4C)
#define IDLE UINT32_C(0x49444C45)
#define CHECKSUM_SEED UINT32_C(0x12345678)
enum { WORDS_PER_FRAME = 15, MAX_RESULT = 8193 };

static bool fail(struct GBLWire* w, const char* reason) {
	w->error = reason;
	return false;
}

size_t gblSaveSize(unsigned type) {
	static const size_t sizes[] = {0, 32768, 65536, 65536, 131072, 512, 8192};
	return type < sizeof(sizes) / sizeof(sizes[0]) ? sizes[type] : 0;
}

static uint32_t readLE(const uint8_t* b) {
	return b[0] | (uint32_t) b[1] << 8 | (uint32_t) b[2] << 16 | (uint32_t) b[3] << 24;
}

static void writeLE(uint8_t* b, uint32_t v) {
	for (unsigned i = 0; i < 4; ++i)
		b[i] = v >> (8 * i);
}

static uint32_t checksum(uint32_t sum, uint32_t word) {
	return ((sum << 5) | (sum >> 27)) + word;
}

static bool progress(struct GBLWire* w, const char* text, uint32_t done, uint32_t total) {
	return !w->io.progress ||
	       w->io.progress(w->io.progressContext ? w->io.progressContext : w->io.context, text, done, total) ||
	       fail(w, "GB-Link operation cancelled.");
}

static bool sendFrame(struct GBLWire* w, unsigned channel, const uint8_t* bytes, size_t size) {
	uint8_t frame[69] = {'G', 'B', channel, size, 0};
	if (size > 64)
		return fail(w, "Invalid GB-Link frame length.");
	memcpy(frame + 5, bytes, size);
	return w->io.send(w->io.context, frame, size + 5) || fail(w, "GB-Link connection write failed.");
}

static int nextFrame(struct GBLWire* w, uint8_t* out, uint64_t until) {
	while (w->io.now(w->io.context) < until) {
		size_t i = 0;
		while (i + 5 <= w->used) {
			const uint8_t* p = w->rx + i;
			const size_t n = p[3] | (size_t) p[4] << 8;
			if (p[0] != 'G' || p[1] != 'B' || n > 64) {
				++i;
				continue;
			}
			if (i + 5 + n > w->used)
				break;
			i += 5 + n;
			if (p[2] != 1 || !n)
				continue;
			memcpy(out, p + 5, n);
			w->used -= i;
			memmove(w->rx, w->rx + i, w->used);
			return (int) n;
		}
		w->used -= i;
		memmove(w->rx, w->rx + i, w->used);
		const int n = w->io.receive(w->io.context, w->rx + w->used, sizeof(w->rx) - w->used, 100);
		if (n < 0 || (size_t) n > sizeof(w->rx) - w->used)
			return -1;
		w->used += (size_t) n;
	}
	return 0;
}

static bool drain(struct GBLWire* w) {
	w->used = 0;
	for (unsigned i = 0; i < 32; ++i) {
		const int n = w->io.receive(w->io.context, w->rx, sizeof(w->rx), 20);
		if (n < 0)
			return fail(w, "GB-Link connection read failed.");
		if (!n)
			break;
	}
	return true;
}

bool gblFirmware(struct GBLWire* w, uint8_t version[3]) {
	const uint8_t cmd = 0x0F;
	if (!drain(w) || !sendFrame(w, 0, &cmd, 1))
		return false;
	const uint64_t end = w->io.now(w->io.context) + 1500;
	uint8_t packet[64];
	int length;
	while ((length = nextFrame(w, packet, end)) > 0) {
		if (length >= 4 && packet[0] == cmd) {
			memcpy(version, packet + 1, 3);
			return true;
		}
	}
	return fail(w, "GB-Link firmware did not answer.");
}

static bool receiveWords(struct GBLWire* w, uint32_t* rx, size_t count) {
	for (size_t received = 0; received < count;) {
		// 2 s without a frame
		const uint64_t end = w->io.now(w->io.context) + 2000;
		uint8_t packet[64];
		int length = nextFrame(w, packet, end);
		if (length <= 0)
			return fail(w, "GB-Link disconnected or stopped responding.");
		if ((length & 3) || (size_t) length / 4 > count - received)
			return fail(w, "Unexpected GB-Link transfer length.");
		for (int i = 0; rx && i < length; i += 4) {
			const uint8_t* p = packet + i;
			rx[received + i / 4] = (uint32_t) p[0] << 24 | (uint32_t) p[1] << 16 |
			                       (uint32_t) p[2] << 8 | p[3];
		}
		received += (size_t) length / 4;
	}
	return true;
}

static bool words(struct GBLWire* w, const uint32_t* tx, uint32_t* rx, size_t count) {
	for (size_t offset = 0; offset < count;) {
		size_t n = count - offset;
		if (n > WORDS_PER_FRAME)
			n = WORDS_PER_FRAME;
		uint8_t request[WORDS_PER_FRAME * 4];
		for (size_t i = 0; i < n; ++i) {
			const uint32_t data = tx ? tx[offset + i] : POLL;
			for (unsigned j = 0; j < 4; ++j)
				request[i * 4 + j] = data >> (24 - j * 8);
		}
		if (!sendFrame(w, 1, request, n * 4) || !receiveWords(w, rx ? rx + offset : NULL, n))
			return false;
		offset += n;
	}
	return true;
}

enum { BURST_FRAME_WORDS = 16, BURST_FRAMES = 6, BURST_WORDS = BURST_FRAME_WORDS * BURST_FRAMES };

static bool pollBurst(struct GBLWire* w, uint32_t* rx, size_t count) {
	// GB-Link 3.0.0 queues 24 host frames and has a 512-byte CDC transmit ring.
	// Six full 69-byte frames fit in the ring even if the host reads after sending all six.
	uint8_t request[BURST_FRAMES * (5 + BURST_FRAME_WORDS * 4)];
	size_t used = 0;
	for (size_t sent = 0; sent < count;) {
		const size_t n = count - sent > BURST_FRAME_WORDS ? BURST_FRAME_WORDS : count - sent;
		const uint8_t header[] = {'G', 'B', 1, n * 4, 0};
		memcpy(request + used, header, sizeof(header));
		used += sizeof(header);
		for (size_t i = 0; i < n; ++i) {
			memcpy(request + used, "POLL", 4);
			used += 4;
		}
		sent += n;
	}
	return (w->io.send(w->io.context, request, used) || fail(w, "GB-Link connection write failed.")) &&
	       receiveWords(w, rx, count);
}

static bool word(struct GBLWire* w, uint32_t tx, uint32_t* rx) {
	return words(w, &tx, rx, 1);
}

static bool timing(struct GBLWire* w, unsigned gap) {
	const uint8_t cmd[] = {0x30, gap, gap >> 8, gap >> 16, 4};
	return sendFrame(w, 0, cmd, sizeof(cmd));
}

static bool configure(struct GBLWire* w, unsigned gap) {
	const uint8_t mode[] = {0, 2};
	if (!sendFrame(w, 0, mode, sizeof(mode)))
		return false;
	w->io.sleep(w->io.context, 100);
	// Firmware 3.0.0 restarts GB Link mode on every SetMode and drops a SetTiming that arrives
	// while it restarts: send it twice, as the PC app does.
	if (!timing(w, gap))
		return false;
	w->io.sleep(w->io.context, 20);
	if (!timing(w, gap))
		return false;
	w->io.sleep(w->io.context, 20);
	return drain(w);
}

static int idle(struct GBLWire* w, unsigned timeout) {
	const uint64_t end = w->io.now(w->io.context) + timeout;
	do {
		uint32_t response[4];
		if (!words(w, NULL, response, 4))
			return -1;
		if (response[3] == IDLE)
			return 1;
		w->io.sleep(w->io.context, 5);
	} while (w->io.now(w->io.context) < end);
	return 0;
}

static int result(struct GBLWire* w, unsigned timeout, uint32_t* out,
                  size_t sizeA, size_t sizeB) {
	const char* errors[] = {"OK", "Unknown flash chip.", "Cartridge timed out.", "Checksum error.",
	                       "Cartridge write failed.", "Cartridge verification failed.",
	                       "Bad helper command.", "Cartridge offset out of range.", "No save chip."};
	const uint64_t end = w->io.now(w->io.context) + timeout;
	size_t len = 0, used = 0;
	unsigned status = 0;
	bool found = false;
	static uint32_t batch[BURST_WORDS > WORDS_PER_FRAME ? BURST_WORDS : WORDS_PER_FRAME];
	while (w->io.now(w->io.context) < end) {
		size_t count = WORDS_PER_FRAME;
		bool ok;
		if (found && w->burstReads) {
			const size_t remaining = len - used + 1;
			count = remaining > BURST_WORDS ? BURST_WORDS : remaining;
			ok = pollBurst(w, batch, count);
		} else {
			ok = words(w, NULL, batch, count);
		}
		if (!ok)
			return -1;
		for (size_t i = 0; i < count; ++i) {
			uint32_t v = batch[i];
			if (!found) {
				status = (v >> 16) & 255;
				len = v & 65535;
				if (v >> 24 != 0x52 || status >= sizeof(errors) / sizeof(errors[0]) ||
				    len > MAX_RESULT || (status == 0 && len != sizeA && len != sizeB))
					continue;
				found = true;
			} else if (used < len) {
				if (!status && out)
					out[used] = v;
				++used;
			} else {
				if (v != IDLE || status == 3)
					return -2;
				if (status) {
					fail(w, errors[status]);
					return -1;
				}
				return (int) len;
			}
		}
	}
	fail(w, "GBA helper stopped responding.");
	return -1;
}

static int command(struct GBLWire* w, unsigned code, const uint32_t* args, size_t argc,
                   const uint8_t* data, size_t wordsCount, unsigned timeout,
                   uint32_t* out, size_t sizeA, size_t sizeB) {
	const size_t count = argc + wordsCount + 2;
	uint32_t* packet = malloc(count * sizeof(*packet));
	if (!packet) {
		fail(w, "Out of memory.");
		return -1;
	}
	packet[0] = UINT32_C(0x42000000) | (uint32_t) code << 16 | (uint32_t) argc;
	if (argc)
		memcpy(packet + 1, args, argc * sizeof(*packet));
	for (size_t i = 0; i < wordsCount; ++i)
		packet[1 + argc + i] = readLE(data + i * 4);
	uint32_t sum = CHECKSUM_SEED;
	for (size_t i = 0; i < count - 1; ++i)
		sum = checksum(sum, packet[i]);
	packet[count - 1] = sum;

	// A write with an uncertain result must be verified by a fresh read, never retried here.
	int length = -1;
	for (unsigned attempt = 0; attempt < (code == 8 ? 1u : 4u); ++attempt) {
		if (idle(w, 8000) != 1) {
			fail(w, "GBA helper is not responding. Restart with START + SELECT.");
			break;
		}
		bool acknowledged = true;
		for (size_t off = 0; off < count;) {
			uint32_t reply[WORDS_PER_FRAME];
			const size_t n = count - off > WORDS_PER_FRAME ? WORDS_PER_FRAME : count - off;
			if (!words(w, packet + off, reply, n))
				goto done;
			for (size_t j = 0; j < n; ++j) {
				uint32_t index = off + j;
				if (reply[j] != (index ? UINT32_C(0xA5000000) | index : IDLE))
					acknowledged = false;
			}
			off += n;
		}
		if (acknowledged) {
			length = result(w, timeout, out, sizeA, sizeB);
			if (length != -2)
				break;
		}
		fail(w, "GB-Link transfer lost sync.");
		if (w->gap < 300)
			w->gap = w->gap + 40 > 300 ? 300 : w->gap + 40;
		if (code == 8 || !timing(w, w->gap))
			break;
		w->io.sleep(w->io.context, 400);
	}
done:
	free(packet);
	return length;
}

static uint32_t crcStep(uint32_t crc, uint32_t value) {
	for (unsigned i = 0; i < 32; ++i) {
		const unsigned bit = (crc ^ value) & 1;
		crc = (crc >> 1) ^ (bit ? 0xC37B : 0);
		value >>= 1;
	}
	return crc;
}

static bool multibootWait(struct GBLWire* w, const uint8_t* data, size_t length, unsigned waitMs) {
	if (length < 0x190 || length > 0x40000)
		return fail(w, "Invalid GBA program image.");
	const size_t padded = (length + 15) & ~(size_t) 15;
	if (!configure(w, 36))
		return false;
	const uint64_t end = w->io.now(w->io.context) + waitMs;
	uint32_t reply = 0;
	do {
		if (!progress(w, "Waiting for GBA multiboot", 0, padded) || !word(w, 0x6202, &reply))
			return false;
		if (reply >> 16 == 0x7202)
			break;
		w->io.sleep(w->io.context, 10);
	} while (w->io.now(w->io.context) < end);
	if (reply >> 16 != 0x7202)
		return fail(w, "No GBA answered. Switch it on holding START + SELECT, then try again.");
	uint32_t header[0x60];
	for (unsigned i = 0; i < 0x60; ++i)
		header[i] = data[2 * i] | (uint32_t) data[2 * i + 1] << 8;
	if (!word(w, 0x6102, NULL) || !words(w, header, NULL, 0x60) ||
	    !word(w, 0x6200, NULL) || !word(w, 0x6202, NULL) ||
	    !word(w, 0x63D1, NULL) || !word(w, 0x63D1, &reply))
		return false;
	if (reply >> 24 != 0x73)
		return fail(w, "GBA multiboot handshake failed.");
	unsigned a = (reply >> 16) & 255;
	uint32_t seed = UINT32_C(0xFFFF00D1) | a << 8;
	a = (a + 15) & 255;
	if (!word(w, 0x6400 | a, NULL) || !word(w, (padded - 0x190) / 4, &reply))
		return false;
	const unsigned b = (reply >> 16) & 255;
	uint32_t crc = 0xC387;
	for (size_t off = 0xC0; off < padded;) {
		static uint32_t tx[WORDS_PER_FRAME], rx[WORDS_PER_FRAME];
		const size_t limit = WORDS_PER_FRAME;
		const size_t n = (padded - off) / 4 > limit ? limit : (padded - off) / 4;
		for (size_t j = 0; j < n; ++j) {
			const size_t pos = off + j * 4;
			uint8_t part[4] = {0};
			for (unsigned k = 0; k < 4 && pos + k < length; ++k)
				part[k] = data[pos + k];
			uint32_t raw = readLE(part);
			crc = crcStep(crc, raw);
			seed = seed * UINT32_C(0x6F646573) + 1;
			tx[j] = seed ^ raw ^ (UINT32_C(0xFE000000) - (uint32_t) pos) ^ UINT32_C(0x43202F2F);
		}
		if (!words(w, tx, rx, n))
			return false;
		for (size_t j = 0; j < n; ++j) {
			if (rx[j] >> 16 != ((off + j * 4) & 65535))
				return fail(w, "GBA multiboot rejected a data block.");
		}
		off += n * 4;
		if (!progress(w, "Sending GBA helper", off, padded))
			return false;
	}
	crc = crcStep(crc, UINT32_C(0xFFFF0000) | b << 8 | a);
	const uint64_t final = w->io.now(w->io.context) + 10000;
	if (!word(w, 0x65, NULL))
		return false;
	do {
		if (!word(w, 0x65, &reply))
			return false;
		if (reply >> 16 == 0x75) {
			if (!word(w, 0x66, NULL) || !word(w, crc & 65535, NULL))
				return false;
			w->io.sleep(w->io.context, 1000);
			return true;
		}
		w->io.sleep(w->io.context, 10);
	} while (w->io.now(w->io.context) < final);
	return fail(w, "GBA rejected the helper image.");
}

bool gblStart(struct GBLWire* w, const uint8_t* helper, size_t length) {
	const uint8_t voltage = 0x40;
	w->gap = 120;
	if (!sendFrame(w, 0, &voltage, 1) || !configure(w, w->gap))
		return false;
	const int ready = idle(w, 500);
	if (ready < 0)
		return false;
	if (!ready && (!multibootWait(w, helper, length, 30000) || !configure(w, w->gap)))
		return false;
	uint32_t version;
	if (command(w, 1, NULL, 0, NULL, 0, 3000, &version, 1, 1) < 0)
		return false;
	w->version = version;
	return true;
}

bool gblRomInfo(struct GBLWire* w, struct GBLCart* cart) {
	uint32_t rom[1 + GBL_HEADER / 4];
	const size_t count = sizeof(rom) / sizeof(*rom);
	if (command(w, 10, NULL, 0, NULL, 0, 30000, rom, count, count) != (int) count)
		return false;
	if (rom[0] == UINT32_MAX)
		return fail(w, "No GBA cartridge found.");
	cart->romSize = rom[0] & UINT32_C(0x3FFFFFFF);
	if (cart->romSize < GBL_HEADER || cart->romSize > 32 * 1024 * 1024)
		return fail(w, "Invalid cartridge ROM size.");
	for (unsigned i = 0; i < GBL_HEADER / 4; ++i)
		writeLE(cart->header + i * 4, rom[i + 1]);
	return true;
}

bool gblCart(struct GBLWire* w, struct GBLCart* cart) {
	uint32_t info[6];
	if (!progress(w, "Identifying cartridge", 0, 0) ||
	    command(w, 6, NULL, 0, NULL, 0, 60000, info, 6, 6) != 6 ||
	    !gblRomInfo(w, cart))
		return false;
	cart->type = info[0];
	if (cart->type > 6)
		return fail(w, "Unsupported cartridge save chip.");
	uint8_t title[16];
	for (unsigned i = 0; i < 4; ++i)
		writeLE(title + i * 4, info[i + 2]);
	return !memcmp(title, cart->header + 0xA0, sizeof(title)) ||
	       fail(w, "Cartridge changed during detection.");
}

static bool unpack(const uint32_t* data, int count, uint8_t* out, size_t size) {
	if (count != 2 && count != (int) (size / 4 + 1))
		return false;
	uint32_t sum = CHECKSUM_SEED;
	for (size_t i = 0; i < size / 4; ++i) {
		const uint32_t v = data[count == 2 ? 1 : i + 1];
		writeLE(out + i * 4, v);
		sum = checksum(sum, v);
	}
	return data[0] == sum;
}

bool gblReadSave(struct GBLWire* w, unsigned type, uint8_t* dst) {
	const size_t size = gblSaveSize(type);
	if (!size)
		return fail(w, "Cartridge has no supported save chip.");
	enum { CHUNK = 16384 };
	uint32_t* reply = malloc((CHUNK / 4 + 1) * sizeof(*reply));
	if (!reply)
		return fail(w, "Out of memory.");
	bool ok = progress(w, "Reading cartridge save", 0, size);
	for (size_t off = 0; ok && off < size; off += CHUNK) {
		const size_t n = size - off < CHUNK ? size - off : CHUNK;
		const uint32_t args[] = {type, off, n, off / CHUNK, (size + CHUNK - 1) / CHUNK};
		int count = command(w, 7, args, 5, NULL, 0, 20000, reply, 2, n / 4 + 1);
		ok = count < 0 ? false : unpack(reply, count, dst + off, n) ||
		     fail(w, "Cartridge save checksum failed.");
		if (ok)
			ok = progress(w, "Reading cartridge save", off + n, size);
	}
	free(reply);
	return ok;
}

bool gblWriteBlock(struct GBLWire* w, unsigned type, uint32_t offset, const uint8_t* data,
                   size_t length, unsigned step, unsigned total) {
	const size_t size = gblSaveSize(type);
	if (!length || length > GBL_WRITE_BLOCK || length % 4 || offset > size || length > size - offset)
		return fail(w, "Invalid cartridge save write.");
	const uint32_t args[] = {type, offset, length, step, total};
	return progress(w, "Writing cartridge save", step, total) &&
	       command(w, 8, args, 5, data, length / 4, 60000, NULL, 0, 3) >= 0;
}

bool gblReadRom(struct GBLWire* w, const struct GBLCart* cart,
                bool (*sink)(void*, const void*, size_t), void* context) {
	enum { CHUNK = 32768 };
	uint32_t* reply = malloc((CHUNK / 4 + 1) * sizeof(*reply));
	uint8_t* bytes = malloc(CHUNK);
	bool ok = reply && bytes;
	if (!ok)
		fail(w, "Out of memory.");
	if (cart->romSize % 4)
		ok = fail(w, "Invalid cartridge ROM alignment.");
	for (size_t off = 0; ok && off < cart->romSize; off += CHUNK) {
		if (!(ok = progress(w, "Copying cartridge ROM", off, cart->romSize)))
			break;
		const size_t n = cart->romSize - off < CHUNK ? cart->romSize - off : CHUNK;
		const uint32_t args[] = {off, n, off / CHUNK, (cart->romSize + CHUNK - 1) / CHUNK};
		int count = command(w, 11, args, 4, NULL, 0, 20000, reply, 2, n / 4 + 1);
		ok = count >= 0 && (unpack(reply, count, bytes, n) || fail(w, "Cartridge ROM checksum failed.")) &&
		     (off || !memcmp(bytes, cart->header, GBL_HEADER) || fail(w, "Cartridge changed.")) &&
		     (sink(context, bytes, n) || fail(w, "Could not write the ROM file."));
	}
	free(reply);
	free(bytes);
	return ok;
}

bool gblHelperAlive(struct GBLWire* w) {
	if (!w->gap)
		w->gap = 120;
	if (!configure(w, w->gap) || idle(w, 1500) != 1)
		return false;
	uint32_t version;
	return command(w, 1, NULL, 0, NULL, 0, 3000, &version, 1, 1) == 1;
}

int gblKeys(struct GBLWire* w) {
	const uint32_t tx[2] = {UINT32_C(0x4B455953), POLL};
	uint32_t rx[2];
	if (!words(w, tx, rx, 2) || rx[0] != IDLE || rx[1] >> 24 != 0x4B)
		return -1;
	return (int) (rx[1] & 0x3FF);
}

bool gblShow(struct GBLWire* w, unsigned message, unsigned arg) {
	const uint32_t args[] = {message, arg};
	return command(w, 9, args, 2, NULL, 0, 3000, NULL, 0, 0) == 0;
}

bool gblStatus(struct GBLWire* w, const uint32_t* args, size_t argc, const uint32_t* data, size_t count) {
	uint8_t* bytes = NULL;
	if (count) {
		bytes = malloc(count * 4);
		if (!bytes)
			return fail(w, "Out of memory.");
		for (size_t i = 0; i < count; ++i)
			writeLE(bytes + i * 4, data[i]);
	}
	const bool ok = command(w, 12, args, argc, bytes, count, 3000, NULL, 0, 0) == 0;
	free(bytes);
	return ok;
}

bool gblWriteSave(struct GBLWire* w, unsigned type, const uint8_t* data) {
	// The whole save, every time (GB-Link Companion 1.6.0): a partial write once left Sapphire
	// loading its previous save.
	const size_t size = gblSaveSize(type);
	if (!size)
		return fail(w, "Cartridge has no supported save chip.");
	const unsigned total = (size + GBL_WRITE_BLOCK - 1) / GBL_WRITE_BLOCK;
	for (unsigned k = 0; k < total; ++k) {
		const size_t off = (size_t) k * GBL_WRITE_BLOCK;
		const size_t n = size - off < GBL_WRITE_BLOCK ? size - off : GBL_WRITE_BLOCK;
		if (!gblWriteBlock(w, type, off, data + off, n, k, total))
			return false;
	}
	return progress(w, "Writing cartridge save", total, total);
}

bool gblRtc(struct GBLWire* w, uint8_t datetime[7], unsigned* status) {
	uint32_t r[4];
	if (command(w, 13, NULL, 0, NULL, 0, 5000, r, 4, 4) != 4)
		return false;
	if (!r[0])
		return fail(w, "The cartridge has no real-time clock.");
	*status = r[1];
	for (unsigned i = 0; i < 4; ++i)
		datetime[i] = r[2] >> (8 * i);
	for (unsigned i = 0; i < 3; ++i)
		datetime[4 + i] = r[3] >> (8 * i);
	return true;
}

bool gblMultiboot(struct GBLWire* w, const uint8_t* image, size_t length, unsigned waitMs) {
	const uint8_t voltage = 0x40;
	return sendFrame(w, 0, &voltage, 1) && multibootWait(w, image, length, waitMs);
}

/* --------------------------------------------------------- Game Boy Color mode (bytes) */
bool gblConfigureGB(struct GBLWire* w) {
	const uint8_t mode[] = {0, 2}, volt5 = 0x41;
	const uint8_t gap[] = {0x30, 50, 0, 0, 1}; // 50 us after every byte, one byte a transfer
	if (!sendFrame(w, 0, mode, sizeof(mode)))
		return false;
	w->io.sleep(w->io.context, 100);
	if (!sendFrame(w, 0, &volt5, 1))
		return false;
	w->io.sleep(w->io.context, 100);
	if (!sendFrame(w, 0, gap, sizeof(gap)))
		return false;
	w->io.sleep(w->io.context, 20);
	if (!sendFrame(w, 0, gap, sizeof(gap)))
		return false;
	w->io.sleep(w->io.context, 30);
	return drain(w);
}

bool gblConfigureGBA(struct GBLWire* w) {
	const uint8_t volt3 = 0x40;
	const uint8_t mode[] = {0, 2};
	if (!sendFrame(w, 0, mode, sizeof(mode)))
		return false;
	w->io.sleep(w->io.context, 100);
	if (!sendFrame(w, 0, &volt3, 1))
		return false;
	w->io.sleep(w->io.context, 100);
	w->gap = 36;
	if (!timing(w, 36))
		return false;
	w->io.sleep(w->io.context, 20);
	if (!timing(w, 36))
		return false;
	w->io.sleep(w->io.context, 30);
	return drain(w);
}

bool gblExchange(struct GBLWire* w, const uint8_t* tx, uint8_t* rx, size_t count, unsigned timeoutMs) {
	enum { FRAME = 56 };
	for (size_t off = 0; off < count;) {
		const size_t n = count - off > FRAME ? FRAME : count - off;
		if (!sendFrame(w, 1, tx + off, n))
			return false;
		for (size_t got = 0; got < n;) {
			const uint64_t end = w->io.now(w->io.context) + timeoutMs;
			uint8_t packet[64];
			const int length = nextFrame(w, packet, end);
			if (length <= 0)
				return fail(w, "The GB-Link stopped answering.");
			const size_t take = (size_t) length > n - got ? n - got : (size_t) length;
			if (rx)
				memcpy(rx + off + got, packet, take);
			got += take;
		}
		off += n;
	}
	return true;
}

bool gblReadRomChunk(struct GBLWire* w, uint32_t offset, size_t n, uint8_t* out) {
	enum { CHUNK = 32768 };
	if (!n || n > CHUNK || n % 4)
		return fail(w, "Invalid cartridge ROM read.");
	uint32_t* reply = malloc((CHUNK / 4 + 1) * sizeof(*reply));
	if (!reply)
		return fail(w, "Out of memory.");
	const uint32_t args[] = {offset, n, 0, 1};
	const int count = command(w, 11, args, 4, NULL, 0, 20000, reply, 2, n / 4 + 1);
	const bool ok = count >= 0 && (unpack(reply, count, out, n) || fail(w, "Cartridge ROM checksum failed."));
	free(reply);
	return ok;
}
