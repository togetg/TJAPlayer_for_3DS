#include "draw.h"
#include "option.h"

// 文字の深さ。既定(0)では図形と同じく描いた順に重なる。0.5 にすると後から描いた図形より手前に出るが、
// 文字の四角い範囲全体に深さが書かれ、後から描く図形がその範囲だけ欠けるので使わない
static float g_text_depth = 0.0f;
void draw_set_text_on_top(bool on) { g_text_depth = on ? 0.5f : 0.0f; }
#include <math.h>
#include <algorithm>

#define TEXT_BUF_GLYPHS 8192
#define TEXT_MAX_BYTES 400		// 1回に描く文字列の上限(バイト)

static C2D_TextBuf g_textbuf = NULL;
static C2D_TextBuf g_cachebuf = NULL;	// 使い回す文字用(下の text_cache_add)
static int g_cache_num = 0;

static C2D_Font g_lang_font = NULL;		// 中国語・韓国語の文字(下の update_lang_font)
static int g_lang_font_lang = -1;			// 読み込んだ文字の言語(-1 = なし)

void draw_init() {
	g_textbuf = C2D_TextBufNew(TEXT_BUF_GLYPHS);
}

void draw_exit() {
	if (g_textbuf) C2D_TextBufDelete(g_textbuf);
	if (g_cachebuf) C2D_TextBufDelete(g_cachebuf);
	g_cachebuf = NULL;
	g_cache_num = 0;
	g_textbuf = NULL;	if (g_lang_font) C2D_FontFree(g_lang_font);
	g_lang_font = NULL;
	g_lang_font_lang = -1;
}

// ---- 中国語・韓国語の文字
// 本体の文字(日本・北米・欧州の本体では日本語の文字)には簡体字やハングルが無い。設定がその言語の時だけ、
// 本体に入っているその地域の文字を読み込み、それで全部描ける文字列はそれで描く(日本語の曲名などは今の文字のまま)
static u16 g_lang_font_alter = 0;		// 読み込んだ文字に無い字の番号
static u16 g_sys_alter = 0;				// 本体の文字に無い字の番号

// 文字列ごとの結果(0 = 未確認, 1 = 本体の文字, 2 = 言語の文字)。毎フレーム同じ文字列を調べ直さない
#define FONT_PICK_SLOTS 1024
static u32 g_pick_hash[FONT_PICK_SLOTS];
static u8 g_pick_val[FONT_PICK_SLOTS];

static void update_lang_font() {
	int want = (g_opt.lang == LANG_ZH || g_opt.lang == LANG_TW || g_opt.lang == LANG_KO) ? g_opt.lang : -1;
	if (want == g_lang_font_lang) return;
	// フレームの始め(前のフレームを描き終えた後)なので、前の文字を消してよい
	if (g_lang_font) C2D_FontFree(g_lang_font);
	g_lang_font = NULL;
	g_lang_font_lang = want;
	memset(g_pick_val, 0, sizeof(g_pick_val));
	if (want < 0) return;
	CFG_Region r = want == LANG_ZH ? CFG_REGION_CHN : want == LANG_TW ? CFG_REGION_TWN : CFG_REGION_KOR;
	g_lang_font = C2D_FontLoadSystem(r);
	if (g_lang_font) g_lang_font_alter = C2D_FontGetInfo(g_lang_font)->alterCharIndex;
	g_sys_alter = C2D_FontGetInfo(NULL)->alterCharIndex;
}

