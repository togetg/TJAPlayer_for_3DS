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
#include <unordered_map>
#include <unordered_set>
#include <map>
#include <jansson.h>

// 上画面の見出し: タイトルの右にバージョン。裏での曲リストの確認の表示は、その右に収める
#define STATUS_X 256.0f
#define STATUS_W 116.0f
static void draw_title_version() {
	char v[32];
	float tw, th;
	text_size(APP_NAME, 0.5f, &tw, &th);
	snprintf(v, sizeof(v), "ver%s", VERSION);
	draw_text(25 + tw + 6, 7, 0.38f, UI_TEXT_DIM, v);
}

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
static bool g_order_dirty = true;	// 曲や曲名が変わったので、並べ替えをやり直す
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
		json_t* root = json_parse_safe(text);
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

// 言語別の曲名(OpenTaiko の TITLEJA など)は全部の言語のものを入れておくので、言語が変わっても使える
#define CACHE_MAGIC_BASE "TJAP3DS-CACHE 14"	// 14: 最後の行に中身の確認の値を付ける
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

// 中身の確認の値(FNV-1a)。書き換えられた・途中で切れたキャッシュを使わないため(使うと、違う曲名などがずっと残る)
static uint32_t cache_sum(const char* p, size_t n, uint32_t h = 2166136261u) {
	for (size_t i = 0; i < n; i++) h = (h ^ (unsigned char)p[i]) * 16777619u;
	return h;
}
#ifdef TJA_FUZZ
bool g_fuzz_ignore_sum = false;
#endif

// 最後の行("E\t" + 16 進 8 桁)が、それより前の中身と合うか
static bool cache_valid(const std::string& raw) {
#ifdef TJA_FUZZ
	if (g_fuzz_ignore_sum) return true;
#endif
	const size_t LEN = 11;		// "E\t" + 8 桁 + "\n"
	if (raw.size() < LEN || raw.compare(raw.size() - LEN, 2, "E\t") != 0) return false;
	char b[16];
	snprintf(b, sizeof(b), "%08lx\n", (unsigned long)cache_sum(raw.data(), raw.size() - LEN));
	return raw.compare(raw.size() - LEN + 2, 9, b) == 0;
}

static void cache_load(const std::string& root) {

	g_cache.clear();
	g_cache_list.clear();
	g_cache_genres.clear();
	g_cache_root.clear();
	std::string raw;
	if (!read_whole_file(CACHE_FILE, raw, 8 * 1024 * 1024) || !cache_valid(raw)) return;	// 作り直す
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
	uint32_t sum = cache_sum(NULL, 0);
	auto put = [&](const std::string& l) {	// 1 行書く
		const std::string t = l + "\n";
		sum = cache_sum(t.data(), t.size(), sum);
		return fwrite(t.data(), 1, t.size(), fp) == t.size();
	};
	const std::string T = "\t";
	bool ok = put(CACHE_MAGIC) && put(root);
	SCANLOG_MSG("cache_save magic=%s lang=%d", CACHE_MAGIC.c_str(), (int)g_opt.lang);
	for (size_t i = 0; i < root_items.size() && ok; i++) ok = put("R\t" + cache_field(root_items[i]));
	for (size_t i = 0; i < genres.size() && ok; i++) {
		const Genre& g = genres[i];
		ok = put("G\t" + cache_field(g.path) + T + cache_field(g.name) + T + std::to_string(g.color) + T + std::to_string(g.font_color) + T + std::to_string(g.parent) +
			T + cache_field(g.name_base) + T + cache_field(g.name_loc));
	}
	for (size_t i = 0; i < entries.size() && ok; i++) {
		const SongEntry& s = entries[i].song;
		int mask = 0;
		for (int c = 0; c < COURSE_NUM; c++) if (s.course[c]) mask |= 1 << c;
		if (s.sub_hide) mask |= 1 << 15;	// 15 ビット目: 副題は演奏の画面で出さない
		char demo[352];		// double は %.3f で 300 桁を超えることがある
		snprintf(demo, sizeof(demo), "%.3f", s.demostart);
		std::string l = std::to_string(entries[i].size) + T + cache_field(s.dir) + T + cache_field(s.file) + T + cache_field(s.title_base) + T +
			cache_field(s.subtitle_base) + T + cache_field(s.wave) + T + std::to_string(mask) + T + demo;
		for (int c = 0; c < COURSE_NUM; c++) l += T + std::to_string(s.level[c]) + (s.level_icon[c] == 2 ? "+" : s.level_icon[c] == 1 ? "-" : "");
		l += T + cache_field(s.genre_name);
		std::string ds;
		for (int c = 0; c < COURSE_NUM; c++) { if (c) ds += '\x1f'; ds += cache_field(s.designer[c]); }
		ok = put(l + T + cache_field(s.uid) + T + cache_field(s.maker) + T + ds + T + std::to_string(s.genre) + T + cache_field(s.loc));
	}
	if (ok) ok = fprintf(fp, "E\t%08lx\n", (unsigned long)sum) > 0;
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
		if (entries[i].is_dir) {
			// 効果音・スキンのフォルダに曲は無い(フォルダが多く、確認が長引くので見ない)
			if (depth == 0 && (strcasecmp(name, "theme") == 0 || strcasecmp(name, "theme2") == 0)) continue;
			subdirs.push_back(entries[i].name);
		}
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
	json_t* root = json_parse_safe(raw);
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
	g_order_dirty = true;
	for (size_t i = 0; i < g_songs.size(); i++) song_localize(g_songs[i]);
	for (size_t i = 0; i < g_genres.size(); i++) {
		Genre& g = g_genres[i];
		if (!g.name_base.empty()) g.name = loc_pick(g.name_loc, 'T', g.name_base, false);
	}
}

// 一覧ができた後の仕上げ(タワーの参照先、並べ替え、曲数、成績の入れ物)
// 言語に合わせた曲名と並べ替え(重いので、少しずつ写す一覧は裏のスレッドで済ませておく)
static void prepare_list(std::vector<SongEntry>& songs, std::vector<Genre>& genres) {
	for (size_t i = 0; i < songs.size(); i++) song_localize(songs[i]);
	for (size_t i = 0; i < genres.size(); i++) {
		Genre& g = genres[i];
		if (!g.name_base.empty()) g.name = loc_pick(g.name_loc, 'T', g.name_base, false);
	}
	// ジャンルはフォルダをたどった順に番号が付くので、番号順に並べると入れ子の中の曲は親の後ろにまとまる
	std::stable_sort(songs.begin(), songs.end(), song_genre_less);
}

