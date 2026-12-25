#pragma once
#include "common.h"

enum TEXT_ALIGN {
	ALIGN_LEFT = 0,
	ALIGN_CENTER,
	ALIGN_RIGHT,
};

void draw_init();
void draw_exit();
void draw_frame_begin();	// フレーム毎の文字バッファをクリア

// color は 0xRRGGBB
void draw_text(float x, float y, float size, int color, const char* text, int align = ALIGN_LEFT,
	float* out_w = NULL, float* out_h = NULL);
void text_size(const char* text, float size, float* w, float* h);
void draw_rect(float x, float y, float w, float h, int color, float alpha = 1.0f);
u32 color_rgb(int color, float alpha = 1.0f);

void draw_sprite(int id, float x, float y);
void draw_sprite_alpha(int id, float x, float y, float alpha);

// 横幅が max_w を超える文字列は横方向に縮める(最小で size の 55%)
void draw_text_fit(float x, float y, float size, int color, const char* text, float max_w, int align = ALIGN_LEFT, float min_scale = 0.55f);
// 曲名用: 少しだけ縮め、それでも入らなければ右へはみ出す(画面の外まで)。上に難易度などを重ねて描く前提
#define TITLE_MIN_SCALE 0.8f

// 上画面で、この四角の外には描かない(文字は図形より手前に出るので、難易度の下に曲名を隠す時に使う)
void draw_clip_begin(float x, float y, float w, float h, float screen_w = TOP_WIDTH);	// screen_w: 描いている画面の幅(下画面は BOTTOM_WIDTH)
void draw_clip_end();
void draw_gradient_v(float x, float y, float w, float h, int top, int bottom, float alpha = 1.0f);
void draw_round_rect(float x, float y, float w, float h, float r, int color, float alpha = 1.0f);
// 縁をなめらかにした角丸の四角(縁の外側 1 ドットを透明へぼかす。角も細かく分ける)。難易度の札など小さく目立つ所に使う
void draw_round_rect_aa(float x, float y, float w, float h, float r, int color, float alpha = 1.0f);
void draw_circle(float x, float y, float r, int color, float alpha = 1.0f);

// 拡大・半透明・基準点つきで画像を描く。(cx, cy) は基準点の位置(左上 0 〜 右下 1)
void draw_sprite_ex(int id, float x, float y, float scale = 1.0f, float alpha = 1.0f, float cx = 0.5f, float cy = 0.5f);
void draw_sprite_xy(int id, float x, float y, float sx, float sy, float cx, float cy);
void draw_sprite_white(int id, float x, float y, float scale, float alpha, float white);

bool hit_rect(const touchPosition& tp, float x, float y, float w, float h);

// 毎フレーム同じ文字を描く用(起動時に一度だけ解析して使い回す)。戻り値は番号(-1 = 失敗)
int text_cache_add(const char* text);
// 番号の文字を描く。outline が 0 以上なら、その色(0xRRGGBB)で縁取りする
void draw_text_cached(int id, float x, float y, float size, int color, int align = ALIGN_LEFT, int outline = -1);

// false の間に描いた文字は、後から描く図形(音符など)の下になる
void draw_set_text_on_top(bool on);

// これから描く物の不透明度を alpha 倍にする(1 で元に戻す。描き終わったら必ず戻す)
void draw_set_alpha_mul(float a);
// 四角 (x0,y0)-(x1,y1) の中で、(cx,cy) からの距離が r_in 〜 r_out の所を塗る(r_out を大きくすれば円の外すべて)
void draw_ring_in_rect(float x0, float y0, float x1, float y1, float cx, float cy, float r_in, float r_out, int color, float alpha);