#ifdef TJA_DEMO
#include "demo.h"
static C2D_Font g_demo_font[2];
void draw_demo_fonts() {
	static const CFG_Region R[2] = { CFG_REGION_CHN, CFG_REGION_KOR };
	for (int i = 0; i < 2; i++) if (!g_demo_font[i]) g_demo_font[i] = C2D_FontLoadSystem(R[i]);
}
static C2D_Font demo_font(const char* text) {	// 本体の文字に無い字がある時だけ、全部そろっている方
	if (!g_demo_font[0] && !g_demo_font[1]) return NULL;
	C2D_Font fs[3] = { NULL, g_demo_font[0], g_demo_font[1] };
	for (int i = 0; i < 3; i++) {
		if (i && !fs[i]) continue;
		const u16 alter = C2D_FontGetInfo(fs[i])->alterCharIndex;
		bool ok = true;
		for (const u8* p = (const u8*)text; *p && ok; ) {
			u32 cp;
			ssize_t n = decode_utf8(&cp, p);
			if (n <= 0) break;
			p += n;
			if (cp >= 0x80 && C2D_FontGlyphIndexFromCodePoint(fs[i], cp) == alter) ok = false;
		}
		if (ok) return fs[i];
	}
	return NULL;
}
#endif

static C2D_Font pick_font(const char* text) {
#ifdef TJA_DEMO
	if (g_lang_font == NULL) return demo_font(text);
#endif
	if (g_lang_font == NULL) return NULL;
	u32 h = 2166136261u;
	bool ascii = true;
	for (const unsigned char* p = (const unsigned char*)text; *p; p++) {
		h = (h ^ *p) * 16777619u;
		if (*p >= 0x80) ascii = false;
	}
	if (ascii) return NULL;		// 英数字だけなら本体の文字(中国語などの文字の英数字は幅が広い)
	int slot = h & (FONT_PICK_SLOTS - 1);
	if (g_pick_val[slot] != 0 && g_pick_hash[slot] == h) return g_pick_val[slot] == 2 ? g_lang_font : NULL;
	// 言語の文字に全部ある時だけ、言語の文字で描く。ただし仮名を含む(日本語の曲名など)は本体の文字の方が自然なので、
	// 本体の文字に無い字がある時だけ言語の文字にする
	bool all = true, kana = false, sys_missing = false;
	const u8* p = (const u8*)text;
	while (*p) {
		u32 cp;
		ssize_t n = decode_utf8(&cp, p);
		if (n <= 0) break;
		p += n;
		if (cp < 0x80) continue;
		if (cp >= 0x3041 && cp <= 0x30FF) kana = true;
		if (all && C2D_FontGlyphIndexFromCodePoint(g_lang_font, cp) == g_lang_font_alter) all = false;
		if (!sys_missing && C2D_FontGlyphIndexFromCodePoint(NULL, cp) == g_sys_alter) sys_missing = true;
	}
	if (kana && !sys_missing) all = false;
	g_pick_hash[slot] = h;
	g_pick_val[slot] = all ? 2 : 1;
	return all ? g_lang_font : NULL;
}

void draw_frame_begin() {
	if (g_textbuf) C2D_TextBufClear(g_textbuf);
	update_lang_font();
}

u32 color_rgb(int color, float alpha) {

	u8 r = (color >> 16) & 0xFF, g = (color >> 8) & 0xFF, b = color & 0xFF;
	if (alpha < 0) alpha = 0;
	if (alpha > 1) alpha = 1;
	return C2D_Color32(r, g, b, (u8)(alpha * 255));
}

static bool parse_text(C2D_Text* t, const char* text) {

	if (g_textbuf == NULL || text == NULL || text[0] == '\0') return false;
	// 画面に入りきらない長さは切る(極端に長い曲名などで毎フレーム重くならないように)。UTF-8 の文字の途中では切らない
	char cut[TEXT_MAX_BYTES + 1];
	size_t len = strlen(text);
	if (len > TEXT_MAX_BYTES) {
		len = TEXT_MAX_BYTES;
		while (len > 0 && ((unsigned char)text[len] & 0xC0) == 0x80) len--;
		memcpy(cut, text, len);
		cut[len] = '\0';
		text = cut;
	}
	if (C2D_TextBufGetNumGlyphs(g_textbuf) + len > TEXT_BUF_GLYPHS) return false;	// あふれ防止
	C2D_TextFontParse(t, pick_font(text), g_textbuf, text);
	C2D_TextOptimize(t);
	return true;
}

void text_size(const char* text, float size, float* w, float* h) {

	C2D_Text t;
	float tw = 0, th = 0;
	if (parse_text(&t, text)) C2D_TextGetDimensions(&t, size, size, &tw, &th);
	if (w) *w = tw;
	if (h) *h = th;
}

