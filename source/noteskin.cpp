#include "noteskin.h"
#include "bgimage.h"
#include "common.h"
#include "draw.h"
#include "option.h"
#include "skintex.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>

// 差し替えられる絵。base は、スキンにこの絵が無くて base の絵がある時に代わりに使うもの(口パクのコマなど)
struct NoteFile { int sprite; const char* name; int base; };
static const NoteFile FILES[] = {
	{ SPRITE_DON, "don", -1 }, { SPRITE_DON_ANIM, "don_anim", SPRITE_DON }, { SPRITE_DON_EX, "don_ex", SPRITE_DON },
	{ SPRITE_KATSU, "katsu", -1 }, { SPRITE_KATSU_ANIM, "katsu_anim", SPRITE_KATSU }, { SPRITE_KATSU_EX, "katsu_ex", SPRITE_KATSU },
	{ SPRITE_BIG_DON, "big_don", -1 }, { SPRITE_BIG_DON_ANIM, "big_don_anim", SPRITE_BIG_DON },
	{ SPRITE_BIG_KATSU, "big_katsu", -1 }, { SPRITE_BIG_KATSU_ANIM, "big_katsu_anim", SPRITE_BIG_KATSU },
	{ SPRITE_ROLL_START, "roll_start", -1 }, { SPRITE_ROLL_START_ANIM, "roll_start_anim", SPRITE_ROLL_START }, { SPRITE_ROLL_START_EX, "roll_start_ex", SPRITE_ROLL_START },
	{ SPRITE_ROLL_INT, "roll_int", -1 }, { SPRITE_ROLL_END, "roll_end", -1 },
	{ SPRITE_BIG_ROLL_START, "big_roll_start", -1 }, { SPRITE_BIG_ROLL_START_ANIM, "big_roll_start_anim", SPRITE_BIG_ROLL_START },
	{ SPRITE_BIG_ROLL_INT, "big_roll_int", -1 }, { SPRITE_BIG_ROLL_END, "big_roll_end", -1 },
	{ SPRITE_BALLOON_FACE, "balloon_face", -1 }, { SPRITE_BALLOON_FACE_ANIM, "balloon_face_anim", SPRITE_BALLOON_FACE }, { SPRITE_BALLOON_FACE_EX, "balloon_face_ex", SPRITE_BALLOON_FACE },
	{ SPRITE_BALLOON_BODY, "balloon_body", -1 },
	{ SPRITE_BALLOON_1, "balloon_1", -1 }, { SPRITE_BALLOON_2, "balloon_2", -1 }, { SPRITE_BALLOON_3, "balloon_3", -1 },
	{ SPRITE_BALLOON_4, "balloon_4", -1 }, { SPRITE_BALLOON_5, "balloon_5", -1 }, { SPRITE_BALLOON_6, "balloon_6", -1 },
	{ SPRITE_KUSU_NOTE, "kusu_note", -1 }, { SPRITE_BOMB, "bomb", -1 },
	{ SPRITE_KADON, "kadon", -1 }, { SPRITE_KADON_ANIM, "kadon_anim", SPRITE_KADON },
	{ SPRITE_FUSE, "fuse", -1 }, { SPRITE_FUSE_ANIM, "fuse_anim", SPRITE_FUSE }, { SPRITE_FUSE_INT, "fuse_int", -1 }, { SPRITE_FUSE_END, "fuse_end", -1 },
	{ SPRITE_JUDGE_FACE_PERFECT, "judge_face_perfect", -1 }, { SPRITE_JUDGE_FACE_NICE, "judge_face_nice", -1 },
	{ SPRITE_JUDGE_FACE_BIG_PERFECT, "judge_face_big_perfect", -1 }, { SPRITE_JUDGE_FACE_BIG_NICE, "judge_face_big_nice", -1 },
	{ SPRITE_KUSU_1000, "kusu_1000", -1 }, { SPRITE_KUSU_1200, "kusu_1200", -1 }, { SPRITE_KUSU_5000, "kusu_5000", -1 }, { SPRITE_KUSU_6000, "kusu_6000", -1 },
};
#define FILE_NUM ((int)(sizeof(FILES) / sizeof(FILES[0])))
#define ATLAS_W 512
#define ATLAS_H_MAX 1024
#define IMG_MAX 200

