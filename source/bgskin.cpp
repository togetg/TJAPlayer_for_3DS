#include "bgskin.h"
#include "bgimage.h"
#include "common.h"
#include "draw.h"
#include "option.h"
#include "skintex.h"
#include "ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { L_BG, L_UP, L_UP2, L_DOWN, L_BOTTOM, L_NUM };
enum { V_NORMAL, V_CLEAR, V_GOGO, V_NUM };
static const char* const L_NAME[L_NUM] = { "bg", "up", "up2", "down", "bottom" };
static const char* const V_NAME[V_NUM] = { "", "_clear", "_gogo" };
#define FADE_TIME 0.35	// 絵が切り替わる時間(秒)

struct Layer { C3D_Tex tex; Tex3DS_SubTexture sub; bool on; };
struct Set {
	Layer layer[L_NUM][V_NUM];
	float scroll[L_NUM];	// 左へ流す速さ(ドット/秒)
	float up_y, dim;		// 上の帯の高さの位置・暗くする濃さ(0〜1)
};
#ifdef TJA_DEMO
#include "demo.h"
static Set g_sets[2 + DEMO_BANK];
#else
static Set g_sets[2];
#endif		// 交互に使う。差し替える前の絵は、同じ画面の中でまだ使っているかもしれないので、次に差し替える時に消す
static int g_side = 0;
#define g_set g_sets[g_side]
static std::vector<SkinEntry> g_list;
static std::string g_id, g_error;
static float g_clear = 0, g_gogo_a = 0;	// 0 = いつもの絵、1 = ノルマに届いた時・ゴーゴーの絵
static double g_last = -1, g_t0 = 0;

void bgskin_list() { skin_list("bg", "bg.txt", g_list, "*.png"); }
const std::vector<SkinEntry>& bg_skins() { return g_list; }
const std::string& bgskin_error() { return g_error; }

static void free_set(Set& s) {
	for (int l = 0; l < L_NUM; l++) for (int v = 0; v < V_NUM; v++) {
		if (s.layer[l][v].on) C3D_TexDelete(&s.layer[l][v].tex);
		s.layer[l][v].on = false;
	}
}

static bool fail(const std::string& name, const char* jp, const char* en) {
	g_error = name + ": " + (g_opt.lang == LANG_JP ? jp : en);
	return false;
}

static void read_txt(const std::string& path) {
	g_set.up_y = 0; g_set.dim = 0;
	for (int l = 0; l < L_NUM; l++) g_set.scroll[l] = 0;
	g_set.scroll[L_UP] = 30; g_set.scroll[L_UP2] = 45;
	FILE* f = fopen(path.c_str(), "rb");
	if (!f) return;
	char line[256], key[64];
	float v;
	while (fgets(line, sizeof(line), f)) {
		if (sscanf(line, " %63s %f", key, &v) != 2 || !(fabsf(v) < 1e5f)) continue;
		if (!strcmp(key, "dim")) g_set.dim = v < 0 ? 0 : v > 100 ? 1 : v / 100;
		else if (!strcmp(key, "up_y")) g_set.up_y = v;
		else for (int l = 0; l < L_NUM; l++) if (std::string(L_NAME[l]) + "_scroll" == key) g_set.scroll[l] = v;
	}
	fclose(f);
}