void draw_text(float x, float y, float size, int color, const char* text, int align, float* out_w, float* out_h) {

	C2D_Text t;
	float w = 0, h = 0;
	if (!parse_text(&t, text)) {
		if (out_w) *out_w = 0;
		if (out_h) *out_h = 0;
		return;
	}
	C2D_TextGetDimensions(&t, size, size, &w, &h);
	if (align == ALIGN_CENTER) x -= w / 2;
	else if (align == ALIGN_RIGHT) x -= w;
	C2D_DrawText(&t, C2D_WithColor, x, y, g_text_depth, size, size, color_rgb(color));
	if (out_w) *out_w = w;
	if (out_h) *out_h = h;
}

// 重ねて使える(内側は外側との重なりだけ)。画面の座標で持つ
struct ClipRect { float x0, y0, x1, y1, sw; };
static ClipRect g_clip[8];
static int g_clip_n = 0;

static void apply_clip() {
	C2D_Flush();
	if (g_clip_n == 0) { C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0); return; }
	const ClipRect& c = g_clip[g_clip_n - 1];
	// 画面メモリは 240x(画面の幅) を横に倒したもの
	const int sw = (int)c.sw;
	int l = (int)(TOP_HEIGHT - c.y1), t = (int)(sw - c.x1);
	int r = (int)(TOP_HEIGHT - c.y0), b = (int)(sw - c.x0);
	if (l < 0) l = 0;
	if (t < 0) t = 0;
	if (r > TOP_HEIGHT) r = TOP_HEIGHT;
	if (b > sw) b = sw;
	if (r < l) r = l;
	if (b < t) b = t;
	C3D_SetScissor(GPU_SCISSOR_NORMAL, l, t, r, b);
}

void draw_clip_begin(float x, float y, float w, float h, float screen_w) {
	ClipRect c = { x, y, x + w, y + h, screen_w };
	if (g_clip_n > 0) {
		const ClipRect& o = g_clip[g_clip_n - 1];
		if (c.x0 < o.x0) c.x0 = o.x0;
		if (c.y0 < o.y0) c.y0 = o.y0;
		if (c.x1 > o.x1) c.x1 = o.x1;
		if (c.y1 > o.y1) c.y1 = o.y1;
	}
	if (g_clip_n < 8) g_clip[g_clip_n++] = c;
	apply_clip();
}

void draw_clip_end() {
	if (g_clip_n > 0) g_clip_n--;
	apply_clip();
}

void draw_text_fit(float x, float y, float size, int color, const char* text, float max_w, int align, float min_scale) {

	C2D_Text t;
	if (!parse_text(&t, text)) return;
	float w = 0, h = 0;
	C2D_TextGetDimensions(&t, size, size, &w, &h);
	float sx = size;
	if (w > max_w && w > 0) {
		sx = size * max_w / w;
		if (sx < size * min_scale) sx = size * min_scale;
		w = w * sx / size;
	}
	if (align == ALIGN_CENTER) x -= w / 2;
	else if (align == ALIGN_RIGHT) x -= w;
	C2D_DrawText(&t, C2D_WithColor, x, y, g_text_depth, sx, size, color_rgb(color));
}

void draw_gradient_v(float x, float y, float w, float h, int top, int bottom, float alpha) {
	u32 a = color_rgb(top, alpha), b = color_rgb(bottom, alpha);
	C2D_DrawRectangle(x, y, 0.0f, w, h, a, a, b, b);
}

// 角丸の四角形。半透明でも重なりが出ないように、重複しない図形で組み立てる
// 角丸の四角。縁はなめらかにする(draw_round_rect_aa と同じ)
void draw_round_rect(float x, float y, float w, float h, float r, int color, float alpha) {
	draw_round_rect_aa(x, y, w, h, r, color, alpha);
}

