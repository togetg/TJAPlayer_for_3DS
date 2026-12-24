#include "select.h"
#include "util.h"
#include "draw.h"
#include "audio.h"
#include "option.h"
#include "ui.h"
#include "score.h"
#include <math.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <algorithm>
#include <map>
#include <jansson.h>

std::vector<SongEntry> g_songs;
std::vector<Genre> g_genres;
// 走査の書き込み先(起動後の裏の確認では、表示中の一覧とは別の入れ物に作る)
static std::vector<SongEntry>* S = &g_songs;
static std::vector<Genre>* G = &g_genres;

static int g_cursor = 0;			// 曲/ジャンル行のカーソル
static bool g_course_mode = false;	// コース選択中
static int g_course_cursor = 0;
static std::string g_query;			// 検索中の文字列(空なら検索していない)
static bool g_search_request = false;
static std::string g_toast;			// 一時的なメッセージ
static double g_toast_until = 0;
static double g_list_updated_until = 0;	// この時刻まで、上の「更新中」の所に「曲リストを更新しました」を出す
static float g_scroll = 0;			// 一覧のスクロール位置(滑らかに追従)
static bool g_scroll_init = false;

// ---------------------------------------------------------------- 走査

static int parse_color(json_t* root, const char* key, int def) {

	const char* s = json_string_value(json_object_get(root, key));
	if (s == NULL) return def;
	if (s[0] == '#') s++;
	char* end = NULL;
	long v = strtol(s, &end, 16);
	if (end == s) return def;
	return (int)(v & 0xFFFFFF);
}

// "#RRGGBB" / "RRGGBB" を読む。読めなければ def
static int parse_hex_color(const std::string& v, int def) {
	std::string s = trim(v);
	if (!s.empty() && s[0] == '#') s = s.substr(1);
	if (s.size() != 6) return def;
	char* end = NULL;
	long c = strtol(s.c_str(), &end, 16);
	return (end && *end == '\0') ? (int)(c & 0xFFFFFF) : def;
}

// TJAPlayer3 の既定のジャンル色(box.def に色が無い時、ジャンル名から決める)
static int tjap3_genre_color(const std::string& genre, int def) {
	static const struct { const char* name; int color; } T[] = {
		{ "J-POP", 0x01455B }, { "アニメ", 0x9D3800 }, { "ボーカロイド", 0x5B6278 }, { "VOCALOID", 0x5B6278 },
		{ "どうよう", 0x99001F }, { "バラエティ", 0x366600 }, { "クラシック", 0x875600 },
		{ "ゲームミュージック", 0x412080 }, { "ナムコオリジナル", 0x980E00 },
	};
	for (size_t i = 0; i < sizeof(T) / sizeof(T[0]); i++) if (genre == T[i].name) return T[i].color;
	return def;
}

// 行ごとに読む(Shift_JIS / UTF-8 どちらでも)
static bool read_text_lines(const std::string& path, std::vector<std::string>& lines) {
	std::string raw;
	if (!read_whole_file(path, raw, 64 * 1024)) return false;
	std::string text = decode_text(raw);
	split_lines(text, lines);
	return true;
}

// 太鼓さん次郎形式の genre.ini
//   [Genre]
//   GenreName=J-POP
//   GenreColor=#ff0000
//   FontColor=#ffffff
static void load_genre_ini(const std::string& path, Genre& g) {
	std::vector<std::string> lines;
	if (!read_text_lines(path, lines)) return;
	for (size_t i = 0; i < lines.size(); i++) {
		std::string l = trim(lines[i]);
		if (l.empty() || l[0] == ';' || l[0] == '[') continue;
		size_t eq = l.find('=');
		if (eq == std::string::npos) continue;
		std::string key = to_upper(trim(l.substr(0, eq))), val = trim(l.substr(eq + 1));
		if (key == "GENRENAME" && !val.empty()) g.name = val;
		else if (key == "GENRECOLOR") g.color = parse_hex_color(val, g.color);
		else if (key == "FONTCOLOR") g.font_color = parse_hex_color(val, g.font_color);
	}
}

// TJAPlayer3 / OpenTaiko 形式の box.def(#TITLE / #GENRE / #BOXCOLOR / #BACKCOLOR / #FORECOLOR)
static void load_box_def(const std::string& path, Genre& g) {
	std::vector<std::string> lines;
	if (!read_text_lines(path, lines)) return;
	std::string title, genre;
	int back = -1, fore = -1, box = -1;
	// OpenTaiko の言語別の名前(#TITLEJA / #TITLEEN / #TITLEZH_TW …)。全部覚えておき、設定の言語に合うものを出す
	g.name_loc.clear();
	for (size_t i = 0; i < lines.size(); i++) {
		std::string l = lines[i];
		size_t sc = l.find(';');
		if (sc != std::string::npos) l = l.substr(0, sc);
		l = trim(l);
		if (l.empty() || l[0] != '#') continue;
		std::string up = to_upper(l);
		auto arg = [&](size_t n) {
			std::string v = l.substr(n);
			size_t b = v.find_first_not_of(" :\t");
			return b == std::string::npos ? std::string() : trim(v.substr(b));
		};
		// 名前の後ろが : か空白の時だけその命令(#TITLEJA などを #TITLE と取り違えない)
		auto is_cmd = [&](const char* c) {
			size_t n = strlen(c);
			return up.compare(0, n, c) == 0 && (up.size() == n || up[n] == ':' || up[n] == ' ' || up[n] == '\t');
		};
		if (is_cmd("#TITLE")) title = arg(6);
		else if (up.size() > 6 && up.compare(0, 6, "#TITLE") == 0 && isalpha((unsigned char)up[6])) {
			size_t e = up.find_first_of(": \t", 6);
			if (e == std::string::npos) e = up.size();
			std::string v = arg(e);
			if (!v.empty()) loc_add(g.name_loc, 'T', up.substr(6, e - 6), v);
		}
		else if (is_cmd("#GENRE")) genre = arg(6);
		else if (is_cmd("#BACKCOLOR")) back = parse_hex_color(arg(10), -1);
		else if (is_cmd("#BOXCOLOR")) box = parse_hex_color(arg(9), -1);	// OpenTaiko の箱の色
		else if (is_cmd("#FORECOLOR")) fore = parse_hex_color(arg(10), -1);
	}
	if (!title.empty()) g.name = title;
	else if (!genre.empty()) g.name = genre;
	g.name_base = g.name;
	g.name = loc_pick(g.name_loc, 'T', g.name_base, false);
	// 箱の色(OpenTaiko)があればそれ、なければ背景の色(TJAPlayer3)
	g.color = box >= 0 ? box : back >= 0 ? back : tjap3_genre_color(genre.empty() ? title : genre, g.color);
	if (fore >= 0) g.font_color = fore;
	else {	// 文字の色の指定がなければ、明るい箱には濃い文字(OpenTaiko は縁取りで読めるようにしている)
		int r = (g.color >> 16) & 0xFF, gr = (g.color >> 8) & 0xFF, b = g.color & 0xFF;
		g.font_color = (r * 299 + gr * 587 + b * 114) / 1000 >= 160 ? 0x202020 : 0xFFFFFF;
	}
}

enum GENRE_FILE_KIND { GF_NONE = 0, GF_JSON, GF_BOXDEF, GF_INI };

static int load_genre(const std::string& dir, int kind, const std::string& file, int parent) {

	Genre g;
	g.path = dir;
	g.parent = parent;
	g.depth = parent >= 0 ? (*G)[parent].depth + 1 : 0;
	size_t sl = dir.find_last_of('/');
	g.name = sl == std::string::npos ? dir : dir.substr(sl + 1);	// 名前が無ければフォルダ名
	g.color = 0x111111;
	g.font_color = 0xFFFFFF;
	g.opened = false;

	if (kind == GF_BOXDEF) load_box_def(path_join(dir, file), g);
	else if (kind == GF_INI) load_genre_ini(path_join(dir, file), g);

	std::string raw;
	if (kind == GF_JSON && read_whole_file(path_join(dir, file), raw, 64 * 1024)) {
		std::string text = decode_text(raw);
		json_error_t err;
		json_t* root = json_loadb(text.data(), text.size(), 0, &err);
		if (root != NULL) {
			const char* name = json_string_value(json_object_get(root, "GenreName"));
			if (name != NULL && name[0] != '\0') g.name = name;
			g.color = parse_color(root, "GenreColor", g.color);
			g.font_color = parse_color(root, "FontColor", g.font_color);
			json_decref(root);
		}
	}
	(*G).push_back(g);
	return (int)(*G).size() - 1;
}

// ジャンルのフォルダ(box.def など)に入っていない曲は、TJA の GENRE: でまとめる(TJAPlayer3 と同じ)
static int genre_from_header(const std::string& name) {

	std::string key = "GENRE:" + name;
	for (size_t i = 0; i < (*G).size(); i++) if ((*G)[i].path == key) return (int)i;
	Genre g;
	g.path = key;
	g.name = name;
	g.color = tjap3_genre_color(name, 0x111111);
	g.font_color = 0xFFFFFF;
	g.opened = false;
	g.parent = -1;
	g.depth = 0;
	(*G).push_back(g);
	return (int)(*G).size() - 1;
}

static bool ends_with_tja(const char* name) {

	return chart_format(name) != FMT_NONE;
}

static bool g_scan_abort = false;

#ifdef TJA_SCANLOG
#include <stdarg.h>
static void scanlog(const char* fmt, ...) {
	FILE* lf = fopen("sdmc:/tjap_scanlog.txt", "a");
	if (lf == NULL) return;
	fprintf(lf, "[%.2f] ", sys_time());
	va_list ap;
	va_start(ap, fmt);
	vfprintf(lf, fmt, ap);
	va_end(ap);
	fputc('\n', lf);
	fclose(lf);
}
#define SCANLOG_MSG(...) scanlog(__VA_ARGS__)
#else
#define SCANLOG_MSG(...)
#endif