// prepared: prepare_list を今の言語で済ませてある
static void finish_list(bool prepared = false) {
	if (!prepared) prepare_list(g_songs, g_genres);	// 裏で読んでいる間に言語が変わっていても今の言語に
	g_order_dirty = true;
	resolve_towers();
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
static volatile bool g_bg_hold = false;		// キーボードを開く間は止める(SD の読み込みとぶつかると、開くまでに数秒かかる)
static volatile bool g_bg_waiting = false;	// 裏の確認が止まって待っている
void select_bg_hold(bool hold) { g_bg_hold = hold; }

static volatile int g_bg_count = 0;		// 裏の確認が済んだ曲数(画面に出す)

// ---- 初めての起動(キャッシュが無い)・曲フォルダが変わった時: 読み込みを待たずに選曲画面を出し、
// 見つかった曲を数秒ごとに選曲画面へ写す(曲が少しずつ増えていく)
#define SNAP_INTERVAL 2.0
static bool g_bg_incremental = false;		// 少しずつ写している最中
static volatile bool g_snap_ready = false;	// 写す一覧ができた(メインが受け取るまで裏は触らない)
static std::vector<SongEntry> g_snap_songs;
static std::vector<Genre> g_snap_genres;
static double g_snap_t = -1;				// 最後に一覧を作った時刻(裏のスレッドだけが使う)
static int g_snap_lang = -1;				// 写しを用意した時の言語
static std::string g_restore_pending;		// 見つかったらカーソルを合わせる曲(前回選んでいた曲)
static std::string g_snap_key;				// 最後に写した後のカーソル(これと違えば、自分で動かしたとみなす)

static bool bg_progress(int songs) {
	g_bg_count = songs;
	if (g_bg_incremental && !g_snap_ready && songs > 0) {
		double now = sys_time();
		if (g_snap_t < 0 || now - g_snap_t >= SNAP_INTERVAL) {
			g_snap_songs = *S;		// 裏のスレッドが作っている途中の一覧の写し
			g_snap_genres = *G;
			g_snap_lang = g_opt.lang;
			prepare_list(g_snap_songs, g_snap_genres);
			SCANLOG_MSG("snapshot copy songs=%d %.1fms", songs, (sys_time() - now) * 1000);
			g_snap_t = now;
			__sync_synchronize();
			g_snap_ready = true;
		}
	}
	return !g_bg_quit;
}

bool select_bg_incremental() { return g_bg_incremental; }
std::string select_pending_key() { return g_restore_pending; }

// 曲を開いている間は止め、流している間は先読みが埋まるのを待ってから少し間をあけて読む
static bool bg_yield() {

	while (!g_bg_quit && (score_loader_hold_level() >= 2 || g_bg_paused || g_bg_hold)) { g_bg_waiting = true; svcSleepThread(10 * 1000 * 1000LL); }
	g_bg_waiting = false;
	if (music_is_open()) {
		for (int i = 0; i < 50 && !g_bg_quit && !music_buffers_full(); i++) svcSleepThread(4 * 1000 * 1000LL);
		svcSleepThread(15 * 1000 * 1000LL);
	}
	return !g_bg_quit;
}

static int g_bg_lang = -1;		// 裏で一覧を用意した時の言語

static void bg_thread(void*) {
	g_scan_yield = bg_yield;
	g_bg_changed = scan_all(g_root_dir, bg_progress);
	g_scan_yield = NULL;
	// 入れ替える一覧は、曲名の言語と並べ替えをここで済ませておく(選曲画面を止めない)
	if (g_bg_changed || g_bg_incremental) {
		g_bg_lang = g_opt.lang;
		prepare_list(*S, *G);
	}
	__sync_synchronize();
	g_bg_done = true;
}

void select_bg_verify_start();

void select_bg_start_initial(const std::string& restore_key) {

	if (g_bg_thread != NULL) return;
	g_root_dir = TJA_ROOT_DIR;
	g_songs.clear();
	g_genres.clear();
	finish_list();
	score_enable_loader(false);		// 一覧が入れ替わり続ける間は成績を読まない(読み終わってからまとめて読む)
	g_bg_incremental = true;
	g_snap_ready = false;
	g_snap_t = -1;
	g_restore_pending = restore_key;
	g_snap_key.clear();
	select_bg_verify_start();
	if (g_bg_thread == NULL) {		// スレッドが作れなければ、その場で全部読む
		g_bg_incremental = false;
		score_enable_loader(true);
		select_scan(NULL);
	}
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
	g_snap_ready = false;
	std::vector<SongEntry>().swap(g_snap_songs);
	std::vector<Genre>().swap(g_snap_genres);
}

bool select_bg_busy() {
	return g_bg_thread != NULL;
}


// ---------------------------------------------------------------- 選曲画面

enum ROW_KND { ROW_GENRE, ROW_SONG, ROW_COURSE, ROW_RANDOM, ROW_FAV };
// ROW_FAV: お気に入りの見出し(開くと、その下にお気に入りの曲を fav = 1 の ROW_SONG で並べる)
// ROW_RANDOM(おまかせ、OpenTaiko と同じ)の id: ジャンルの番号(そのジャンルと中の入れ子から)、-1 = すべての曲、-2 = 検索で見つかった曲

struct Row {
	int kind;
	int id;			// genre id / song id / course
	int fav;		// お気に入りの見出しの下に並べた曲(同じ曲が元のジャンルにもある)
};
#define FAV_COLOR 0xE8507E	// お気に入りの見出しとハートの色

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

// ---- お気に入り(OpenTaiko と同じく一覧の一番上にまとめる。X で入れる・外す)
#define FAV_FILE TJA_ROOT_DIR "/TJAPlayerfor3ds2_favorites.txt"	// 1 行に 1 曲(譜面のパス)
static std::vector<std::string> g_fav_keys;	// 入れた順
static bool g_fav_loaded = false;
static std::vector<int> g_fav_ids;			// 今の一覧での曲の番号(一覧に無い曲は飛ばす)
static std::vector<char> g_is_fav;
static bool g_fav_dirty = true;
static bool g_fav_open = false;

static std::string song_key(int i) { return path_join(g_songs[i].dir, g_songs[i].file); }

static void fav_load() {
	if (g_fav_loaded) return;
	g_fav_loaded = true;
	std::string raw;
	if (!read_whole_file(FAV_FILE, raw, 1024 * 1024)) {
		if (file_exists(FAV_FILE)) keep_backup(FAV_FILE);	// 大きすぎるなど。次に保存する時に上書きしてなくさない
		return;
	}
	if (raw.compare(0, 3, "\xEF\xBB\xBF") == 0) raw.erase(0, 3);	// メモ帳などで保存した時の BOM
	std::unordered_set<std::string> seen;
	size_t a = 0;
	while (a < raw.size()) {
		size_t b = raw.find('\n', a);
		if (b == std::string::npos) b = raw.size();
		std::string l = raw.substr(a, b - a);
		l = trim(l.substr(0, l.find('\0')));
		if (!is_valid_utf8(l.data(), l.size())) l = decode_text(l);	// Shift_JIS で保存した時
		if (!l.empty() && seen.insert(l).second) g_fav_keys.push_back(l);
		a = b + 1;
	}
}

static void fav_save() {
	std::string tmp = std::string(FAV_FILE) + ".tmp";
	FILE* f = fopen(tmp.c_str(), "w");
	if (!f) return;
	bool ok = true;
	for (const std::string& k : g_fav_keys) if (fprintf(f, "%s\n", k.c_str()) < 0) ok = false;
	if (fclose(f) != 0) ok = false;
	if (!ok) { remove(tmp.c_str()); return; }	// SD の空きが無いなど。前のファイルを残す
	remove(FAV_FILE);
	rename(tmp.c_str(), FAV_FILE);
}

static int g_sort = -1;				// 今の一覧の並べ替え(SORT_KND。-1 = まだ作っていない)
static std::vector<int> g_order;	// 一覧に並べる順の曲の番号
static std::vector<int> g_rank;		// 曲の番号 → ジャンルに関係なく並べた時の順番
static std::vector<int> g_matches;	// 検索に一致した曲
static bool rank_less(int a, int b) { return g_rank[a] < g_rank[b]; }
static int main_course(const SongEntry& s);
static void order_refresh();

static void fav_refresh() {
	fav_load();
	order_refresh();
	if (!g_fav_dirty && g_is_fav.size() == g_songs.size()) return;
	g_fav_dirty = false;
	g_fav_ids.clear();
	g_is_fav.assign(g_songs.size(), 0);
	if (g_fav_keys.empty()) return;
	std::unordered_map<std::string, int> idx;
	for (int i = 0; i < (int)g_songs.size(); i++) idx[song_key(i)] = i;
	for (const std::string& k : g_fav_keys) {
		auto it = idx.find(k);
		if (it == idx.end() || g_is_fav[it->second]) continue;
		g_fav_ids.push_back(it->second);
		g_is_fav[it->second] = 1;
	}
	if (g_sort != SORT_FOLDER) std::sort(g_fav_ids.begin(), g_fav_ids.end(), rank_less);	// 並べ替えていなければ、入れた順
}

static bool is_fav(int id) { fav_refresh(); return id >= 0 && id < (int)g_is_fav.size() && g_is_fav[id]; }

// 入れたら true、外したら false
static bool fav_toggle(int id) {
	fav_refresh();
	std::string k = song_key(id);
	bool now = !is_fav(id);
	if (now) g_fav_keys.push_back(k);
	else g_fav_keys.erase(std::remove(g_fav_keys.begin(), g_fav_keys.end(), k), g_fav_keys.end());
	g_fav_dirty = true;
	fav_save();
	return now;
}

#ifdef TJA_FUZZ
void select_fuzz_reset() { g_fav_loaded = false; g_fav_dirty = true; g_fav_keys.clear(); g_query.clear(); g_matches.clear(); g_sort = -1; }
#endif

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

// ---- 並べ替え

// 曲の番号は変えずに、並べる順番だけを作る(曲名などが変わった時と、設定を変えた時だけ)
static void order_refresh() {

	if (g_sort < 0) g_sort = g_opt.song_sort;
	const int n = (int)g_songs.size();
	if (!g_order_dirty && (int)g_order.size() == n) return;
	g_order_dirty = false;
	g_order.resize(n);
	for (int i = 0; i < n; i++) g_order[i] = i;
	if (g_sort == SORT_TITLE || g_sort == SORT_SUBTITLE) {
		std::vector<std::string> key(n);
		for (int i = 0; i < n; i++) {	// 大文字・小文字、カタカナ・ひらがな、全角・半角は区別しない(検索と同じ)
			const std::string t = search_key(g_songs[i].title);
			if (g_sort == SORT_TITLE) key[i] = t;
			else {	// サブタイトルの無い曲は後ろ。同じサブタイトルの中は曲名の順
				const std::string s = search_key(g_songs[i].subtitle);
				key[i] = (s.empty() ? std::string("\xff") : s) + '\x01' + t;
			}
		}
		std::stable_sort(g_order.begin(), g_order.end(), [&](int a, int b) { return key[a] < key[b]; });
	}
	else if (g_sort == SORT_LEVEL_DESC || g_sort == SORT_LEVEL_ASC) {
		std::vector<int> lv(n);
		for (int i = 0; i < n; i++) {	// 一覧の札に出ている難易度の★(10- < 10 < 10+)。段位・タワーは後ろ
			const SongEntry& s = g_songs[i];
			const int c = main_course(s), icon = s.level_icon[c];
			lv[i] = s.level[c] * 3 + (icon == 1 ? 0 : icon == 2 ? 2 : 1);
			if (g_sort == SORT_LEVEL_DESC) lv[i] = -lv[i];
			if (c == COURSE_DAN || c == COURSE_TOWER) lv[i] += 1000000;
		}
		std::stable_sort(g_order.begin(), g_order.end(), [&](int a, int b) { return lv[a] < lv[b]; });
	}
	g_rank.resize(n);
	for (int i = 0; i < n; i++) g_rank[g_order[i]] = i;
	// 一覧はジャンルごと。検索とお気に入りはジャンルに関係なく並べる
	std::stable_sort(g_order.begin(), g_order.end(), [](int a, int b) { return song_genre_less(g_songs[a], g_songs[b]); });
	std::sort(g_matches.begin(), g_matches.end(), rank_less);
	g_fav_dirty = true;
}

// ---- 選曲中の曲再生(プレビュー)
// カーソルが曲の上で少し止まったら、DEMOSTART の位置から流す。最後まで流れたら DEMOSTART に戻ってくり返す

#define PREVIEW_DELAY  0.5		// カーソルが止まってから流し始めるまで(秒)
#define PREVIEW_FADE   0.6		// フェードイン(秒)

// 曲を開く・止める処理(ファイルの読み込みとデコードで時間がかかる)は裏のスレッドで行い、選曲画面の描画を止めない
// メインは「流してほしい曲」を pv_request で渡すだけ。音楽まわりはこのスレッドだけが触る

// 曲リストは裏の読み込みで入れ替わる(曲の番号も変わる)ので、スレッドには番号でなく曲のファイルの場所を渡す
static std::string g_pv_target;		// カーソルのある曲(曲のファイルの場所。"" = なし)
static double g_pv_since = 0;		// カーソルがその曲に来た時刻
struct PreviewReq { std::string path; double demostart; };
static PreviewReq g_pv_req;			// 流してほしい曲(path が空 = 止める)。g_pv_lock で守る
static LightLock g_pv_lock;
static bool g_pv_lock_init = false;
static volatile bool g_pv_quit = false;
static Thread g_pv_thread = NULL;

static void pv_request(const std::string& path, double demostart) {
	if (!g_pv_lock_init) { LightLock_Init(&g_pv_lock); g_pv_lock_init = true; }
	LightLock_Lock(&g_pv_lock);
	g_pv_req.path = path;
	g_pv_req.demostart = demostart;
	LightLock_Unlock(&g_pv_lock);
}

// 選曲画面では遅れは気にならないので大きめ(途切れにくい)。裏で曲リストを確かめている間はさらに大きく
static int preview_buffer_size() {
	int min = g_bg_thread != NULL && !g_bg_done ? 32768 : 16384;
	return g_opt.buffer_size > min ? g_opt.buffer_size : min;
}

static void preview_thread(void*) {

	std::string cur, failed;
	double started = 0, cur_demo = 0;
	while (!g_pv_quit) {
		LightLock_Lock(&g_pv_lock);
		PreviewReq want = g_pv_req;
		LightLock_Unlock(&g_pv_lock);
		if (want.path != cur) {
			if (!cur.empty()) {
				music_close();
				cur.clear();
				score_loader_hold(0);
			}
			if (!want.path.empty() && want.path != failed) {
				int bs = preview_buffer_size();
				score_loader_hold(2);		// 開いている間は成績の読み込みを止める(SDカードを取り合わない)
				if (music_open(want.path, bs, 0, want.demostart, false) == MUSIC_OK) {
					music_set_speed((float)g_opt.song_speed);	// 試聴も「曲のはやさ」で流す
					music_start();
					SCANLOG_MSG("pv open %s", want.path.c_str());
					cur = want.path;
					cur_demo = want.demostart;
					started = sys_time();
				}
				else failed = want.path;	// 同じ曲でくり返し試さない
				score_loader_hold(!cur.empty() ? 1 : 0);
			}
		}
		else if (!cur.empty() && music_is_finished()) {	// 最後まで流れたら DEMOSTART からくり返す
			int bs = preview_buffer_size();
			score_loader_hold(2);
			if (music_open(cur, bs, 0, cur_demo, false) == MUSIC_OK) {
				music_set_speed((float)g_opt.song_speed);
				music_start();
				started = sys_time();
			}
			else cur.clear();
			score_loader_hold(!cur.empty() ? 1 : 0);
		}
		if (!cur.empty()) {
			double f = (sys_time() - started) / PREVIEW_FADE;
			music_set_volume(f >= 1 ? 1.0f : (float)(f > 0 ? f : 0));
		}
		if (want.path.empty() && !failed.empty()) failed.clear();
		svcSleepThread(10 * 1000 * 1000LL);
	}
	if (!cur.empty()) music_close();
	score_loader_hold(0);
}

// 裏のスレッドを止めて、曲も必ず閉じる(演奏を始める前・キーボードを開く前・終了時)
void select_preview_stop() {
	pv_request(std::string(), 0);
	g_pv_target.clear();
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
		pv_request(std::string(), 0);
		g_pv_target.clear();
		return;
	}
	if (g_pv_thread == NULL) {
		g_pv_quit = false;
		pv_request(std::string(), 0);
		s32 prio = 0x30;
		svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
		g_pv_thread = threadCreate(preview_thread, NULL, 32 * 1024, prio + 1 < 0x3F ? prio + 1 : 0x3F, -2, false);
		if (g_pv_thread == NULL) return;
	}
	// 曲のファイルの場所で見分ける(裏の読み込みで曲リストが入れ替わっても、同じ曲なら流し続ける)
	std::string target;
	double demo = 0;
	if (song_id >= 0 && song_id < (int)g_songs.size() && !g_songs[song_id].wave.empty()) {
		target = path_join(g_songs[song_id].dir, g_songs[song_id].wave);
		demo = g_songs[song_id].demostart;
	}
	if (target != g_pv_target) {
		g_pv_target = target;
		g_pv_since = now;
		pv_request(std::string(), 0);	// 動かしている間は止める
	}
	if (!g_pv_target.empty() && now - g_pv_since >= PREVIEW_DELAY) pv_request(g_pv_target, demo);
}