void draw_round_rect_aa(float x, float y, float w, float h, float r, int color, float alpha) {

	if (w <= 0 || h <= 0) return;
	if (r > w / 2) r = w / 2;
	if (r > h / 2) r = h / 2;
	if (w < 2 || h < 2) { C2D_DrawRectSolid(x, y, 0.0f, w, h, color_rgb(color, alpha)); return; }	// 細い線はそのまま
	const float F = 1.0f;		// ぼかす幅
	// 中身は縁から 0.5 ドット内側まで(ぼかしと合わせて元の大きさに見える)
	float ix = x + 0.5f, iy = y + 0.5f, iw = w - 1, ih = h - 1, ir = r - 0.5f;
	if (ir < 0) ir = 0;
	u32 c = color_rgb(color, alpha), c0 = color_rgb(color, 0);
	C2D_DrawRectSolid(ix + ir, iy, 0.0f, iw - 2 * ir, ih, c);
	C2D_DrawRectSolid(ix, iy + ir, 0.0f, ir, ih - 2 * ir, c);
	C2D_DrawRectSolid(ix + iw - ir, iy + ir, 0.0f, ir, ih - 2 * ir, c);
	// 縁を一周する点(角は半径に合わせて 3〜12 分割)。中の点と、外へ F だけ出した点で帯を作る
	int SEG = (int)(ir / 1.5f) + 3;
	if (SEG > 12) SEG = 12;
	const float ccx[4] = { ix + iw - ir, ix + iw - ir, ix + ir, ix + ir };
	const float ccy[4] = { iy + ir, iy + ih - ir, iy + ih - ir, iy + ir };
	float px[4 * 13], py[4 * 13], nx[4 * 13], ny[4 * 13];
	int n = 0;
	for (int k = 0; k < 4; k++) {		// 右上 → 右下 → 左下 → 左上(時計回り)
		float a0 = -(float)M_PI / 2 + k * (float)M_PI / 2;
		for (int i = 0; i <= SEG; i++) {
			float a = a0 + i * ((float)M_PI / 2) / SEG;
			nx[n] = cosf(a); ny[n] = sinf(a);
			px[n] = ccx[k] + nx[n] * ir; py[n] = ccy[k] + ny[n] * ir;
			n++;
		}
	}
	for (int k = 0; k < 4; k++) {		// 角の扇形(中身)
		if (ir <= 0) break;
		for (int i = 0; i < SEG; i++) {
			int a = k * (SEG + 1) + i;
			C2D_DrawTriangle(ccx[k], ccy[k], c, px[a], py[a], c, px[a + 1], py[a + 1], c, 0.0f);
		}
	}
	for (int i = 0; i < n; i++) {		// ぼかしの帯(角の間の直線も、次の点との間で埋まる)
		int j = (i + 1) % n;
		float ox0 = px[i] + nx[i] * F, oy0 = py[i] + ny[i] * F, ox1 = px[j] + nx[j] * F, oy1 = py[j] + ny[j] * F;
		C2D_DrawTriangle(px[i], py[i], c, ox0, oy0, c0, px[j], py[j], c, 0.0f);
		C2D_DrawTriangle(px[j], py[j], c, ox0, oy0, c0, ox1, oy1, c0, 0.0f);
	}
}

void draw_circle(float x, float y, float r, int color, float alpha) {
	C2D_DrawCircleSolid(x, y, 0.0f, r, color_rgb(color, alpha));
}

void draw_rect(float x, float y, float w, float h, int color, float alpha) {
	C2D_DrawRectSolid(x, y, 0.0f, w, h, color_rgb(color, alpha));
}

// 絵の左上をドットの境目に合わせる。半端な位置だと線形補間でにじみ、流れる音符の細かい模様がちらつく
// (大きさが奇数の絵を中心で合わせた時も同じ)
static inline float snap_px(float v) { return floorf(v + 0.5f); }
static inline void set_sprite_pos_snapped(C2D_Sprite* s, float x, float y) {
	C2D_SpriteSetPos(s, snap_px(x - s->params.center.x) + s->params.center.x, snap_px(y - s->params.center.y) + s->params.center.y);
}

