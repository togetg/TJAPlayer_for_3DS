#include "score.h"
#include "select.h"
#include "util.h"
#include "audio.h"
#include <stdio.h>

static std::vector<SongScore> g_scores;

void score_reset(size_t song_count) {
	g_scores.assign(song_count, SongScore());
	for (size_t i = 0; i < g_scores.size(); i++) g_scores[i].loaded = false;
}

static std::string score_path(const SongEntry& s) {
	return path_join(s.dir, s.file) + ".score.ini";
}

// ---- INI(Shift_JIS のまま行単位で扱う。知らない行はそのまま残す)

static void read_lines(const std::string& path, std::vector<std::string>& lines) {

	lines.clear();
	std::string raw;
	if (!read_whole_file(path, raw, 1024 * 1024)) return;
	size_t p = raw.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;	// BOM
	while (p < raw.size()) {
		size_t e = raw.find('\n', p);
		if (e == std::string::npos) e = raw.size();
		std::string l = raw.substr(p, e - p);
		if (!l.empty() && l[l.size() - 1] == '\r') l.erase(l.size() - 1);
		lines.push_back(l);
		p = e + 1;
	}
}

static bool is_section(const std::string& l, std::string* name) {
	size_t b = l.find_first_not_of(" \t");
	if (b == std::string::npos || l[b] != '[') return false;
	size_t e = l.find(']', b);
	if (e == std::string::npos) return false;
	if (name) *name = l.substr(b + 1, e - b - 1);
	return true;
}

// section 内の key の値を探す。見つかれば行番号
static int find_key(const std::vector<std::string>& lines, const char* section, const char* key, std::string* value) {

	std::string cur;
	size_t klen = strlen(key);
	for (size_t i = 0; i < lines.size(); i++) {
		std::string name;
		if (is_section(lines[i], &name)) { cur = name; continue; }
		if (cur != section) continue;
		size_t b = lines[i].find_first_not_of(" \t");
		if (b == std::string::npos) continue;
		if (lines[i].compare(b, klen, key) == 0 && b + klen < lines[i].size() && lines[i][b + klen] == '=') {
			if (value) *value = lines[i].substr(b + klen + 1);
			return (int)i;
		}
	}
	return -1;
}

static long long get_int(const std::vector<std::string>& lines, const char* section, const char* key, long long def) {
	std::string v;
	if (find_key(lines, section, key, &v) < 0) return def;
	return strtoll(v.c_str(), NULL, 10);
}

// 範囲の外の値(手で書き換えたなど)は 0 とみなす。そのまま使うと、以後の記録が残らなくなる
#define HISCORE_LIMIT 999999999LL
static long long get_range(const std::vector<std::string>& lines, const char* section, const char* key, long long max) {
	const long long v = get_int(lines, section, key, 0);
	return v >= 0 && v <= max ? v : 0;
}

static void set_value(std::vector<std::string>& lines, const char* section, const char* key, const std::string& value) {

	int i = find_key(lines, section, key, NULL);
	std::string line = std::string(key) + "=" + value;
	if (i >= 0) {
		lines[i] = line;
		return;
	}
	// セクションの最後の空でない行の後ろに足す。セクションが無ければ末尾に作る
	int sec = -1, last = -1;
	std::string cur;
	for (size_t k = 0; k < lines.size(); k++) {
		std::string name;
		if (is_section(lines[k], &name)) {
			cur = name;
			if (cur == section) { sec = (int)k; last = (int)k; }
			continue;
		}
		if (cur == section && lines[k].find_first_not_of(" \t") != std::string::npos) last = (int)k;
	}
	if (sec < 0) {
		if (!lines.empty() && !lines.back().empty()) lines.push_back("");
		lines.push_back(std::string("[") + section + "]");
		lines.push_back(line);
		return;
	}
	lines.insert(lines.begin() + last + 1, line);
}

static void set_int(std::vector<std::string>& lines, const char* section, const char* key, long long v) {
	char buf[32];
	snprintf(buf, sizeof(buf), "%lld", v);
	set_value(lines, section, key, buf);
}