bool select_bg_idle() { return g_bg_thread == NULL || g_bg_done || g_bg_waiting; }
bool select_search_pending() { return g_search_request; }
void select_request_search() { g_search_request = true; }
void select_toast(const std::string& msg, double sec) { g_toast = msg; g_toast_until = sys_time() + sec; }
const char* select_query() { return g_query.c_str(); }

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
	swkbdSetFeatures(&swkbd, SWKBD_PREDICTIVE_INPUT);	// 変換の候補を出す(日本の本体では、これが無いと漢字を入力できない)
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
	order_refresh();
	std::sort(g_matches.begin(), g_matches.end(), rank_less);
	g_cursor = 0;
	g_course_mode = false;
	g_course_cursor = 0;
	g_scroll_init = false;
	return true;
}

// カーソルで移動できる行(ジャンル見出しと曲)
static void build_nav_rows(std::vector<Row>& rows) {

	rows.clear();
	order_refresh();
	if (!g_query.empty()) {		// 検索中は一致した曲だけを並べる
		for (size_t i = 0; i < g_matches.size(); i++) {
			Row r = { ROW_SONG, g_matches[i] };
			rows.push_back(r);
		}
		if (!g_matches.empty()) { Row r = { ROW_RANDOM, -2 }; rows.push_back(r); }
		return;
	}
	// お気に入り(一番上。開くとお気に入りの曲と、そのおまかせ)
	fav_refresh();
	if (!g_fav_ids.empty()) {
		Row h = { ROW_FAV, -1, 0 };
		rows.push_back(h);
		if (g_fav_open) {
			for (int id : g_fav_ids) { Row r = { ROW_SONG, id, 1 }; rows.push_back(r); }
			Row r = { ROW_RANDOM, -3, 1 };
			rows.push_back(r);
		}
	}
	// 入れ子のジャンルは、親がすべて開いている時だけ見出しを出す
	std::vector<char> shown(g_genres.size(), 0);
	int prev_genre = -2;
	bool song_visible = true;
	for (int i : g_order) {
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
			Row r = { ROW_SONG, i };
			rows.push_back(r);
		}
	}
	// おまかせ(OpenTaiko と同じく、開いているジャンルの終わりと一覧の一番下)
	// ジャンルの終わり = そのジャンル(入れ子を含む)の最後の行の次
	std::vector<int> last(g_genres.size(), -1);
	for (int i = 0; i < (int)rows.size(); i++) {
		if (rows[i].kind == ROW_FAV || rows[i].kind == ROW_RANDOM || rows[i].fav) continue;	// お気に入りの所
		int g = rows[i].kind == ROW_GENRE ? g_genres[rows[i].id].parent : g_songs[rows[i].id].genre;
		if (rows[i].kind == ROW_GENRE) last[rows[i].id] = i;
		for (; g >= 0; g = g_genres[g].parent) last[g] = i;
	}
	std::vector<std::pair<int, int> > ins;	// (入れる位置, ジャンル)
	for (int g = 0; g < (int)g_genres.size(); g++) if (shown[g] && g_genres[g].opened && last[g] >= 0) ins.push_back(std::make_pair(last[g] + 1, g));
	// 後ろから入れる。同じ位置なら、外のジャンルを先に入れて内側のおまかせが前に来るようにする
	std::sort(ins.begin(), ins.end(), [](const std::pair<int, int>& a, const std::pair<int, int>& b) {
		if (a.first != b.first) return a.first > b.first;
		return g_genres[a.second].depth < g_genres[b.second].depth;
	});
	for (size_t k = 0; k < ins.size(); k++) { Row r = { ROW_RANDOM, ins[k].second }; rows.insert(rows.begin() + ins[k].first, r); }
	if (!g_songs.empty()) { Row r = { ROW_RANDOM, -1 }; rows.push_back(r); }
}