// 開発用: make SCANLOG=1 で、曲リストの読み込みにかかった時間を sdmc:/tjap_scanlog.txt に書く
#ifdef TJA_SCANLOG
static double g_sl_t[6];	// 0 list_dir 1 uid 2 genre 3 tja_scan 4 cache_load 5 cache_save
static int g_sl_n[6];
#define SCANLOG_BEGIN double _sl0 = sys_time()
#define SCANLOG_END(k) (g_sl_t[k] += sys_time() - _sl0, g_sl_n[k]++)
#else
#define SCANLOG_BEGIN
#define SCANLOG_END(k)
#endif

struct DirEntry {
	std::string name;
	bool is_dir;
	long long size;		// 不明なら -1
};

// ---- 曲リストのキャッシュ
// TJA のパスとファイルサイズが前回と同じなら、ファイルを開かずに前回の解析結果を使う

#define CACHE_FILE "sdmc:/TJAPlayerfor3ds_cache.txt"
// 言語別の曲名(OpenTaiko の TITLEJA など)は全部の言語のものを入れておくので、言語が変わっても使える
#define CACHE_MAGIC_BASE "TJAP3DS-CACHE 12"	// 12: 言語別の副題の "--" を残す
#define CACHE_MAGIC std::string(CACHE_MAGIC_BASE)

struct CacheEntry {
	long long size;
	SongEntry song;
};

static std::map<std::string, CacheEntry> g_cache;
static std::vector<CacheEntry> g_cache_list;	// キャッシュの曲(前回たどった順)
static std::vector<Genre> g_cache_genres;		// キャッシュのジャンル
static std::vector<std::string> g_cache_root;	// 前回の曲フォルダ直下(先頭は目印の "."。空なら記録なし)
static int g_cache_hits = 0, g_cache_miss = 0;

static std::string cache_field(const std::string& v) {

	std::string r = v;
	for (size_t i = 0; i < r.size(); i++) if (r[i] == '\t' || r[i] == '\n' || r[i] == '\r') r[i] = ' ';
	return r;
}

static void cache_load(const std::string& root) {

	g_cache.clear();
	g_cache_list.clear();
	g_cache_genres.clear();
	g_cache_root.clear();
	std::string raw;
	if (!read_whole_file(CACHE_FILE, raw, 8 * 1024 * 1024)) return;
	std::vector<std::string> lines;
	split_lines(raw, lines);
	// 言語だけ違う時は、一覧の表示には使う(曲名・ジャンル名は裏の確認で読み直す)
	bool same_lang = lines.size() >= 1 && lines[0] == CACHE_MAGIC;
	bool other_lang = false;
	if (lines.size() < 2 || !(same_lang || other_lang) || lines[1] != root) {
		SCANLOG_MSG("cache_load rejected: lines=%d head='%s' want='%s' root='%s'", (int)lines.size(), lines.empty() ? "" : lines[0].c_str(), CACHE_MAGIC.c_str(), lines.size() > 1 ? lines[1].c_str() : "");
		return;
	}

	for (size_t i = 2; i < lines.size(); i++) {
		std::vector<std::string> f = split(lines[i], '\t');
		if (f.size() == 2 && f[0] == "R") {	// 曲フォルダ直下にあるもの: R name
			g_cache_root.push_back(f[1]);
			continue;
		}
		if (f.size() == 8 && f[0] == "G") {	// ジャンル: G path name color font_color parent name_base name_loc
			Genre g;
			g.path = f[1];
			g.name = f[2];
			g.name_base = f[6];
			g.name_loc = f[7];
			if (!g.name_base.empty()) g.name = loc_pick(g.name_loc, 'T', g.name_base, false);
			g.color = parse_int(f[3], 0x111111);
			g.font_color = parse_int(f[4], 0xFFFFFF);
			g.parent = parse_int(f[5], -1);
			if (g.parent < 0 || g.parent >= (int)g_cache_genres.size()) g.parent = -1;	// 親は必ず前にある
			g.depth = g.parent >= 0 ? g_cache_genres[g.parent].depth + 1 : 0;
			g.opened = false;
			g_cache_genres.push_back(g);
			continue;
		}
		if (f.size() != 14 + COURSE_NUM) continue;
		CacheEntry e;
		e.size = strtoll(f[0].c_str(), NULL, 10);
		e.song.dir = f[1];
		e.song.file = f[2];
		e.song.title_base = f[3];
		e.song.subtitle_base = f[4];
		e.song.loc = f[13 + COURSE_NUM];
		e.song.wave = f[5];
		int mask = parse_int(f[6], 0);
		e.song.sub_hide = (mask >> 15) & 1;
		song_localize(e.song);	// sub_hide を入れてから(今の言語で隠すかを決める)
		e.song.demostart = parse_double(f[7], 0);
		for (int c = 0; c < COURSE_NUM; c++) {
			e.song.course[c] = (mask >> c) & 1;
			e.song.level[c] = parse_int(f[8 + c], 0);
			const std::string& lf = f[8 + c];		// 小数の記号は数字の後ろに + / - で書く
			e.song.level_icon[c] = (!lf.empty() && lf[lf.size() - 1] == '+') ? 2 : (!lf.empty() && lf[lf.size() - 1] == '-' && lf.size() > 1) ? 1 : 0;
		}
		e.song.genre_name = f[8 + COURSE_NUM];
		e.song.uid = f[9 + COURSE_NUM];
		e.song.maker = f[10 + COURSE_NUM];
		std::vector<std::string> ds = split(f[11 + COURSE_NUM], '\x1f');
		for (int c = 0; c < COURSE_NUM && c < (int)ds.size(); c++) e.song.designer[c] = ds[c];
		e.song.genre = parse_int(f[12 + COURSE_NUM], -1);
		if (e.song.genre < 0 || e.song.genre >= (int)g_cache_genres.size()) e.song.genre = -1;
		if (same_lang) g_cache[path_join(e.song.dir, e.song.file)] = e;
		g_cache_list.push_back(e);
	}
}

static void cache_save(const std::string& root, const std::vector<CacheEntry>& entries, const std::vector<Genre>& genres, const std::vector<std::string>& root_items) {

	std::string tmp = std::string(CACHE_FILE) + ".tmp";
	FILE* fp = fopen(tmp.c_str(), "wb");
	if (fp == NULL) return;
	bool ok = fprintf(fp, "%s\n%s\n", CACHE_MAGIC.c_str(), root.c_str()) > 0;
	SCANLOG_MSG("cache_save magic=%s lang=%d", CACHE_MAGIC.c_str(), (int)g_opt.lang);
	for (size_t i = 0; i < root_items.size() && ok; i++) ok = fprintf(fp, "R\t%s\n", cache_field(root_items[i]).c_str()) > 0;
	for (size_t i = 0; i < genres.size() && ok; i++) {
		const Genre& g = genres[i];
		ok = fprintf(fp, "G\t%s\t%s\t%d\t%d\t%d\t%s\t%s\n", cache_field(g.path).c_str(), cache_field(g.name).c_str(), g.color, g.font_color, g.parent,
			cache_field(g.name_base).c_str(), cache_field(g.name_loc).c_str()) > 0;
	}
	for (size_t i = 0; i < entries.size() && ok; i++) {
		const SongEntry& s = entries[i].song;
		int mask = 0;
		for (int c = 0; c < COURSE_NUM; c++) if (s.course[c]) mask |= 1 << c;
		if (s.sub_hide) mask |= 1 << 15;	// 15 ビット目: 副題は演奏の画面で出さない
		ok = fprintf(fp, "%lld\t%s\t%s\t%s\t%s\t%s\t%d\t%.3f", entries[i].size, cache_field(s.dir).c_str(), cache_field(s.file).c_str(),
			cache_field(s.title_base).c_str(), cache_field(s.subtitle_base).c_str(), cache_field(s.wave).c_str(), mask, s.demostart) > 0;
		for (int c = 0; c < COURSE_NUM && ok; c++) ok = fprintf(fp, "\t%d%s", s.level[c], s.level_icon[c] == 2 ? "+" : s.level_icon[c] == 1 ? "-" : "") > 0;
		if (ok) ok = fprintf(fp, "\t%s", cache_field(s.genre_name).c_str()) >= 0;
		std::string ds;
		for (int c = 0; c < COURSE_NUM; c++) { if (c) ds += '\x1f'; ds += cache_field(s.designer[c]); }
		if (ok) ok = fprintf(fp, "\t%s\t%s\t%s\t%d\t%s", cache_field(s.uid).c_str(), cache_field(s.maker).c_str(), ds.c_str(), s.genre, s.loc.c_str()) >= 0;
		if (ok) ok = fputc('\n', fp) != EOF;
	}
	if (fclose(fp) != 0) ok = false;
	if (ok) {
		remove(CACHE_FILE);
		ok = rename(tmp.c_str(), CACHE_FILE) == 0;
	}
	if (!ok) remove(tmp.c_str());
}

static std::vector<CacheEntry> g_cache_out;		// 今回の走査結果(次回用)

int select_cache_hits() { return g_cache_hits; }

static FS_Archive g_arch;
static bool g_arch_open = false;