static bool write_lines(const std::string& path, const std::vector<std::string>& lines) {

	std::string tmp = path + ".tmp";
	FILE* fp = fopen(tmp.c_str(), "wb");
	if (fp == NULL) return false;
	bool ok = true;
	for (size_t i = 0; i < lines.size() && ok; i++) {
		ok = fwrite(lines[i].data(), 1, lines[i].size(), fp) == lines[i].size() && fwrite("\r\n", 1, 2, fp) == 2;
	}
	if (fclose(fp) != 0) ok = false;
	if (ok) {
		remove(path.c_str());
		ok = rename(tmp.c_str(), path.c_str()) == 0;
	}
	if (!ok) remove(tmp.c_str());
	return ok;
}

// ---- 読み込み

static void load_score(const SongEntry& s, SongScore& sc) {

	std::vector<std::string> lines;
	read_lines(score_path(s), lines);
	for (int c = 0; c < COURSE_NUM; c++) {
		char k[16];
		snprintf(k, sizeof(k), "HiScore%d", c + 1);
		sc.hiscore[c] = (int)get_range(lines, "HiScore.Drums", k, HISCORE_LIMIT);
		snprintf(k, sizeof(k), "Crown%d", c + 1);
		sc.crown[c] = (int)get_range(lines, "HiScore.Drums", k, CROWN_DONDAFULL);
	}
}

// ---- 裏で全曲分を読むスレッド
static Thread g_loader = NULL;
static volatile bool g_loader_quit = false;
static int g_loader_prio_req = -1;		// 先に読んでほしい曲(選曲画面のカーソル付近)
static volatile int g_loader_hold = 0;		// 0 = 普通、1 = 控えめ(曲を流している)、2 = 止める(曲を開いている)

static volatile bool g_loader_paused = false;	// 演奏中(読み込み・演奏・結果の画面)は止める
void score_loader_hold(int level) { g_loader_hold = level; }
void score_loader_pause(bool pause) { g_loader_paused = pause; }
int score_loader_hold_level() { return g_loader_hold; }

static void loader_thread(void*) {

	size_t n = g_scores.size();
	size_t next = 0;
	while (!g_loader_quit) {
		// 曲を開いている間は読まない(SDカードの読み込みを取り合って曲の読み込みが遅くなるため)
		// 演奏中も読まない(演奏を重くしない)
		if (g_loader_hold >= 2 || g_loader_paused) {
			svcSleepThread(10 * 1000 * 1000LL);
			continue;
		}
		// カーソル付近の曲を優先し、なければ先頭から順に
		int id = -1;
		int pr = g_loader_prio_req;
		if (pr >= 0) {
			for (int d = 0; d < 12 && id < 0; d++) {
				int a = pr + d, b = pr - d;
				if (a < (int)n && !g_scores[a].loaded) id = a;
				else if (b >= 0 && !g_scores[b].loaded) id = b;
			}
		}
		while (id < 0 && next < n) {
			if (!g_scores[next].loaded) id = (int)next;
			next++;
		}
		if (id < 0) break;		// 全部読んだ
		SongScore tmp;
		load_score(g_songs[id], tmp);
		if (!g_scores[id].loaded) {		// 演奏の記録で先に埋まっていなければ
			for (int c = 0; c < COURSE_NUM; c++) {
				g_scores[id].hiscore[c] = tmp.hiscore[c];
				g_scores[id].crown[c] = tmp.crown[c];
			}
			__sync_synchronize();
			g_scores[id].loaded = true;
		}
		// 曲を流している間は間をあけて読む(曲のデコードがSDカードを読めるように)
		if (g_loader_hold == 1 || music_is_open()) {
			bool near_cursor = pr >= 0 && id >= pr - 12 && id <= pr + 12;	// 選曲画面に出ている曲は早めに
			svcSleepThread((near_cursor ? 5 : 40) * 1000 * 1000LL);
		}
	}
}

static bool g_loader_enabled = true;
void score_enable_loader(bool on) { g_loader_enabled = on; }

