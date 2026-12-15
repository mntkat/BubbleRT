// zip.h - uncompressed ("stored") zip files, the format .fzx and .fzl packages use, as
// gamepak's .snb and .slib.
#ifndef FZ_ZIP_H
#define FZ_ZIP_H

#include "../core/error_list.h"
#include "../core/typedefs.h"

#include <map>
#include <vector>

uint32_t crc32(const void *p_data, size_t p_len, uint32_t p_crc = 0);

class ZipWriter {
	struct Entry {
		String name;
		String data;
	};
	std::vector<Entry> entries;

public:
	// Adds (or replaces) a file. Names use '/' separators.
	void add(const String &p_name, const String &p_data);
	bool has(const String &p_name) const;
	int get_file_count() const { return (int)entries.size(); }
	Error save(const String &p_path) const;
};

class ZipReader {
	struct Entry {
		uint32_t offset; // Of the file data.
		uint32_t size;
		uint32_t crc;
		uint16_t method;
	};
	String data;
	std::map<String, Entry> entries;
	std::vector<String> names;

public:
	Error open(const String &p_path);
	// Takes the whole zip file as bytes.
	Error open_buffer(const String &p_bytes);
	void close();

	bool has(const String &p_name) const { return entries.count(p_name) != 0; }
	// Reads a stored (uncompressed) file. Compressed entries give ERR_UNAVAILABLE.
	Error read(const String &p_name, String &r_data) const;
	const std::vector<String> &get_files() const { return names; }
};

#endif
