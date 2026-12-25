#ifdef TJA_FUZZ
// 開発用: make FUZZ=1 で、設定・キャッシュ・お気に入り・成績・スキンのファイルをでたらめに壊して読ませ、選曲画面を動かし続ける
// 回ごとの乱数の種を sdmc:/tja_fuzz.log に書く(落ちたら、最後の行が原因の回)
#include "common.h"
#include "option.h"
#include "select.h"
#include "score.h"
#include "util.h"
#include "donchan.h"
#include "dancer.h"
#include "bgskin.h"
#include "noteskin.h"
#include "tone.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

void fuzz_frame(int k);
void select_fuzz_reset();
extern bool g_fuzz_ignore_sum;

#define SK TJA_ROOT_DIR "/theme2/"

static u32 g_r;
static u32 rnd(u32 n) { g_r ^= g_r << 13; g_r ^= g_r >> 17; g_r ^= g_r << 5; return n ? g_r % n : 0; }

static std::string mutate(std::string s) {
	static const std::string W[] = { "nan", "inf", "-1", "0", "-99999999999999999999", "99999999999999999999", "2147483647", "-2147483648", "1e308", "1e-300", "", "[", "{", "}", "]",
		"\"", ",", "\t", "\n", "\t\t\t\t", std::string(1, '\0'), "\xEF\xBB\xBF", "\xE3", "\xFF\xFE", "\x81", "%s%n", "../", "sdmc:/", "null", "true", "\x1e", "\x1f", "+", "-", " ", "\\u0000", "fav:", "random:", "genre:" };
	if (rnd(40) == 0) return std::string();
	if (rnd(60) == 0) return s + std::string(rnd(200000), (char)rnd(256));
	for (int n = 1 + rnd(rnd(4) ? 4 : 60); n > 0; n--) {
		const size_t p = rnd(s.size() + 1), len = 1 + rnd(rnd(3) ? 8 : 400);
		switch (rnd(7)) {
		case 0: if (p < s.size()) s[p] = (char)rnd(256); break;
		case 1: if (p < s.size()) s.erase(p, len); break;
		case 2: s.insert(p, s.substr(rnd(s.size() + 1), len)); break;
		case 3: s.insert(p, W[rnd(sizeof(W) / sizeof(W[0]))]); break;
		case 4: if (rnd(6) == 0) s.resize(p); break;
		default: {	// 数の 1 つを極端な値にする(形は壊れないので、奥まで届く)
			size_t a = s.find_first_of("0123456789", p);
			if (a == std::string::npos) break;
			size_t b = a;
			while (b < s.size() && (isdigit((unsigned char)s[b]) || s[b] == '.')) b++;
			s.replace(a, b - a, W[rnd(10)]);
		}
		}
	}
	return s;
}

static void put(const std::string& path, const std::string& s) {
	if (FILE* f = fopen(path.c_str(), "wb")) { fwrite(s.data(), 1, s.size(), f); fclose(f); }
}
static std::string get(const std::string& path) { std::string s; read_whole_file(path, s, 4 * 1024 * 1024); return s; }

