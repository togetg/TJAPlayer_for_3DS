// 隠しミニゲーム(選曲画面でコナミコマンド)。ヘビは連打ノーツ、卵はカツ。画像と音はすべて既存のもの
#include "snake.h"
#include "common.h"
#include "draw.h"
#include "audio.h"
#include "ui.h"
#include "option.h"
#include <citro2d.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <string.h>


#define SN_COLS   16
#define SN_ROWS   9
#define SN_CELL   24
#define SN_X0     8					// 盤の左上
#define SN_Y0     22
#define SN_MAX    (SN_COLS * SN_ROWS)

enum { SN_PLAY, SN_OVER, SN_CLEAR };

static int g_sx[SN_MAX], g_sy[SN_MAX];	// [0] が頭
static int g_len;
static int g_dir, g_dir_q[2], g_dir_qn;	// 0=右 1=下 2=左 3=上
static int g_egg_x, g_egg_y;
static int g_score, g_hi;
static int g_state;
static double g_next_t, g_step;
static double g_eat_t = -100, g_over_t;
static float g_eat_x, g_eat_y;

static const int DX[4] = { 1, 0, -1, 0 };
static const int DY[4] = { 0, 1, 0, -1 };

static bool on_snake(int x, int y, int from) {
	for (int i = from; i < g_len; i++) if (g_sx[i] == x && g_sy[i] == y) return true;
	return false;
}

static void place_egg() {
	int free_n = SN_MAX - g_len;
	if (free_n <= 0) { g_state = SN_CLEAR; return; }
	int k = rand() % free_n;
	for (int y = 0; y < SN_ROWS; y++) for (int x = 0; x < SN_COLS; x++) {
		if (on_snake(x, y, 0)) continue;
		if (k-- == 0) { g_egg_x = x; g_egg_y = y; return; }
	}
}

static void reset() {
	g_len = 3;
	for (int i = 0; i < g_len; i++) { g_sx[i] = 5 - i; g_sy[i] = SN_ROWS / 2; }
	g_dir = 0;
	g_dir_qn = 0;
	g_score = 0;
	g_state = SN_PLAY;
	g_step = 0.20;
	g_next_t = sys_time() + 0.6;
	g_eat_t = -100;
	place_egg();
}

void snake_start() {
	srand((unsigned)(sys_time() * 1000));
	reset();
	se_play(SOUND_DON);
}

static void push_dir(int d) {
	int last = g_dir_qn > 0 ? g_dir_q[g_dir_qn - 1] : g_dir;
	if (d == last || (d + 2) % 4 == last) return;	// 同じ向きと真後ろは受け付けない
	if (g_dir_qn < 2) g_dir_q[g_dir_qn++] = d;
}

static void step() {
	if (g_dir_qn > 0) {
		g_dir = g_dir_q[0];
		g_dir_q[0] = g_dir_q[1];
		g_dir_qn--;
	}
	int nx = g_sx[0] + DX[g_dir], ny = g_sy[0] + DY[g_dir];
	bool eat = nx == g_egg_x && ny == g_egg_y;
	// 壁と自分の体。しっぽは同じ時に動くので、食べない時はしっぽのマスへ進んでよい
	bool wall = nx < 0 || nx >= SN_COLS || ny < 0 || ny >= SN_ROWS;
	bool body = false;
	int check = eat ? g_len : g_len - 1;
	for (int i = 0; i < check && !wall && !body; i++) if (g_sx[i] == nx && g_sy[i] == ny) body = true;
	if (wall || body) {
		// 体に当たった時は、頭が体の上に乗った所まで進めてから止める(どこに当たったかわかるように)
		if (body) {
			for (int i = g_len - 1; i > 0; i--) { g_sx[i] = g_sx[i - 1]; g_sy[i] = g_sy[i - 1]; }
			g_sx[0] = nx; g_sy[0] = ny;
		}
		g_state = SN_OVER;
		g_over_t = sys_time();
		if (g_score > g_hi) g_hi = g_score;
		se_play(SOUND_BALLOONBREAK);
		return;
	}
	if (eat && g_len < SN_MAX) g_len++;
	for (int i = g_len - 1; i > 0; i--) { g_sx[i] = g_sx[i - 1]; g_sy[i] = g_sy[i - 1]; }
	g_sx[0] = nx; g_sy[0] = ny;
	if (eat) {
		g_score++;
		if (g_score > g_hi) g_hi = g_score;
		g_eat_t = sys_time();
		g_eat_x = SN_X0 + nx * SN_CELL + SN_CELL / 2.0f;
		g_eat_y = SN_Y0 + ny * SN_CELL + SN_CELL / 2.0f;
		se_play(SOUND_KATSU);
		if (g_step > 0.08) g_step -= 0.006;
		place_egg();
		if (g_state == SN_CLEAR) { g_over_t = sys_time(); se_play(SOUND_BALLOONBREAK); }
	}
}

