#include "zip.h"

#include "../core/error_macros.h"

#include <stdio.h>
#include <time.h>

uint32_t crc32(const void *p_data, size_t p_len, uint32_t p_crc) {
	static uint32_t table[256];
	static bool ready = false;
	if (!ready) {
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t c = i;
			for (int k = 0; k < 8; k++) {
				c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
			}
			table[i] = c;
		}
		ready = true;
	}
	const unsigned char *d = (const unsigned char *)p_data;
	uint32_t c = p_crc ^ 0xFFFFFFFFu;
	for (size_t i = 0; i < p_len; i++) {
		c = table[(c ^ d[i]) & 0xFF] ^ (c >> 8);
	}
	return c ^ 0xFFFFFFFFu;
}

static void put16(String &s, uint32_t v) {
	s += (char)(v & 0xFF);
	s += (char)((v >> 8) & 0xFF);
}

static void put32(String &s, uint32_t v) {
	put16(s, v & 0xFFFF);
	put16(s, v >> 16);
}

static uint32_t get16(const String &s, size_t at) {
	return (uint32_t)(unsigned char)s[at] | ((uint32_t)(unsigned char)s[at + 1] << 8);
}

static uint32_t get32(const String &s, size_t at) {
	return get16(s, at) | (get16(s, at + 2) << 16);
}

// ZipWriter

void ZipWriter::add(const String &p_name, const String &p_data) {
	for (size_t i = 0; i < entries.size(); i++) {
		if (entries[i].name == p_name) {
			entries[i].data = p_data;
			return;
		}
	}
	Entry e;
	e.name = p_name;
	e.data = p_data;
	entries.push_back(e);
}

bool ZipWriter::has(const String &p_name) const {
	for (size_t i = 0; i < entries.size(); i++) {
		if (entries[i].name == p_name) {
			return true;
		}
	}
	return false;
}

Error ZipWriter::save(const String &p_path) const {
	// MS-DOS date and time of now.
	time_t now = time(NULL);
	struct tm *t = localtime(&now);
	uint32_t dos_time = 0, dos_date = (1 << 5) | 1;
	if (t && t->tm_year >= 80) {
		dos_time = (t->tm_hour << 11) | (t->tm_min << 5) | (t->tm_sec / 2);
		dos_date = ((t->tm_year - 80) << 9) | ((t->tm_mon + 1) << 5) | t->tm_mday;
	}

	String out, central;
	for (size_t i = 0; i < entries.size(); i++) {
		const Entry &e = entries[i];
		uint32_t crc = crc32(e.data.data(), e.data.size());
		uint32_t offset = (uint32_t)out.size();
		ERR_FAIL_COND_V_MSG(out.size() + e.data.size() > 0xFFFFFFF0u, ERR_OUT_OF_MEMORY, "The package is too big for a zip file without zip64.");

		put32(out, 0x04034b50);
		put16(out, 10); // Version needed.
		put16(out, 0x0800); // Flags: UTF-8 names.
		put16(out, 0); // Stored.
		put16(out, dos_time);
		put16(out, dos_date);
		put32(out, crc);
		put32(out, (uint32_t)e.data.size());
		put32(out, (uint32_t)e.data.size());
		put16(out, (uint32_t)e.name.size());
		put16(out, 0);
		out += e.name;
		out += e.data;

		put32(central, 0x02014b50);
		put16(central, 20); // Made by.
		put16(central, 10);
		put16(central, 0x0800);
		put16(central, 0);
		put16(central, dos_time);
		put16(central, dos_date);
		put32(central, crc);
		put32(central, (uint32_t)e.data.size());
		put32(central, (uint32_t)e.data.size());
		put16(central, (uint32_t)e.name.size());
		put16(central, 0); // Extra.
		put16(central, 0); // Comment.
		put16(central, 0); // Disk.
		put16(central, 0); // Internal attributes.
		put32(central, 0); // External attributes.
		put32(central, offset);
		central += e.name;
	}
	uint32_t central_offset = (uint32_t)out.size();
	out += central;
	put32(out, 0x06054b50);
	put16(out, 0);
	put16(out, 0);
	put16(out, (uint32_t)entries.size());
	put16(out, (uint32_t)entries.size());
	put32(out, (uint32_t)central.size());
	put32(out, central_offset);
	put16(out, 0);

	FILE *f = fopen(p_path.c_str(), "wb");
	ERR_FAIL_COND_V_MSG(!f, ERR_FILE_CANT_WRITE, "Cannot write " + p_path);
	size_t written = fwrite(out.data(), 1, out.size(), f);
	fclose(f);
	ERR_FAIL_COND_V_MSG(written != out.size(), ERR_FILE_CANT_WRITE, "Cannot write " + p_path);
	return OK;
}

