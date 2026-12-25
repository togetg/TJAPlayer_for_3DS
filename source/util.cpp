#include "util.h"
#include "sjis_table.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <algorithm>
#include <vector>
#include <sys/stat.h>
#include <jansson.h>

#ifdef TJA_SELFTEST
#include <3ds.h>
double g_prof_open = 0, g_prof_read = 0;
#endif

bool read_whole_file(const std::string& path, std::string& out, size_t max_size) {

	out.clear();
#ifdef TJA_SELFTEST
	u64 t0 = svcGetSystemTick();
#endif
	FILE* fp = fopen(path.c_str(), "rb");
#ifdef TJA_SELFTEST
	u64 t1 = svcGetSystemTick();
	g_prof_open += (t1 - t0) / (double)SYSCLOCK_ARM11;
#endif
	if (fp == NULL) return false;

	bool ok = false;
	if (fseek(fp, 0, SEEK_END) == 0) {
		long size = ftell(fp);
		if (size >= 0 && (size_t)size <= max_size && fseek(fp, 0, SEEK_SET) == 0) {
			out.resize((size_t)size);
			ok = (size == 0) || fread(&out[0], 1, (size_t)size, fp) == (size_t)size;
		}
	}
	fclose(fp);
#ifdef TJA_SELFTEST
	g_prof_read += (svcGetSystemTick() - t1) / (double)SYSCLOCK_ARM11;
#endif
	if (!ok) out.clear();
	return ok;
}

bool is_valid_utf8(const char* str, size_t len) {

	const unsigned char* s = (const unsigned char*)str;
	size_t i = 0;
	while (i < len) {
		unsigned char c = s[i];
		int n;
		if (c < 0x80) { i++; continue; }
		else if ((c & 0xE0) == 0xC0) { n = 1; if (c < 0xC2) return false; }
		else if ((c & 0xF0) == 0xE0) n = 2;
		else if ((c & 0xF8) == 0xF0) { n = 3; if (c > 0xF4) return false; }
		else return false;
		for (int k = 1; k <= n; k++) {
			if (i + k >= len) return false;
			if ((s[i + k] & 0xC0) != 0x80) return false;
		}
		i += n + 1;
	}
	return true;
}

static void append_utf8(std::string& out, unsigned int cp) {

	if (cp < 0x80) out += (char)cp;
	else if (cp < 0x800) {
		out += (char)(0xC0 | (cp >> 6));
		out += (char)(0x80 | (cp & 0x3F));
	}
	else {
		out += (char)(0xE0 | (cp >> 12));
		out += (char)(0x80 | ((cp >> 6) & 0x3F));
		out += (char)(0x80 | (cp & 0x3F));
	}
}

std::string sjis_to_utf8(const char* str, size_t len) {

	const unsigned char* s = (const unsigned char*)str;
	std::string out;
	out.reserve(len + len / 2);

	for (size_t i = 0; i < len; i++) {
		unsigned char c = s[i];
		if (c < 0x80) {
			out += (char)c;
		}
		else if (c >= 0xA1 && c <= 0xDF) {	// 半角カナ
			append_utf8(out, 0xFF61 + (c - 0xA1));
		}
		else if (((c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC)) && i + 1 < len) {
			unsigned char t = s[i + 1];
			int lead = (c <= 0x9F) ? (c - 0x81) : (c - 0xE0 + 31);
			unsigned int cp = 0;
			if (t >= 0x40 && t <= 0xFC) cp = SJIS_TABLE[lead][t - 0x40];
			if (cp != 0) {
				append_utf8(out, cp);
				i++;
			}
			else {
				out += '?';
				if (t >= 0x40 && t <= 0xFC) i++;
			}
		}
		else {
			out += '?';
		}
	}
	return out;
}

// UTF-16 → Shift_JIS の逆引き表(初めて使う時に作る)
struct SjisRev { uint16_t uni, sjis; };
static std::vector<SjisRev> g_sjis_rev;

static bool sjis_rev_less(const SjisRev& a, const SjisRev& b) { return a.uni < b.uni; }

static void build_sjis_rev() {
	for (int lead = 0; lead < 60; lead++) {
		int lb = lead < 31 ? 0x81 + lead : 0xE0 + (lead - 31);
		for (int t = 0; t < 189; t++) {
			uint16_t u = SJIS_TABLE[lead][t];
			if (u == 0) continue;
			SjisRev r = { u, (uint16_t)((lb << 8) | (0x40 + t)) };
			g_sjis_rev.push_back(r);
		}
	}
	std::stable_sort(g_sjis_rev.begin(), g_sjis_rev.end(), sjis_rev_less);	// 同じ文字は先に出てくる(NEC 特殊文字より JIS 側)を使う
}