// おまかせ: その行の範囲から 1 曲選ぶ(無ければ -1)
static int pick_random_song(int id) {
	std::vector<int> pool;
	if (id == -2) pool = g_matches;
	else if (id == -3) { fav_refresh(); pool = g_fav_ids; }
	else {
		for (int i = 0; i < (int)g_songs.size(); i++) {
			if (id == -1) { pool.push_back(i); continue; }
			for (int g = g_songs[i].genre; g >= 0; g = g_genres[g].parent) if (g == id) { pool.push_back(i); break; }
		}
	}
	// 段位道場だけの曲などコースの無い曲は外す
	std::vector<int> ok;
	for (int s : pool) for (int c = 0; c < COURSE_NUM; c++) if (g_songs[s].course[c]) { ok.push_back(s); break; }
	if (ok.empty()) return -1;
	static bool seeded = false;
	if (!seeded) { srand((unsigned)(sys_time() * 1000)); seeded = true; }	// 起動ごとに違う曲になるように
	return ok[rand() % ok.size()];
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
	if (r.kind == ROW_FAV) return "fav:";
	if (r.kind == ROW_SONG) return (r.fav ? "fav:" : "") + song_key(r.id);
	if (r.kind == ROW_RANDOM) return r.id >= 0 ? "random:" + g_genres[r.id].path : r.id == -1 ? "random:" : r.id == -3 ? "random:fav" : std::string();
	return "genre:" + g_genres[r.id].path;
}

