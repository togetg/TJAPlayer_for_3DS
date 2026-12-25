// 演奏中のキャラクター(ドンちゃん)。character.txt の形式は anmset.h。ドンちゃんで使うもの:
//   pos normal / balloon / kusudama / balloon_fx   ふだん・風船・くす玉の時・風船の中心の原点
//   balloon_mouth x y                 風船の口(ゲームが描く風船の左端)の位置
//   動きの名前: normal miss gogo combo balloon balloon_ok balloon_ng balloon_ng_fx kusudama kusudama_hit kusudama_ok kusudama_ng clear_turn clear_dance
#include "donchan.h"
#include <string.h>

#ifdef TJA_DEMO
#include "demo.h"
static AnmSet g_bank[DEMO_BANK];
static int g_cur = 0;
#define g_set g_bank[g_cur]
#else
static AnmSet g_set;
#endif
static std::vector<SkinEntry> g_skins;
static std::string g_id, g_error;

void donchan_list_skins() { skin_list("character", "character.txt", g_skins); }
const std::vector<SkinEntry>& donchan_skins() { return g_skins; }

bool donchan_load(const std::string& id) {
	if (g_skins.empty()) donchan_list_skins();
	const SkinEntry* s = skin_find(g_skins, id);
	g_error.clear();
	if (s && g_set.ready() && g_id == s->id) return true;	// 読み込み済み
	g_set.free();
	g_id.clear();
	if (s) {
		if (g_set.load(s->dir, "character.txt")) {
			if (g_set.anim("normal") >= 0) { g_id = s->id; return true; }
			g_error = "character.txt: normal ?";
			g_set.free();
		}
		else g_error = g_set.error();
		skin_log(s->dir, g_error);
	}
	for (const SkinEntry& e : g_skins) {	// 読めなければ一覧のはじめから
		if (&e != s && g_set.load(e.dir, "character.txt") && g_set.anim("normal") >= 0) { g_id = e.id; return true; }
	}
	g_set.free();
	return false;
}

void donchan_free() { g_set.free(); g_id.clear(); }
const std::string& donchan_error() { return g_error; }
bool donchan_ready() { return g_set.ready(); }
const std::string& donchan_loaded_id() { return g_id; }
int donchan_anim(const char* name) { return g_set.anim(name); }
int donchan_frames(int a) { return g_set.frames(a); }
bool donchan_loop(int a) { return g_set.loop(a); }
float donchan_frames_per_beat() { return g_set.frames_per_beat(); }
bool donchan_anim_at_balloon(int a) { return a >= 0 && !strcmp(g_set.pos_name_of(a), "balloon"); }
bool donchan_anim_at_kusudama(int a) { return a >= 0 && !strcmp(g_set.pos_name_of(a), "kusudama"); }
void donchan_balloon_mouth(float* x, float* y) {
	const std::vector<float>* v = g_set.value("balloon_mouth");
	if (v && v->size() >= 2) { *x = (*v)[0]; *y = (*v)[1]; }
	else { *x = 104; *y = 109; }
}
void donchan_draw(int a, int frame, float alpha) { g_set.draw(a, frame, 0, 0, alpha); }

#ifdef TJA_DEMO
void donchan_demo_set(int slot) { g_cur = slot; if (!g_set.ready()) g_cur = 0; }
void donchan_demo_load(int slot, const std::string& id) {
	const SkinEntry* s = skin_find(g_skins, id);
	g_cur = slot;
	g_set.free();
	if (s) g_set.load(s->dir, "character.txt");
	g_cur = 0;
}
#endif