void draw_sprite_ex(int id, float x, float y, float scale, float alpha, float cx, float cy) {

	if (id < 0 || id >= SPRITES_ALL || !g_sprites[id].image.tex || alpha <= 0) return;
	if (alpha > 1) alpha = 1;
	const C2D_Image& img = g_sprites[id].image;
	float w = img.subtex->width * scale, h = img.subtex->height * scale;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha);
	C2D_DrawImageAt(img, snap_px(x - w * cx), snap_px(y - h * cy), 0.0f, alpha < 1 ? &tint : NULL, scale, scale);
}

// 横と縦で別の倍率で描く。(cx, cy) は絵の中の基準点(0〜1)で、そこが (x, y) に来る
void draw_sprite_xy(int id, float x, float y, float sx, float sy, float cx, float cy) {

	if (id < 0 || id >= SPRITES_ALL || !g_sprites[id].image.tex) return;
	const C2D_Image& img = g_sprites[id].image;
	float w = img.subtex->width * sx, h = img.subtex->height * sy;
	C2D_DrawImageAt(img, x - w * cx, y - h * cy, 0.0f, NULL, sx, sy);
}

// white: 0〜1 で絵を白に寄せる(白く光る演出用)
void draw_sprite_white(int id, float x, float y, float scale, float alpha, float white) {

	if (id < 0 || id >= SPRITES_ALL || !g_sprites[id].image.tex || alpha <= 0) return;
	if (alpha > 1) alpha = 1;
	if (white < 0) white = 0;
	if (white > 1) white = 1;
	const C2D_Image& img = g_sprites[id].image;
	float w = img.subtex->width * scale, h = img.subtex->height * scale;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32f(1, 1, 1, alpha), white);
	C2D_DrawImageAt(img, snap_px(x - w * 0.5f), snap_px(y - h * 0.5f), 0.0f, &tint, scale, scale);
}

void draw_sprite(int id, float x, float y) {

	if (id < 0 || id >= SPRITES_ALL || !g_sprites[id].image.tex) return;
	set_sprite_pos_snapped(&g_sprites[id], x, y);
	C2D_DrawSprite(&g_sprites[id]);
}

void draw_sprite_alpha(int id, float x, float y, float alpha) {

	if (id < 0 || id >= SPRITES_ALL || !g_sprites[id].image.tex) return;
	if (alpha <= 0) return;
	if (alpha > 1) alpha = 1;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha);
	set_sprite_pos_snapped(&g_sprites[id], x, y);
	C2D_DrawSpriteTinted(&g_sprites[id], &tint);
}

bool hit_rect(const touchPosition& tp, float x, float y, float w, float h) {
	return tp.px >= x && tp.px < x + w && tp.py >= y && tp.py < y + h;
}

// ---- 使い回す文字(フレーム毎の文字バッファとは別に持つ)
#define TEXT_CACHE_MAX    32
#define TEXT_CACHE_GLYPHS 512

static C2D_Text g_cache[TEXT_CACHE_MAX];

int text_cache_add(const char* text) {

	if (text == NULL || text[0] == '\0' || g_cache_num >= TEXT_CACHE_MAX) return -1;
	if (g_cachebuf == NULL) g_cachebuf = C2D_TextBufNew(TEXT_CACHE_GLYPHS);
	if (g_cachebuf == NULL) return -1;
	if (C2D_TextBufGetNumGlyphs(g_cachebuf) + strlen(text) > TEXT_CACHE_GLYPHS) return -1;
	C2D_Text& t = g_cache[g_cache_num];
	C2D_TextParse(&t, g_cachebuf, text);
	C2D_TextOptimize(&t);
	return g_cache_num++;
}

void draw_text_cached(int id, float x, float y, float size, int color, int align, int outline) {

	if (id < 0 || id >= g_cache_num) return;
	C2D_Text& t = g_cache[id];
	float w = 0, h = 0;
	C2D_TextGetDimensions(&t, size, size, &w, &h);
	if (align == ALIGN_CENTER) x -= w / 2;
	else if (align == ALIGN_RIGHT) x -= w;
	if (outline >= 0) {
		u32 oc = color_rgb(outline);
		static const float d[4][2] = { {-1,0},{1,0},{0,-1},{0,1} };
		for (int i = 0; i < 4; i++) C2D_DrawText(&t, C2D_WithColor, x + d[i][0], y + d[i][1], g_text_depth, size, size, oc);
	}
	C2D_DrawText(&t, C2D_WithColor, x, y, g_text_depth, size, size, color_rgb(color));
}

