#include "common.h"
#include "draw.h"
#include "audio.h"
#include "tone.h"
#include "noteskin.h"
#include "bgskin.h"
#include "donchan.h"
#include "dancer.h"
#include "option.h"
#include "select.h"
#include "snake.h"
#include "score.h"
#include "game.h"
#include "ui.h"
#include <algorithm>
#include <sys/stat.h>

C2D_Sprite g_sprites[SPRITES_ALL];
static C2D_SpriteSheet g_sheet = NULL;
static C3D_RenderTarget* g_top = NULL;
static C3D_RenderTarget* g_bottom = NULL;

enum SCENE {
	SCENE_SELECT = 0,
	SCENE_WARNING,
	SCENE_GAME,
	SCENE_RESULT,
	SCENE_LOADING,		// 選曲後、演奏画面に切り替えてから裏で読み込む
	SCENE_SNAKE,		// 隠しミニゲーム(選曲画面でコナミコマンド)
	SCENE_CALIB,		// オフセット調整
};

#define BG_COLOR 0x424242

static volatile bool g_suspend_request = false;
static aptHookCookie g_apt_cookie;

static void apt_callback(APT_HookType hook, void*) {
	if (hook == APTHOOK_ONSUSPEND || hook == APTHOOK_ONSLEEP) g_suspend_request = true;
}

static bool load_sprites() {

	g_sheet = C2D_SpriteSheetLoad("romfs:/gfx/sprites.t3x");
	if (!g_sheet) return false;
	if (C2D_SpriteSheetCount(g_sheet) < SPRITES_NUMBER) return false;

	for (int i = 0; i < SPRITES_NUMBER; i++) {
		C2D_SpriteFromSheet(&g_sprites[i], g_sheet, i);
		C2D_SpriteSetCenter(&g_sprites[i], 0.5f, 0.5f);
	}
	C2D_SpriteSetCenterRaw(&g_sprites[SPRITE_BALLOON], 13, 13);
	C2D_SpriteSetCenterRaw(&g_sprites[SPRITE_BALLOON_ANIM], 13, 13);
	C2D_SpriteSetCenterRaw(&g_sprites[SPRITE_BALLOON_1], 9, 12);
	C2D_SpriteSetCenterRaw(&g_sprites[SPRITE_BALLOON_2], 9, 26);
	C2D_SpriteSetCenterRaw(&g_sprites[SPRITE_BALLOON_3], 9, 31);
	C2D_SpriteSetCenterRaw(&g_sprites[SPRITE_BALLOON_4], 9, 45);
	C2D_SpriteSetCenterRaw(&g_sprites[SPRITE_BALLOON_5], 9, 51);
	C2D_SpriteSetCenterRaw(&g_sprites[SPRITE_BALLOON_6], 9, 59);
	return true;
}

// コナミコマンド ↑↑↓↓←→←→BA が入力されたら true
static bool konami_input(u32 kDown) {
	static const u32 seq[10] = { KEY_DUP, KEY_DUP, KEY_DDOWN, KEY_DDOWN, KEY_DLEFT, KEY_DRIGHT, KEY_DLEFT, KEY_DRIGHT, KEY_B, KEY_A };
	static int pos = 0;
	const u32 keys = KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT | KEY_A | KEY_B | KEY_X | KEY_Y | KEY_L | KEY_R | KEY_START | KEY_SELECT;
	u32 k = kDown & keys;
	if (k == 0) return false;
	if (k == seq[pos]) pos++;
	else if (!(k == KEY_DUP && pos == 2)) pos = (k == seq[0]) ? 1 : 0;	// ↑↑↑ の時は最後の2つを数える
	if (pos == 10) { pos = 0; return true; }
	return false;
}

static void frame_begin() {

	C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
	draw_frame_begin();
	C2D_TargetClear(g_top, color_rgb(BG_COLOR));
	C2D_TargetClear(g_bottom, color_rgb(BG_COLOR));
	C2D_SceneBegin(g_top);
}

static void frame_bottom() {
	C2D_SceneBegin(g_bottom);
}

static void frame_end() {
	C3D_FrameEnd(0);
}
#ifdef TJA_FUZZ
void fuzz_frame(int k) { if (k == 0) frame_begin(); else if (k == 1) frame_bottom(); else frame_end(); }
#endif

// 走査中の進捗表示(1フレーム分描く)
static void draw_loading(int songs) {

	frame_begin();
	ui_background(TOP_WIDTH, TOP_HEIGHT);

	// ロゴ(ノーツと同じく外が白、中が赤)
	float cx = TOP_WIDTH / 2, cy = 78;
	draw_circle(cx, cy, 30, 0xFFFFFF, 0.95f);
	draw_circle(cx, cy, 23, UI_ACCENT);
	ui_app_name(cx, 120, 0.75f, ALIGN_CENTER);
	char buf[64];
	snprintf(buf, sizeof(buf), "ver%s", VERSION);
	draw_text(cx, 146, 0.42f, UI_TEXT_SUB, buf, ALIGN_CENTER);

	// 進み具合の分からないバー(流れる帯)
	const float bx = 110, bw = TOP_WIDTH - 220, by = 176;
	draw_round_rect(bx, by, bw, 6, 3, 0x15183A);
	float t = fmodf((float)sys_time() * 0.8f, 1.0f);
	float seg = 50, x = bx + (bw + seg) * t - seg;
	float x0 = x < bx ? bx : x, x1 = x + seg > bx + bw ? bx + bw : x + seg;
	if (x1 > x0) draw_round_rect(x0, by, x1 - x0, 6, 3, UI_ACCENT);

	snprintf(buf, sizeof(buf), "%s  %d %s", tr(select_list_outdated() ? TEXT_LIST_UPDATING : TEXT_LOADING), songs, tr(TEXT_SONGS_FOUND));
	draw_text(cx, 190, 0.45f, UI_TEXT_SUB, buf, ALIGN_CENTER);
	frame_bottom();
	ui_background(BOTTOM_WIDTH, BOTTOM_HEIGHT);
	frame_end();
}