void run_fuzz() {
	const std::string set = get(SETTING_FILE), cache = get(CACHE_FILE), fav = get(TJA_ROOT_DIR "/TJAPlayerfor3ds2_favorites.txt"), score = get("sdmc:/fuzz_score.ini");
	const struct { const char* dir; const char* src; const char* txt; const char* png; } KIND[4] = {
		{ SK "character/zfuzz/", SK "character/sample/", "character.txt", "character.png" }, { SK "dancer/zfuzz/", SK "dancer/sample/", "dancer.txt", "dancer.png" },
		{ SK "bg/zfuzz/", SK "bg/05_yozora/", "bg.txt", "up.png" }, { SK "note/zfuzz/", SK "note/01_kuma/", "note.txt", "don.png" } };
	std::string txt[4], png[4];
	for (int k = 0; k < 4; k++) {
		txt[k] = get(std::string(KIND[k].src) + KIND[k].txt); png[k] = get(std::string(KIND[k].src) + KIND[k].png);
		mkdir(KIND[k].dir, 0777);
	}
	if (txt[3].empty()) txt[3] = "name_ja x\ncenter don 10 10\ncenter ka 3.5 4\n";
	int loaded = 0, skins = 0;
	for (int it = 0; it < FUZZ && aptMainLoop(); it++) {
		if (FILE* f = fopen("sdmc:/tja_fuzz.log", it ? "a" : "w")) {
			fprintf(f, "%d loaded=%d skins=%d songs=%d free=%lu linear=%lu\n", it, loaded, skins, (int)g_songs.size(), (unsigned long)osGetMemRegionFree(MEMREGION_APPLICATION), (unsigned long)linearSpaceFree());
			fclose(f);
		}
		g_r = 2463534242u + it * 7919u;
		for (int i = 0; i < 8; i++) rnd(0);
		put(SETTING_FILE, rnd(4) ? mutate(set) : set);
		option_load();
		g_fuzz_ignore_sum = rnd(5) != 0;
		put(CACHE_FILE, mutate(cache));
		put(TJA_ROOT_DIR "/TJAPlayerfor3ds2_favorites.txt", mutate(fav));
		put(TJA_ROOT_DIR "/DonTest/dontest.tja.score.ini", mutate(score));
		score_stop_loader();
		select_preview_stop();
		select_fuzz_reset();
		if (select_load_cache()) loaded++;
		select_restore(g_opt.last_song);
		score_start_loader();
		const int kind = it % 6;
		const bool relist = it < 12 || rnd(12) == 0;	// 一覧の作り直しは遅い
		if (kind < 4) {
			put(std::string(KIND[kind].dir) + KIND[kind].txt, mutate(txt[kind]));
			put(std::string(KIND[kind].dir) + KIND[kind].png, rnd(6) ? png[kind] : mutate(png[kind]));
			if (kind == 0) { if (relist) donchan_list_skins(); donchan_free(); donchan_load("sd:zfuzz"); skins += donchan_error().empty(); }
			if (kind == 1) { if (relist) dancer_list_skins(); dancer_free(); dancer_load("sd:zfuzz"); skins += dancer_error().empty(); }
			if (kind == 2) { if (relist) bgskin_list(); g_opt.bg_on = true; g_opt.bg_random = false; g_opt.bg_skin = "sd:zfuzz"; bgskin_apply(true, true); skins += bgskin_error().empty(); }
			if (kind == 3) { if (relist) note_list(); g_opt.note_on = true; g_opt.note_random = false; g_opt.note_skin = "sd:zfuzz"; note_apply(true, true); skins += note_error().empty(); }
		}
		for (int f = 0; f < 4; f++) {
			static const u32 K[] = { KEY_A, KEY_A, KEY_B, KEY_X, KEY_SELECT, KEY_DOWN, KEY_DOWN, KEY_UP, KEY_LEFT, KEY_RIGHT, 0 };
			const u32 k = K[rnd(sizeof(K) / sizeof(K[0]))];
			touchPosition tp;
			tp.px = rnd(320); tp.py = rnd(240);
			int sid, co;
			fuzz_frame(0);
			select_update(k, k, &sid, &co);
			if (kind == 0) for (int a = 0; a < 6; a++) donchan_draw(rnd(12), (int)rnd(200) - 20, 1.0f);
			if (kind == 2) { bgskin_state(rnd(2), rnd(2)); bgskin_draw_top(); }
			fuzz_frame(1);
			option_draw(tp, KEY_TOUCH);
			fuzz_frame(2);
		}
		if (rnd(3) == 0) option_save_if_changed();
	}
	if (FILE* f = fopen("sdmc:/tja_fuzz.log", "a")) { fprintf(f, "loaded=%d skins=%d\nEND\n", loaded, skins); fclose(f); }
}
#endif
