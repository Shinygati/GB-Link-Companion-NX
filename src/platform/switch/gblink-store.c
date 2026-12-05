/* SPDX-License-Identifier: GPL-3.0-only
 * Save journal design adapted from GB-Link Companion for Android (Store.java).
 */
#include "gblink-store.h"

#include <switch.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { STORE_VERSION = 1 };
static const uint8_t emptyHash[GBL_HASH];

static void hex(const uint8_t* bytes, size_t n, char* out) {
	static const char digits[] = "0123456789abcdef";
	for (size_t i = 0; i < n; ++i) {
		*out++ = digits[bytes[i] >> 4];
		*out++ = digits[bytes[i] & 15];
	}
	*out = 0;
}

static bool directory(const char* path) {
	if (mkdir(path, 0755) == 0)
		return true;
	struct stat state;
	return errno == EEXIST && stat(path, &state) == 0 && S_ISDIR(state.st_mode);
}

bool gblStorage(void) {
	return directory("sdmc:/switch") && directory(GBL_ROOT) && directory(GBL_ROOT "/sessions") &&
	       directory(GBL_ROOT "/exports");
}

static bool readExact(const char* path, void* out, size_t size) {
	FILE* file = fopen(path, "rb");
	if (!file)
		return false;
	bool ok = fread(out, 1, size, file) == size && fgetc(file) == EOF && !ferror(file);
	fclose(file);
	return ok;
}

bool gblFlush(void* file) {
	FILE* output = file;
	return fflush(output) == 0 && fsync(fileno(output)) == 0;
}

static bool writeExact(const char* path, const void* data, size_t size) {
	FILE* file = fopen(path, "wb");
	if (!file)
		return false;
	bool ok = fwrite(data, 1, size, file) == size && gblFlush(file);
	return fclose(file) == 0 && ok;
}

static bool pathFor(const struct GBLStore* store, const char* name, char path[GBL_PATH]) {
	int length = snprintf(path, GBL_PATH, "%s/%s", store->directory, name);
	return length >= 0 && length < GBL_PATH;
}

struct Journal {
	uint32_t version;
	struct GBLSession session;
	uint8_t seal[GBL_HASH];
};

static bool readJournal(const struct GBLStore* store, unsigned slot, struct Journal* journal,
                        bool* exists) {
	char path[GBL_PATH];
	if (!pathFor(store, slot ? "session.1" : "session.0", path))
		return false;
	struct stat state;
	*exists |= stat(path, &state) == 0;
	if (!readExact(path, journal, sizeof(*journal)) || journal->version != STORE_VERSION ||
	    !journal->session.serial || !gblSaveSize(journal->session.type))
		return false;
	uint8_t seal[GBL_HASH];
	sha256CalculateHash(seal, journal, offsetof(struct Journal, seal));
	return !memcmp(seal, journal->seal, GBL_HASH);
}

bool gblStoreOpen(struct GBLStore* store, const char* rom, uint8_t header[GBL_HEADER]) {
	FILE* file = fopen(rom, "rb");
	if (!file)
		return false;
	bool ok = fread(header, 1, GBL_HEADER, file) == GBL_HEADER && header[0xB2] == 0x96;
	unsigned check = 0x19;
	for (unsigned i = 0xA0; ok && i <= 0xBD; ++i)
		check += header[i];
	if (!ok || (check & 255)) {
		fclose(file);
		return false;
	}

	Sha256Context hash;
	uint8_t buffer[8192], digest[GBL_HASH];
	sha256ContextCreate(&hash);
	sha256ContextUpdate(&hash, header, GBL_HEADER);
	size_t count, total = GBL_HEADER;
	while ((count = fread(buffer, 1, sizeof(buffer), file)) != 0) {
		total += count;
		if (total > 32 * 1024 * 1024)
			break;
		sha256ContextUpdate(&hash, buffer, count);
	}
	ok = !ferror(file) && total <= 32 * 1024 * 1024;
	fclose(file);
	if (!ok || !gblStorage())
		return false;
	sha256ContextGetHash(&hash, digest);
	char id[GBL_HASH * 2 + 1];
	hex(digest, sizeof(digest), id);
	snprintf(store->directory, sizeof(store->directory), GBL_ROOT "/sessions/%s", id);
	if (!directory(store->directory))
		return false;

	struct Journal a, b;
	bool exists = false;
	const bool validA = readJournal(store, 0, &a, &exists);
	const bool validB = readJournal(store, 1, &b, &exists);
	if (validA || validB) {
		store->session = validA && (!validB || a.session.serial >= b.session.serial) ? a.session : b.session;
		return !memcmp(header, store->session.header, GBL_HEADER);
	}
	return !exists;
}

bool gblSaveSession(struct GBLStore* store, struct GBLSession session) {
	if (store->session.serial == UINT32_MAX || !gblSaveSize(session.type))
		return false;
	session.serial = store->session.serial + 1;
	struct Journal journal = {.version = STORE_VERSION, .session = session};
	sha256CalculateHash(journal.seal, &journal, offsetof(struct Journal, seal));
	char path[GBL_PATH];
	if (!pathFor(store, session.serial % 2 ? "session.1" : "session.0", path) ||
	    !writeExact(path, &journal, sizeof(journal)))
		return false;
	store->session = session;
	return true;
}

static bool snapshotPath(const struct GBLStore* store, const uint8_t hash[GBL_HASH], char path[GBL_PATH]) {
	char name[GBL_HASH * 2 + sizeof(".sav")];
	hex(hash, GBL_HASH, name);
	memcpy(name + GBL_HASH * 2, ".sav", sizeof(".sav"));
	return pathFor(store, name, path);
}

bool gblReadSnapshot(const struct GBLStore* store, const uint8_t hash[GBL_HASH], void* data, size_t size) {
	char path[GBL_PATH];
	if (!snapshotPath(store, hash, path) || !readExact(path, data, size))
		return false;
	uint8_t actual[GBL_HASH];
	sha256CalculateHash(actual, data, size);
	return !memcmp(hash, actual, GBL_HASH);
}

bool gblSnapshot(const struct GBLStore* store, const void* data, size_t size, uint8_t hash[GBL_HASH]) {
	sha256CalculateHash(hash, data, size);
	char path[GBL_PATH], temp[GBL_PATH];
	if (!snapshotPath(store, hash, path) || !pathFor(store, "snapshot.tmp", temp))
		return false;
	uint8_t* current = malloc(size);
	if (!current)
		return false;
	const bool exists = gblReadSnapshot(store, hash, current, size);
	free(current);
	if (exists)
		return true;
	if (!writeExact(temp, data, size))
		return false;
	return rename(temp, path) == 0;
}

bool gblPending(const struct GBLSession* s) {
	return s->serial && (memcmp(s->save, s->base, GBL_HASH) || memcmp(s->after, emptyHash, GBL_HASH));
}

bool gblAccepts(const struct GBLSession* s, const uint8_t hash[GBL_HASH]) {
	return !memcmp(s->base, hash, GBL_HASH) || !memcmp(s->before, hash, GBL_HASH) ||
	       !memcmp(s->after, hash, GBL_HASH) || !memcmp(s->save, hash, GBL_HASH);
}