// FS API で一度に多くのエントリを読む(readdir より大幅に速い)
static bool list_dir_fs(const std::string& dir, std::vector<DirEntry>& out) {

	if (dir.compare(0, 5, "sdmc:") != 0) return false;
	std::string p = dir.substr(5);
	if (p.empty()) p = "/";

	static uint16_t wpath[1024];
	ssize_t n = utf8_to_utf16(wpath, (const uint8_t*)p.c_str(), 1023);
	if (n < 0 || n >= 1023) return false;
	wpath[n] = 0;

	if (!g_arch_open) return false;
	Handle h;
	if (R_FAILED(FSUSER_OpenDirectory(&h, g_arch, fsMakePath(PATH_UTF16, wpath)))) return false;

	static FS_DirectoryEntry ents[32];
	static uint8_t name8[0x106 * 3 + 1];
	for (int guard = 0; guard < 10000; guard++) {
		u32 got = 0;
		if (R_FAILED(FSDIR_Read(h, &got, 32, ents)) || got == 0) break;
		for (u32 i = 0; i < got; i++) {
			ents[i].name[0x105] = 0;
			ssize_t l = utf16_to_utf8(name8, ents[i].name, sizeof(name8) - 1);
			if (l <= 0) continue;
			if (l > (ssize_t)sizeof(name8) - 1) l = sizeof(name8) - 1;
			name8[l] = 0;
			DirEntry e;
			e.name = (const char*)name8;
			e.is_dir = (ents[i].attributes & FS_ATTRIBUTE_DIRECTORY) != 0;
			e.size = (long long)ents[i].fileSize;
			out.push_back(e);
		}
	}
	FSDIR_Close(h);
	return true;
}

static bool list_dir(const std::string& dir, std::vector<DirEntry>& out) {

	out.clear();
	if (list_dir_fs(dir, out)) return true;

	out.clear();
	DIR* d = opendir(dir.c_str());
	if (d == NULL) return false;
	struct dirent* ent;
	while ((ent = readdir(d)) != NULL) {
		DirEntry e;
		e.name = ent->d_name;
		e.size = -1;
		if (ent->d_type == DT_DIR) e.is_dir = true;
		else if (ent->d_type == DT_REG) e.is_dir = false;
		else {
			struct stat st;
			e.is_dir = stat(path_join(dir, ent->d_name).c_str(), &st) == 0 && S_ISDIR(st.st_mode);
		}
		out.push_back(e);
	}
	closedir(d);
	return true;
}

// 曲フォルダ直下のフォルダと譜面の名前(g_cache_root と同じ形)。読めなければ空
static std::vector<std::string> list_root_items(const std::string& root) {

	std::vector<std::string> names;
	std::vector<DirEntry> ents;
	if (!list_dir(root, ents)) return names;
	names.push_back(".");
	for (size_t i = 0; i < ents.size(); i++) {
		const std::string& n = ents[i].name;
		if (n[0] != '.' && (ents[i].is_dir || ends_with_tja(n.c_str()))) names.push_back(cache_field(n));
	}
	std::sort(names.begin() + 1, names.end());
	return names;
}

static std::string read_unique_id(const std::string& dir);

// 裏で確かめている時に、曲の読み込みと SD カードを取り合わないように待つ(false なら中止)
static bool (*g_scan_yield)() = NULL;

static void scan_dir(const std::string& dir, int depth, int genre, ScanProgressFn progress) {
	if (g_scan_yield && !g_scan_yield()) {
		g_scan_abort = true;
		return;
	}

	if (depth > MAX_SCAN_DEPTH || g_scan_abort || (*S).size() >= MAX_SONGS) return;

	std::vector<DirEntry> entries;
	{ SCANLOG_BEGIN; bool ok = list_dir(dir, entries); SCANLOG_END(0); if (!ok) return; }

	std::vector<std::string> subdirs;
	std::vector<DirEntry> files;
	// ジャンルの定義: genre.json(このアプリ独自) > box.def(TJAPlayer3) > genre.ini(太鼓さん次郎)
	int gkind = GF_NONE;
	std::string gfile;
	bool has_uid = false, uid_read = false;
	std::string dir_uid;
	for (size_t i = 0; i < entries.size(); i++) {
		const char* name = entries[i].name.c_str();
		if (name[0] == '.') continue;
		if (entries[i].is_dir) subdirs.push_back(entries[i].name);
		else if (ends_with_tja(name)) files.push_back(entries[i]);
		else if (strcasecmp(name, "uniqueID.json") == 0) has_uid = true;
		else {
			int k = GF_NONE;
			if (strcasecmp(name, GENRE_FILE) == 0) k = GF_JSON;
			else if (strcasecmp(name, "box.def") == 0) k = GF_BOXDEF;
			else if (strcasecmp(name, "genre.ini") == 0) k = GF_INI;
			if (k != GF_NONE && (gkind == GF_NONE || k < gkind)) { gkind = k; gfile = entries[i].name; }
		}
	}

	// ジャンルのフォルダの中のジャンルのフォルダは、入れ子のジャンルにする(TJAPlayer3 / OpenTaiko の BOX の中の BOX)
	if (gkind != GF_NONE && depth > 0) { SCANLOG_BEGIN; genre = load_genre(dir, gkind, gfile, genre); SCANLOG_END(2); }

	std::sort(files.begin(), files.end(), [](const DirEntry& a, const DirEntry& b) { return a.name < b.name; });
	std::sort(subdirs.begin(), subdirs.end());

	for (size_t i = 0; i < files.size() && (*S).size() < MAX_SONGS; i++) {
		SongEntry s;
		s.dir = dir;
		s.file = files[i].name;
		bool found = false;
		if (files[i].size >= 0) {
			std::map<std::string, CacheEntry>::const_iterator it = g_cache.find(path_join(dir, s.file));
			if (it != g_cache.end() && it->second.size == files[i].size) {
				s = it->second.song;
				found = true;
				g_cache_hits++;
			}
		}
		if (!found) {
			g_cache_miss++;
			SCANLOG_BEGIN;
			found = tja_scan(s);
			SCANLOG_END(3);
		}
		// OpenTaiko の曲の ID(.tcm/.tct が参照する)。uniqueID.json を後から置いた時のため、ID が無ければキャッシュがあっても読む
		// キャッシュに ID があればそれを使う(毎回読むと、曲の多いフォルダでは起動が遅くなる)
		if (found && has_uid && s.uid.empty()) {
			if (!uid_read) { SCANLOG_BEGIN; dir_uid = read_unique_id(dir); uid_read = true; SCANLOG_END(1); }
			s.uid = dir_uid;
		}
		s.genre = genre;
		if (genre < 0 && !s.genre_name.empty()) s.genre = genre_from_header(s.genre_name);
		if (found) {
			if (files[i].size >= 0) {
				CacheEntry e;
				e.size = files[i].size;
				e.song = s;
				g_cache_out.push_back(e);
			}
			(*S).push_back(s);
			if (progress && !progress((int)(*S).size())) {
				g_scan_abort = true;
				return;
			}
		}
	}
	for (size_t i = 0; i < subdirs.size(); i++) {
		scan_dir(path_join(dir, subdirs[i]), depth + 1, genre, progress);
		if (g_scan_abort) return;
	}
}

// uniqueID.json の "id"
static std::string read_unique_id(const std::string& dir) {
	std::string raw;
	if (!read_whole_file(path_join(dir, "uniqueID.json"), raw, 64 * 1024)) return std::string();
	size_t skip = (raw.size() >= 3 && (unsigned char)raw[0] == 0xEF && (unsigned char)raw[1] == 0xBB && (unsigned char)raw[2] == 0xBF) ? 3 : 0;
	json_error_t err;
	json_t* root = json_loadb(raw.data() + skip, raw.size() - skip, 0, &err);
	std::string id;
	json_t* v = root ? json_object_get(root, "id") : NULL;
	if (json_is_string(v)) id = json_string_value(v);
	if (root) json_decref(root);
	return id;
}

static std::string g_root_dir = TJA_ROOT_DIR;
const std::string& song_root_dir() { return g_root_dir; }

const SongEntry* song_find_by_uid(const std::string& id) {
	if (id.empty() || id[0] == '>') return NULL;
	for (size_t i = 0; i < g_songs.size(); i++) if (g_songs[i].uid == id) return &g_songs[i];
	return NULL;
}

// .tct(タワー)は参照先の曲から題名・音源・レベルを埋める
static void resolve_towers() {
	for (size_t i = 0; i < g_songs.size(); i++) {
		SongEntry& s = g_songs[i];
		if (s.uid.size() < 3 || s.uid[0] != '>') continue;
		bool has_title = s.uid[s.uid.size() - 1] == '*';
		int diff = s.uid[1] - '0';
		std::string id = s.uid.substr(2, s.uid.size() - 2 - (has_title ? 1 : 0));
		const SongEntry* src = song_find_by_uid(id);
		if (src == NULL) continue;
		if (!has_title) { s.title = src->title; s.subtitle = src->subtitle; s.sub_hide = src->sub_hide; s.sub_hide_cur = src->sub_hide_cur; }
		s.wave = path_join(src->dir, src->wave);
		s.demostart = src->demostart;
		if (s.level[COURSE_TOWER] <= 0 && diff >= 0 && diff < COURSE_NUM) { s.level[COURSE_TOWER] = src->level[diff]; s.level_icon[COURSE_TOWER] = src->level_icon[diff]; }
		if (s.maker.empty()) s.maker = src->maker;
		if (diff >= 0 && diff < COURSE_NUM) s.designer[COURSE_TOWER] = src->designer[diff];
	}
}

// ジャンルごとの曲数(入れ子の中の曲も数える)
static std::vector<int> g_genre_count;

static void count_genre_songs() {
	g_genre_count.assign(g_genres.size(), 0);
	for (size_t i = 0; i < g_songs.size(); i++)
		for (int g = g_songs[i].genre; g >= 0; g = g_genres[g].parent) g_genre_count[g]++;
}