// 下画面のカード型ウィンドウの土台
static void window_base(float x, float y, float w, float h) {
	draw_rect(0, 0, BOTTOM_WIDTH, BOTTOM_HEIGHT, 0x000000, 0.6f);
	draw_round_rect(x - 1, y - 1, w + 2, h + 2, 13, UI_PANEL_LINE);
	draw_round_rect(x, y, w, h, 12, UI_PANEL);
}

// 下画面のメッセージウィンドウ。OK が押されたら true
// 開発用: make DSPWARNTEST=1 で、音が出る環境でも DSP1 の警告を出す
#ifdef TJA_DSPWARNTEST
#define DSPWARN_TEST 1
#else
#define DSPWARN_TEST 0
#endif

// detail: 本文の下に小さく出す補足(見つからないファイルの名前など)
static bool message_window(const char* text, const touchPosition& tp, u32 kDown, const std::string& detail = std::string()) {

	ui_background(BOTTOM_WIDTH, BOTTOM_HEIGHT);
	window_base(20, 24, BOTTOM_WIDTH - 40, BOTTOM_HEIGHT - 48);
	draw_circle(BOTTOM_WIDTH / 2, 52, 13, UI_GOLD);
	draw_text(BOTTOM_WIDTH / 2, 42, 0.6f, UI_BG_BOTTOM, "!", ALIGN_CENTER);
	draw_text(BOTTOM_WIDTH / 2, 78, 0.48f, UI_TEXT, text, ALIGN_CENTER);
	if (!detail.empty()) draw_text_fit(BOTTOM_WIDTH / 2, 124, 0.42f, UI_TEXT_SUB, detail.c_str(), BOTTOM_WIDTH - 64, ALIGN_CENTER);
	bool ok = ui_button(BOTTOM_WIDTH / 2 - 60, BOTTOM_HEIGHT - 66, 120, 32, "OK", true, tp, kDown);
	return ok || (kDown & KEY_A) != 0;
}

// ポーズ画面。戻り値 -1:なし 0:続ける 1:はじめから 2:曲選択へ
static int g_pause_cursor = 0;
static int pause_window(const touchPosition& tp, u32 kDown) {

	const int items[3] = { TEXT_CONTINUE, TEXT_STARTOVER, TEXT_RETURNSELECT };
	window_base(30, 22, BOTTOM_WIDTH - 60, BOTTOM_HEIGHT - 44);
	draw_text(BOTTOM_WIDTH / 2, 32, 0.55f, UI_TEXT_SUB, tr(TEXT_PAUSE), ALIGN_CENTER);

	if (kDown & KEY_UP) g_pause_cursor = (g_pause_cursor + 2) % 3;
	if (kDown & KEY_DOWN) g_pause_cursor = (g_pause_cursor + 1) % 3;

	int result = -1;
	for (int i = 0; i < 3; i++) {
		if (ui_button(48, 62 + i * 48, BOTTOM_WIDTH - 96, 38, tr(items[i]), i == g_pause_cursor, tp, kDown, 0.55f)) result = i;
	}
	if (kDown & KEY_A) result = g_pause_cursor;
	if (kDown & KEY_B) result = 0;
	return result;
}

static bool g_input_block = false;	// キーボードを閉じた直後の入力を無視する
static bool g_kb_announced = false;	// キーボードを開く前の案内を 1 フレーム出した

// ポーズ解除のカウントダウン(3,2,1 のあと再開)。-1 = カウントダウンしていない
#define RESUME_COUNT 3
static double g_resume_t = -1;
static int g_resume_shown = 0;	// 音を鳴らした数字

static void resume_countdown_start() {
	if (!g_opt.resume_count) { g_resume_t = -1; game_set_paused(false); return; }	// カウントなしの設定なら、すぐ再開
	g_resume_t = sys_time();
	g_resume_shown = 0;
}
static bool resume_counting() { return g_resume_t >= 0; }

// 上画面の中央に残り秒数を出す。終わったら true
static bool resume_countdown_update() {
	double e = sys_time() - g_resume_t;
	if (e >= RESUME_COUNT) {
		g_resume_t = -1;
		return true;
	}
	int n = RESUME_COUNT - (int)e;
	if (n != g_resume_shown) {	// 数字が変わるたびに鳴らす
		g_resume_shown = n;
		se_play(SOUND_COUNTDOWN);
	}
	float f = (float)(e - (int)e);					// 数字ごとの経過(0..1)
	float size = 2.2f + (f < 0.15f ? 0.5f * (1.0f - f / 0.15f) : 0.0f);	// 出た瞬間だけ少し大きく
	draw_circle(TOP_WIDTH / 2, TOP_HEIGHT / 2, 46, 0x000000, 0.55f);
	// 数字は表示する大きさで描いた絵(文字を広げるとぼやけるため)。出た瞬間だけ少し大きく
	if (n >= 1 && n <= 3) draw_sprite_ex(SPRITE_COUNT_1 + n - 1, TOP_WIDTH / 2, TOP_HEIGHT / 2, size / 2.2f);
	return false;
}

