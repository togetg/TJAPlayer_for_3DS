#include "draw.h"
#include "option.h"

// 文字の深さ。既定(0)では図形と同じく描いた順に重なる。0.5 にすると後から描いた図形より手前に出るが、
// 文字の四角い範囲全体に深さが書かれ、後から描く図形がその範囲だけ欠けるので使わない
static float g_text_depth = 0.0f;
void draw_set_text_on_top(bool on) { g_text_depth = on ? 0.5f : 0.0f; }
#include <math.h>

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

static C2D_Font pick_font(const char* text) {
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
struct ClipRect { float x0, y0, x1, y1; };
static ClipRect g_clip[8];
static int g_clip_n = 0;

static void apply_clip() {
	C2D_Flush();
	if (g_clip_n == 0) { C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0); return; }
	const ClipRect& c = g_clip[g_clip_n - 1];
	// 上画面の画面メモリは 240x400 を横に倒したもの
	int l = (int)(TOP_HEIGHT - c.y1), t = (int)(TOP_WIDTH - c.x1);
	int r = (int)(TOP_HEIGHT - c.y0), b = (int)(TOP_WIDTH - c.x0);
	if (l < 0) l = 0;
	if (t < 0) t = 0;
	if (r > TOP_HEIGHT) r = TOP_HEIGHT;
	if (b > TOP_WIDTH) b = TOP_WIDTH;
	if (r < l) r = l;
	if (b < t) b = t;
	C3D_SetScissor(GPU_SCISSOR_NORMAL, l, t, r, b);
}

void draw_clip_begin(float x, float y, float w, float h) {
	ClipRect c = { x, y, x + w, y + h };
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
void draw_round_rect(float x, float y, float w, float h, float r, int color, float alpha) {

	if (w <= 0 || h <= 0) return;
	if (r > w / 2) r = w / 2;
	if (r > h / 2) r = h / 2;
	u32 c = color_rgb(color, alpha);
	if (r < 1) {
		C2D_DrawRectSolid(x, y, 0.0f, w, h, c);
		return;
	}
	C2D_DrawRectSolid(x + r, y, 0.0f, w - 2 * r, h, c);
	C2D_DrawRectSolid(x, y + r, 0.0f, r, h - 2 * r, c);
	C2D_DrawRectSolid(x + w - r, y + r, 0.0f, r, h - 2 * r, c);

	static float cs[7], sn[7];
	static bool init = false;
	if (!init) {
		for (int i = 0; i <= 6; i++) {
			cs[i] = cosf(i * (float)M_PI / 12);
			sn[i] = sinf(i * (float)M_PI / 12);
		}
		init = true;
	}
	const float cx[4] = { x + r, x + w - r, x + w - r, x + r };
	const float cy[4] = { y + r, y + r, y + h - r, y + h - r };
	const float dx[4] = { -1, 1, 1, -1 };
	const float dy[4] = { -1, -1, 1, 1 };
	for (int k = 0; k < 4; k++) {
		for (int i = 0; i < 6; i++) {
			C2D_DrawTriangle(cx[k], cy[k], c,
				cx[k] + dx[k] * cs[i] * r, cy[k] + dy[k] * sn[i] * r, c,
				cx[k] + dx[k] * cs[i + 1] * r, cy[k] + dy[k] * sn[i + 1] * r, c, 0.0f);
		}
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

	if (id < 0 || id >= SPRITES_NUMBER || alpha <= 0) return;
	if (alpha > 1) alpha = 1;
	const C2D_Image& img = g_sprites[id].image;
	float w = img.subtex->width * scale, h = img.subtex->height * scale;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha);
	C2D_DrawImageAt(img, snap_px(x - w * cx), snap_px(y - h * cy), 0.0f, alpha < 1 ? &tint : NULL, scale, scale);
}

// 横と縦で別の倍率で描く。(cx, cy) は絵の中の基準点(0〜1)で、そこが (x, y) に来る
void draw_sprite_xy(int id, float x, float y, float sx, float sy, float cx, float cy) {

	if (id < 0 || id >= SPRITES_NUMBER) return;
	const C2D_Image& img = g_sprites[id].image;
	float w = img.subtex->width * sx, h = img.subtex->height * sy;
	C2D_DrawImageAt(img, x - w * cx, y - h * cy, 0.0f, NULL, sx, sy);
}

// white: 0〜1 で絵を白に寄せる(白く光る演出用)
void draw_sprite_white(int id, float x, float y, float scale, float alpha, float white) {

	if (id < 0 || id >= SPRITES_NUMBER || alpha <= 0) return;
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

	if (id < 0 || id >= SPRITES_NUMBER) return;
	set_sprite_pos_snapped(&g_sprites[id], x, y);
	C2D_DrawSprite(&g_sprites[id]);
}

void draw_sprite_alpha(int id, float x, float y, float alpha) {

	if (id < 0 || id >= SPRITES_NUMBER) return;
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