#ifdef TJA_SNAKETEST
// 開発用: (x, y) から体を通らずに行けるマスの数
static int free_area(int x, int y) {
	static bool seen[SN_ROWS][SN_COLS];
	static int qx[SN_ROWS * SN_COLS], qy[SN_ROWS * SN_COLS];
	memset(seen, 0, sizeof(seen));
	int h = 0, t = 0;
	qx[t] = x; qy[t] = y; t++; seen[y][x] = true;
	while (h < t) {
		int cx = qx[h], cy = qy[h]; h++;
		for (int d = 0; d < 4; d++) {
			int nx = cx + DX[d], ny = cy + DY[d];
			if (nx < 0 || nx >= SN_COLS || ny < 0 || ny >= SN_ROWS || seen[ny][nx] || on_snake(nx, ny, 0)) continue;
			seen[ny][nx] = true;
			qx[t] = nx; qy[t] = ny; t++;
		}
	}
	return t;
}
#endif

bool snake_update(u32 kDown, u32 kHeld, const touchPosition& tp) {

	(void)kHeld;
	if (kDown & (KEY_B | KEY_START)) return true;

	if (g_state == SN_PLAY) {
		if (kDown & (KEY_DRIGHT | KEY_CPAD_RIGHT)) push_dir(0);
		if (kDown & (KEY_DDOWN | KEY_CPAD_DOWN)) push_dir(1);
		if (kDown & (KEY_DLEFT | KEY_CPAD_LEFT)) push_dir(2);
		if (kDown & (KEY_DUP | KEY_CPAD_UP)) push_dir(3);
		if (kDown & KEY_TOUCH) {	// 下画面をタッチ: 真ん中から見た向き
			int dx = tp.px - 160, dy = tp.py - 120;
			if (abs(dx) > abs(dy)) push_dir(dx > 0 ? 0 : 2);
			else push_dir(dy > 0 ? 1 : 3);
		}
		double now = sys_time();
#ifdef TJA_SNAKETEST
		if (now >= g_next_t && g_dir_qn == 0) {	// 開発用: 卵へ向かって自動で動く(体と壁はよける)
			int best = -1, bd = 1 << 30;
			for (int d = 0; d < 4; d++) {
				if ((d + 2) % 4 == g_dir) continue;
				int nx = g_sx[0] + DX[d], ny = g_sy[0] + DY[d];
				if (nx < 0 || nx >= SN_COLS || ny < 0 || ny >= SN_ROWS || on_snake(nx, ny, 0)) continue;
				// 進んだ先の空きマスが体より狭ければ、閉じ込められるので後回しにする
				int dist = abs(nx - g_egg_x) + abs(ny - g_egg_y);
				if (free_area(nx, ny) < g_len) dist += 1000;
				if (dist < bd) { bd = dist; best = d; }
			}
			if (best >= 0 && best != g_dir) push_dir(best);
#ifdef TJA_SNAKEBODY
			// 開発用: 体が 6 以上になったら、右回りに3回曲がって自分の体に当てる
			static int turns = 0;
			if (g_len >= 6 && turns < 3) { g_dir_qn = 0; push_dir((g_dir + 1) % 4); turns++; }
#endif
		}
#endif
		if (now >= g_next_t) {
			step();
			g_next_t = now + g_step;
		}
	}
	else if ((kDown & (KEY_A | KEY_TOUCH)) && sys_time() - g_over_t > 0.5) {
		reset();
		se_play(SOUND_DON);
	}
	return false;
}

static void cell_center(int i, float* x, float* y) {
	*x = SN_X0 + g_sx[i] * SN_CELL + SN_CELL / 2.0f;
	*y = SN_Y0 + g_sy[i] * SN_CELL + SN_CELL / 2.0f;
}

