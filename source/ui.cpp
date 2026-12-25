#include "ui.h"
#include "audio.h"
#include "draw.h"
#include <math.h>

int ui_course_color(int course) {

	switch (course) {
	case COURSE_EASY: return 0xFF8A3D;
	case COURSE_NORMAL: return 0x6CC04A;
	case COURSE_HARD: return 0x3FA2E0;
	case COURSE_ONI: return 0xE8407A;
	case COURSE_DAN: return 0xC89A2E;	// 段位
	case COURSE_TOWER: return 0x2E9C8A;	// タワー
	default: return 0x9B5DE5;	// 裏
	}
}

void ui_background(float w, float h) {

	draw_gradient_v(0, 0, w, h, UI_BG_TOP, UI_BG_BOTTOM);
	// 太鼓の面をイメージした大きな円をうっすら重ねる
	draw_circle(w - 40, h - 30, 120, 0xFFFFFF, 0.025f);
	draw_circle(w - 40, h - 30, 80, 0xFFFFFF, 0.025f);
}

float ui_app_name(float x, float y, float size, int align) {
	float w, w2, h;
	text_size(APP_NAME, size, &w, &h);
	text_size("2", size, &w2, &h);
	if (align == ALIGN_CENTER) x -= w / 2;
	else if (align == ALIGN_RIGHT) x -= w;
	draw_text(x, y, size, UI_TEXT, "TJAPlayer for 3DS");
	draw_text(x + w - w2, y, size, UI_TITLE2, "2");
	return w;
}

void ui_header(float w, const char* title, const char* right) {

	draw_rect(0, 0, w, 24, 0x000000, 0.35f);
	draw_rect(0, 24, w, 1, 0xFFFFFF, 0.08f);
	draw_circle(13, 12, 6.5f, 0xFFFFFF);
	draw_circle(13, 12, 4.5f, UI_ACCENT);
	if (title) draw_text(25, 4, 0.5f, UI_TEXT, title);
	else ui_app_name(25, 4, 0.5f);
	if (right) draw_text(w - 8, 5, 0.45f, UI_TEXT_SUB, right, ALIGN_RIGHT);
}

void ui_footer_begin(float w, float h) {
	draw_rect(0, h - 20, w, 20, 0x000000, 0.4f);
	draw_rect(0, h - 21, w, 1, 0xFFFFFF, 0.08f);
}

float ui_hint(float x, float y, const char* key, const char* label) {

	float kw, kh, lw, lh;
	text_size(key, 0.4f, &kw, &kh);
	float bw = kw + 10 < 15 ? 15 : kw + 10;
	draw_round_rect(x, y, bw, 15, 7.5f, 0xFFFFFF, 0.9f);
	draw_text(x + bw / 2, y + 1, 0.4f, UI_BG_BOTTOM, key, ALIGN_CENTER);
	draw_text(x + bw + 4, y + 1, 0.42f, UI_TEXT_SUB, label, ALIGN_LEFT, &lw, &lh);
	return x + bw + 4 + lw + 12;
}

bool ui_button(float x, float y, float w, float h, const char* label, bool selected, const touchPosition& tp, u32 kDown,
	float size) {

	if (selected) draw_round_rect(x, y, w, h, h / 2 > 10 ? 10 : h / 2, UI_ACCENT);
	else draw_round_rect(x, y, w, h, h / 2 > 10 ? 10 : h / 2, UI_PANEL_HI);
	float tw, th;
	text_size(label, size, &tw, &th);
	draw_text_fit(x + w / 2, y + (h - th) / 2, size, selected ? UI_TEXT : 0xD8DCF0, label, w - 8, ALIGN_CENTER);
	bool hit = (kDown & KEY_TOUCH) && hit_rect(tp, x, y, w, h);
	if (hit) se_play(SOUND_CLICK);	// ボタンを触った音(カチッ)
	return hit;
}