// 大きいくす玉の絵(gfx/kusu.t3s の順)。1 枚ずつ別のテクスチャにする
struct KusuGroup { const char* name; int count; bool fill; };	// fill: 一部のコマだけある時、無いコマに隣のコマを使う(本体の絵と混ざらないように)
static const KusuGroup KUSU[] = { { "kusu_ball", 1, false }, { "kusu_open", 4, true }, { "kusu_num", 10, false }, { "kusu_spark", 13, true }, { "kusu_lines", 3, true }, { "kusu_glow", 1, false } };
#define KUSU_NUM 32
#define KUSU_MAX 512
struct KusuPic { bool on; C3D_Tex tex; Tex3DS_SubTexture sub; C2D_Image im; float cx, cy; };
static KusuPic g_kusu[KUSU_NUM];
static int g_kusu_use[KUSU_NUM];	// 使う絵の番号(-1 = 本体のもの)
static bool g_kusu_on = false;
static std::string g_dir;			// 今のスキンのフォルダ("" = 通常)

static std::string kusu_name(int i) {
	for (const KusuGroup& g : KUSU) {
		if (i < g.count) return g.count > 1 ? g.name + std::to_string(i) : g.name;
		i -= g.count;
	}
	return "";
}

static std::vector<SkinEntry> g_list;
static std::string g_id, g_error;	// 今のスキン("" = 通常)
static C2D_Sprite g_orig[FILE_NUM];	// 本体の絵
static bool g_orig_ready = false;
#ifdef TJA_DEMO
#include "demo.h"
#define SIDES (2 + DEMO_BANK)
#else
#define SIDES 2
#endif
static C3D_Tex g_texs[SIDES];		// 交互に使う。差し替える前の絵は、同じ画面の中でまだ使っているかもしれないので、次に差し替える時に消す
static bool g_tex_ons[SIDES];
static int g_side = 0;
#define g_tex g_texs[g_side]
#define g_tex_on g_tex_ons[g_side]
static Tex3DS_SubTexture g_sub[SIDES][FILE_NUM];

void note_list() { skin_list("note", "note.txt", g_list, "*.png"); }
const std::vector<SkinEntry>& note_skins() { return g_list; }
const std::string& note_error() { return g_error; }

static void restore() {
	if (!g_orig_ready) return;
	for (int i = 0; i < FILE_NUM; i++) g_sprites[FILES[i].sprite] = g_orig[i];
}

// 絵を差し替える。基準点(ふつうは真ん中)は、本体の絵と同じ割合の所
static void set_image(int i, const C2D_Image& im, const float* center) {
	C2D_Sprite& s = g_sprites[FILES[i].sprite];
	const C2D_Sprite& o = g_orig[i];
	const bool own = o.image.tex != NULL && FILES[i].sprite != SPRITE_BOMB;	// 本体の絵が無いもの(と、火花の分だけずらしてある爆弾)は真ん中
	const float cx = center ? center[0] / im.subtex->width : own ? o.params.center.x / o.params.pos.w : 0.5f;
	const float cy = center ? center[1] / im.subtex->height : own ? o.params.center.y / o.params.pos.h : 0.5f;
	C2D_SpriteFromImage(&s, im);
	C2D_SpriteSetCenter(&s, cx, cy);
}

static bool fail(const std::string& name, const char* jp, const char* en) {
	g_error = name + ": " + (g_opt.lang == LANG_JP ? jp : en);
	return false;
}

struct Img { unsigned char* p; int w, h, x, y; };

// note.txt の center の行(center balloon_3 9 31 = 絵の中の (9, 31) を音符の位置に合わせる)
static void read_centers(const std::string& path, int n, std::string (*name)(int), float (*c)[2], bool* has) {
	FILE* f = fopen(path.c_str(), "rb");
	if (!f) return;
	char line[256], nm[64];
	float x, y;
	while (fgets(line, sizeof(line), f)) {
		if (sscanf(line, " center %63s %f %f", nm, &x, &y) != 3 || !(fabsf(x) < 1e4f && fabsf(y) < 1e4f)) continue;
		for (int i = 0; i < n; i++) if (name(i) == nm) { c[i][0] = x; c[i][1] = y; has[i] = true; }
	}
	fclose(f);
}