// 曲の入ったジャンルと、その親をすべて開く
static void open_genre_chain(int g) {
	for (; g >= 0; g = g_genres[g].parent) g_genres[g].opened = true;
}

static bool song_genre_less(const SongEntry& a, const SongEntry& b) {
	int ga = a.genre < 0 ? 0x7FFFFFFF : a.genre;
	int gb = b.genre < 0 ? 0x7FFFFFFF : b.genre;
	return ga < gb;
}

static bool same_genres(const std::vector<Genre>& a, const std::vector<Genre>& b) {
	if (a.size() != b.size()) return false;
	for (size_t i = 0; i < a.size(); i++)
		if (a[i].path != b[i].path || a[i].name != b[i].name || a[i].name_base != b[i].name_base || a[i].name_loc != b[i].name_loc || a[i].color != b[i].color ||
			a[i].font_color != b[i].font_color || a[i].parent != b[i].parent) return false;
	return true;
}

// フォルダをたどって *S / *G に曲とジャンルを作る。戻り値: キャッシュから変わった(追加・更新・削除)
static bool scan_all(const std::string& root_dir, ScanProgressFn progress) {

	S->clear();
	G->clear();
	g_scan_abort = false;
#ifdef TJA_SCANLOG
	memset(g_sl_t, 0, sizeof(g_sl_t)); memset(g_sl_n, 0, sizeof(g_sl_n));
	double sl_start = sys_time();
#endif
	{ SCANLOG_BEGIN; cache_load(root_dir); SCANLOG_END(4); }
	g_cache_out.clear();
	g_cache_hits = g_cache_miss = 0;
	size_t cached = g_cache.size();
	g_arch_open = R_SUCCEEDED(FSUSER_OpenArchive(&g_arch, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, "")));
	std::vector<std::string> root_items = list_root_items(root_dir);
	scan_dir(root_dir, 0, -1, progress);
	if (g_arch_open) FSUSER_CloseArchive(g_arch);
	g_arch_open = false;
	// 変化があったとき(追加・更新・削除、ジャンルの変更)だけ書き直す。中断したときは書かない
	bool changed = !g_scan_abort && (g_cache_miss > 0 || g_cache_out.size() != cached || !same_genres(*G, g_cache_genres));
	// 裏で確かめている時は、演奏中に書き込まない(SD カードを取り合って曲が止まるため。選曲画面に戻るまで待つ)
	if ((changed || (!g_scan_abort && root_items != g_cache_root)) && g_scan_yield && !g_scan_yield()) changed = false, g_scan_abort = true;
	if (changed || (!g_scan_abort && root_items != g_cache_root)) { SCANLOG_BEGIN; cache_save(root_dir, g_cache_out, *G, root_items); SCANLOG_END(5); }
#ifdef TJA_SCANLOG
	if (FILE* lf = fopen("sdmc:/tjap_scanlog.txt", "a")) {
		const char* names[6] = { "list_dir", "uid", "genre", "tja_scan", "cache_load", "cache_save" };
		fprintf(lf, "total %.2fs songs %d hits %d miss %d changed %d (out %d cached %d genres %d/%d same %d)\n", sys_time() - sl_start, (int)S->size(), g_cache_hits, g_cache_miss, (int)changed, (int)g_cache_out.size(), (int)cached, (int)G->size(), (int)g_cache_genres.size(), (int)same_genres(*G, g_cache_genres));
		for (int k = 0; k < 6; k++) fprintf(lf, "  %-10s %4d  %.2fs\n", names[k], g_sl_n[k], g_sl_t[k]);
		fclose(lf);
	}
#endif
	g_cache.clear();
	std::vector<CacheEntry>().swap(g_cache_list);
	std::vector<Genre>().swap(g_cache_genres);
	std::vector<CacheEntry>().swap(g_cache_out);
	return changed;
}

void select_relocalize() {
	for (size_t i = 0; i < g_songs.size(); i++) song_localize(g_songs[i]);
	for (size_t i = 0; i < g_genres.size(); i++) {
		Genre& g = g_genres[i];
		if (!g.name_base.empty()) g.name = loc_pick(g.name_loc, 'T', g.name_base, false);
	}
}

// 一覧ができた後の仕上げ(タワーの参照先、並べ替え、曲数、成績の入れ物)
static void finish_list() {
	select_relocalize();	// 裏で読んでいる間に言語が変わっていても今の言語に
	resolve_towers();
	// ジャンルはフォルダをたどった順に番号が付くので、番号順に並べると入れ子の中の曲は親の後ろにまとまる
	std::stable_sort(g_songs.begin(), g_songs.end(), song_genre_less);
	count_genre_songs();
	score_reset(g_songs.size());
	g_cursor = 0;
	g_course_mode = false;
	g_course_cursor = 0;
}

void select_scan(ScanProgressFn progress, const char* root) {

	std::string root_dir = root ? root : TJA_ROOT_DIR;
	g_root_dir = root_dir;
	S = &g_songs;
	G = &g_genres;
	scan_all(root_dir, progress);
	finish_list();
}

// ---- キャッシュから一覧を作ってすぐ選曲画面を出し、フォルダの確認は裏で行う

static bool g_list_outdated = false;
bool select_list_outdated() { return g_list_outdated; }

bool select_load_cache() {

	g_root_dir = TJA_ROOT_DIR;
	cache_load(g_root_dir);
	bool ok = !g_cache_list.empty();
	if (ok) {
		// 曲フォルダ直下が前回と違えば(曲をフォルダごと追加・削除した)、古い一覧は出さずに読み込み画面で確認する
		// 裏の確認は曲を流しながらゆっくり読むので、曲が多いと一覧に出るまで時間がかかり、途中で終了するとやり直しになる
		g_arch_open = R_SUCCEEDED(FSUSER_OpenArchive(&g_arch, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, "")));
		std::vector<std::string> items = list_root_items(g_root_dir);
		if (g_arch_open) FSUSER_CloseArchive(g_arch);
		g_arch_open = false;
		if (!items.empty() && items != g_cache_root) {
			ok = false;
			g_list_outdated = true;
		}
	}
	if (ok) {
		g_genres = g_cache_genres;
		g_songs.clear();
		g_songs.reserve(g_cache_list.size());
		for (size_t i = 0; i < g_cache_list.size(); i++) g_songs.push_back(g_cache_list[i].song);
		finish_list();
	}
	g_cache.clear();
	std::vector<CacheEntry>().swap(g_cache_list);
	std::vector<Genre>().swap(g_cache_genres);
	SCANLOG_MSG("load_cache ok=%d songs=%d genres=%d", (int)ok, (int)g_songs.size(), (int)g_genres.size());
	return ok;
}

static Thread g_bg_thread = NULL;
static volatile bool g_bg_done = false, g_bg_quit = false;
static bool g_bg_changed = false;
static std::vector<SongEntry> g_bg_songs;
static std::vector<Genre> g_bg_genres;

static volatile bool g_bg_paused = false;	// 演奏中(読み込み・演奏・結果の画面)は止める
void select_bg_pause(bool pause) { g_bg_paused = pause; }

static volatile int g_bg_count = 0;		// 裏の確認が済んだ曲数(画面に出す)

static bool bg_progress(int songs) {
	g_bg_count = songs;
	return !g_bg_quit;
}

// 曲を開いている間は止め、流している間は先読みが埋まるのを待ってから少し間をあけて読む
static bool bg_yield() {

	while (!g_bg_quit && (score_loader_hold_level() >= 2 || g_bg_paused)) svcSleepThread(10 * 1000 * 1000LL);
	if (music_is_open()) {
		for (int i = 0; i < 50 && !g_bg_quit && !music_buffers_full(); i++) svcSleepThread(4 * 1000 * 1000LL);
		svcSleepThread(15 * 1000 * 1000LL);
	}
	return !g_bg_quit;
}

static void bg_thread(void*) {
	g_scan_yield = bg_yield;
	g_bg_changed = scan_all(g_root_dir, bg_progress);
	g_scan_yield = NULL;
	__sync_synchronize();
	g_bg_done = true;
}

void select_bg_verify_start() {

	if (g_bg_thread != NULL) return;
	S = &g_bg_songs;
	G = &g_bg_genres;
	g_bg_done = g_bg_quit = false;
	g_bg_count = 0;
	g_cache_miss = 0;
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	g_bg_thread = threadCreate(bg_thread, NULL, 256 * 1024, prio + 2 < 0x3F ? prio + 2 : 0x3F, -2, false);
	if (g_bg_thread == NULL) { S = &g_songs; G = &g_genres; }
}

static void bg_join() {
	threadJoin(g_bg_thread, U64_MAX);
	threadFree(g_bg_thread);
	g_bg_thread = NULL;
	S = &g_songs;
	G = &g_genres;
}

void select_bg_stop() {
	if (g_bg_thread == NULL) return;
	g_bg_quit = true;
	SCANLOG_MSG("bg_stop requested (done=%d)", (int)g_bg_done);
	bg_join();
	SCANLOG_MSG("bg_stop joined");
	g_bg_songs.clear();
	g_bg_genres.clear();
}

bool select_bg_busy() {
	return g_bg_thread != NULL;
}


// ---------------------------------------------------------------- 選曲画面

enum ROW_KND { ROW_GENRE, ROW_SONG, ROW_COURSE };

struct Row {
	int kind;
	int id;			// genre id / song id / course
};

static const int COURSE_ORDER[COURSE_NUM] = { COURSE_DAN, COURSE_TOWER, COURSE_EDIT, COURSE_ONI, COURSE_HARD, COURSE_NORMAL, COURSE_EASY };