// 下画面の太鼓(タッチ)
static int g_touch_count = 0, g_prev_tx = 0, g_prev_ty = 0;

// タッチしたときの太鼓の揺れとエフェクト
#define DRUM_CX 160
#define DRUM_CY 130
#define DRUM_R  104
#define FX_NUM 8
#define FX_LIFE 0.25		// 叩いた所の波紋
#define FLASH_LIFE 0.45		// ドンで太鼓の面、カツで面の外側が光る時間
#define BOUNCE_TIME 0.12
#define BOUNCE_PX 5.0
struct TouchFx { float x, y; bool don; double t; };
static TouchFx g_fx[FX_NUM] = {};
static int g_fx_next = 0;
static double g_bounce_t = -1;

static void touch_fx_add(float x, float y, bool don) {
	double now = sys_time();
	TouchFx& f = g_fx[g_fx_next];
	g_fx_next = (g_fx_next + 1) % FX_NUM;
	f.x = x; f.y = y; f.don = don; f.t = now;
	g_bounce_t = now;
}

// 太鼓を揺らすだけ(ボタン操作用。波紋などは出さない)
static void drum_bounce() {
	g_bounce_t = sys_time();
}

static void touch_fx_clear() {
	for (int i = 0; i < FX_NUM; i++) g_fx[i].t = -1;
	g_bounce_t = -1;
}

// 下画面の、太鼓の面(円)の外側すべてを塗る。円の周りと画面の縁を結ぶ四角形を並べる
// (画面の四隅の向きも区切りに入れるので、隅まで隙間なく塗れる)
static void fill_outside_circle(float cx, float cy, float r, int color, float alpha) {
	const int N = 64;
	float ang[N + 4];
	int n = 0;
	for (int i = 0; i < N; i++) ang[n++] = (float)(i * 2 * M_PI / N);
	const float CX[4] = { 0, (float)BOTTOM_WIDTH, (float)BOTTOM_WIDTH, 0 }, CY[4] = { 0, 0, (float)BOTTOM_HEIGHT, (float)BOTTOM_HEIGHT };
	for (int i = 0; i < 4; i++) {
		float a = atan2f(CY[i] - cy, CX[i] - cx);
		if (a < 0) a += (float)(2 * M_PI);
		ang[n++] = a;
	}
	std::sort(ang, ang + n);
	u32 c = color_rgb(color, alpha);
	auto edge = [&](float a, float* x, float* y) {	// 中心から a の向きに進んで画面の縁に当たる所
		float dx = cosf(a), dy = sinf(a), t = 1e9f;
		if (dx > 1e-6f) t = std::min(t, (BOTTOM_WIDTH - cx) / dx);
		if (dx < -1e-6f) t = std::min(t, -cx / dx);
		if (dy > 1e-6f) t = std::min(t, (BOTTOM_HEIGHT - cy) / dy);
		if (dy < -1e-6f) t = std::min(t, -cy / dy);
		*x = cx + dx * t; *y = cy + dy * t;
	};
	for (int i = 0; i < n; i++) {
		float a0 = ang[i], a1 = i + 1 < n ? ang[i + 1] : ang[0] + (float)(2 * M_PI);
		float c0x = cx + cosf(a0) * r, c0y = cy + sinf(a0) * r, c1x = cx + cosf(a1) * r, c1y = cy + sinf(a1) * r;
		float b0x, b0y, b1x, b1y;
		edge(a0, &b0x, &b0y);
		edge(a1, &b1x, &b1y);
		C2D_DrawTriangle(c0x, c0y, c, c1x, c1y, c, b1x, b1y, c, 0);
		C2D_DrawTriangle(c0x, c0y, c, b1x, b1y, c, b0x, b0y, c, 0);
	}
}

