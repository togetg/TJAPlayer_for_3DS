// 演奏中の踊り子。dancer.txt で使うもの:
//   pos slot1 .. slotN   立つ場所(出てくる順。8 か所まで。無ければ原作の 5 か所、y = 240)
//   appear p1 .. pN      その場所の踊り子が出てくる魂ゲージ(クリアの線に対する %)。0 ならいつもいる
//   動きの名前: dance<m>(踊り。拍に合わせて繰り返す) in<m>(出てくる) out<m>(去る)。<m> は踊り子の番号(1 から)
//   cast random          場所ごとに、だれが立つかを毎回抽選する(原作の色違いの組)
//   cast m1 .. mN        場所ごとに決まった踊り子(無ければ 1, 2, 3, ... の順)
#include "dancer.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define MAX_SLOTS 8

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
struct Member { int dance, in, out; };
static std::vector<Member> g_members;	// 踊り子(絵の種類)
static int g_slots = 0;					// 立つ場所の数
static int g_cast[MAX_SLOTS];			// 場所ごとの踊り子
static float g_slot_x[MAX_SLOTS], g_slot_y[MAX_SLOTS];
static float g_appear[MAX_SLOTS];
// 人ごとの今の様子
enum { DS_HIDDEN, DS_IN, DS_SHOWN, DS_OUT };
static int g_state[MAX_SLOTS];
static double g_since[MAX_SLOTS];	// 出入りの動きを始めた拍

void dancer_list_skins() { skin_list("dancer", "dancer.txt", g_skins); }
const std::vector<SkinEntry>& dancer_skins() { return g_skins; }

// 場所ごとの踊り子を決める
void dancer_shuffle() {
	const std::vector<float>* c = g_set.value("cast");
	const int m = (int)g_members.size();
	if (m <= 0) return;
	const bool random = c && c->size() == 1 && (*c)[0] < 1;	// "random" は数として読むと 0
	for (int i = 0; i < g_slots; i++) {
		int k = random ? rand() % m : (c && i < (int)c->size()) ? (int)(*c)[i] - 1 : i % m;
		g_cast[i] = k < 0 || k >= m ? 0 : k;
	}
}

static bool setup() {
	g_slots = 0;
	g_members.clear();
	char n[16];
	for (int i = 1; ; i++) {
		Member m;
		snprintf(n, sizeof(n), "dance%d", i); m.dance = g_set.anim(n);
		if (m.dance < 0) break;
		snprintf(n, sizeof(n), "in%d", i); m.in = g_set.anim(n);
		snprintf(n, sizeof(n), "out%d", i); m.out = g_set.anim(n);
		g_members.push_back(m);
	}
	const std::vector<float>* ap = g_set.value("appear");
	for (int i = 0; i < MAX_SLOTS; i++) {
		snprintf(n, sizeof(n), "slot%d", i + 1);
		if (!g_set.pos(n, &g_slot_x[i], &g_slot_y[i])) {
			static const float DX[5] = { 200, 132, 268, 66, 334 };	// pos slot1 が無ければ原作の 5 か所(y は足の位置)
			float x, y;
			if (i >= 5 || g_set.pos("slot1", &x, &y)) break;
			g_slot_x[i] = DX[i]; g_slot_y[i] = 240;
		}
		g_appear[i] = (ap && i < (int)ap->size()) ? (*ap)[i] / 100.0f : 0.25f * i;	// 既定は原作と同じ 0 25 50 75 100
		g_slots = i + 1;
	}
	dancer_shuffle();
	dancer_reset();
	return !g_members.empty() && g_slots > 0;
}

static bool load_one(const SkinEntry& e) {
	g_error.clear();
	if (g_set.load(e.dir, "dancer.txt")) {
		if (setup()) { g_id = e.id; return true; }
		g_error = "dancer.txt: dance1 ?";
		dancer_free();
	}
	else g_error = g_set.error();
	skin_log(e.dir, g_error);
	return false;
}