void select_restore(const std::string& key) {

	if (key.empty() || g_songs.empty()) return;
	if (key.compare(0, 4, "fav:") == 0 || key == "random:fav") {	// お気に入りの所(見出し・曲・おまかせ)
		std::string k = key == "random:fav" ? std::string() : key.substr(4);
		int kind = key == "random:fav" ? ROW_RANDOM : k.empty() ? ROW_FAV : ROW_SONG, id = key == "random:fav" ? -3 : -1;
		if (kind == ROW_SONG) {
			for (int i = 0; i < (int)g_songs.size(); i++) if (song_key(i) == k) { id = i; break; }
			if (id < 0 || !is_fav(id)) return;
		}
		if (kind != ROW_FAV) g_fav_open = true;
		std::vector<Row> nav;
		build_nav_rows(nav);
		for (int i = 0; i < (int)nav.size(); i++) {
			if (nav[i].kind == kind && nav[i].id == id && (kind == ROW_FAV || nav[i].fav)) { g_cursor = i; g_scroll_init = false; break; }
		}
		return;
	}
	bool genre = key.compare(0, 6, "genre:") == 0;
	bool rnd = key.compare(0, 7, "random:") == 0;
	int kind = genre ? ROW_GENRE : rnd ? ROW_RANDOM : ROW_SONG, id = -1;
	if (rnd) {
		if (key.size() == 7) id = -1;
		else {
			for (size_t i = 0; i < g_genres.size(); i++) if ("random:" + g_genres[i].path == key) id = (int)i;
			if (id < 0) return;
			open_genre_chain(id);
		}
	}
	else if (genre) {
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
	if (id < 0 && !(rnd && id == -1)) return;		// 消された曲なら先頭のまま
	std::vector<Row> nav;
	build_nav_rows(nav);
	for (int i = 0; i < (int)nav.size(); i++) {
		if (nav[i].kind == kind && nav[i].id == id && !nav[i].fav) {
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
#define LIST_BOTTOM  (g_opt.disp_key_guide ? TOP_HEIGHT - 22.0f : (float)TOP_HEIGHT)	// 操作ガイドを消した時は、その分まで一覧を広げる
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

	if (r.kind == ROW_GENRE || r.kind == ROW_RANDOM || r.kind == ROW_FAV || !selected) return ROW_H;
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

	// 幅をそろえ、★の位置が行ごとに変わらないようにする(2 桁や +・- があってもそろう)
	char buf[16];
	snprintf(buf, sizeof(buf), "%d%s", level, ui_level_suffix(icon));
	float w, h, mw;
	text_size(buf, 0.42f, &w, &h);
	text_size("10+", 0.42f, &mw, &h);
	float bw = (w > mw ? w : mw) + 26;
	draw_round_rect_aa(right - bw - 1.5f, y - 1.5f, bw + 3, 19, 9.5f, 0x000000, 0.45f);	// 曲名に重なっても見えるよう縁取り
	draw_round_rect_aa(right - bw, y, bw, 16, 8, ui_course_color(course));
	ui_star_number_fixed(right - 8, y + 1.5f, 0.42f, UI_TEXT, level, icon);
	return bw;
}

static void level_bar(float x, float y, int course, int level) {

	int col = ui_course_color(course);
	// 小さい角丸の四角は、ドットの境目からずれると角の欠け方が上下で変わって見えるので、ドットにそろえる
	x = floorf(x + 0.5f);
	y = floorf(y + 0.5f);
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
		else if (r.kind == ROW_FAV) {	// お気に入りの見出し
			float gx = CARD_X, gw = CARD_W;
			if (sel) draw_round_rect(gx - 2, y - 2, gw + 4, h + 4, 9, UI_GOLD);
			draw_round_rect(gx, y, gw, h, 7, FAV_COLOR);
			draw_rect(gx + 6, y + 4, gw - 12, 1, 0xFFFFFF, 0.25f);
			if (g_fav_open) ui_tri_down(gx + 11, y + 9, 9, 0xFFFFFF);
			else ui_tri_right(gx + 12, y + 7.5f, 9, 0xFFFFFF);
			ui_heart(gx + 34, y + 12, 6, 0xFFFFFF);
			draw_text_fit(gx + 46, y + 4, 0.52f, 0xFFFFFF, tr(TEXT_FAVORITES), gw - 120);
			snprintf(buf, sizeof(buf), "%d %s", (int)g_fav_ids.size(), tr(TEXT_SONGS_FOUND));
			draw_text(gx + gw - 10, y + 5, 0.42f, 0xFFFFFF, buf, ALIGN_RIGHT);
		}
		else if (r.kind == ROW_RANDOM) {	// おまかせ
			int depth = r.id >= 0 ? g_genres[r.id].depth : r.id == -3 ? 0 : -1;
			float x = CARD_X + (depth >= 0 ? 12 + GENRE_INDENT * depth : 0);
			float w = CARD_W - (x - CARD_X);
			int gcol = r.id >= 0 ? g_genres[r.id].color : r.id == -3 ? FAV_COLOR : UI_ACCENT2;
			if (sel) draw_round_rect(x - 2, y - 2, w + 4, h + 4, 9, UI_GOLD);
			draw_round_rect(x, y, w, h, 7, UI_PANEL);
			draw_round_rect(x + 4, y + 5, 4, h - 10, 2, gcol);
			draw_circle(x + 22, y + h / 2, 8, gcol);	// ? の札
			draw_text(x + 22, y + h / 2 - 7.5f, 0.5f, 0xFFFFFF, "?", ALIGN_CENTER);
			const char* where = r.id >= 0 ? g_genres[r.id].name.c_str() : r.id == -2 ? g_query.c_str() : r.id == -3 ? tr(TEXT_FAVORITES) : tr(TEXT_ALL_SONGS);
			std::string label = std::string(tr(TEXT_OMAKASE)) + " (" + where + ")";	// 長いジャンル名でも文字の途中で切らない
			draw_text_fit(x + 36, y + 4, 0.48f, sel ? UI_GOLD : UI_TEXT, label.c_str(), w - 44);
		}
		else {
			const SongEntry& s = g_songs[r.id];
			float x = CARD_X + (r.fav ? 12 : s.genre >= 0 ? 12 + GENRE_INDENT * g_genres[s.genre].depth : 0);
			float w = CARD_W - (x - CARD_X);
			int gcol = r.fav ? FAV_COLOR : s.genre >= 0 ? g_genres[s.genre].color : UI_ACCENT2;
			const bool fav = is_fav(r.id);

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
				float mw;
				text_size("10+", 0.42f, &mw, &lh);	// 難易度の札は幅がそろえてある(level_badge)
				if (lw < mw) lw = mw;
				float cut = x + w - 8 - (lw + 26) - (sc && sc->crown[mc] ? 22 : 3);
				if (fav) { cut -= 14; ui_heart(cut + 7, y + 12, 4.5f, FAV_COLOR); }	// お気に入りの印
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
				if (fav) ui_heart(x + w - 14, y + 13, 5, FAV_COLOR);
				draw_text_fit(x + 14, y + 5, 0.58f, UI_TEXT, s.title.c_str(), w - (fav ? 40 : 24), ALIGN_LEFT, TITLE_MIN_SCALE);
				float cy = y + 30;
				if (has_subtitle(s)) {
					draw_text_fit(x + 14, y + 25, 0.4f, UI_TEXT_SUB, s.subtitle.c_str(), w - 24);
					cy += 12;
				}
				if (has_credit(s)) {	// 譜面の作者(コースを選んでいる時はそのコースの)
					int cc = g_course_mode && g_course_cursor < (int)courses.size() ? courses[g_course_cursor] : main_course(s);
					const std::string& cr = song_credit(s, cc);
					if (!cr.empty()) draw_text_fit(x + 14, cy - 5, 0.38f, UI_TEXT_SUB, cr.c_str(), w - 24);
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
					ui_star_number_fixed(x + w - 5, cy + 3, 0.45f, csel ? UI_GOLD : UI_TEXT, s.level[co], s.level_icon[co]);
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
		ui_header(TOP_WIDTH, NULL, buf);
		draw_title_version();
		if (select_bg_busy()) {		// 裏で曲フォルダを確認している間(追加・変更が見つかったら「更新中」)
			bool upd = g_cache_miss > 0 || (g_bg_done && g_bg_changed);
			char st[96];
			int label = g_bg_incremental && !g_list_outdated ? TEXT_LOADING : upd ? TEXT_LIST_UPDATING : TEXT_LIST_CHECKING;	// 初めての読み込みは「読み込み中」
			snprintf(st, sizeof(st), "%s %d", tr(label), (int)g_bg_count);
			draw_text_fit(STATUS_X, 6, 0.4f, upd ? UI_GOLD : UI_TEXT_SUB, st, STATUS_W, ALIGN_CENTER);
		}
		else if (sys_time() < g_list_updated_until) {	// 更新が終わった直後(右の曲数と重ならない幅に収める)
			draw_text_fit(STATUS_X, 6, 0.4f, UI_GOLD, tr(TEXT_LIST_UPDATED), STATUS_W, ALIGN_CENTER);
		}
		else if (g_sort > SORT_FOLDER) draw_text_fit(STATUS_X, 6, 0.4f, UI_TEXT_SUB, tr(TEXT_SORT_FOLDER + g_sort), STATUS_W, ALIGN_CENTER);	// 今の並べ替え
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
	if (g_opt.disp_key_guide) {	// 操作ガイド(詳細で消せる)
		ui_footer_begin(TOP_WIDTH, TOP_HEIGHT);
		const char* keys[6];
		const char* labels[6];
		int hn = 0;
		// 決定(A)と戻る(B)は見ればわかるので出さない
		if (!g_course_mode) { keys[hn] = "Y"; labels[hn++] = tr(TEXT_SEARCH); }
		keys[hn] = "X"; labels[hn++] = tr(TEXT_FAVORITES);
		if (!g_course_mode) { keys[hn] = "←→/L/R"; labels[hn++] = tr(TEXT_HINT_SKIP); }	// 左右でも 5 曲ずつ動く
		if (g_query.empty()) { keys[hn] = "SELECT"; labels[hn++] = tr(TEXT_HINT_CLOSE); }
		keys[hn] = "START"; labels[hn++] = tr(TEXT_HINT_EXIT);
		ui_hints(8, TOP_HEIGHT - 17, keys, labels, hn, TOP_WIDTH - 16);
	}

	// 一時メッセージ
	if (!g_toast.empty() && sys_time() < g_toast_until) {
		// \n で改行できる(行ごとに幅を合わせる)
		std::vector<std::string> lines;
		for (size_t a = 0;;) {
			size_t b = g_toast.find('\n', a);
			lines.push_back(g_toast.substr(a, b == std::string::npos ? std::string::npos : b - a));
			if (b == std::string::npos) break;
			a = b + 1;
		}
		float tw = 0, th;
		for (const std::string& l : lines) { float w; text_size(l.c_str(), 0.48f, &w, &th); if (w > tw) tw = w; }
		if (tw > TOP_WIDTH - 60) tw = TOP_WIDTH - 60;
		const float LH = 17;
		float bh = 11 + LH * lines.size(), by = 114 - bh / 2;
		draw_round_rect(TOP_WIDTH / 2 - tw / 2 - 14, by, tw + 28, bh, bh / 2 > 14 ? 14 : bh / 2, 0x000000, 0.8f);
		for (size_t k = 0; k < lines.size(); k++)
			draw_text_fit(TOP_WIDTH / 2, by + 5 + LH * k, 0.48f, k == 0 ? UI_TEXT : UI_TEXT_SUB, lines[k].c_str(), TOP_WIDTH - 60, ALIGN_CENTER);
	}
}

int select_update(u32 kDown, u32 kRepeat, int* song_id, int* course) {

	// 下画面の設定で言語が変わったら、曲名とジャンル名をその言語のものに入れ替える
	static int s_lang = -1;
	if (s_lang != g_opt.lang || (g_sort >= 0 && g_sort != g_opt.song_sort)) {	// 並びが変わっても、同じ曲を選んだままにする
		const std::string key = g_songs.empty() ? std::string() : select_current_key();
		if (s_lang >= 0 && s_lang != g_opt.lang) select_relocalize();
		s_lang = g_opt.lang;
		g_sort = g_opt.song_sort;
		g_order_dirty = true;
		select_restore(key);
	}

	if (g_songs.empty()) {
		ui_background(TOP_WIDTH, TOP_HEIGHT);
		ui_header(TOP_WIDTH, NULL, NULL);
		draw_title_version();
		draw_round_rect(30, 50, TOP_WIDTH - 60, 140, 12, UI_PANEL);
		if (select_bg_busy()) {		// 読み込みの途中(まだ1曲も見つかっていない)
			char b[96];
			snprintf(b, sizeof(b), "%s  %d %s", tr(TEXT_LOADING), (int)g_bg_count, tr(TEXT_SONGS_FOUND));
			draw_text(TOP_WIDTH / 2, 110, 0.5f, UI_TEXT, b, ALIGN_CENTER);
		}
		else draw_text(TOP_WIDTH / 2, 70, 0.5f, UI_TEXT, tr(TEXT_WARNING_NO_SONGS), ALIGN_CENTER);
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
		else if (r.kind == ROW_FAV) {
			g_fav_open = !g_fav_open;
			se_play(SOUND_DON);
		}
		else if (r.kind == ROW_RANDOM) {	// おまかせ: 範囲から 1 曲選んで、その曲の難易度選択へ(OpenTaiko と同じ)
			int sid = pick_random_song(r.id);
			if (sid >= 0) {
				const bool in_fav = r.id == -3;	// お気に入りのおまかせなら、お気に入りの中の曲へ
				if (r.id != -2 && !in_fav) open_genre_chain(g_songs[sid].genre);
				build_nav_rows(nav);
				for (int i = 0; i < (int)nav.size(); i++) if (nav[i].kind == ROW_SONG && nav[i].id == sid && (nav[i].fav != 0) == in_fav) g_cursor = i;
				g_course_mode = true;
				g_course_cursor = 0;
				g_scroll_init = false;
			}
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
	else if ((kDown & KEY_X) && nav[g_cursor].kind == ROW_SONG) {	// お気に入りに入れる・外す
		const Row cur = nav[g_cursor];
		bool added = fav_toggle(cur.id);
		select_toast(tr(added ? TEXT_FAV_ADDED : TEXT_FAV_REMOVED), 1.5);
		if (!added && cur.fav) g_course_mode = false;	// お気に入りの中で外した曲は一覧から消える
		else if (!cur.fav) {	// 上のお気に入りの行が増減しても、同じ曲を選んだままにする
			build_nav_rows(nav);
			for (int i = 0; i < (int)nav.size(); i++) if (nav[i].kind == ROW_SONG && nav[i].id == cur.id && !nav[i].fav) g_cursor = i;
			g_scroll_init = false;
		}
		se_play(SOUND_DON);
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
		if (r.kind == ROW_FAV || r.fav) {	// お気に入りを閉じて見出しへ
			g_fav_open = false;
			g_course_mode = false;
			build_nav_rows(nav);
			for (int i = 0; i < (int)nav.size(); i++) if (nav[i].kind == ROW_FAV) g_cursor = i;
			se_play(SOUND_KATSU);
		}
		else if (r.kind == ROW_GENRE) g = g_genres[r.id].opened ? r.id : g_genres[r.id].parent;
		else if (r.kind == ROW_RANDOM) g = r.id;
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
			int sid = nav[g_cursor].kind == ROW_SONG ? nav[g_cursor].id : -1;	// おまかせの上なら一番上へ
			g_query.clear();
			g_matches.clear();
			if (sid >= 0) open_genre_chain(g_songs[sid].genre);
			build_nav_rows(nav);
			g_cursor = 0;
			for (int i = 0; i < (int)nav.size(); i++) if (nav[i].kind == ROW_SONG && nav[i].id == sid && !nav[i].fav) g_cursor = i;
		}
		else if (nav[g_cursor].fav) {	// お気に入りの中で B → 閉じて見出しへ
			g_fav_open = false;
			build_nav_rows(nav);
			for (int i = 0; i < (int)nav.size(); i++) if (nav[i].kind == ROW_FAV) g_cursor = i;
		}
		else if ((nav[g_cursor].kind == ROW_SONG && g_songs[nav[g_cursor].id].genre >= 0) ||
			(nav[g_cursor].kind == ROW_RANDOM && nav[g_cursor].id >= 0) ||
			(nav[g_cursor].kind == ROW_GENRE && g_genres[nav[g_cursor].id].parent >= 0)) {
			// ジャンル内で B → ジャンルを閉じて見出しへ(入れ子のジャンルの見出しの上なら親を閉じる)
			int g = nav[g_cursor].kind == ROW_SONG ? g_songs[nav[g_cursor].id].genre : nav[g_cursor].kind == ROW_RANDOM ? nav[g_cursor].id : g_genres[nav[g_cursor].id].parent;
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

// 新しい一覧を選曲画面に入れる。カーソルの曲と開いていたジャンルはそのまま残す
static void apply_list(std::vector<SongEntry>& songs, std::vector<Genre>& genres, bool final_list, bool prepared = false) {

	std::string key = select_current_key();
	// カーソルの曲が消えていた時は、その曲の入っていたジャンルの見出しへ
	std::string fallback;
	if (!g_songs.empty()) {
		std::vector<Row> nav;
		build_nav_rows(nav);
		if (g_cursor >= 0 && g_cursor < (int)nav.size() && nav[g_cursor].kind == ROW_SONG && g_songs[nav[g_cursor].id].genre >= 0)
			fallback = "genre:" + g_genres[g_songs[nav[g_cursor].id].genre].path;
	}
	// 前回の曲がまだ見つかっていない間は、カーソルを動かしていなければその曲を待つ
	if (!g_restore_pending.empty() && !g_snap_key.empty() && key != g_snap_key) g_restore_pending.clear();
	std::vector<std::string> opened;
	for (size_t i = 0; i < g_genres.size(); i++) if (g_genres[i].opened) opened.push_back(g_genres[i].path);
	int old_cursor = g_cursor;
	score_stop_loader();	// 成績の読み込みは曲の番号で g_songs を読むので、入れ替える間は止める
	g_songs.swap(songs);
	g_fav_dirty = true;	// 曲の番号が変わるので、お気に入りの番号を作り直す
	g_genres.swap(genres);
	std::vector<SongEntry>().swap(songs);
	std::vector<Genre>().swap(genres);
	finish_list(prepared);
	for (size_t i = 0; i < g_genres.size(); i++)
		for (size_t k = 0; k < opened.size(); k++) if (g_genres[i].path == opened[k]) g_genres[i].opened = true;
	if (!g_restore_pending.empty()) {
		select_restore(g_restore_pending);
		if (select_current_key() == g_restore_pending) g_restore_pending.clear();
		else if (!key.empty()) select_restore(key);
	}
	else if (!key.empty()) {
		select_restore(key);
		if (select_current_key() != key && !fallback.empty()) select_restore(fallback);
	}
	else g_cursor = old_cursor;
	g_snap_key = select_current_key();
	g_scroll_init = false;
	if (final_list) {
		g_bg_incremental = false;
		g_restore_pending.clear();
		score_enable_loader(true);
	}
	score_start_loader();
}

// 選曲画面で毎フレーム呼ぶ。裏の確認が終わって変化があれば一覧を入れ替える(検索中・コース選択中は待つ)
// コース選択中は一覧の入れ替えを待つので、その間に始めた曲は、書き換える前の名前のままになる。確認が終わっていれば新しい方を使う
const SongEntry& select_fresh_song(const SongEntry& s) {
	if (g_bg_done && g_bg_changed) {
		for (const SongEntry& n : g_bg_songs) if (n.file == s.file && n.dir == s.dir) return n;
	}
	return s;
}

bool select_bg_poll() {

	if (g_bg_thread == NULL) return false;
	if (!g_bg_done) {
		// 少しずつ写している時は、できた一覧を入れる
		if (!g_snap_ready || !g_query.empty() || g_course_mode) return false;
		__sync_synchronize();
#ifdef TJA_SCANLOG
		double t0 = sys_time();
#endif
		apply_list(g_snap_songs, g_snap_genres, false, g_snap_lang == g_opt.lang);
		SCANLOG_MSG("snapshot applied songs=%d genres=%d apply=%.1fms", (int)g_songs.size(), (int)g_genres.size(), (sys_time() - t0) * 1000);
		__sync_synchronize();
		g_snap_ready = false;
		return true;
	}
	if (g_bg_changed && (!g_query.empty() || g_course_mode)) return false;	// 検索中・コース選択中は待つ
	bg_join();
	g_snap_ready = false;
	std::vector<SongEntry>().swap(g_snap_songs);
	std::vector<Genre>().swap(g_snap_genres);
#ifdef TJA_SCANLOG
	{ extern int g_music_underruns; SCANLOG_MSG("underruns=%d", g_music_underruns); }
#endif
	SCANLOG_MSG("bg_poll done changed=%d new_songs=%d new_genres=%d", (int)g_bg_changed, (int)g_bg_songs.size(), (int)g_bg_genres.size());
	if (!g_bg_changed && !g_bg_incremental) {
		std::vector<SongEntry>().swap(g_bg_songs);
		std::vector<Genre>().swap(g_bg_genres);
		return false;
	}
	std::string key = select_current_key();
#ifdef TJA_SCANLOG
	double t0 = sys_time();
#endif
	apply_list(g_bg_songs, g_bg_genres, true, g_bg_lang == g_opt.lang);
	SCANLOG_MSG("final apply %.1fms", (sys_time() - t0) * 1000);
	g_list_updated_until = sys_time() + 3.0;
	SCANLOG_MSG("swap applied songs=%d genres=%d key_before=%s key_after=%s", (int)g_songs.size(), (int)g_genres.size(), key.c_str(), select_current_key().c_str());
	return true;
}