void ui_heart(float cx, float cy, float r, int color) {
	// ふちをなめらかにした絵に色を付けて描く(小さい図形で組むと、肩に角が出たり左右の形が違って見えたりする)
	const C2D_Image& img = g_sprites[r < 5.5f ? SPRITE_UI_HEART : SPRITE_UI_HEART_L].image;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, color_rgb(color), 1.0f);
	C2D_DrawImageAt(img, floorf(cx - img.subtex->width * 0.5f + 0.5f), floorf(cy - img.subtex->height * 0.5f + 0.5f), 0.0f, &tint, 1.0f, 1.0f);
}

void ui_star(float cx, float cy, float r, int color) {

	// 小さい星は三角形で描くとふちがぎざぎざでつぶれて見えるので、ふちをなめらかにした画像に色を付けて描く。
	// 位置のずれで形が変わらないよう、ドットにそろえる(どの行も同じ形になる)
	cx = floorf(cx + 0.5f);
	cy = floorf(cy + 0.5f);
	if (r < 9.0f) {
		const C2D_Image& img = g_sprites[SPRITE_UI_STAR].image;
		float s = r / 5.4f;
		if (s > 0.9f && s < 1.1f) s = 1.0f;	// 等倍に近ければ等倍(ぼやけない)
		float w = img.subtex->width * s, h = img.subtex->height * s;
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, color_rgb(color), 1.0f);
		C2D_DrawImageAt(img, floorf(cx - w * 0.5f + 0.5f), floorf(cy - h * 0.5f + 0.5f), 0.0f, &tint, s, s);
		return;
	}
	u32 c = color_rgb(color);
	float px[10], py[10];
	for (int i = 0; i < 10; i++) {
		float a = -(float)M_PI / 2 + i * (float)M_PI / 5;
		float rr = (i % 2 == 0) ? r : r * 0.45f;
		px[i] = cx + cosf(a) * rr;
		py[i] = cy + sinf(a) * rr;
	}
	for (int i = 0; i < 10; i++) {
		int j = (i + 1) % 10;
		C2D_DrawTriangle(cx, cy, c, px[i], py[i], c, px[j], py[j], c, 0.0f);
	}
}

void ui_tri_right(float x, float y, float size, int color) {
	u32 c = color_rgb(color);
	C2D_DrawTriangle(x, y, c, x, y + size, c, x + size * 0.85f, y + size / 2, c, 0.0f);
}

void ui_tri_down(float x, float y, float size, int color) {
	u32 c = color_rgb(color);
	C2D_DrawTriangle(x, y, c, x + size, y, c, x + size / 2, y + size * 0.85f, c, 0.0f);
}

void ui_crown(float cx, float cy, float s, int kind) {

	if (kind <= 0) return;
	// 形: 下の帯(高さ 0.45s) + 上に3つの山。y は中心
	const float top = cy - s * 0.75f, band = cy + s * 0.15f, bottom = cy + s * 0.6f;
	u32 edge = color_rgb(0x1A1D3A);
	// 縁取り(少し大きく暗い色で描いてから中身を重ねる)
	for (int pass = 0; pass < 2; pass++) {
		float g = pass == 0 ? s * 0.16f : 0;
		u32 c0, c1, c2, cb;
		if (pass == 0) c0 = c1 = c2 = cb = edge;
		else if (kind == 1) { c0 = c1 = c2 = color_rgb(0xE6EBF2); cb = color_rgb(0xA9B3C2); }
		else if (kind == 2) { c0 = c1 = c2 = color_rgb(0xFFE07A); cb = color_rgb(0xE8A21C); }
		else { c0 = color_rgb(0xFF5DA2); c1 = color_rgb(0xFFE24A); c2 = color_rgb(0x48D7FF); cb = color_rgb(0x8E6CFF); }
		float l = cx - s - g, r = cx + s + g;
		// 山(左・中・右)
		C2D_DrawTriangle(l, band + g, c0, cx - s * 0.62f, top - g, c0, cx - s * 0.1f, band + g, c0, 0.0f);
		C2D_DrawTriangle(cx - s * 0.5f - g * 0.5f, band + g, c1, cx, top - s * 0.18f - g, c1, cx + s * 0.5f + g * 0.5f, band + g, c1, 0.0f);
		C2D_DrawTriangle(cx + s * 0.1f, band + g, c2, cx + s * 0.62f, top - g, c2, r, band + g, c2, 0.0f);
		// 帯
		if (kind == 3 && pass == 1) {
			C2D_DrawRectangle(l, band - s * 0.05f, 0.0f, (r - l) / 2, bottom - band + s * 0.05f, c0, c1, c0, c1);
			C2D_DrawRectangle(cx, band - s * 0.05f, 0.0f, (r - l) / 2, bottom - band + s * 0.05f, c1, c2, c1, c2);
		}
		else C2D_DrawRectangle(l, band - s * 0.05f, 0.0f, r - l, bottom - band + s * 0.05f + g, cb, cb, cb, cb);
	}
	// 山の先の玉
	draw_circle(cx - s * 0.62f, top, s * 0.17f, 0xFFFFFF);
	draw_circle(cx, top - s * 0.18f, s * 0.17f, 0xFFFFFF);
	draw_circle(cx + s * 0.62f, top, s * 0.17f, 0xFFFFFF);
}