static int course_text(int course) {
	switch (course) {
	case COURSE_EASY: return TEXT_EASY;
	case COURSE_NORMAL: return TEXT_NORMAL;
	case COURSE_HARD: return TEXT_HARD;
	case COURSE_EDIT: return TEXT_EDIT;
	case COURSE_DAN: return TEXT_DAN;
	case COURSE_TOWER: return TEXT_TOWER;
	default: return TEXT_ONI;
	}
}

// ---- 検索

// UTF-8 を1文字ずつ読む
static uint32_t next_cp(const std::string& s, size_t& i) {

	unsigned char c = s[i];
	uint32_t cp;
	int n;
	if (c < 0x80) { cp = c; n = 0; }
	else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; n = 1; }
	else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; n = 2; }
	else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; n = 3; }
	else { i++; return 0xFFFD; }
	i++;
	for (int k = 0; k < n && i < s.size(); k++, i++) cp = (cp << 6) | (s[i] & 0x3F);
	return cp;
}

static void put_cp(std::string& out, uint32_t cp) {
	if (cp < 0x80) out += (char)cp;
	else if (cp < 0x800) {
		out += (char)(0xC0 | (cp >> 6));
		out += (char)(0x80 | (cp & 0x3F));
	}
	else if (cp < 0x10000) {
		out += (char)(0xE0 | (cp >> 12));
		out += (char)(0x80 | ((cp >> 6) & 0x3F));
		out += (char)(0x80 | (cp & 0x3F));
	}
	else {
		out += (char)(0xF0 | (cp >> 18));
		out += (char)(0x80 | ((cp >> 12) & 0x3F));
		out += (char)(0x80 | ((cp >> 6) & 0x3F));
		out += (char)(0x80 | (cp & 0x3F));
	}
}

// アクセント付きのラテン文字(À〜ÿ)を元の英字にする(é → e、ß は s)。それ以外はそのまま
static uint32_t strip_accent(uint32_t cp) {
	static const char LATIN1[] =		// 0xC0〜0xFF
		"aaaaaaaceeeeiiii" "dnooooo*ouuuuyts"
		"aaaaaaaceeeeiiii" "dnooooo/ouuuuyty";
	if (cp >= 0xC0 && cp <= 0xFF) {
		char c = LATIN1[cp - 0xC0];
		if (c != '*' && c != '/') return (uint32_t)c;
	}
	if (cp == 0x152 || cp == 0x153) return 'o';		// Œ œ
	if (cp == 0x178) return 'y';					// Ÿ
	return cp;
}

// 半角カタカナ(U+FF66〜FF9D)に対応する全角カタカナ
static const uint16_t HALF_KANA[] = { 0x30F2, 0x30A1, 0x30A3, 0x30A5, 0x30A7, 0x30A9, 0x30E3, 0x30E5, 0x30E7, 0x30C3, 0x30FC, 0x30A2, 0x30A4, 0x30A6, 0x30A8, 0x30AA, 0x30AB, 0x30AD, 0x30AF, 0x30B1, 0x30B3, 0x30B5, 0x30B7, 0x30B9, 0x30BB, 0x30BD, 0x30BF, 0x30C1, 0x30C4, 0x30C6, 0x30C8, 0x30CA, 0x30CB, 0x30CC, 0x30CD, 0x30CE, 0x30CF, 0x30D2, 0x30D5, 0x30D8, 0x30DB, 0x30DE, 0x30DF, 0x30E0, 0x30E1, 0x30E2, 0x30E4, 0x30E6, 0x30E8, 0x30E9, 0x30EA, 0x30EB, 0x30EC, 0x30ED, 0x30EF, 0x30F3 };

// 検索用の正規化: 英字・アクセント付き文字・ギリシャ文字・キリル文字は小文字(アクセントは外す)、
// 全角英数は半角、カタカナはひらがな、空白は無視
static std::string search_key(const std::string& s) {

	std::string out;
	size_t i = 0;
	while (i < s.size()) {
		uint32_t cp = next_cp(s, i);
		if (cp >= 0xFF01 && cp <= 0xFF5E) cp -= 0xFEE0;			// 全角 → 半角
		if (cp >= 0xFF66 && cp <= 0xFF9D) {						// 半角カタカナ → 全角(濁点・半濁点は前の字と合わせる)
			cp = HALF_KANA[cp - 0xFF66];
			uint32_t mark = 0;
			size_t j = i;
			if (j < s.size()) mark = next_cp(s, j);
			bool kst = (cp >= 0x30AB && cp <= 0x30C2 && (cp - 0x30AB) % 2 == 0) || cp == 0x30C4 || cp == 0x30C6 || cp == 0x30C8;	// カ〜チ、ツテト
			bool h = cp >= 0x30CF && cp <= 0x30DD && (cp - 0x30CF) % 3 == 0;	// ハヒフヘホ
			if (mark == 0xFF9E && (kst || h)) { cp += 1; i = j; }
			else if (mark == 0xFF9E && cp == 0x30A6) { cp = 0x30F4; i = j; }
			else if (mark == 0xFF9F && cp >= 0x30CF && cp <= 0x30DD && (cp - 0x30CF) % 3 == 0) { cp += 2; i = j; }
		}
		if (cp == 0xFF9E) cp = 0x309B;							// 単独の濁点・半濁点
		if (cp == 0xFF9F) cp = 0x309C;
		if (cp >= 'A' && cp <= 'Z') cp += 'a' - 'A';
		cp = strip_accent(cp);
		if (cp >= 0x391 && cp <= 0x3A9) cp += 0x20;				// ギリシャ文字の大文字
		if (cp >= 0x410 && cp <= 0x42F) cp += 0x20;				// キリル文字の大文字
		else if (cp >= 0x400 && cp <= 0x40F) cp += 0x50;		// Ё など
		if (cp == 0x451) cp = 0x435;							// ё → е
		if (cp >= 0x30A1 && cp <= 0x30F6) cp -= 0x60;			// カタカナ → ひらがな
		if (cp == ' ' || cp == 0x3000 || cp == '\t') continue;
		put_cp(out, cp);
	}
	return out;
}

static bool song_matches(const SongEntry& s, const std::string& key) {
	if (search_key(s.title).find(key) != std::string::npos || search_key(s.subtitle).find(key) != std::string::npos) return true;
	// 他の言語の曲名・副題(TITLEJA: など)と、言語指定なしの曲名も探す(検索した時だけなので重くならない)
	if (s.title_base != s.title && search_key(s.title_base).find(key) != std::string::npos) return true;
	if (s.subtitle_base != s.subtitle && search_key(s.subtitle_base).find(key) != std::string::npos) return true;
	size_t p = 0;
	while (p < s.loc.size()) {		// 種類 + 言語 + '\x1f' + 値 + '\x1e' の並び
		size_t us = s.loc.find('\x1f', p), rs = s.loc.find('\x1e', p);
		if (us == std::string::npos || rs == std::string::npos || us > rs) break;
		if (search_key(s.loc.substr(us + 1, rs - us - 1)).find(key) != std::string::npos) return true;
		p = rs + 1;
	}
	return false;
}

static std::vector<int> g_matches;	// 検索に一致した曲

// ---- 選曲中の曲再生(プレビュー)
// カーソルが曲の上で少し止まったら、DEMOSTART の位置から流す。最後まで流れたら DEMOSTART に戻ってくり返す

#define PREVIEW_DELAY  0.5		// カーソルが止まってから流し始めるまで(秒)
#define PREVIEW_FADE   0.6		// フェードイン(秒)

// 曲を開く・止める処理(ファイルの読み込みとデコードで時間がかかる)は裏のスレッドで行い、選曲画面の描画を止めない
// メインは「流してほしい曲」を g_pv_want に入れるだけ。音楽まわりはこのスレッドだけが触る

static int g_pv_target = -1;		// カーソルのある曲
static double g_pv_since = 0;		// カーソルがその曲に来た時刻
static volatile int g_pv_want = -1;	// 流してほしい曲(-1 = 止める)
static volatile bool g_pv_quit = false;
static Thread g_pv_thread = NULL;

// 選曲画面では遅れは気にならないので大きめ(途切れにくい)。裏で曲リストを確かめている間はさらに大きく
static int preview_buffer_size() {
	int min = g_bg_thread != NULL && !g_bg_done ? 32768 : 16384;
	return g_opt.buffer_size > min ? g_opt.buffer_size : min;
}

static void preview_thread(void*) {

	int cur = -1, failed = -1;
	double started = 0;
	while (!g_pv_quit) {
		int want = g_pv_want;
		if (want != cur) {
			if (cur >= 0) {
				music_close();
				cur = -1;
				score_loader_hold(0);
			}
			if (want >= 0 && want != failed && want < (int)g_songs.size()) {
				const SongEntry& s = g_songs[want];
				int bs = preview_buffer_size();
				score_loader_hold(2);		// 開いている間は成績の読み込みを止める(SDカードを取り合わない)
				if (!s.wave.empty() && music_open(path_join(s.dir, s.wave), bs, 0, s.demostart) == MUSIC_OK) {
					music_start();
					cur = want;
					started = sys_time();
				}
				else failed = want;	// 同じ曲でくり返し試さない
				score_loader_hold(cur >= 0 ? 1 : 0);
			}
		}
		else if (cur >= 0 && music_is_finished()) {	// 最後まで流れたら DEMOSTART からくり返す
			const SongEntry& s = g_songs[cur];
			int bs = preview_buffer_size();
			score_loader_hold(2);
			if (music_open(path_join(s.dir, s.wave), bs, 0, s.demostart) == MUSIC_OK) {
				music_start();
				started = sys_time();
			}
			else cur = -1;
			score_loader_hold(cur >= 0 ? 1 : 0);
		}
		if (cur >= 0) {
			double f = (sys_time() - started) / PREVIEW_FADE;
			music_set_volume(f >= 1 ? 1.0f : (float)(f > 0 ? f : 0));
		}
		if (want < 0 && failed >= 0) failed = -1;
		svcSleepThread(10 * 1000 * 1000LL);
	}
	if (cur >= 0) music_close();
	score_loader_hold(0);
}