// 太鼓と、その上のエフェクトを描く
static void draw_drum() {

	double now = sys_time();
	float off = 0;
	if (g_bounce_t >= 0) {
		double t = now - g_bounce_t;
		if (t < BOUNCE_TIME) off = (float)(BOUNCE_PX * sin(M_PI * t / BOUNCE_TIME));	// 沈んで戻る
	}
	if (!bgskin_draw_bottom()) ui_background(BOTTOM_WIDTH, BOTTOM_HEIGHT);	// 背景のスキンか、上画面(演奏画面のいつもの背景)と同じ色
	draw_sprite(SPRITE_BOTTOM, BOTTOM_WIDTH / 2, BOTTOM_HEIGHT / 2 + off);

	for (int i = 0; i < FX_NUM; i++) {
		TouchFx& f = g_fx[i];
		if (f.t <= 0) continue;
		double t = now - f.t;
		if (t >= FLASH_LIFE || t < 0) { f.t = -1; continue; }
		int col = f.don ? 0xFF5A3C : 0x3CC8FF;
		{	// ドンは太鼓の面全体、カツは面の外側すべてが光る
			float fa = 1.0f - (float)(t / FLASH_LIFE);
			// ドンは明るい太鼓の面に重ねるので、薄い所が見えにくく短く感じる。消え方をゆるやかにして、カツ(暗い背景)と同じくらいに見せる
			if (f.don) draw_circle(DRUM_CX, DRUM_CY + off, DRUM_R, col, 0.40f * fa * sqrtf(fa));
			else fill_outside_circle(DRUM_CX, DRUM_CY + off, DRUM_R, col, 0.35f * fa * fa);
		}
		if (t >= FX_LIFE) continue;
		float k = (float)(t / FX_LIFE);		// 0 → 1
		float a = 1.0f - k;
		// 叩いた所から広がる波紋(点の輪)と、中心の光
		float r = 10 + 38 * k;
		for (int j = 0; j < 14; j++) {
			float ang = (float)(j * (2 * M_PI / 14));
			draw_circle(f.x + cosf(ang) * r, f.y + off + sinf(ang) * r, 3.2f * a + 0.8f, col, 0.9f * a);
		}
		draw_circle(f.x, f.y + off, 14 * (1 - k * 0.5f), 0xFFFFFF, 0.55f * a);
	}
}
static void touch_drum(const touchPosition& tp, u32 kDown, u32 kHeld, int* don, int* katsu) {

	if (!(kHeld & KEY_TOUCH)) {
		g_touch_count = 0;
		return;
	}
	int dx = tp.px - g_prev_tx, dy = tp.py - g_prev_ty;
	bool slid = !(kDown & KEY_TOUCH) && (dx * dx + dy * dy) > 20 * 20;
	if (kDown & KEY_TOUCH) g_touch_count = 0;
	g_prev_tx = tp.px;
	g_prev_ty = tp.py;

	if (((kDown & KEY_TOUCH) || slid) && g_touch_count < 2) {
		int cx = tp.px - 160, cy = tp.py - 135;
		bool d = cx * cx + cy * cy <= 105 * 105;
		if (d) (*don)++;
		else (*katsu)++;
		touch_fx_add(tp.px, tp.py, d);
		g_touch_count++;
	}
}

static void draw_fps() {

	static double last = 0, acc = 0, fps = 0;
	static int frames = 0;
	double now = sys_time();
	if (last > 0) {
		acc += now - last;
		if (++frames >= 20) {
			fps = acc > 0 ? frames / acc : 0;
			frames = 0;
			acc = 0;
		}
	}
	last = now;
	char buf[16];
	snprintf(buf, sizeof(buf), "%.1ffps", fps);
	draw_text(TOP_WIDTH - 2, 0, 0.45f, 0x00FF00, buf, ALIGN_RIGHT);
}

// ---------------------------------------------------------------- オフセット調整(OpenTaiko と同じく、0.5 秒ごとの音に合わせて叩いたずれの中央値)
#define CAL_IV     0.5		// 音の間隔(秒)
#define CAL_SPEED  300.0f	// 音符の流れる速さ(px/秒)
static double g_cal_t0;
static int g_cal_tick;					// 鳴らした音の数
static double g_cal_play[2];			// 直前の2回の音を鳴らした時刻(g_cal_t0 から)
static std::vector<int> g_cal_ms;		// 叩いたずれ(ms。+ は遅い)
static int g_cal_last;

static void calib_start() {
	g_cal_t0 = sys_time() + 1.0;	// 1 秒後から鳴らす
	g_cal_tick = 0;
	g_cal_play[0] = g_cal_play[1] = -100;
	g_cal_ms.clear();
	g_cal_last = 0;
}

static int calib_median() {
	if (g_cal_ms.empty()) return 0;
	std::vector<int> v = g_cal_ms;
	std::sort(v.begin(), v.end());
	return v[v.size() / 2];
}