// ZipReader

Error ZipReader::open(const String &p_path) {
	FILE *f = fopen(p_path.c_str(), "rb");
	if (!f) {
		return ERR_FILE_NOT_FOUND;
	}
	String bytes;
	char buf[16384];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
		bytes.append(buf, n);
	}
	fclose(f);
	return open_buffer(bytes);
}

Error ZipReader::open_buffer(const String &p_bytes) {
	close();
	data = p_bytes;
	// The end of central directory record is in the last 22 + 65535 bytes.
	if (data.size() < 22) {
		return ERR_FILE_CORRUPT;
	}
	size_t eocd = String::npos;
	size_t lowest = data.size() > 22 + 65535 ? data.size() - 22 - 65535 : 0;
	for (size_t i = data.size() - 22 + 1; i-- > lowest;) {
		if (get32(data, i) == 0x06054b50) {
			eocd = i;
			break;
		}
	}
	if (eocd == String::npos) {
		return ERR_FILE_CORRUPT;
	}
	uint32_t count = get16(data, eocd + 10);
	size_t at = get32(data, eocd + 16);
	for (uint32_t i = 0; i < count; i++) {
		if (at + 46 > data.size() || get32(data, at) != 0x02014b50) {
			close();
			return ERR_FILE_CORRUPT;
		}
		Entry e;
		e.method = (uint16_t)get16(data, at + 10);
		e.crc = get32(data, at + 16);
		e.size = get32(data, at + 20);
		uint32_t name_len = get16(data, at + 28);
		uint32_t extra_len = get16(data, at + 30);
		uint32_t comment_len = get16(data, at + 32);
		uint32_t local = get32(data, at + 42);
		if (at + 46 + name_len > data.size() || local + 30 > data.size()) {
			close();
			return ERR_FILE_CORRUPT;
		}
		String name = data.substr(at + 46, name_len);
		e.offset = local + 30 + get16(data, local + 26) + get16(data, local + 28);
		if (e.method == 0 && (size_t)e.offset + e.size > data.size()) {
			close();
			return ERR_FILE_CORRUPT;
		}
		if (!name.empty() && name[name.size() - 1] != '/') { // Skip folder entries.
			if (!entries.count(name)) {
				names.push_back(name);
			}
			entries[name] = e;
		}
		at += 46 + name_len + extra_len + comment_len;
	}
	return OK;
}

void ZipReader::close() {
	data.clear();
	entries.clear();
	names.clear();
}

Error ZipReader::read(const String &p_name, String &r_data) const {
	std::map<String, Entry>::const_iterator it = entries.find(p_name);
	if (it == entries.end()) {
		return ERR_FILE_NOT_FOUND;
	}
	const Entry &e = it->second;
	ERR_FAIL_COND_V_MSG(e.method != 0, ERR_UNAVAILABLE, "'" + p_name + "' is compressed; packages must be stored without compression.");
	r_data = data.substr(e.offset, e.size);
	if (crc32(r_data.data(), r_data.size()) != e.crc) {
		ERR_PRINT("CRC mismatch in '" + p_name + "'.");
		return ERR_FILE_CORRUPT;
	}
	return OK;
}