static bool load(const std::string& dir) {
	Img im[FILE_NUM];
	memset(im, 0, sizeof(im));
	std::vector<int> order;
	bool ok = true;
	for (int i = 0; i < FILE_NUM && ok; i++) {
		const std::string nm = std::string(FILES[i].name) + ".png";
		FILE* f = fopen((dir + nm).c_str(), "rb");
		if (!f) continue;	// 無い絵は本体のまま
		fclose(f);
		im[i].p = image_load_rgba((dir + nm).c_str(), &im[i].w, &im[i].h);
		if (!im[i].p) ok = fail(nm, "PNG として読めません", "cannot read as PNG");
		else if (im[i].w > IMG_MAX || im[i].h > IMG_MAX) ok = fail(nm, "絵が大きすぎます(縦横 200 まで)", "image too large (max 200x200)");
		else order.push_back(i);
	}
	int kusu = 0;	// 大きいくす玉の絵は、ここでは大きさだけを確かめる(読むのは演奏の時)
	for (int i = 0; i < KUSU_NUM && ok; i++) {
		const std::string nm = kusu_name(i) + ".png";
		FILE* f = fopen((dir + nm).c_str(), "rb");
		if (!f) continue;
		fclose(f);
		int w, h;
		if (!image_size((dir + nm).c_str(), &w, &h)) ok = fail(nm, "PNG として読めません", "cannot read as PNG");
		else if (w > KUSU_MAX || h > KUSU_MAX) ok = fail(nm, "絵が大きすぎます(縦横 512 まで)", "image too large (max 512x512)");
		else kusu++;
	}
	if (ok && order.empty() && kusu == 0) ok = fail("note", "使える名前の PNG がありません", "no PNG with a known name");
	int height = 0;
	if (ok) {	// 高い順に、棚に並べるように 1 枚の絵へ詰める(まわりに 1 画素ずつ空ける)
		std::sort(order.begin(), order.end(), [&](int a, int b) { return im[a].h != im[b].h ? im[a].h > im[b].h : a < b; });
		int x = 0, y = 0, row = 0;
		for (int i : order) {
			if (x + im[i].w + 2 > ATLAS_W) { x = 0; y += row; row = 0; }
			im[i].x = x + 1; im[i].y = y + 1;
			x += im[i].w + 2;
			if (im[i].h + 2 > row) row = im[i].h + 2;
		}
		height = tex_pow2(y + row);
		if (height > ATLAS_H_MAX) ok = fail("note", "絵の合計が大きすぎます", "images are too large in total");
	}
	if (ok && !order.empty() && !C3D_TexInit(&g_tex, ATLAS_W, height, GPU_RGBA8)) ok = fail("note", "メモリが足りません", "out of memory");
	if (ok && !order.empty()) {
		g_tex_on = true;
		memset(g_tex.data, 0, g_tex.size);
		float center[FILE_NUM][2];
		bool has_center[FILE_NUM] = {};
		read_centers(dir + "note.txt", FILE_NUM, [](int i) { return std::string(FILES[i].name); }, center, has_center);
		for (int i : order) {
			tex_blit(&g_tex, im[i].x, im[i].y, im[i].p, im[i].w, im[i].h);
			tex_sub(&g_tex, im[i].x, im[i].y, im[i].w, im[i].h, &g_sub[g_side][i]);
			set_image(i, C2D_Image{ &g_tex, &g_sub[g_side][i] }, has_center[i] ? center[i] : NULL);
		}
		C3D_TexFlush(&g_tex);
		C3D_TexSetFilter(&g_tex, GPU_LINEAR, GPU_LINEAR);
		for (int i = 0; i < FILE_NUM; i++) {	// 口パクのコマが無ければ、いつもの絵のまま動かさない
			if (im[i].p || FILES[i].base < 0) continue;
			for (int b = 0; b < FILE_NUM; b++) if (FILES[b].sprite == FILES[i].base && im[b].p) set_image(i, C2D_Image{ &g_tex, &g_sub[g_side][b] }, has_center[b] ? center[b] : NULL);
		}
	}
	for (int i = 0; i < FILE_NUM; i++) if (im[i].p) image_free(im[i].p);
	return ok;
}

void note_apply(bool draw, bool reload) {
	if (!g_orig_ready) {
		for (int i = 0; i < FILE_NUM; i++) g_orig[i] = g_sprites[FILES[i].sprite];
		g_orig_ready = true;
	}
	std::string id;
	if (g_opt.note_on && !g_list.empty()) {
		if (!g_opt.note_random) id = g_opt.note_skin;
		else {
			bool keep = false;
			if (!draw) for (const std::string& p : g_opt.note_pool) if (p == g_id) keep = true;
			id = keep ? g_id : skin_pick(g_list, g_opt.note_pool, g_id);
		}
	}
	const SkinEntry* s = id.empty() ? NULL : skin_find(g_list, id);
	id = s ? s->id : "";
	if (id == g_id && !reload) return;
	g_id = id;
	g_error.clear();
	restore();
	g_side ^= 1;
	if (g_tex_on) C3D_TexDelete(&g_tex);
	g_tex_on = false;
	g_dir = s ? s->dir : "";
	if (s && !load(s->dir)) { skin_log(s->dir, g_error); g_dir.clear(); }
}