bool dancer_load(const std::string& id) {
	if (g_skins.empty()) dancer_list_skins();
	const SkinEntry* s = skin_find(g_skins, id);
	if (s && g_set.ready() && g_id == s->id) { g_error.clear(); return true; }
	dancer_free();
	g_error.clear();
	if (s && load_one(*s)) return true;
	const std::string err = g_error;	// 選んだものを読めなければ、一覧のはじめから。理由は残す
	for (const SkinEntry& e : g_skins) if (&e != s && load_one(e)) { g_error = err; return true; }
	g_error = err;
	return false;
}

const std::string& dancer_loaded_id() { return g_id; }
const std::string& dancer_error() { return g_error; }

void dancer_free() { g_set.free(); g_id.clear(); g_slots = 0; g_members.clear(); }
bool dancer_ready() { return g_set.ready() && g_slots > 0; }

void dancer_reset() {	// だれもいない所から(いつもいる踊り子も、曲の始めに出てくる動きで登場する。原作)
	for (int i = 0; i < MAX_SLOTS; i++) { g_state[i] = DS_HIDDEN; g_since[i] = 0; }
}

void dancer_draw(double loop_beat, double beat, float ratio) {
	if (!dancer_ready()) return;
	const float fpb = g_set.frames_per_beat();
	const int loop_frame = (int)floor(loop_beat * fpb);
	for (int i = 0; i < g_slots; i++) {
		const Member& m = g_members[g_cast[i]];
		const bool want = g_appear[i] <= 0 || ratio >= g_appear[i] - 1e-4f;
		int f = (int)floor((beat - g_since[i]) * fpb);
		// 出入りの動きが終わったら次へ(動きが無ければすぐ)
		if (g_state[i] == DS_IN && f >= g_set.frames(m.in)) g_state[i] = DS_SHOWN;
		if (g_state[i] == DS_OUT && f >= g_set.frames(m.out)) g_state[i] = DS_HIDDEN;
		// 出入りは拍を待たず、ゲージが線を越えた・割った時にすぐ始める(原作)
		if (want && g_state[i] == DS_HIDDEN) { g_state[i] = m.in >= 0 ? DS_IN : DS_SHOWN; g_since[i] = beat; f = 0; }
		else if (!want && g_state[i] == DS_SHOWN) { g_state[i] = m.out >= 0 ? DS_OUT : DS_HIDDEN; g_since[i] = beat; f = 0; }
		int a = -1;
		switch (g_state[i]) {
		case DS_IN: a = m.in; break;
		case DS_OUT: a = m.out; break;
		case DS_SHOWN: a = m.dance; f = loop_frame; break;
		}
		if (a >= 0) {	// 動きの行に書かれた位置は使わない
			float px = 0, py = 0;
			g_set.pos(g_set.pos_name_of(a), &px, &py);
			g_set.draw(a, f, g_slot_x[i] - px, g_slot_y[i] - py);
		}
	}
}

#ifdef TJA_DEMO
void dancer_demo_set(int slot) {	// 立っている人は、そのまま入れ替わる
	int st[MAX_SLOTS];
	double since[MAX_SLOTS];
	for (int i = 0; i < MAX_SLOTS; i++) { st[i] = g_state[i] == DS_IN ? DS_SHOWN : g_state[i] == DS_OUT ? DS_HIDDEN : g_state[i]; since[i] = g_since[i]; }
	g_cur = slot;
	if (!g_set.ready()) g_cur = 0;
	if (!g_set.ready()) return;
	setup();
	for (int i = 0; i < MAX_SLOTS; i++) { g_state[i] = st[i]; g_since[i] = since[i]; }
}
void dancer_demo_load(int slot, const std::string& id) {
	const SkinEntry* s = skin_find(g_skins, id);
	g_cur = slot;
	g_set.free();
	if (s) g_set.load(s->dir, "dancer.txt");
	g_cur = 0;
}
#endif