void snake_draw_top() {

	ui_background(TOP_WIDTH, TOP_HEIGHT);
	char buf[48];
	snprintf(buf, sizeof(buf), "SCORE %d", g_score);
	draw_text(SN_X0, 3, 0.5f, 0xFFFFFF, buf);
	snprintf(buf, sizeof(buf), "HI %d", g_hi);
	draw_text(TOP_WIDTH - SN_X0, 3, 0.5f, UI_GOLD, buf, ALIGN_RIGHT);

	// 盤(レーンの色)
	draw_rect(SN_X0 - 2, SN_Y0 - 2, SN_COLS * SN_CELL + 4, SN_ROWS * SN_CELL + 4, 0x000000, 0.5f);
	draw_rect(SN_X0, SN_Y0, SN_COLS * SN_CELL, SN_ROWS * SN_CELL, 0x1B2146);
	for (int x = 1; x < SN_COLS; x++) draw_rect(SN_X0 + x * SN_CELL, SN_Y0, 1, SN_ROWS * SN_CELL, 0x2A3260);
	for (int y = 1; y < SN_ROWS; y++) draw_rect(SN_X0, SN_Y0 + y * SN_CELL, SN_COLS * SN_CELL, 1, 0x2A3260);

	// 卵(カツ)
	if (g_state != SN_CLEAR) {
		float ex = SN_X0 + g_egg_x * SN_CELL + SN_CELL / 2.0f, ey = SN_Y0 + g_egg_y * SN_CELL + SN_CELL / 2.0f;
		float bob = sinf((float)sys_time() * 6) * 1.0f;
		C2D_Sprite& s = g_sprites[SPRITE_KATSU];
		C2D_SpriteSetScale(&s, 0.85f, 0.85f);
		C2D_SpriteSetPos(&s, ex, ey + bob);
		C2D_DrawSprite(&s);
		C2D_SpriteSetScale(&s, 1, 1);
	}

	// 体: 連打ノーツの帯と同じ色(黒い縁と黄色)で、マスの中心どうしを太い線でつなぐ。曲がり角としっぽは丸く
	// 連打ノーツと同じく、頭と体を同じ太さにする(連打の画像は顔・帯とも 26px。体はマスに収まるよう 24px に縮める)
	const float sn_scale = SN_CELL / 26.0f;
	for (int pass = 0; pass < 2; pass++) {
		float r = pass == 0 ? 12.0f : 12.0f - 1.5f * sn_scale;
		int col = pass == 0 ? 0x000000 : 0xFFB500;
		for (int i = g_len - 1; i >= 1; i--) {
			float x0, y0, x1, y1;
			cell_center(i, &x0, &y0);
			cell_center(i - 1, &x1, &y1);
			float lx = x0 < x1 ? x0 : x1, ly = y0 < y1 ? y0 : y1;
			if (y0 == y1) draw_rect(lx, y0 - r, fabsf(x1 - x0), 2 * r, col);
			else draw_rect(x0 - r, ly, 2 * r, fabsf(y1 - y0), col);
			draw_circle(x0, y0, r, col);
		}
		if (pass == 1) {	// 帯の上の明るい筋(連打の帯の光)
			for (int i = g_len - 1; i >= 1; i--) {
				float x0, y0, x1, y1;
				cell_center(i, &x0, &y0);
				cell_center(i - 1, &x1, &y1);
				if (y0 == y1) draw_rect(x0 < x1 ? x0 : x1, y0 - 8, fabsf(x1 - x0), 2, 0xFFD24A);
			}
		}
	}
	// 頭(連打の始まりの顔)
	{
		float hx, hy;
		cell_center(0, &hx, &hy);
		C2D_Sprite& s = g_sprites[SPRITE_ROLL_START];
		// 顔の外側 1px の縁は暗く背景に溶けるので、等倍で白い輪の外側が体の太さ(24px)とそろう
		C2D_SpriteSetPos(&s, hx, hy);
		C2D_DrawSprite(&s);
	}

	// 食べた時の「良」
	double e = sys_time() - g_eat_t;
	if (e >= 0 && e < 0.4) {
		draw_sprite_alpha(SPRITE_EFFECT_PERFECT, g_eat_x, g_eat_y, (float)(1 - e / 0.4));
		draw_sprite(SPRITE_JUDGE_PERFECT, g_eat_x, g_eat_y - 22 - (float)e * 20);
	}

	if (g_state != SN_PLAY) {
		draw_rect(0, 0, TOP_WIDTH, TOP_HEIGHT, 0x000000, 0.55f);
		bool clear = g_state == SN_CLEAR;
		if (!clear) draw_sprite(SPRITE_JUDGE_BAD, TOP_WIDTH / 2, 90);
		draw_text_fit(TOP_WIDTH / 2, 108, 1.0f, clear ? UI_GOLD : 0xFFFFFF, clear ? tr(TEXT_SNAKE_CLEAR) : "GAME OVER", TOP_WIDTH - 20, ALIGN_CENTER);
		snprintf(buf, sizeof(buf), "SCORE %d   HI %d", g_score, g_hi);
		draw_text(TOP_WIDTH / 2, 146, 0.6f, 0xFFFFFF, buf, ALIGN_CENTER);
	}
}

void snake_draw_bottom() {

	ui_background(BOTTOM_WIDTH, BOTTOM_HEIGHT);
	// タッチで向きを変えられることがわかるよう、上下左右に三角を出す
	const float cx = BOTTOM_WIDTH / 2.0f, cy = 106;
	for (int d = 0; d < 4; d++) {
		float x = cx + DX[d] * 80, y = cy + DY[d] * 52;
		draw_circle(x, y, 20, UI_PANEL_HI);
		C2D_DrawTriangle(x + DX[d] * 10, y + DY[d] * 10, color_rgb(UI_ROLL),
			x - DX[d] * 6 + DY[d] * 9, y - DY[d] * 6 + DX[d] * 9, color_rgb(UI_ROLL),
			x - DX[d] * 6 - DY[d] * 9, y - DY[d] * 6 - DX[d] * 9, color_rgb(UI_ROLL), 0);
	}
	draw_sprite(SPRITE_ROLL_START, cx, cy);
	draw_text_fit(cx, 190, 0.45f, 0xFFFFFF, g_state == SN_PLAY ? tr(TEXT_SNAKE_HINT) : tr(TEXT_SNAKE_RETRY), BOTTOM_WIDTH - 12, ALIGN_CENTER);
	draw_text_fit(cx, 210, 0.45f, 0xB8C0E8, tr(TEXT_SNAKE_BACK), BOTTOM_WIDTH - 12, ALIGN_CENTER);
}