std::string utf8_to_sjis(const std::string& str) {

	if (g_sjis_rev.empty()) build_sjis_rev();
	const unsigned char* s = (const unsigned char*)str.data();
	size_t n = str.size();
	std::string out;
	for (size_t i = 0; i < n;) {
		unsigned int cp;
		unsigned char c = s[i];
		if (c < 0x80) { cp = c; i++; }
		else if ((c & 0xE0) == 0xC0 && i + 1 < n) { cp = ((c & 0x1F) << 6) | (s[i + 1] & 0x3F); i += 2; }
		else if ((c & 0xF0) == 0xE0 && i + 2 < n) { cp = ((c & 0x0F) << 12) | ((s[i + 1] & 0x3F) << 6) | (s[i + 2] & 0x3F); i += 3; }
		else if ((c & 0xF8) == 0xF0 && i + 3 < n) { cp = 0x10000; i += 4; }
		else { cp = '?'; i++; }

		if (cp < 0x80) out += (char)cp;
		else if (cp >= 0xFF61 && cp <= 0xFF9F) out += (char)(0xA1 + (cp - 0xFF61));
		else {
			SjisRev key = { (uint16_t)(cp > 0xFFFF ? 0 : cp), 0 };
			std::vector<SjisRev>::const_iterator it = std::lower_bound(g_sjis_rev.begin(), g_sjis_rev.end(), key, sjis_rev_less);
			if (cp <= 0xFFFF && it != g_sjis_rev.end() && it->uni == cp) {
				out += (char)(it->sjis >> 8);
				out += (char)(it->sjis & 0xFF);
			}
			else out += '?';
		}
	}
	return out;
}

std::string decode_text(const std::string& raw) {

	if (raw.size() >= 3 && (unsigned char)raw[0] == 0xEF && (unsigned char)raw[1] == 0xBB && (unsigned char)raw[2] == 0xBF) {
		return raw.substr(3);
	}
	if (is_valid_utf8(raw.data(), raw.size())) return raw;
	return sjis_to_utf8(raw.data(), raw.size());
}

std::string trim(const std::string& s) {

	size_t b = 0, e = s.size();
	while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) b++;
	while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) e--;
	return s.substr(b, e - b);
}

bool starts_with_ci(const std::string& s, const char* prefix) {

	size_t n = strlen(prefix);
	if (s.size() < n) return false;
	for (size_t i = 0; i < n; i++) {
		if (toupper((unsigned char)s[i]) != toupper((unsigned char)prefix[i])) return false;
	}
	return true;
}

bool equals_ci(const std::string& a, const char* b) {
	return a.size() == strlen(b) && starts_with_ci(a, b);
}

std::string to_upper(const std::string& s) {

	std::string r = s;
	for (size_t i = 0; i < r.size(); i++) r[i] = (char)toupper((unsigned char)r[i]);
	return r;
}

std::string strip_comment(const std::string& s) {

	size_t p = s.find("//");
	if (p == std::string::npos) return s;
	return s.substr(0, p);
}

void split_lines(const std::string& text, std::vector<std::string>& lines) {

	lines.clear();
	size_t start = 0;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '\n' || text[i] == '\r') {
			lines.push_back(text.substr(start, i - start));
			if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') i++;
			start = i + 1;
		}
	}
	if (start < text.size()) lines.push_back(text.substr(start));
}

std::vector<std::string> split(const std::string& s, char sep) {

	std::vector<std::string> r;
	size_t start = 0;
	for (size_t i = 0; i <= s.size(); i++) {
		if (i == s.size() || s[i] == sep) {
			r.push_back(s.substr(start, i - start));
			start = i + 1;
		}
	}
	return r;
}

double parse_double(const std::string& s, double def) {

	std::string t = trim(s);
	if (t.empty()) return def;
	char* end = NULL;
	double v = strtod(t.c_str(), &end);
	if (end == t.c_str() || !isfinite(v)) return def;
	return v;
}

int parse_int(const std::string& s, int def) {

	std::string t = trim(s);
	if (t.empty()) return def;
	char* end = NULL;
	long v = strtol(t.c_str(), &end, 10);
	if (end == t.c_str()) return def;
	if (v > 100000000L) v = 100000000L;
	if (v < -100000000L) v = -100000000L;
	return (int)v;
}

#define JSON_DEPTH_MAX 32
json_t* json_parse_safe(const std::string& raw) {

	const size_t skip = raw.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
	int depth = 0;
	bool str = false;
	for (size_t i = skip; i < raw.size(); i++) {
		const char c = raw[i];
		if (str) {
			if (c == '\\') i++;
			else if (c == '"') str = false;
		}
		else if (c == '"') str = true;
		else if (c == '[' || c == '{') { if (++depth > JSON_DEPTH_MAX) return NULL; }
		else if (c == ']' || c == '}') depth--;
	}
	json_error_t err;
	return json_loadb(raw.data() + skip, raw.size() - skip, 0, &err);
}

void keep_backup(const std::string& path) {
	const std::string bak = path + ".bak";
	remove(bak.c_str());
	rename(path.c_str(), bak.c_str());
}

std::string path_join(const std::string& dir, const std::string& name) {

	if (dir.empty()) return name;
	if (name.find(":/") != std::string::npos) return name;	// "sdmc:/…" のような絶対パスはそのまま
	if (dir[dir.size() - 1] == '/') return dir + name;
	return dir + "/" + name;
}

bool file_exists(const std::string& path) {

	struct stat st;
	return stat(path.c_str(), &st) == 0 && !S_ISDIR(st.st_mode);
}