// 戻り値: 0 = 続ける 1 = 保存して戻る 2 = 保存せずに戻る
static int calib_update(const touchPosition& tp, u32 kDown, u32 kHeld) {

	double now = sys_time() - g_cal_t0;
	// 音を鳴らす(鳴らした実際の時刻を覚えて、それとのずれを測る)
	while (now >= g_cal_tick * CAL_IV) {
		se_play(SOUND_KATSU);
		g_cal_play[0] = g_cal_play[1];
		g_cal_play[1] = now;
		g_cal_tick++;
	}

	// ---- 上画面
	ui_background(TOP_WIDTH, TOP_HEIGHT);
	ui_header(TOP_WIDTH, tr(TEXT_CALIB), NULL);
	draw_rect(0, 86, TOP_WIDTH, 46, 0x30324A);
	draw_rect(0, 86, TOP_WIDTH, 1, 0x8088B0);
	draw_rect(0, 131, TOP_WIDTH, 1, 0x8088B0);
	draw_sprite(SPRITE_JUDGE_CIRCLE, NOTES_JUDGE_X, NOTES_Y);
	for (int k = g_cal_tick - 1; k < g_cal_tick + 4; k++) {	// 音の時刻に判定枠に来る音符
		if (k < 0) continue;
		float x = (float)(NOTES_JUDGE_X + (k * CAL_IV - now) * CAL_SPEED);
		if (x < -20 || x > TOP_WIDTH + 20) continue;
		draw_rect(x, 86, 1, 46, 0xFFFFFF, 0.6f);
		draw_sprite(SPRITE_DON, x, NOTES_Y);
	}
	draw_text(TOP_WIDTH / 2, 150, 0.5f, UI_TEXT, tr(TEXT_CALIB_HINT), ALIGN_CENTER);
	char buf[96];
	int med = calib_median();
	snprintf(buf, sizeof(buf), tr(TEXT_CALIB_RESULT), med, (int)g_cal_ms.size());
	draw_text(TOP_WIDTH / 2, 174, 0.6f, UI_ACCENT, buf, ALIGN_CENTER);
	if (!g_cal_ms.empty()) {
		snprintf(buf, sizeof(buf), "last %+d ms   offset %+.3f → %+.3f", g_cal_last, g_opt.offset, -med / 1000.0);
		draw_text(TOP_WIDTH / 2, 200, 0.42f, UI_TEXT_SUB, buf, ALIGN_CENTER);
	}
	if (g_opt.disp_fps) draw_fps();

	// ---- 下画面(太鼓をタッチ・ボタンで叩く)
	frame_bottom();
	draw_drum();
	const float bw = 80, bh = 28;
	bool back = ui_button(6, 6, bw, bh, tr(TEXT_HINT_BACK), false, tp, kDown, 0.45f);
	bool save = ui_button(BOTTOM_WIDTH - 6 - bw, 6, bw, bh, tr(TEXT_CALIB_SAVE), true, tp, g_cal_ms.empty() ? 0 : kDown, 0.45f);
	if (back) return 2;
	if (save) return 1;
	if (kDown & KEY_SELECT) return 2;
	if ((kDown & KEY_START) && !g_cal_ms.empty()) return 1;

	int don = 0, katsu = 0;
	for (int i = 0; i < KEYMAP_NUM; i++)
		if (kDown & KEYMAP_MASK[i]) { if (g_opt.keymap[i] == KEYMAP_DON) don++; else if (g_opt.keymap[i] == KEYMAP_KATSU) katsu++; }
	if (don > 0 || katsu > 0) drum_bounce();
	bool on_button = (kDown & KEY_TOUCH) && tp.py < 6 + bh + 4 && (tp.px < 6 + bw + 4 || tp.px > BOTTOM_WIDTH - 10 - bw);
	if (!on_button) touch_drum(tp, kDown, kHeld, &don, &katsu);
	if (don > 0) se_play(SOUND_DON);
	if (katsu > 0) se_play(SOUND_KATSU);
	if (don + katsu > 0 && g_cal_tick > 0) {
		// 近い方の音とのずれ(前後 0.25 秒の範囲)
		double d = now - g_cal_play[1];
		if (d > CAL_IV / 2) d -= CAL_IV;
		int ms = (int)floor(d * 1000 + 0.5);
		if (ms > -250 && ms < 250) {
			g_cal_ms.push_back(ms);
			g_cal_last = ms;
		}
	}
	return 0;
}

int main() {

	romfsInit();
	gfxInitDefault();
	osSetSpeedupEnable(true);
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2);		// 描くものを増やした分、GPU への命令の置き場も広げる
	C2D_Init(C2D_DEFAULT_MAX_OBJECTS * 4);		// 16384 個(game.cpp の DRAW_*_MAX の合計より十分大きく)
	C2D_Prepare();
	g_top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
	g_bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
	draw_init();
	aptHook(&g_apt_cookie, apt_callback, NULL);

	if (!load_sprites()) {
		// 画像が読めない場合はエラーを表示して終了(フリーズさせない)
		consoleInit(GFX_TOP, NULL);
		printf("Failed to load romfs:/gfx/sprites.t3x\n\nPress START to exit.\n");
		while (aptMainLoop()) {
			hidScanInput();
			if (hidKeysDown() & KEY_START) break;
			gspWaitForVBlank();
		}
		gfxExit();
		romfsExit();
		return 0;
	}

	cfguInit();		// 本体の言語(初めての起動)と、中国語・韓国語の文字の読み込みに使う
	mkdir(TJA_ROOT_DIR, 0777);	// 設定・キャッシュ・曲を置くフォルダ(すでにあれば何もしない)
	option_load();
	draw_loading(0);

#ifdef TJA_SELFTEST
	{
#ifdef SEEK_BENCH
		void audio_bench(const char* path, const char* dump, FILE* log, double start_sec);
		FILE* bl = fopen("sdmc:/tja_bench.log", "w");
		if (bl) {
			const char* fs[][2] = {
				{ "sdmc:/mp3seek/cbr.mp3", "sdmc:/mp3seek/cbr.raw" },
				{ "sdmc:/mp3seek/vbr.mp3", "sdmc:/mp3seek/vbr.raw" },
				{ "sdmc:/mp3seek/notag.mp3", "sdmc:/mp3seek/notag.raw" },
			};
			for (auto& f : fs) { audio_bench(f[0], f[1], bl, 60.0); fflush(bl); }
			fprintf(bl, "END\n");
			fclose(bl);
		}
#else
		void run_selftest(const char* root, const char* log_path);
#ifndef SELFTEST_ROOT
#define SELFTEST_ROOT "sdmc:/tjafiles_all"
#endif
		run_selftest(SELFTEST_ROOT, "sdmc:/tja_selftest.log");
		run_selftest(SELFTEST_ROOT, "sdmc:/tja_selftest2.log");	// 2回目(キャッシュ後)の速度
#endif
		draw_exit();
		C2D_SpriteSheetFree(g_sheet);
		C2D_Fini();
		C3D_Fini();
		gfxExit();
		romfsExit();
		return 0;
	}
