/* SPDX-License-Identifier: GPL-3.0-only */
#include "gblink-app.h"
#include "gblink-store.h"
#include "gblink-ui.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

bool gblMakeDirs(const char* path) {
	char buffer[GBL_PATH];
	snprintf(buffer, sizeof(buffer), "%s", path);
	for (char* p = strchr(buffer, '/'); p; p = strchr(p + 1, '/')) {
		if (p == buffer || p[-1] == ':')
			continue;
		*p = '\0';
		mkdir(buffer, 0777);
		*p = '/';
	}
	return mkdir(buffer, 0777) == 0 || errno == EEXIST;
}

bool gblWriteFile(const char* path, const void* data, size_t size) {
	char temp[GBL_PATH + 8];
	snprintf(temp, sizeof(temp), "%s.part", path);
	FILE* f = fopen(temp, "wb");
	if (!f)
		return false;
	bool ok = fwrite(data, 1, size, f) == size && gblFlush(f);
	ok = fclose(f) == 0 && ok;
	if (ok) {
		remove(path);
		ok = rename(temp, path) == 0;
	}
	if (!ok)
		remove(temp);
	return ok;
}

uint8_t* gblReadFile(const char* path, size_t* size) {
	FILE* f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long length = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t* data = length > 0 && length < 64 * 1024 * 1024 ? malloc(length) : NULL;
	if (data && fread(data, 1, length, f) != (size_t) length) {
		free(data);
		data = NULL;
	}
	fclose(f);
	if (data)
		*size = length;
	return data;
}

/* ---------------------------------------------------------------------- the file picker */
struct Entry {
	char name[128];
	bool dir;
};

static int compareEntries(const void* a, const void* b) {
	const struct Entry* x = a;
	const struct Entry* y = b;
	if (x->dir != y->dir)
		return x->dir ? -1 : 1;
	return strcasecmp(x->name, y->name);
}

static bool wanted(const char* name, const char* const* extensions) {
	const char* dot = strrchr(name, '.');
	if (!dot)
		return false;
	for (; *extensions; ++extensions)
		if (!strcasecmp(dot, *extensions))
			return true;
	return false;
}

bool gblPickFile(struct GUIParams* gui, const char* titleText, const char* folder, const char* const* extensions,
                 char* out, size_t size) {
	char dir[GBL_PATH];
	snprintf(dir, sizeof(dir), "%s", folder);
	gblMakeDirs(dir);
	enum { MAX = 512 };
	struct Entry* entries = malloc(sizeof(struct Entry) * MAX);
	if (!entries)
		return false;
	bool picked = false;
	while (appletMainLoop()) {
		unsigned count = 0;
		DIR* d = opendir(dir);
		if (d) {
			struct dirent* e;
			while ((e = readdir(d)) && count < MAX) {
				if (e->d_name[0] == '.')
					continue;
				const bool isDir = e->d_type == DT_DIR;
				if (!isDir && !wanted(e->d_name, extensions))
					continue;
				snprintf(entries[count].name, sizeof(entries[count].name), "%s", e->d_name);
				entries[count].dir = isDir;
				++count;
			}
			closedir(d);
		}
		qsort(entries, count, sizeof(*entries), compareEntries);
		const bool atRoot = !strcmp(dir, "sdmc:/") || !strcmp(dir, "sdmc:");
		struct GBLMenuItem* items = malloc(sizeof(*items) * (count + 1));
		if (!items)
			break;
		unsigned n = 0;
		if (!atRoot)
			items[n++] = (struct GBLMenuItem) {"..", "Up one folder"};
		for (unsigned i = 0; i < count; ++i)
			items[n++] = (struct GBLMenuItem) {entries[i].name, entries[i].dir ? "Folder" : NULL};
		if (!n) {
			free(items);
			gblNotify(gui, "No files of that kind here.");
			break;
		}
		struct GBLMenu menu = {.title = titleText, .subtitle = dir, .items = items, .count = n};
		const int choice = gblRunMenu(gui, &menu);
		if (choice < 0) {
			free(items);
			break;
		}
		if (!atRoot && choice == 0) {
			char* slash = strrchr(dir, '/');
			if (slash && slash > dir && slash[-1] != ':')
				*slash = '\0';
			else if (slash)
				slash[1] = '\0';
			free(items);
			continue;
		}
		const struct Entry* e = &entries[choice - (atRoot ? 0 : 1)];
		char next[GBL_PATH];
		const size_t len = strlen(dir);
		snprintf(next, sizeof(next), "%s%s%s", dir, len && dir[len - 1] == '/' ? "" : "/", e->name);
		free(items);
		if (e->dir) {
			snprintf(dir, sizeof(dir), "%s", next);
			continue;
		}
		snprintf(out, size, "%s", next);
		picked = true;
		break;
	}
	free(entries);
	return picked;
}