void score_start_loader() {

	score_stop_loader();
	if (g_scores.empty() || !g_loader_enabled) return;
	g_loader_quit = false;
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	g_loader = threadCreate(loader_thread, NULL, 32 * 1024, prio + 1 < 0x3F ? prio + 1 : 0x3F, -2, false);
}

void score_stop_loader() {
	if (g_loader == NULL) return;
	g_loader_quit = true;
	threadJoin(g_loader, U64_MAX);
	threadFree(g_loader);
	g_loader = NULL;
}

const SongScore* score_peek(int song_id) {

	if (song_id < 0 || song_id >= (int)g_scores.size()) return NULL;
	SongScore& sc = g_scores[song_id];
	if (!sc.loaded) {
		g_loader_prio_req = song_id;
		return NULL;
	}
	__sync_synchronize();
	return &sc;
}

int score_crown_of(const GameResult& r) {
	if (!r.cleared) return CROWN_NONE;
	if (r.bad > 0) return CROWN_CLEAR;
	return r.nice == 0 ? CROWN_DONDAFULL : CROWN_FULLCOMBO;
}

// ---- 記録

bool score_record(int song_id, int course, const GameResult& r) {

	if (song_id < 0 || song_id >= (int)g_songs.size() || course < 0 || course >= COURSE_NUM) return false;
	const SongEntry& s = g_songs[song_id];
	std::string path = score_path(s), raw;
	std::vector<std::string> lines;
	read_lines(path, lines);
	const bool unreadable = lines.empty() && file_exists(path) && !read_whole_file(path, raw, 1024 * 1024);	// あるのに読めない時は上書きしない(前の記録を消さない)

	const char* F = "File";
	const char* H = "HiScore.Drums";
	if (find_key(lines, F, "Title", NULL) < 0) set_value(lines, F, "Title", utf8_to_sjis(s.title));
	set_int(lines, F, "PlayCountDrums", get_range(lines, F, "PlayCountDrums", HISCORE_LIMIT) + 1);
	if (r.cleared) set_int(lines, F, "ClearCountDrums", get_range(lines, F, "ClearCountDrums", HISCORE_LIMIT) + 1);

	// その曲で一番良かった演奏の詳細(TJAPlayer3 と同じく、コースによらず1つ)
	if (r.score > get_range(lines, H, "Score", HISCORE_LIMIT)) {
		set_int(lines, H, "Score", r.score);
		set_int(lines, H, "Perfect", r.perfect);
		set_int(lines, H, "Great", 0);
		set_int(lines, H, "Good", r.nice);
		set_int(lines, H, "Poor", 0);
		set_int(lines, H, "Miss", r.bad);
		set_int(lines, H, "MaxCombo", r.max_combo);
		set_int(lines, H, "TotalChips", r.perfect + r.nice + r.bad);
	}

	char k[16];
	snprintf(k, sizeof(k), "HiScore%d", course + 1);
	long long old_hi = get_range(lines, H, k, HISCORE_LIMIT);
	bool new_record = r.score > old_hi;
	if (new_record) set_int(lines, H, k, r.score);

	int crown = score_crown_of(r);
	snprintf(k, sizeof(k), "Crown%d", course + 1);
	long long old_crown = get_range(lines, H, k, CROWN_DONDAFULL);
	if (crown > old_crown) set_int(lines, H, k, crown);

	if (!unreadable) write_lines(path, lines);

	// 表示用の記録も更新
	if (song_id < (int)g_scores.size()) {
		SongScore& sc = g_scores[song_id];
		if (!sc.loaded) {
			SongScore tmp;
			load_score(s, tmp);		// 書いたばかりのファイルを読む
			for (int c = 0; c < COURSE_NUM; c++) { sc.hiscore[c] = tmp.hiscore[c]; sc.crown[c] = tmp.crown[c]; }
			__sync_synchronize();
			sc.loaded = true;
		}
		else {
			if (r.score > sc.hiscore[course]) sc.hiscore[course] = r.score;
			if (crown > sc.crown[course]) sc.crown[course] = crown;
		}
	}
	return new_record;
}