#endif
	tone_list();
	tone_apply(true);	// 音は audio_init で読む
	note_list();
	note_apply(true);
	bgskin_list();	// 背景を読むのは演奏の前
	bool dsp_ok = audio_init(g_opt.exse);
	donchan_list_skins();	// キャラクター・踊り子のスキンの一覧(読むのは演奏の前)
	dancer_list_skins();
#ifdef TJA_PLAYTEST
	// 開発用: make PLAYTEST=1 PLAYTEST_ROOT=sdmc:/... でビルドすると、そのフォルダの全譜面(鬼)をオートで
	// PLAYTEST_SEC 秒ずつ演奏し、フレーム時間と空きメモリを sdmc:/tja_playtest.log に書いて終了する
	{
#ifdef TJA_PRTEST
#define PLAYTEST_SEC 0		// れんしゅうの小節移動の確認だけ(読み込みの中で行う)
#endif
#ifndef PLAYTEST_SEC
#define PLAYTEST_SEC 20
#endif
		FILE* fp = fopen("sdmc:/tja_playtest.log", "w");
		select_scan(NULL, PLAYTEST_ROOT);
		g_opt.autoplay = true;
		fprintf(fp, "songs=%d free=%lu linear=%lu\n", (int)g_songs.size(), (unsigned long)osGetMemRegionFree(MEMREGION_APPLICATION), (unsigned long)linearSpaceFree());
		fflush(fp);
		for (size_t i = 0; i < g_songs.size() && aptMainLoop(); i++) {
			int c = COURSE_ONI;
			if (!g_songs[i].course[c]) for (c = 0; c < COURSE_NUM && !g_songs[i].course[c]; c++) {}
			if (c >= COURSE_NUM) continue;
			fprintf(fp, "%s: loading\n", g_songs[i].dir.c_str()); fflush(fp);
			double l0 = sys_time();
			int r = game_load(g_songs[i], c);
			double l1 = sys_time();
			fprintf(fp, "  load=%d %.2fs free=%lu\n", r, l1 - l0, (unsigned long)osGetMemRegionFree(MEMREGION_APPLICATION)); fflush(fp);
			if (r != GAME_OK) { game_unload(); continue; }
			double t0 = sys_time(), prev = t0, worst = 0; int frames = 0;
			while (aptMainLoop() && sys_time() - t0 < PLAYTEST_SEC && !game_is_finished()) {
				frame_begin();
				game_update(0, 0);
				frame_bottom();
				draw_drum();
				frame_end();
				double now = sys_time();
				if (now - prev > worst) worst = now - prev;
				prev = now; frames++;
			}
			double el = sys_time() - t0;
			fprintf(fp, "  played %.1fs frames=%d avg_fps=%.1f worst_frame=%.0fms\n", el, frames, frames / el, worst * 1000); fflush(fp);
			game_unload();
			fprintf(fp, "  unloaded free=%lu\n", (unsigned long)osGetMemRegionFree(MEMREGION_APPLICATION)); fflush(fp);
		}
		fprintf(fp, "END\n");
		fclose(fp);
		audio_exit();
		draw_exit();
		C2D_SpriteSheetFree(g_sheet);
		C2D_Fini();
		C3D_Fini();
		gfxExit();
		romfsExit();
		return 0;
	}
#endif
#ifdef TJA_FUZZ
	{ void run_fuzz(); run_fuzz(); while (aptMainLoop()) svcSleepThread(100 * 1000 * 1000LL); }