// ---- これから描く物の不透明度を alpha 倍にする(1 で元に戻す)。citro2d が使っていない TexEnv の 5段目(4番)で掛ける。
// 切り替えるたびに溜まった頂点を描き出すので、何度も切り替えないこと
static float g_alpha_mul = 1.0f;
void draw_set_alpha_mul(float a) {
	if (a < 0) a = 0;
	if (a > 1) a = 1;
	if (a == g_alpha_mul) return;
	C2D_Flush();
	g_alpha_mul = a;
	C3D_TexEnv* env = C3D_GetTexEnv(4);
	C3D_TexEnvInit(env);
	if (a < 1.0f) {
		C3D_TexEnvSrc(env, C3D_Alpha, GPU_PREVIOUS, GPU_CONSTANT, GPU_PRIMARY_COLOR);
		C3D_TexEnvFunc(env, C3D_Alpha, GPU_MODULATE);
		C3D_TexEnvColor(env, ((u32)(a * 255 + 0.5f) << 24) | 0xFFFFFF);
	}
}

// 四角 (x0,y0)-(x1,y1) の中で、(cx,cy) からの距離が r_in 〜 r_out の所を塗る(r_out が大きければ円の外すべて)
void draw_ring_in_rect(float x0, float y0, float x1, float y1, float cx, float cy, float r_in, float r_out, int color, float alpha) {
	if (x1 <= x0 || y1 <= y0 || r_out <= r_in) return;
	if (cx < x0) cx = x0;
	if (cx > x1) cx = x1;
	if (cy < y0) cy = y0;
	if (cy > y1) cy = y1;
	const int N = 48;
	float ang[N + 4];
	int n = 0;
	for (int i = 0; i < N; i++) ang[n++] = (float)(i * 2 * M_PI / N);
	const float CX[4] = { x0, x1, x1, x0 }, CY[4] = { y0, y0, y1, y1 };
	for (int i = 0; i < 4; i++) {
		float a = atan2f(CY[i] - cy, CX[i] - cx);
		if (a < 0) a += (float)(2 * M_PI);
		ang[n++] = a;
	}
	std::sort(ang, ang + n);
	u32 c = color_rgb(color, alpha);
	auto edge = [&](float a) {	// 中心から a の向きに進んで四角の縁に当たるまでの長さ
		float dx = cosf(a), dy = sinf(a), t = 1e9f;
		if (dx > 1e-6f) t = std::min(t, (x1 - cx) / dx);
		if (dx < -1e-6f) t = std::min(t, (x0 - cx) / dx);
		if (dy > 1e-6f) t = std::min(t, (y1 - cy) / dy);
		if (dy < -1e-6f) t = std::min(t, (y0 - cy) / dy);
		return t < 0 ? 0.0f : t;
	};
	for (int i = 0; i < n; i++) {
		float a0 = ang[i], a1 = i + 1 < n ? ang[i + 1] : ang[0] + (float)(2 * M_PI);
		if (a1 - a0 < 1e-5f) continue;
		float e0 = edge(a0), e1 = edge(a1);
		float i0 = std::min(r_in, e0), o0 = std::min(r_out, e0), i1 = std::min(r_in, e1), o1 = std::min(r_out, e1);
		if (o0 <= i0 && o1 <= i1) continue;
		float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
		C2D_DrawTriangle(cx + c0 * i0, cy + s0 * i0, c, cx + c1 * i1, cy + s1 * i1, c, cx + c1 * o1, cy + s1 * o1, c, 0);
		C2D_DrawTriangle(cx + c0 * i0, cy + s0 * i0, c, cx + c1 * o1, cy + s1 * o1, c, cx + c0 * o0, cy + s0 * o0, c, 0);
	}
}