bool note_custom(int sprite) {
	const C3D_Tex* t = g_sprites[sprite].image.tex;
	return t != NULL && t == &g_tex;
}

void note_kusu_free() {
	for (KusuPic& p : g_kusu) { if (p.on) C3D_TexDelete(&p.tex); p.on = false; }
	g_kusu_on = false;
}

void note_kusu_load() {
	note_kusu_free();
	if (g_dir.empty()) return;
	float center[KUSU_NUM][2];
	bool has[KUSU_NUM] = {};
	read_centers(g_dir + "note.txt", KUSU_NUM, [](int i) { return kusu_name(i); }, center, has);
	for (int i = 0; i < KUSU_NUM; i++) {
		KusuPic& p = g_kusu[i];
		const std::string path = g_dir + kusu_name(i) + ".png";
		int w, h;
		FILE* f = fopen(path.c_str(), "rb");	// 無い絵は本体のまま
		if (!f) continue;
		fclose(f);
		if (!image_size(path.c_str(), &w, &h) || w > KUSU_MAX || h > KUSU_MAX) continue;
		unsigned char* px = image_load_rgba(path.c_str(), &w, &h);
		if (!px) continue;
		if (C3D_TexInit(&p.tex, tex_pow2(w), tex_pow2(h), GPU_RGBA8)) {	// メモリが足りなければ本体の絵
			p.on = true;
			memset(p.tex.data, 0, p.tex.size);
			tex_blit(&p.tex, 0, 0, px, w, h);
			tex_sub(&p.tex, 0, 0, w, h, &p.sub);
			C3D_TexFlush(&p.tex);
			C3D_TexSetFilter(&p.tex, GPU_LINEAR, GPU_LINEAR);
			C3D_TexSetWrap(&p.tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
			p.im = C2D_Image{ &p.tex, &p.sub };
			p.cx = has[i] ? center[i][0] / w : 0.5f;
			p.cy = has[i] ? center[i][1] / h : i == 0 ? 192.0f / 282.0f : 0.5f;	// 玉の絵は、ひもの分だけ中心が下にある
		}
		image_free(px);
	}
	int base = 0;
	for (const KusuGroup& g : KUSU) {
		for (int i = 0; i < g.count; i++) {
			int use = g_kusu[base + i].on ? base + i : -1;
			for (int d = 1; g.fill && use < 0 && d < g.count; d++) {
				if (i - d >= 0 && g_kusu[base + i - d].on) use = base + i - d;
				else if (i + d < g.count && g_kusu[base + i + d].on) use = base + i + d;
			}
			g_kusu_use[base + i] = use;
		}
		base += g.count;
	}
	g_kusu_on = true;
}

const C2D_Image* note_kusu(int i, float* cx, float* cy) {
	if (!g_kusu_on || i < 0 || i >= KUSU_NUM || g_kusu_use[i] < 0) return NULL;
	const KusuPic& p = g_kusu[g_kusu_use[i]];
	if (cx) *cx = p.cx;
	if (cy) *cy = p.cy;
	return &p.im;
}

#ifdef TJA_DEMO
static C2D_Sprite g_snap[DEMO_BANK][FILE_NUM];
static bool g_snap_on[DEMO_BANK];
static int g_side0 = 0;
static void demo_snap(int slot) { for (int i = 0; i < FILE_NUM; i++) g_snap[slot][i] = g_sprites[FILES[i].sprite]; g_snap_on[slot] = true; }
void note_demo_load(int slot, const std::string& id) {	// note_apply の後に呼ぶ
	const SkinEntry* s = skin_find(g_list, id);
	if (!s) return;
	g_side0 = g_side;
	demo_snap(0);
	restore();
	g_side = 2 + slot;
	if (g_tex_on) C3D_TexDelete(&g_tex);
	g_tex_on = false;
	if (load(s->dir)) demo_snap(slot);
	g_side = g_side0;
	for (int i = 0; i < FILE_NUM; i++) g_sprites[FILES[i].sprite] = g_snap[0][i];
}
void note_demo_set(int slot) {
	if (!g_snap_on[slot]) return;
	g_side = slot ? 2 + slot : g_side0;
	for (int i = 0; i < FILE_NUM; i++) g_sprites[FILES[i].sprite] = g_snap[slot][i];
}
#endif