// 裏のスレッドを止めて、曲も必ず閉じる(演奏を始める前・キーボードを開く前・終了時)
void select_preview_stop() {
	g_pv_want = -1;
	g_pv_target = -1;
	if (g_pv_thread != NULL) {
		g_pv_quit = true;
		threadJoin(g_pv_thread, U64_MAX);
		threadFree(g_pv_thread);
		g_pv_thread = NULL;
	}
}

static void preview_update(int song_id) {

	double now = sys_time();
	if (!g_opt.preview || !audio_available()) {
		// ここではスレッドの終了を待たない(曲を開いている最中だと数秒待たされて画面が止まるため)。
		// 「止めて」と伝えるだけで、スレッドは開き終わり次第すぐ曲を閉じる
		g_pv_want = -1;
		g_pv_target = -1;
		return;
	}
	if (g_pv_thread == NULL) {
		g_pv_quit = false;
		g_pv_want = -1;
		s32 prio = 0x30;
		svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
		g_pv_thread = threadCreate(preview_thread, NULL, 32 * 1024, prio + 1 < 0x3F ? prio + 1 : 0x3F, -2, false);
		if (g_pv_thread == NULL) return;
	}
	if (song_id != g_pv_target) {
		g_pv_target = song_id;
		g_pv_since = now;
		g_pv_want = -1;			// 動かしている間は止める
	}
	if (g_pv_target >= 0 && now - g_pv_since >= PREVIEW_DELAY) g_pv_want = g_pv_target;
}

bool select_handle_search() {

	if (!g_search_request) return false;
	g_search_request = false;
	select_preview_stop();		// キーボード表示中は止める

	SwkbdState swkbd;
	char buf[256];
	memset(buf, 0, sizeof(buf));
	swkbdInit(&swkbd, SWKBD_TYPE_NORMAL, 2, 64);
	swkbdSetHintText(&swkbd, tr(TEXT_SEARCH_HINT));
	swkbdSetInitialText(&swkbd, g_query.c_str());
	swkbdSetValidation(&swkbd, SWKBD_ANYTHING, 0, 0);
	SwkbdButton button = swkbdInputText(&swkbd, buf, sizeof(buf));
	if (button != SWKBD_BUTTON_CONFIRM) return true;

	std::string key = search_key(buf);
	if (key.empty()) {		// 空で決定 → 検索解除
		g_query.clear();
		g_matches.clear();
		return true;
	}
	std::vector<int> m;
	for (size_t i = 0; i < g_songs.size(); i++) if (song_matches(g_songs[i], key)) m.push_back((int)i);
	if (m.empty()) {
		g_toast = std::string(tr(TEXT_SEARCH_NOT_FOUND)) + ": " + buf;
		g_toast_until = sys_time() + 2.5;
		return true;
	}
	g_query = buf;
	g_matches.swap(m);
	g_cursor = 0;
	g_course_mode = false;
	g_course_cursor = 0;
	g_scroll_init = false;
	return true;
}

// カーソルで移動できる行(ジャンル見出しと曲)
static void build_nav_rows(std::vector<Row>& rows) {

	rows.clear();
	if (!g_query.empty()) {		// 検索中は一致した曲だけを並べる
		for (size_t i = 0; i < g_matches.size(); i++) {
			Row r = { ROW_SONG, g_matches[i] };
			rows.push_back(r);
		}
		return;
	}
	// 入れ子のジャンルは、親がすべて開いている時だけ見出しを出す
	std::vector<char> shown(g_genres.size(), 0);
	int prev_genre = -2;
	bool song_visible = true;
	for (size_t i = 0; i < g_songs.size(); i++) {
		int g = g_songs[i].genre;
		if (g != prev_genre) {
			prev_genre = g;
			song_visible = true;
			if (g >= 0) {
				int chain[MAX_SCAN_DEPTH + 2], cn = 0;
				for (int k = g; k >= 0 && cn < MAX_SCAN_DEPTH + 2; k = g_genres[k].parent) chain[cn++] = k;
				for (int j = cn - 1; j >= 0; j--) {		// 一番上のジャンルから
					int k = chain[j];
					if (!shown[k]) {
						Row r = { ROW_GENRE, k };
						rows.push_back(r);
						shown[k] = 1;
					}
					if (!g_genres[k].opened) { song_visible = false; break; }
				}
			}
		}
		if (song_visible) {
			Row r = { ROW_SONG, (int)i };
			rows.push_back(r);
		}
	}
}

static void available_courses(const SongEntry& s, std::vector<int>& out) {
	out.clear();
	for (int i = 0; i < COURSE_NUM; i++) if (s.course[COURSE_ORDER[i]]) out.push_back(COURSE_ORDER[i]);
}

// ---- 前回選んでいた曲の保存・復元

std::string select_current_key() {

	std::vector<Row> nav;
	build_nav_rows(nav);
	if (g_cursor < 0 || g_cursor >= (int)nav.size()) return std::string();
	const Row& r = nav[g_cursor];
	if (r.kind == ROW_SONG) return path_join(g_songs[r.id].dir, g_songs[r.id].file);
	return "genre:" + g_genres[r.id].path;
}

void select_restore(const std::string& key) {

	if (key.empty() || g_songs.empty()) return;
	bool genre = key.compare(0, 6, "genre:") == 0;
	int kind = genre ? ROW_GENRE : ROW_SONG, id = -1;
	if (genre) {
		for (size_t i = 0; i < g_genres.size(); i++) if ("genre:" + g_genres[i].path == key) id = (int)i;
		if (id >= 0) open_genre_chain(g_genres[id].parent);	// 入れ子のジャンルなら親を開く
	}
	else {
		for (size_t i = 0; i < g_songs.size(); i++) {
			if (path_join(g_songs[i].dir, g_songs[i].file) == key) {
				id = (int)i;
				open_genre_chain(g_songs[i].genre);	// 曲の入ったジャンルを開く
				break;
			}
		}
	}
	if (id < 0) return;		// 消された曲なら先頭のまま
	std::vector<Row> nav;
	build_nav_rows(nav);
	for (int i = 0; i < (int)nav.size(); i++) {
		if (nav[i].kind == kind && nav[i].id == id) {
			g_cursor = i;
			g_scroll_init = false;
			break;
		}
	}
}

void select_reset_course_mode() {
	g_scroll_init = false;
	g_course_mode = false;
	g_course_cursor = 0;
}

// ---- 描画

#define LIST_TOP     28.0f
#define LIST_BOTTOM  (TOP_HEIGHT - 22.0f)
#define CARD_X       12.0f
#define CARD_W       (TOP_WIDTH - 24.0f)
#define ROW_H        24.0f
#define ROW_GAP      4.0f
#define COURSE_H     22.0f


static bool has_subtitle(const SongEntry& s) {
	return !s.subtitle.empty();
}

static bool has_credit(const SongEntry& s) {
	if (!s.maker.empty()) return true;
	for (int c = 0; c < COURSE_NUM; c++) if (!s.designer[c].empty()) return true;
	return false;
}

static float row_height(const Row& r, bool selected, int ncourses) {

	if (r.kind == ROW_GENRE || !selected) return ROW_H;
	float h = 30;
	if (has_subtitle(g_songs[r.id])) h += 12;
	if (has_credit(g_songs[r.id])) h += 12;
	return h + ncourses * COURSE_H + 6;
}

// 一覧に表示するレベル(おに があれば おに、なければ一番上のコース)
static int main_course(const SongEntry& s) {
	if (s.course[COURSE_ONI]) return COURSE_ONI;
	for (int c = 0; c < COURSE_NUM; c++) if (s.course[COURSE_ORDER[c]]) return COURSE_ORDER[c];
	return COURSE_ONI;
}

static float level_badge(float right, float y, int course, int level, int icon) {

	char buf[16];
	snprintf(buf, sizeof(buf), "%d%s", level, ui_level_suffix(icon));
	float w, h;
	text_size(buf, 0.42f, &w, &h);
	float bw = w + 26;
	draw_round_rect(right - bw - 1.5f, y - 1.5f, bw + 3, 19, 9.5f, 0x000000, 0.45f);	// 曲名に重なっても見えるよう縁取り
	draw_round_rect(right - bw, y, bw, 16, 8, ui_course_color(course));
	ui_star_number(right - 8, y + 1.5f, 0.42f, UI_TEXT, level, icon);
	return bw;
}

static void level_bar(float x, float y, int course, int level) {

	int col = ui_course_color(course);
	for (int j = 0; j < 10; j++) {
		bool on = j < level;
		draw_round_rect(x + j * 11, y, 8, 8, 2, on ? col : 0x4A5185);
	}
}

static int genre_song_count(int g) {
	return g >= 0 && g < (int)g_genre_count.size() ? g_genre_count[g] : 0;
}

#define GENRE_INDENT 10.0f	// 入れ子のジャンル 1 段ごとの字下げ