const char* ui_level_suffix(int icon) {
	return icon == 2 ? "+" : icon == 1 ? "-" : "";
}

float ui_star_number(float right, float y, float size, int color, int value, int icon) {

	char buf[16];
	snprintf(buf, sizeof(buf), "%d%s", value, ui_level_suffix(icon));
	float w, h;
	text_size(buf, size, &w, &h);
	float sr = size * 11;
	draw_text(right, y, size, color, buf, ALIGN_RIGHT);
	ui_star(right - w - sr - 1, y + h / 2, sr, color);
	return w + sr * 2 + 1;
}

float ui_star_number_fixed(float right, float y, float size, int color, int value, int icon) {

	char buf[16];
	snprintf(buf, sizeof(buf), "%d%s", value, ui_level_suffix(icon));
	float w, h, mw, mh;
	text_size(buf, size, &w, &h);
	text_size("10+", size, &mw, &mh);
	if (w > mw) mw = w;		// 3 桁などは、その分だけ左へ
	float sr = size * 11;
	draw_text(right - mw, y, size, color, buf, ALIGN_LEFT);
	ui_star(right - mw - sr - 1, y + h / 2, sr, color);
	return mw + sr * 2 + 1;
}

void ui_hints(float x, float y, const char* const* keys, const char* const* labels, int n, float max_w) {

	if (n <= 0) return;
	// 普通の大きさで並べた時の幅を測る
	float kw[16], lw[16], th;
	if (n > 16) n = 16;
	float body = 0;
	for (int i = 0; i < n; i++) {
		text_size(keys[i], 0.4f, &kw[i], &th);
		kw[i] = kw[i] + 10 < 15 ? 15 : kw[i] + 10;
		text_size(labels[i], 0.42f, &lw[i], &th);
		body += kw[i] + 4 + lw[i];
	}
	float gap = 12;
	if (body + gap * (n - 1) > max_w) gap = (max_w - body) / (n - 1);
	if (gap < 6) gap = 6;
	float total = body + gap * (n - 1);
	float s = total > max_w ? max_w / total : 1.0f;		// それでも入らない時は全体を縮める

	for (int i = 0; i < n; i++) {
		float bw = kw[i] * s;
		draw_round_rect(x, y, bw, 15, 7.5f, 0xFFFFFF, 0.9f);
		draw_text_fit(x + bw / 2, y + 1, 0.4f, UI_BG_BOTTOM, keys[i], bw - 2, ALIGN_CENTER);
		draw_text_fit(x + bw + 4 * s, y + 1, 0.42f, UI_TEXT_SUB, labels[i], lw[i] * s + 0.5f);
		x += (kw[i] + 4 + lw[i] + gap) * s;
	}
}
