#include "common.h"
#include "draw.h"
#include "audio.h"
#include "option.h"
#include "select.h"
#include "snake.h"
#include "score.h"
#include "game.h"
#include "ui.h"

C2D_Sprite g_sprites[SPRITES_NUMBER];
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

// 走査中の進捗表示(1フレーム分描く)
static void draw_loading(int songs) {

	frame_begin();
	ui_background(TOP_WIDTH, TOP_HEIGHT);

	// ロゴ(ノーツと同じく外が白、中が赤)
	float cx = TOP_WIDTH / 2, cy = 78;
	draw_circle(cx, cy, 30, 0xFFFFFF, 0.95f);
	draw_circle(cx, cy, 23, UI_ACCENT);
	draw_text(cx, 120, 0.75f, UI_TEXT, "TJAPlayer for 3DS 2", ALIGN_CENTER);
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

// ---- 曲の走査は別スレッドで行い、その間メインスレッドはローディング画面を毎フレーム描く
static volatile int g_scan_songs = 0;
static volatile bool g_scan_quit = false;
static volatile bool g_scan_done = false;

static bool scan_progress(int songs) {
	g_scan_songs = songs;
	return !g_scan_quit;
}

static void scan_thread(void*) {
	select_scan(scan_progress);
	g_scan_done = true;
}

// 戻り値: false = 走査中にアプリの終了を求められた
static bool scan_songs_with_loading() {

	g_scan_songs = 0;
	g_scan_quit = false;
	g_scan_done = false;
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	Thread th = threadCreate(scan_thread, NULL, 256 * 1024, prio + 1 < 0x3F ? prio + 1 : 0x3F, -2, false);
	if (th == NULL) {		// スレッドが作れなければその場で走査する
		select_scan(NULL);
		return true;
	}
	bool ok = true;
	while (!g_scan_done) {
		if (!aptMainLoop()) {
			g_scan_quit = true;
			ok = false;
			break;
		}
		draw_loading(g_scan_songs);
	}
	threadJoin(th, U64_MAX);
	threadFree(th);
	return ok;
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

// ポーズ解除のカウントダウン(3,2,1 のあと再開)。-1 = カウントダウンしていない
#define RESUME_COUNT 3
static double g_resume_t = -1;
static int g_resume_shown = 0;	// 音を鳴らした数字

static void resume_countdown_start() { g_resume_t = sys_time(); g_resume_shown = 0; }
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
	char buf[12];
	snprintf(buf, sizeof(buf), "%d", n);
	draw_circle(TOP_WIDTH / 2, TOP_HEIGHT / 2, 46, 0x000000, 0.55f);
	float w, h;
	text_size(buf, size, &w, &h);
	draw_text(TOP_WIDTH / 2 + 2, TOP_HEIGHT / 2 - h / 2 + 2, size, 0x000000, buf, ALIGN_CENTER);
	draw_text(TOP_WIDTH / 2, TOP_HEIGHT / 2 - h / 2, size, UI_TEXT, buf, ALIGN_CENTER);
	return false;
}

// 下画面の太鼓(タッチ)
static int g_touch_count = 0, g_prev_tx = 0, g_prev_ty = 0;

// タッチしたときの太鼓の揺れとエフェクト
#define DRUM_CX 160
#define DRUM_CY 130
#define DRUM_R  104
#define FX_NUM 8
#define FX_LIFE 0.25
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

// 太鼓と、その上のエフェクトを描く
static void draw_drum() {

	double now = sys_time();
	float off = 0;
	if (g_bounce_t >= 0) {
		double t = now - g_bounce_t;
		if (t < BOUNCE_TIME) off = (float)(BOUNCE_PX * sin(M_PI * t / BOUNCE_TIME));	// 沈んで戻る
	}
	ui_background(BOTTOM_WIDTH, BOTTOM_HEIGHT);	// 上画面(演奏画面のいつもの背景)と同じ色
	draw_sprite(SPRITE_BOTTOM, BOTTOM_WIDTH / 2, BOTTOM_HEIGHT / 2 + off);

	for (int i = 0; i < FX_NUM; i++) {
		TouchFx& f = g_fx[i];
		if (f.t <= 0) continue;
		double t = now - f.t;
		if (t >= FX_LIFE || t < 0) { f.t = -1; continue; }
		float k = (float)(t / FX_LIFE);		// 0 → 1
		float a = 1.0f - k;
		int col = f.don ? 0xFF5A3C : 0x3CC8FF;
		if (f.don) draw_circle(DRUM_CX, DRUM_CY + off, DRUM_R, col, 0.35f * a * a);	// 面全体が光る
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
	option_load();
	draw_loading(0);

#ifdef TJA_SELFTEST
	{
#ifdef SEEK_BENCH
		void audio_bench(const char* path, const char* dump, FILE* log, double start_sec);
		FILE* bl = fopen("sdmc:/tja_bench.log", "w");
		if (bl) {
			const char* fs[][2] = {
				{ "sdmc:/tjafiles/[27]10がしゃどくろ/がしゃどくろ.ogg", "sdmc:/seek_ogg.raw" },
				{ "sdmc:/tjafiles/ZZfmt_MP3/song.mp3", "sdmc:/seek_mp3.raw" },
				{ "sdmc:/tjafiles/ZZfmt_MP3ID3/song.mp3", "sdmc:/seek_mp3id3.raw" },
				{ "sdmc:/tjafiles/ZZfmt_WAV16/song.wav", "sdmc:/seek_wav16.raw" },
				{ "sdmc:/tjafiles/ZZfmt_WAVADPCM/song.wav", "sdmc:/seek_adpcm.raw" },
				{ "sdmc:/tjafiles/ZZfmt_AIFF/song.aiff", "sdmc:/seek_aiff.raw" },
				{ "sdmc:/tjafiles/ZZfmt_FLAC/song.flac", "sdmc:/seek_flac.raw" },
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
	bool dsp_ok = audio_init();
#ifdef TJA_PLAYTEST
	// 開発用: make PLAYTEST=1 PLAYTEST_ROOT=sdmc:/... でビルドすると、そのフォルダの全譜面(鬼)をオートで
	// PLAYTEST_SEC 秒ずつ演奏し、フレーム時間と空きメモリを sdmc:/tja_playtest.log に書いて終了する
	{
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
	// 2回目からはキャッシュですぐ選曲画面を出し、曲の追加・変更の確認は裏で行う
	bool scan_ok = true;
	if (select_load_cache()) select_bg_verify_start();
	else scan_ok = scan_songs_with_loading();
	select_restore(g_opt.last_song);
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

		if (scene == SCENE_SELECT) {	// キーボードは描画フレームの外で開く
			bool kb = select_handle_search();
			kb = option_handle_input() || kb;
			if (kb) {
				g_input_block = true;
				kDown = kHeld = kRepeat = 0;
			}
		}

		frame_begin();

		// 曲リストの裏の確認は、読み込み・演奏・結果の画面では止める(演奏が重くならないように)
		{	// 成績の読み込みも同じく止める
			bool playing = scene == SCENE_LOADING || scene == SCENE_GAME || scene == SCENE_RESULT;
			select_bg_pause(playing);
			score_loader_pause(playing);
		}

		switch (scene) {

		case SCENE_WARNING: {
			ui_background(TOP_WIDTH, TOP_HEIGHT);
			ui_header(TOP_WIDTH, "TJAPlayer for 3DS 2", NULL);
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
			if (g_opt.disp_fps) draw_fps();
			frame_bottom();
			option_draw(tp, kDown);
			if (r == SELRESULT_EXIT) exit_request = true;
			else if (r == SELRESULT_START) {
				// 先に演奏画面へ切り替え、曲を止める・設定の保存・譜面と音源の読み込みは裏で行う(画面を止めない)
				g_opt.last_song = select_current_key();
				select_reset_course_mode();
				game_load_begin(g_songs[song_id], course);
				touch_fx_clear();
				scene = SCENE_LOADING;
			}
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
			else if (kDown & (KEY_START | KEY_SELECT)) {
				resume_countdown_start();
				kDown = 0;
			}

			game_update(don, katsu);
			if (resume_counting() && resume_countdown_update()) game_set_paused(false);
			if (g_opt.disp_fps) draw_fps();

			frame_bottom();
			draw_drum();

			if (game_is_paused() && !resume_counting()) {
				int p = pause_window(tp, kDown);
				if (p == 0) resume_countdown_start();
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
				if (!g_opt.autoplay) rec = score_record(song_id, course, gr);
				game_set_result_info(score_crown_of(gr), rec, !g_opt.autoplay);
			}
			break;
		}

		case SCENE_RESULT: {
			game_draw_result();
			frame_bottom();
			ui_background(BOTTOM_WIDTH, BOTTOM_HEIGHT);	// 演奏中と同じ背景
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
	if (scan_ok) g_opt.last_song = select_current_key();	// 終了時に選んでいた曲を保存
	option_save_if_changed();
	audio_exit();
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