static void draw_select_screen(const std::vector<Row>& nav, const std::vector<int>& courses) {

	int n = (int)nav.size();
	ui_background(TOP_WIDTH, TOP_HEIGHT);

	// 選択中の行の位置を求めてスクロール量を滑らかに追従させる
	float y_cur = 0, y = 0;
	for (int i = 0; i < n; i++) {
		if (i == g_cursor) y_cur = y;
		y += row_height(nav[i], i == g_cursor, (int)courses.size()) + ROW_GAP;
	}
	float total = y;
	float area = LIST_BOTTOM - LIST_TOP;
	float cur_h = row_height(nav[g_cursor], true, (int)courses.size());
	float target = y_cur - 46;
	if (target + area > total) target = total - area;
	if (y_cur + cur_h - target > area - 6) target = y_cur + cur_h - area + 6;	// 展開した曲が下にはみ出さない
	if (target < 0) target = 0;
	if (!g_scroll_init) {
		g_scroll = target;
		g_scroll_init = true;
	}
	g_scroll += (target - g_scroll) * 0.35f;
	if (fabsf(target - g_scroll) < 0.5f) g_scroll = target;

	// 一覧の領域だけに描く
	draw_clip_begin(0, LIST_TOP, TOP_WIDTH, LIST_BOTTOM - LIST_TOP);

	y = LIST_TOP - g_scroll;
	char buf[48];
	for (int i = 0; i < n; i++) {

		const Row& r = nav[i];
		bool sel = (i == g_cursor);
		float h = row_height(r, sel, (int)courses.size());
		if (y > LIST_BOTTOM) break;
		if (y + h < LIST_TOP) {
			y += h + ROW_GAP;
			continue;
		}

		if (r.kind == ROW_GENRE) {
			const Genre& g = g_genres[r.id];
			float gx = CARD_X + GENRE_INDENT * g.depth, gw = CARD_W - GENRE_INDENT * g.depth;
			if (sel) draw_round_rect(gx - 2, y - 2, gw + 4, h + 4, 9, UI_GOLD);
			draw_round_rect(gx, y, gw, h, 7, g.color);
			draw_rect(gx + 6, y + 4, gw - 12, 1, 0xFFFFFF, 0.25f);
			if (g.opened) ui_tri_down(gx + 11, y + 9, 9, g.font_color);
			else ui_tri_right(gx + 12, y + 7.5f, 9, g.font_color);
			draw_text_fit(gx + 28, y + 4, 0.52f, g.font_color, g.name.c_str(), gw - 100);
			snprintf(buf, sizeof(buf), "%d %s", genre_song_count(r.id), tr(TEXT_SONGS_FOUND));
			draw_text(gx + gw - 10, y + 5, 0.42f, g.font_color, buf, ALIGN_RIGHT);
		}
		else {
			const SongEntry& s = g_songs[r.id];
			float x = CARD_X + (s.genre >= 0 ? 12 + GENRE_INDENT * g_genres[s.genre].depth : 0);
			float w = CARD_W - (x - CARD_X);
			int gcol = s.genre >= 0 ? g_genres[s.genre].color : UI_ACCENT2;

			if (!sel) {
				draw_round_rect(x, y, w, h, 7, UI_PANEL);
				draw_round_rect(x + 4, y + 5, 4, h - 10, 2, gcol);
				int mc = main_course(s);
				const SongScore* sc = score_peek(r.id);
				// 長い曲名は、王冠と難易度の下に隠れる
				char lv[16];
				snprintf(lv, sizeof(lv), "%d%s", s.level[mc], ui_level_suffix(s.level_icon[mc]));
				float lw, lh;
				text_size(lv, 0.42f, &lw, &lh);
				float cut = x + w - 8 - (lw + 26) - (sc && sc->crown[mc] ? 22 : 3);
				draw_clip_begin(0, y, cut, h);
				draw_text_fit(x + 14, y + 4, 0.5f, UI_TEXT, s.title.c_str(), w - 96, ALIGN_LEFT, TITLE_MIN_SCALE);
				draw_clip_end();
				float bw = level_badge(x + w - 8, y + 4, mc, s.level[mc], s.level_icon[mc]);
				if (sc) ui_crown(x + w - 8 - bw - 12, y + 12, 7, sc->crown[mc]);
			}
			else {
				draw_round_rect(x - 2, y - 2, w + 4, h + 4, 9, UI_GOLD);
				draw_round_rect(x, y, w, h, 7, UI_PANEL_HI);
				draw_round_rect(x + 4, y + 6, 4, 18, 2, gcol);
				draw_text_fit(x + 14, y + 5, 0.58f, UI_TEXT, s.title.c_str(), w - 24, ALIGN_LEFT, TITLE_MIN_SCALE);
				float cy = y + 30;
				if (has_subtitle(s)) {
					draw_text_fit(x + 14, y + 25, 0.4f, UI_TEXT_SUB, s.subtitle.c_str(), w - 24);
					cy += 12;
				}
				if (has_credit(s)) {	// 譜面の作者(コースを選んでいる時はそのコースの)
					int cc = g_course_mode && g_course_cursor < (int)courses.size() ? courses[g_course_cursor] : main_course(s);
					const std::string& cr = song_credit(s, cc);
					if (!cr.empty()) {
						snprintf(buf, sizeof(buf), "%s: ", tr(TEXT_CHARTER));
						std::string line = std::string(buf) + cr;
						draw_text_fit(x + 14, cy - 5, 0.38f, UI_TEXT_SUB, line.c_str(), w - 24);
					}
					cy += 12;
				}
				const SongScore* sc = score_peek(r.id);
				for (size_t c = 0; c < courses.size(); c++) {
					int co = courses[c];
					bool csel = g_course_mode && (int)c == g_course_cursor;
					if (csel) draw_round_rect(x + 6, cy, w - 12, COURSE_H - 2, 6, 0xFFFFFF, 0.14f);
					if (csel) ui_tri_right(x + 12, cy + 6, 9, UI_GOLD);
					draw_round_rect(x + 26, cy + 3, 92, 15, 7.5f, ui_course_color(co));
					draw_text_fit(x + 72, cy + 4, 0.4f, UI_TEXT, tr(course_text(co)), 86, ALIGN_CENTER);
					level_bar(x + 130, cy + 6.5f, co, s.level[co]);
					if (sc) {
						ui_crown(x + 254, cy + 11, 7, sc->crown[co]);
						if (sc->hiscore[co] > 0) {
							snprintf(buf, sizeof(buf), "%d", sc->hiscore[co]);
							draw_text(x + w - 46, cy + 5, 0.38f, UI_TEXT_SUB, buf, ALIGN_RIGHT);
						}
					}
					ui_star_number(x + w - 12, cy + 3, 0.45f, csel ? UI_GOLD : UI_TEXT, s.level[co], s.level_icon[co]);
					cy += COURSE_H;
				}
			}
		}
		y += h + ROW_GAP;
	}

	draw_clip_end();

	// スクロールバー
	if (total > area) {
		float bh = area * area / total;
		if (bh < 12) bh = 12;
		float by = LIST_TOP + (area - bh) * (g_scroll / (total - area));
		draw_round_rect(TOP_WIDTH - 5, by, 3, bh, 1.5f, 0xFFFFFF, 0.3f);
	}

	if (g_query.empty()) {
		snprintf(buf, sizeof(buf), "%d %s", (int)g_songs.size(), tr(TEXT_SONGS_FOUND));
		ui_header(TOP_WIDTH, "TJAPlayer for 3DS 2", buf);
		if (select_bg_busy()) {		// 裏で曲フォルダを確認している間(追加・変更が見つかったら「更新中」)
			bool upd = g_cache_miss > 0 || (g_bg_done && g_bg_changed);
			char st[96];
			snprintf(st, sizeof(st), "%s %d", tr(upd ? TEXT_LIST_UPDATING : TEXT_LIST_CHECKING), (int)g_bg_count);
			draw_text_fit(228, 6, 0.4f, upd ? UI_GOLD : UI_TEXT_SUB, st, 140, ALIGN_CENTER);
		}
		else if (sys_time() < g_list_updated_until) {	// 更新が終わった直後(右の曲数と重ならない幅に収める)
			draw_text_fit(228, 6, 0.4f, UI_GOLD, tr(TEXT_LIST_UPDATED), 140, ALIGN_CENTER);
		}
	}
	else {
		snprintf(buf, sizeof(buf), "%d %s", (int)g_matches.size(), tr(TEXT_SONGS_FOUND));
		ui_header(TOP_WIDTH, NULL, buf);
		// 検索中の文字列を虫眼鏡付きのピルで表示
		draw_round_rect(26, 4, 270, 17, 8.5f, UI_ACCENT2);
		draw_circle(37, 11.5f, 4.5f, 0xFFFFFF);
		draw_circle(37, 11.5f, 3, UI_ACCENT2);
		C2D_DrawLine(40, 14.5f, color_rgb(0xFFFFFF), 43, 17.5f, color_rgb(0xFFFFFF), 1.8f, 0.0f);
		draw_text_fit(48, 5.5f, 0.42f, UI_TEXT, g_query.c_str(), 240);
	}
	ui_footer_begin(TOP_WIDTH, TOP_HEIGHT);
	{
		const char* keys[6];
		const char* labels[6];
		int hn = 0;
		// 決定(A)と戻る(B)は見ればわかるので出さない
		if (!g_course_mode) { keys[hn] = "Y"; labels[hn++] = tr(TEXT_SEARCH); }
		if (!g_course_mode) { keys[hn] = "L/R"; labels[hn++] = tr(TEXT_HINT_SKIP); }
		if (g_query.empty()) { keys[hn] = "SELECT"; labels[hn++] = tr(TEXT_HINT_CLOSE); }
		keys[hn] = "START"; labels[hn++] = tr(TEXT_HINT_EXIT);
		ui_hints(8, TOP_HEIGHT - 17, keys, labels, hn, TOP_WIDTH - 16);
	}

	// 一時メッセージ
	if (!g_toast.empty() && sys_time() < g_toast_until) {
		float tw, th;
		text_size(g_toast.c_str(), 0.48f, &tw, &th);
		if (tw > TOP_WIDTH - 60) tw = TOP_WIDTH - 60;
		draw_round_rect(TOP_WIDTH / 2 - tw / 2 - 14, 100, tw + 28, 28, 14, 0x000000, 0.8f);
		draw_text_fit(TOP_WIDTH / 2, 106, 0.48f, UI_TEXT, g_toast.c_str(), TOP_WIDTH - 60, ALIGN_CENTER);
	}
}