#endif
	// 2回目からはキャッシュですぐ選曲画面を出し、曲の追加・変更の確認は裏で行う
	// キャッシュが無い時(初めての起動・曲フォルダの変更)も読み込みを待たずに選曲画面を出し、見つかった曲から順に出す
	bool scan_ok = true;
	if (select_load_cache()) {
		select_bg_verify_start();
		select_restore(g_opt.last_song);
	}
	else select_bg_start_initial(g_opt.last_song);
	score_start_loader();

	int scene = SCENE_SELECT;
	int warning_text = -1;
	std::string warning_detail;
	if (!dsp_ok || DSPWARN_TEST) {
		warning_text = TEXT_WARNING_DSP1;
		scene = SCENE_WARNING;
	}
	int song_id = 0, course = COURSE_ONI;
	bool exit_request = !scan_ok;
	double exit_t = -1;		// START で終了した時刻

	while (aptMainLoop() && !exit_request) {

		hidScanInput();
		u32 kDown = hidKeysDown();
		u32 kHeld = hidKeysHeld();
		u32 kRepeat = hidKeysDownRepeat();
		touchPosition tp;
		hidTouchRead(&tp);
#ifdef TJA_AUTOSTART
		{	// 開発用: 起動後に A を自動で押す(エミュレーターで通常の流れの演奏を確かめる)
			static int af = 0;
			af++;
#ifdef TJA_SNAKETEST
			// 開発用: コナミコマンドを入れてミニゲームを動かす
			static const u32 kseq[10] = { KEY_DUP, KEY_DUP, KEY_DDOWN, KEY_DDOWN, KEY_DLEFT, KEY_DRIGHT, KEY_DLEFT, KEY_DRIGHT, KEY_B, KEY_A };
			if (af >= 200 && af < 300 && (af - 200) % 10 == 0) kDown |= kseq[(af - 200) / 10];
#else
			if (af == 240 || af == 330 || (scene == SCENE_SELECT && af > 330 && af % 90 == 0)) kDown |= KEY_A;	// 曲リストの確認中などで取りこぼしても、始まるまで押す
#endif
		}
#endif
		// キーボードを閉じた直後は、決定/キャンセルに使ったボタンやタッチが離されるまで入力を無視する
		// (押したままのAで曲が始まる、Bで検索が消える、などを防ぐ)
		if (g_input_block) {
			if (kHeld == 0) g_input_block = false;
			kDown = kHeld = kRepeat = 0;
		}

		if (g_suspend_request) {
			g_suspend_request = false;
			if (scene == SCENE_GAME && !game_is_paused()) {
				game_set_paused(true);
				g_pause_cursor = 0;
			}
			g_resume_t = -1;	// カウントダウン中ならポーズ画面に戻す
		}

		// キーボードは描画フレームの外で開く。開くまで数秒かかることがあるので、先に 1 フレーム「開いています」を出し、
		// 裏の曲リストの確認(SD の読み込み)を止めてから開く
		bool kb_notice = false;
		if (scene == SCENE_SELECT && (select_search_pending() || option_input_pending())) {
			if (!g_kb_announced) {
				g_kb_announced = true;
				kb_notice = true;
				select_bg_hold(true);
				select_preview_stop();
			}
			else {
				for (int i = 0; i < 150 && !select_bg_idle(); i++) svcSleepThread(10 * 1000 * 1000LL);	// 最大 1.5 秒
			}
		}
		if (scene == SCENE_SELECT && !kb_notice) {
			bool kb = select_handle_search();
			kb = option_handle_input() || kb;
			if (kb) {
				g_input_block = true;
				kDown = kHeld = kRepeat = 0;
			}
			if (g_kb_announced) {
				g_kb_announced = false;
				select_bg_hold(false);
			}
		}
		if (kb_notice) kDown = kHeld = kRepeat = 0;

		frame_begin();

		// 曲リストの裏の確認は、読み込み・演奏・結果の画面では止める(演奏が重くならないように)
		{	// 成績の読み込みも同じく止める
			bool playing = scene == SCENE_LOADING || scene == SCENE_GAME || scene == SCENE_RESULT || scene == SCENE_CALIB;
			select_bg_pause(playing);
			score_loader_pause(playing);
		}

		switch (scene) {

		case SCENE_WARNING: {
			ui_background(TOP_WIDTH, TOP_HEIGHT);
			ui_header(TOP_WIDTH, NULL, NULL);
			frame_bottom();
			if (message_window(tr(warning_text), tp, kDown, warning_detail)) scene = SCENE_SELECT;
			break;
		}

		case SCENE_SELECT: {
			select_bg_poll();
			// コナミコマンド(↑↑↓↓←→←→BA)で隠しミニゲーム。最後の A は選曲に渡さない
			if (konami_input(kDown)) {
				snake_start();
				scene = SCENE_SNAKE;
				kDown = kRepeat = 0;
			}
			int r = select_update(kDown, kRepeat, &song_id, &course);
			if (r == SELRESULT_EXIT) {	// 終了する時の画面(後片付けが終わるまで出ている)
				ui_background(TOP_WIDTH, TOP_HEIGHT);
				draw_text(TOP_WIDTH / 2, 96, 0.85f, UI_TEXT, "Thank you for Playing!", ALIGN_CENTER);
				ui_app_name(TOP_WIDTH / 2, 134, 0.45f, ALIGN_CENTER);
				exit_t = sys_time();
				frame_bottom();
				ui_background(BOTTOM_WIDTH, BOTTOM_HEIGHT);
				exit_request = true;
				break;
			}
			if (g_opt.disp_fps) draw_fps();
			if (kb_notice) {	// キーボードを開くまでの案内(キーボードが出るまでこの画面のまま)
				draw_rect(0, 0, TOP_WIDTH, TOP_HEIGHT, 0x000000, 0.35f);
				draw_round_rect(TOP_WIDTH / 2 - 130, TOP_HEIGHT / 2 - 22, 260, 44, 12, UI_PANEL_HI);
				draw_text_fit(TOP_WIDTH / 2, TOP_HEIGHT / 2 - 9, 0.55f, UI_TEXT, tr(TEXT_KB_OPENING), 240, ALIGN_CENTER);
			}
			frame_bottom();
			option_draw(tp, kDown);
			if (option_calib_requested()) {
				select_preview_stop();
				calib_start();
				touch_fx_clear();
				scene = SCENE_CALIB;
				break;
			}
			if (r == SELRESULT_START) {
				// 先に演奏画面へ切り替え、曲を止める・設定の保存・譜面と音源の読み込みは裏で行う(画面を止めない)
				g_opt.last_song = select_current_key();
				select_reset_course_mode();
				game_load_begin(select_fresh_song(g_songs[song_id]), course);
				touch_fx_clear();
				scene = SCENE_LOADING;
			}
			break;
		}

		case SCENE_CALIB: {
			int r = calib_update(tp, kDown, kHeld);
			if (r == 1) g_opt.offset = -calib_median() / 1000.0;	// 遅れて叩くなら、音符を遅らせる(OpenTaiko と同じ向き)
			if (r != 0) { touch_fx_clear(); scene = SCENE_SELECT; }
			break;
		}

		case SCENE_SNAKE: {
			bool back = snake_update(kDown, kHeld, tp);
			snake_draw_top();
			if (g_opt.disp_fps) draw_fps();
			frame_bottom();
			snake_draw_bottom();
			if (back) scene = SCENE_SELECT;
			break;
		}

		case SCENE_LOADING: {
			int lr = GAME_OK;
			bool done = game_load_poll(&lr);
			game_draw_loading();
			frame_bottom();
			draw_drum();
			if (done) {
				if (lr == GAME_OK) {
					scene = SCENE_GAME;
					g_resume_t = -1;
					g_pause_cursor = 0;
				}
				else {
					warning_text = (lr == GAME_WAVE_NOT_FOUND) ? TEXT_WARNING_WAVE_NO_EXIST :
						(lr == GAME_WAVE_NOT_OGG) ? TEXT_WARNING_WAVE_NOT_OGG : TEXT_WARNING_CHART_ERROR;
					// 音楽ファイルの問題なら、TJA の WAVE: に書かれたファイル名も出す
					warning_detail.clear();
					if (lr == GAME_WAVE_NOT_FOUND || lr == GAME_WAVE_NOT_OGG)
						warning_detail = game_error_file().empty() ? std::string(tr(TEXT_NO_WAVE)) : "WAVE: " + game_error_file();
					scene = SCENE_WARNING;
				}
			}
			break;
		}

		case SCENE_GAME: {
			int don = 0, katsu = 0;
			if (!game_is_paused()) {
				for (int i = 0; i < KEYMAP_NUM; i++) {
					if (kDown & KEYMAP_MASK[i]) {
						if (g_opt.keymap[i] == KEYMAP_DON) don++;
						else if (g_opt.keymap[i] == KEYMAP_KATSU) katsu++;
					}
				}
				// ボタンで叩いた時は太鼓を揺らすだけ(タッチ用の波紋・光は出さない)
				if (don > 0 || katsu > 0) drum_bounce();
				touch_drum(tp, kDown, kHeld, &don, &katsu);
				// オートでも叩いた音は鳴らす(判定はしない)
				if (don > 0) se_play(SOUND_DON);
				if (katsu > 0) se_play(SOUND_KATSU);
				if (kDown & (KEY_START | KEY_SELECT)) {
					game_set_paused(true);
					g_pause_cursor = 0;
					don = katsu = 0;
				}
			}
			else if (resume_counting()) {
				// カウントダウン中に START/SELECT でポーズ画面に戻る
				if (kDown & (KEY_START | KEY_SELECT)) g_resume_t = -1;
				kDown = 0;
			}
			else if ((kDown & KEY_START) || (!game_is_practice() && (kDown & KEY_SELECT))) {	// れんしゅうの SELECT は前のしおり
				game_practice_prepare_resume();
				resume_countdown_start();
				kDown = 0;
			}

			game_update(don, katsu);
			if (resume_counting() && resume_countdown_update()) game_set_paused(false);
			if (g_opt.disp_fps) draw_fps();

			frame_bottom();
			draw_drum();

			if (game_is_paused() && !resume_counting()) {
				int p = game_is_practice() ? game_practice_window(tp, kDown, kRepeat) : pause_window(tp, kDown);
				if (p == 0) { game_practice_prepare_resume(); resume_countdown_start(); }
				else if (p == 1) {
					game_restart();
					touch_fx_clear();
				}
				else if (p == 2) {
					g_resume_t = -1;
					game_unload();
					scene = SCENE_SELECT;
				}
				if (p >= 0) se_play(SOUND_DON);
			}
			else if (game_is_finished()) {
				scene = SCENE_RESULT;
				// オートでなければ記録する(TJAPlayer3 と同じ .score.ini)
				GameResult gr;
				game_get_result(&gr);
				bool rec = false;
				bool save = !g_opt.autoplay && !game_is_practice();	// れんしゅうは記録しない(曲のはやさを変えた時は記録する)
				if (save) rec = score_record(song_id, course, gr);
				game_set_result_info(score_crown_of(gr), rec, save);
			}
			break;
		}

		case SCENE_RESULT: {
			game_draw_result();
			frame_bottom();
			if (!bgskin_draw_bottom()) ui_background(BOTTOM_WIDTH, BOTTOM_HEIGHT);	// 演奏中と同じ背景
			draw_sprite(SPRITE_BOTTOM, BOTTOM_WIDTH / 2, BOTTOM_HEIGHT / 2);
			if (kDown & (KEY_START | KEY_A)) {
				game_unload();
				scene = SCENE_SELECT;
			}
			break;
		}
		}

		frame_end();
	}

	// 終了処理: 音楽スレッドを止めてから順に解放する
	// 読み込み中に終了した時は、裏の読み込みが終わるのを待つ
	if (scene == SCENE_LOADING) {
		int lr;
		while (!game_load_poll(&lr)) svcSleepThread(10 * 1000 * 1000LL);
	}
	select_bg_stop();
	select_preview_stop();
	score_stop_loader();
	game_unload();
	if (scan_ok) g_opt.last_song = select_pending_key().empty() ? select_current_key() : select_pending_key();	// 前回の曲がまだ見つかっていなければ、そのまま残す	// 終了時に選んでいた曲を保存
	option_save_if_changed();
	audio_exit();
	while (exit_t >= 0 && sys_time() - exit_t < 0.8) svcSleepThread(10 * 1000 * 1000LL);	// 終了の画面が読めるように
	aptUnhook(&g_apt_cookie);
	draw_exit();
	C2D_SpriteSheetFree(g_sheet);
	C2D_Fini();
	C3D_Fini();
	cfguExit();
	gfxExit();
	romfsExit();
	return 0;
}