static bool load(const std::string& dir) {
	read_txt(dir + "bg.txt");
	int n = 0;
	for (int l = 0; l < L_NUM; l++) for (int v = 0; v < V_NUM; v++) {
		const std::string nm = std::string(L_NAME[l]) + V_NAME[v] + ".png";
		FILE* f = fopen((dir + nm).c_str(), "rb");
		if (!f) continue;
		fclose(f);
		int w, h;
		unsigned char* p = image_load_rgba((dir + nm).c_str(), &w, &h);
		if (!p) return fail(nm, "PNG として読めません", "cannot read as PNG");
		Layer& a = g_set.layer[l][v];
		if (w > 1024 || h > 512) { image_free(p); return fail(nm, "絵が大きすぎます(幅 1024・高さ 512 まで)", "image too large (max 1024x512)"); }
		if (!C3D_TexInit(&a.tex, tex_pow2(w), tex_pow2(h), GPU_RGBA8)) { image_free(p); return fail(nm, "メモリが足りません", "out of memory"); }
		a.on = true;
		memset(a.tex.data, 0, a.tex.size);
		tex_blit(&a.tex, 0, 0, p, w, h);
		image_free(p);
		C3D_TexFlush(&a.tex);
		C3D_TexSetFilter(&a.tex, GPU_LINEAR, GPU_LINEAR);
		C3D_TexSetWrap(&a.tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
		tex_sub(&a.tex, 0, 0, w, h, &a.sub);
		n++;
	}
	return n > 0 || fail("bg", "使える名前の PNG がありません", "no PNG with a known name");
}

void bgskin_apply(bool draw, bool reload) {
	std::string id;
	if (g_opt.bg_on && !g_list.empty()) {
		if (!g_opt.bg_random) id = g_opt.bg_skin;
		else {
			bool keep = false;
			if (!draw) for (const std::string& p : g_opt.bg_pool) if (p == g_id) keep = true;
			id = keep ? g_id : skin_pick(g_list, g_opt.bg_pool, g_id);
		}
	}
	const SkinEntry* s = id.empty() ? NULL : skin_find(g_list, id);
	id = s ? s->id : "";
	if (id == g_id && !reload) return;
	g_id = id;
	g_error.clear();
	g_side ^= 1;
	free_set(g_set);
	bgskin_reset();
	if (s && !load(s->dir)) {
		skin_log(s->dir, g_error);
		free_set(g_set);	// まだ描いていないので、すぐ消してよい
	}
}

static bool has(int l) { return g_set.layer[l][V_NORMAL].on; }
bool bgskin_top_ready() { return has(L_BG) || has(L_UP) || has(L_DOWN); }

void bgskin_reset() { g_clear = g_gogo_a = 0; g_last = -1; g_t0 = sys_time(); }

static void approach(float* v, bool on, double dt) {
	*v += (float)((on ? dt : -dt) / FADE_TIME);
	if (*v > 1) *v = 1;
	if (*v < 0) *v = 0;
}

void bgskin_state(bool clear, bool gogo) {
	const double now = sys_time();
	const double dt = g_last < 0 ? 0 : now - g_last;
	g_last = now;
	approach(&g_clear, clear, dt);
	approach(&g_gogo_a, gogo, dt);
}

// 1 枚を (ox, oy) から倍率 k で描く。W×H は画面の大きさ
static void draw_image(int l, int v, float alpha, float ox, float oy, float k, float W, float H) {
	Layer& a = g_set.layer[l][v];
	if (!a.on || alpha <= 0) return;
	const float w = a.sub.width, h = a.sub.height;
	C2D_Image im = { &a.tex, &a.sub };
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha);
	const C2D_ImageTint* tp = alpha < 1 ? &tint : NULL;
	const float sc = g_set.scroll[l];
	const bool strip = l == L_UP || l == L_UP2 || l == L_DOWN;
	if (!strip && sc == 0) {	// 画面を覆う大きさにして、はみ出す所は切る
		float z = W / w > H / h ? W / w : H / h;
		C2D_DrawImageAt(im, ox + (W - w * z) / 2 * k, oy + (H - h * z) / 2 * k, 0.0f, tp, z * k, z * k);
		return;
	}
	const float y = l == L_UP || l == L_UP2 ? g_set.up_y : l == L_DOWN ? H - h : (H - h) / 2;
	float x = sc != 0 ? -(float)fmod((sys_time() - g_t0) * sc, w) : w < W ? 0 : (W - w) / 2;
	if (sc != 0 && x > 0) x -= w;	// 右へ流す時
	if (k == 1.0f) x = floorf(x * 2 + 0.5f) / 2;	// 0.5 ドットずつ動かす(細かい模様がちらつかないように)
	const bool tile = sc != 0 || w < W;
	do {
		C2D_DrawImageAt(im, ox + x * k, oy + y * k, 0.0f, tp, k, k);
		x += w;
	} while (tile && x < W);
}

static void draw_layer(int l, float ox, float oy, float k, float W, float H) {
	const float c = g_set.layer[l][V_CLEAR].on ? g_clear : 0, g = g_set.layer[l][V_GOGO].on ? g_gogo_a : 0;
	if (l == L_UP2) {	// 透ける所のある飾りは、前の絵を消しながら入れ替える
		draw_image(l, V_NORMAL, (1 - c) * (1 - g), ox, oy, k, W, H);
		draw_image(l, V_CLEAR, c * (1 - g), ox, oy, k, W, H);
		draw_image(l, V_GOGO, g, ox, oy, k, W, H);
		return;
	}
	if (c < 1 && g < 1) draw_image(l, V_NORMAL, 1, ox, oy, k, W, H);
	if (g < 1) draw_image(l, V_CLEAR, c, ox, oy, k, W, H);
	draw_image(l, V_GOGO, g, ox, oy, k, W, H);
}

static void draw_top(float ox, float oy, float k) {
	for (int l = L_BG; l <= L_DOWN; l++) if (has(l)) draw_layer(l, ox, oy, k, TOP_WIDTH, TOP_HEIGHT);
	if (g_set.dim > 0) draw_rect(ox, oy, TOP_WIDTH * k, TOP_HEIGHT * k, 0x000000, g_set.dim);
}

void bgskin_draw_top() { draw_top(0, 0, 1); }

bool bgskin_draw_bottom() {
	if (!has(L_BOTTOM)) return false;
	draw_layer(L_BOTTOM, 0, 0, 1, BOTTOM_WIDTH, BOTTOM_HEIGHT);
	return true;
}

void bgskin_draw_preview(float x, float y, float h, float screen_w) {
	const float k = h / TOP_HEIGHT, w = TOP_WIDTH * k;
	draw_clip_begin(x, y, w, h, screen_w);
	draw_gradient_v(x, y, w, h, UI_BG_TOP, UI_BG_BOTTOM);
	draw_top(x, y, k);
	draw_rect(x, y + 86 * k, w, 58 * k, 0x10132A);
	draw_clip_end();
}

#ifdef TJA_DEMO
static int g_side0 = 0;
void bgskin_demo_load(int slot, const std::string& id) {	// bgskin_apply の後に呼ぶ
	const SkinEntry* s = skin_find(g_list, id);
	if (!s) return;
	g_side0 = g_side;
	g_side = 2 + slot;
	free_set(g_set);
	if (!load(s->dir)) free_set(g_set);
	g_side = g_side0;
}
void bgskin_demo_set(int slot) { g_side = slot ? 2 + slot : g_side0; }
#endif