int select_update(u32 kDown, u32 kRepeat, int* song_id, int* course) {

	// 下画面の設定で言語が変わったら、曲名とジャンル名をその言語のものに入れ替える
	static int s_lang = -1;
	if (s_lang != g_opt.lang) {
		if (s_lang >= 0) select_relocalize();
		s_lang = g_opt.lang;
	}

	if (g_songs.empty()) {
		ui_background(TOP_WIDTH, TOP_HEIGHT);
		ui_header(TOP_WIDTH, "TJAPlayer for 3DS 2", NULL);
		draw_round_rect(30, 50, TOP_WIDTH - 60, 140, 12, UI_PANEL);
		draw_text(TOP_WIDTH / 2, 70, 0.5f, UI_TEXT, tr(TEXT_WARNING_NO_SONGS), ALIGN_CENTER);
		ui_footer_begin(TOP_WIDTH, TOP_HEIGHT);
		ui_hint(8, TOP_HEIGHT - 17, "START", tr(TEXT_HINT_EXIT));
		if (kDown & KEY_START) return SELRESULT_EXIT;
		return SELRESULT_NONE;
	}

	std::vector<Row> nav;
	build_nav_rows(nav);
	int n = (int)nav.size();
	if (g_cursor >= n) g_cursor = n - 1;
	if (g_cursor < 0) g_cursor = 0;

	std::vector<int> courses;
	if (nav[g_cursor].kind == ROW_SONG) available_courses(g_songs[nav[g_cursor].id], courses);
	if (courses.empty()) g_course_mode = false;
	if (g_course_cursor >= (int)courses.size()) g_course_cursor = 0;

	// ---- 入力
	int result = SELRESULT_NONE;
	if (kDown & KEY_START) return SELRESULT_EXIT;

	if (kRepeat & KEY_UP) {
		if (!g_course_mode) g_cursor = (g_cursor - 1 + n) % n;
		else if (g_course_cursor > 0) g_course_cursor--;
		se_play(SOUND_KATSU);
	}
	else if (kRepeat & KEY_DOWN) {
		if (!g_course_mode) g_cursor = (g_cursor + 1) % n;
		else if (g_course_cursor < (int)courses.size() - 1) g_course_cursor++;
		se_play(SOUND_KATSU);
	}
	else if ((kRepeat & (KEY_LEFT | KEY_L)) && !g_course_mode) {
		// 一番上なら一番下へ回り込む
		if (g_cursor == 0) g_cursor = n - 1;
		else g_cursor = g_cursor - 5 < 0 ? 0 : g_cursor - 5;
		se_play(SOUND_KATSU);
	}
	else if ((kRepeat & (KEY_RIGHT | KEY_R)) && !g_course_mode) {
		// 一番下なら一番上へ回り込む
		if (g_cursor == n - 1) g_cursor = 0;
		else g_cursor = g_cursor + 5 >= n ? n - 1 : g_cursor + 5;
		se_play(SOUND_KATSU);
	}
	else if (kDown & KEY_A) {
		const Row& r = nav[g_cursor];
		if (r.kind == ROW_GENRE) {
			g_genres[r.id].opened = !g_genres[r.id].opened;
			se_play(SOUND_DON);
		}
		else if (!courses.empty()) {
			if (!g_course_mode) {
				g_course_mode = true;
				g_course_cursor = 0;
			}
			else {
				*song_id = r.id;
				*course = courses[g_course_cursor];
				result = SELRESULT_START;
			}
			se_play(SOUND_DON);
		}
	}
	else if ((kDown & KEY_Y) && !g_course_mode) {
		g_search_request = true;
		se_play(SOUND_DON);
	}
	else if ((kDown & KEY_SELECT) && g_query.empty()) {
		// SELECT: カーソルのあるジャンルを閉じて、その見出しへ(曲の上でも見出しの上でも)
		// 閉じているジャンルの見出しの上なら、その親を閉じる(入れ子を1段ずつ戻る)
		const Row& r = nav[g_cursor];
		int g = -1;
		if (r.kind == ROW_GENRE) g = g_genres[r.id].opened ? r.id : g_genres[r.id].parent;
		else if (g_songs[r.id].genre >= 0) g = g_songs[r.id].genre;
		if (g >= 0) {
			g_course_mode = false;
			g_course_cursor = 0;
			g_genres[g].opened = false;
			build_nav_rows(nav);
			for (int i = 0; i < (int)nav.size(); i++) if (nav[i].kind == ROW_GENRE && nav[i].id == g) g_cursor = i;
			se_play(SOUND_KATSU);
		}
	}
	else if (kDown & KEY_B) {
		if (g_course_mode) {
			g_course_mode = false;
			g_course_cursor = 0;
		}
		else if (!g_query.empty()) {
			// 検索解除。選んでいた曲の位置に戻る(ジャンルは開く)
			int sid = nav[g_cursor].id;
			g_query.clear();
			g_matches.clear();
			open_genre_chain(g_songs[sid].genre);
			build_nav_rows(nav);
			for (int i = 0; i < (int)nav.size(); i++) if (nav[i].kind == ROW_SONG && nav[i].id == sid) g_cursor = i;
		}
		else if ((nav[g_cursor].kind == ROW_SONG && g_songs[nav[g_cursor].id].genre >= 0) ||
			(nav[g_cursor].kind == ROW_GENRE && g_genres[nav[g_cursor].id].parent >= 0)) {
			// ジャンル内で B → ジャンルを閉じて見出しへ(入れ子のジャンルの見出しの上なら親を閉じる)
			int g = nav[g_cursor].kind == ROW_SONG ? g_songs[nav[g_cursor].id].genre : g_genres[nav[g_cursor].id].parent;
			g_genres[g].opened = false;
			build_nav_rows(nav);
			for (int i = 0; i < (int)nav.size(); i++) if (nav[i].kind == ROW_GENRE && nav[i].id == g) g_cursor = i;
		}
		se_play(SOUND_KATSU);
	}

	// 入力で行構成が変わった可能性があるので作り直す
	build_nav_rows(nav);
	n = (int)nav.size();
	if (g_cursor >= n) g_cursor = n - 1;
	courses.clear();
	if (nav[g_cursor].kind == ROW_SONG) available_courses(g_songs[nav[g_cursor].id], courses);

	if (result == SELRESULT_NONE) preview_update(nav[g_cursor].kind == ROW_SONG ? nav[g_cursor].id : -1);

	// ---- 描画
	draw_select_screen(nav, courses);
	return result;
}

// 選曲画面で毎フレーム呼ぶ。裏の確認が終わって変化があれば一覧を入れ替える(検索中・コース選択中は待つ)
bool select_bg_poll() {

	if (g_bg_thread == NULL || !g_bg_done) return false;
	if (g_bg_changed && (!g_query.empty() || g_course_mode)) return false;	// 検索中・コース選択中は待つ
	bg_join();
#ifdef TJA_SCANLOG
	{ extern int g_music_underruns; SCANLOG_MSG("underruns=%d", g_music_underruns); }
#endif
	SCANLOG_MSG("bg_poll done changed=%d new_songs=%d new_genres=%d", (int)g_bg_changed, (int)g_bg_songs.size(), (int)g_bg_genres.size());
	if (!g_bg_changed) {
		std::vector<SongEntry>().swap(g_bg_songs);
		std::vector<Genre>().swap(g_bg_genres);
		return false;
	}
	// カーソルの曲と開いていたジャンルを覚えて入れ替える
	std::string key = select_current_key();
	// カーソルの曲が消えていた時は、その曲の入っていたジャンルの見出しへ
	std::string fallback;
	{
		std::vector<Row> nav;
		build_nav_rows(nav);
		if (g_cursor >= 0 && g_cursor < (int)nav.size() && nav[g_cursor].kind == ROW_SONG && g_songs[nav[g_cursor].id].genre >= 0)
			fallback = "genre:" + g_genres[g_songs[nav[g_cursor].id].genre].path;
	}
	std::vector<std::string> opened;
	for (size_t i = 0; i < g_genres.size(); i++) if (g_genres[i].opened) opened.push_back(g_genres[i].path);
	select_preview_stop();
	score_stop_loader();
	g_songs.swap(g_bg_songs);
	g_genres.swap(g_bg_genres);
	std::vector<SongEntry>().swap(g_bg_songs);
	std::vector<Genre>().swap(g_bg_genres);
	finish_list();
	for (size_t i = 0; i < g_genres.size(); i++)
		for (size_t k = 0; k < opened.size(); k++) if (g_genres[i].path == opened[k]) g_genres[i].opened = true;
	select_restore(key);
	if (select_current_key() != key && !fallback.empty()) select_restore(fallback);
	g_scroll_init = false;
	score_start_loader();
	g_list_updated_until = sys_time() + 3.0;
	SCANLOG_MSG("swap applied songs=%d genres=%d key_before=%s key_after=%s", (int)g_songs.size(), (int)g_genres.size(), key.c_str(), select_current_key().c_str());
	return true;
}
