#include <sys/stat.h>
#include "game.h"
#include "ui.h"
#include "audio.h"
#include "draw.h"
#include "option.h"
#include "util.h"
#include "select.h"
#include "score.h"
#include "bgimage.h"
#include <algorithm>
#include <math.h>
#include <string.h>

#define AUTO_ROLL_INTERVAL  (1.0 / 15.0)	// オート時の連打間隔(秒)。TJAPlayer3 と同じ 1秒15打
#define AUTO_BALLOON_INTERVAL (1.0 / 30.0)	// オート時の風船を叩く最短の間隔(秒)。OpenTaiko と同じ 1秒30打
#define LEAD_IN_TIME        1.0				// 最初のノーツが流れてくるまでの余裕(秒)
#define JUDGE_DISP_TIME     0.5
#define FINISH_WAIT         1.0
#define SENOTE_BAND_H       14					// レーン下の帯の高さ(ノーツの文字を出す)
#define SENOTE_Y            133.0f			// ノーツの文字の上端
#define SENOTE_SIZE         0.4f

enum JUDGE_KND {
	J_PERFECT = 0,
	J_SPECIAL_PERFECT,
	J_NICE,
	J_SPECIAL_NICE,
	J_BAD,
	J_THROUGH,
	J_ROLL,
	J_BIG_ROLL,
	J_BALLOON,
	J_BALLOON_BREAK,
	J_KUSU_BREAK,
};

static Chart g_chart;
static bool g_loaded = false;
static std::string g_wave_path;

// ---- 時計
static double g_origin;			// game_time = sys_time() - g_origin
static bool g_paused;
static double g_paused_at;
static double g_now;
static double g_finish_time;	// 終了条件を満たした時刻(-1 = 未)
// 曲の終わりの演出(クリア成功・フルコンボ・クリア失敗)
enum { ENDFX_CLEAR, ENDFX_FULLCOMBO, ENDFX_FAILED };
static double g_endfx_t;		// 始まった時刻(-1 = まだ)
static int g_endfx_kind;
static double endfx_length() { return g_endfx_kind == ENDFX_FULLCOMBO ? 3.8 : 2.6; }

// ---- 進行
static size_t g_note_ptr, g_bar_ptr, g_event_ptr, g_branch_ptr;
// 時刻を過ぎても画面に残る小節線(拍で動く方式で BPM・小節が負の時や、判定枠が動いた時。OpenTaiko は画面にある間は描く)
static std::vector<size_t> g_bar_linger;
static std::vector<size_t> g_bar_beat_past;	// BPM が負になる譜面で、時刻が過ぎた拍で流れる小節線(拍が戻ると画面に戻ってくるので捨てない)
static bool g_beat_back;
#define BAR_LINGER_MAX 32
static bool draw_bar(size_t i, double t, bool draw = true);
static int g_branch;			// 現在の分岐(普通/玄人/達人)
static bool g_levelhold;
static bool g_gogo;
static double g_gogo_t = -1e9;	// ゴーゴータイムが始まった/終わった時刻(炎とレーンの出入りの演出)
static std::vector<int> g_draw_list;
static double g_note_ahead = 60, g_bar_ahead = 30;	// 何秒先のノーツ・小節線まで描くか(譜面の一番遅いノーツから決める)

// ---- スコア
static int g_init, g_diff;
static int g_base_init, g_base_diff;	// 譜面全体から求めた初項・公差(段位道場で曲ごとの値が無い時に使う)
static int g_combo, g_max_combo, g_score;
static double g_anim_lag_until;	// これより前は口パクを1つ前の段階のままにする
// 足した点数(スコアの上に小さく出す。OpenTaiko の CActImplScore と同じ流れ): 値と出した時刻
struct AddPop { int value; double t; bool bonus; };
static const int ADDPOP_MAX = 16;
static AddPop g_addpop[ADDPOP_MAX];
static int g_addpop_next;
static double g_score_bump_t = -10;	// スコアの数字を縦に少し伸ばす演出
static void addpop_push(int value, bool bonus) {
	if (value <= 0) return;
	g_addpop[g_addpop_next] = { value, g_now, bonus };
	g_addpop_next = (g_addpop_next + 1) % ADDPOP_MAX;
	if (!bonus) g_score_bump_t = g_now;
}
static double g_combo_bump_time = -1;	// コンボが増えた時刻(数字を一瞬伸ばす演出用)
static int g_perfect, g_nice, g_bad, g_total_roll;
static int g_adlib_hit, g_mine_hit;	// アドリブ・爆弾を叩いた数(段位の条件)
static int g_sec_roll, g_sec_perfect, g_sec_nice, g_sec_bad, g_sec_score;	// #SECTION からの集計(分岐用)
static int g_cur_roll;			// 表示中の連打数
static int g_cur_balloon;		// 表示中の風船の残り
static double g_roll_disp_until;

// ---- ゲージ(GAUGEINCR で1打の増え方が小数になることがあるので double)
static double g_gauge, g_gauge_perfect, g_gauge_nice, g_gauge_bad;
static int g_gauge_norma, g_gauge_soul;

// ---- 譜面の演出命令
static float g_jx = (float)NOTES_JUDGE_X, g_jy = (float)NOTES_Y;	// 判定枠の位置(#JPOSSCROLL で動く)
static size_t g_jpos_ptr;
static bool g_jpos_active;
static float g_jpos_fx, g_jpos_fy, g_jpos_tx, g_jpos_ty;
static double g_jpos_start, g_jpos_dur;
static size_t g_tempo_ptr;
static TempoPoint g_tempo_cur;
// ノーツの口パクを数え始めた時刻(OpenTaiko の ctChipAnime を作り直した時): 始まり・最初の小節線・#BPMCHANGE
static double g_anim_reset_t;
static bool g_anim_bar_reset;
static double g_beat_now;			// 今の位置(16分音符 = 1。BMSCROLL/HBSCROLL 用)
static size_t g_lyric_ptr;
static bool g_info_hide_credit;			// 曲名の欄の譜面作者を1行目に出す(歌詞が出ている間)
static int g_lyric_idx;				// 表示中の #LYRIC(-1 = なし)
static bool g_branch_shown;			// HIDDENBRANCH: 分岐するまで分岐を見せない

// ---- 段位道場(#NEXTSONG)
static bool g_dan;					// 段位道場の譜面
static int g_dan_seg = -1;			// 音源を開いている曲
static double g_music_base = 0;		// 今の音源を鳴らし始める譜面の時刻(普通の譜面は 0)
static double g_dan_fade = -1;		// 次の曲へ移る前に音を小さくし始めた時刻
static bool g_dan_failed;			// 途中で不合格が決まって終わった
static int g_dan_total;				// 段位道場の音符の数(残りの数を出すため)
static std::string g_song_dir;
struct ExamState {
	int value;
	bool red, gold;		// 今の値で 合格 / 金合格 か
	bool reached;		// 不合格が決まった
};
#define EXAM_MAX 32
static ExamState g_exam[EXAM_MAX];
// OpenTaiko: 曲ごとの成績(その曲だけの合格条件のため)
#define SEG_MAX 64
// 真打配点(OpenTaiko の Gen4 ShinUchi): 1打の点。段位道場は曲ごと
static int g_shin_add[SEG_MAX], g_shin_cur;
struct SegStat { int perfect, nice, bad, roll, score, combo, max_combo, total, adlib, mine; };
static SegStat g_segst[SEG_MAX];

// 読み込みに失敗した時の音楽ファイル名(TJA の WAVE: に書かれた名前)
static std::string g_error_file;
const std::string& game_error_file() { return g_error_file; }


// ---- タワー(OpenTaiko の COURSE:Tower)
static bool g_tower;
static bool g_life_on;		// ライフ制(タワー・LIFE: のある .tjc のコース)
static int g_life, g_life_max;
static double g_life_inv_until = -100;	// 当たってから少しの間は減らない
static double g_life_hit_t = -100;
static bool g_tower_over;				// ライフが無くなって終わった
// 階(OpenTaiko と同じく小節線を 1 本越えるごとに 1 階上がる。最上階 = 小節の数)
static int g_floor, g_floor_total;
static size_t g_floor_ptr;
static double g_floor_t = -100;			// 最後に階が上がった時刻

// ---- #SPLITLANE(OpenTaiko)
static bool g_split_on;
static bool g_doron;		// #ENABLEDORON の時刻を過ぎた(OpenTaiko と同じく、その間は流れている音符をすべて隠す)
static double g_split_t = -100;

static void kusu_sheet_load();
static void kusu_sheet_free();

// ---- 演出
static int g_judge_kind;
static double g_judge_time;
static int g_balloon_break_frames;

// ---- くす玉
enum { KUSU_FX_NONE = 0, KUSU_FX_BREAK, KUSU_FX_MISS };
static int g_kusu_fx;				// 割れた / 割れなかった の演出
static double g_kusu_fx_t;			// 演出を始めた時刻
static double g_kusu_hit_t = -10;	// 最後に叩いた時刻(揺らす)
static bool g_kusu_late;			// 境目を過ぎてから割った(ボーナスが小さい)
static bool g_kusu_fx_gogo;			// 割った時がゴーゴータイム(6000 点)

static inline bool visible_branch(int b) {
	return b == BRANCH_COMMON || b == g_branch;
}

static inline bool is_hit_note(int type) {
	return (type >= NOTE_DON && type <= NOTE_BIG_KATSU) || type == NOTE_KADON;
}

static inline bool is_balloon(int type) {
	return type == NOTE_BALLOON || type == NOTE_KUSUDAMA || type == NOTE_FUSE;
}

// 爆弾・アドリブ(叩いても叩かなくてもよい音符。数には入れない)
static inline bool is_free_note(int type) {
	return type == NOTE_BOMB || type == NOTE_ADLIB;
}

// ---- 爆弾・アドリブの表示
enum { TJ_NONE = 0, TJ_ADLIB, TJ_BOMB };
static int g_text_judge;			// 文字で出す判定
static double g_text_judge_t = -10;
static double g_boom_t = -10;		// 爆発した時刻
static float g_boom_x, g_boom_y;

static inline int round_down10(double v) {
	int i = (int)v;
	return i - i % 10;
}

// ---------------------------------------------------------------- 時計

static double clock_now() {
	return g_paused ? g_paused_at : sys_time() - g_origin;
}

static void clock_set(double t) {
	g_origin = sys_time() - t;
	if (g_paused) g_paused_at = t;
}

// ---------------------------------------------------------------- 描画範囲
// 画面に入る時刻 = 判定時刻 - (画面端までの距離 / 速さ)。BPM や SCROLL が極端に小さいノーツは
// 何十秒も前から流れてくるので、譜面の中で一番早く画面に入るものに合わせて描く範囲を決める
// #DIRECTION の向き(未来のノーツがある側。TJAPlayer3 と同じく縦は画面の下が正)
static const float DIR_X[8] = { 1, 0, 0, 1, 1, -1, -1, -1 };
static const float DIR_Y[8] = { 0, -1, 1, -1, 1, 0, -1, 1 };

// 速さ(px/秒。横 vx・縦 vy)のものが画面に入ってから判定枠に来るまでの時間
static double ahead_of(float vx, float vy) {
	const double VIEW_MAX = 600;
	double a = VIEW_MAX;
	if (fabsf(vx) >= 0.01f) a = std::min(a, (TOP_WIDTH + 80.0) / fabsf(vx));
	if (fabsf(vy) >= 0.01f) a = std::min(a, (TOP_HEIGHT + 80.0) / fabsf(vy));
	return a;
}

static void obj_velocity(float speed, float speed_y, float bms, float bms_y, float bpm, int dir, int smode, float* vx, float* vy) {
	if (smode != SCROLL_NORMAL) {	// 拍で動くので、その時の BPM での速さで見積もる
		speed = bms * bpm / 15.0f;
		speed_y = bms_y * bpm / 15.0f;
	}
	*vx = speed * DIR_X[dir & 7];
	*vy = speed_y != 0 ? speed_y : speed * DIR_Y[dir & 7];
}

// 音符・小節線ごとに、何秒先から描くか(遅い物が1つあるだけで、全部を毎フレーム調べないように)
static std::vector<float> g_note_ahead_v, g_bar_ahead_v;

static void calc_view_ahead() {
	g_note_ahead = 10;
	g_bar_ahead = 10;
	g_note_ahead_v.assign(g_chart.notes.size(), 10.0f);
	g_bar_ahead_v.assign(g_chart.bars.size(), 10.0f);
	for (size_t i = 0; i < g_chart.notes.size(); i++) {
		const Note& n = g_chart.notes[i];
		float vx, vy;
		obj_velocity(n.speed, n.speed_y, n.bms_speed, n.bms_speed_y, n.bpm, n.dir, n.smode, &vx, &vy);
		double a = ahead_of(vx, vy);
		if (n.move > 0) a = 600;			// 動き出すまで画面内で止まっている
		if (n.appear > 0 && n.appear < a) a = n.appear;
		if (a > g_note_ahead) g_note_ahead = a;
		if (a > g_note_ahead_v[i]) g_note_ahead_v[i] = (float)a;
	}
	double bpm = g_chart.bpm > 0 ? g_chart.bpm : 120;
	for (size_t i = 0; i < g_chart.bars.size(); i++) {
		const BarLine& b = g_chart.bars[i];
		float vx, vy;
		obj_velocity(b.speed, b.speed_y, b.bms_speed, b.bms_speed_y, (float)bpm, b.dir, b.smode, &vx, &vy);
		double a = ahead_of(vx, vy);
		if (a > g_bar_ahead) g_bar_ahead = a;
		if (a > g_bar_ahead_v[i]) g_bar_ahead_v[i] = (float)a;
	}
	double k = 1.0;
	if (g_chart.scroll_mode != SCROLL_NORMAL) {
		// BPM が途中で下がると見積もりより早く入ってくるので余裕を持たせる
		double mn = bpm;
		for (size_t i = 0; i < g_chart.tempo.size(); i++) if (g_chart.tempo[i].bpm > 0 && g_chart.tempo[i].bpm < mn) mn = g_chart.tempo[i].bpm;
		k = bpm / mn;
		g_note_ahead *= k;
		g_bar_ahead *= k;
	}
	// 1 つずつの見積もりにも同じ余裕を持たせ、上限は全体と同じ 600 秒
	for (size_t i = 0; i < g_note_ahead_v.size(); i++) g_note_ahead_v[i] = (float)std::min(600.0, g_note_ahead_v[i] * k * 1.5 + 1.0);
	for (size_t i = 0; i < g_bar_ahead_v.size(); i++) g_bar_ahead_v[i] = (float)std::min(600.0, g_bar_ahead_v[i] * k * 1.5 + 1.0);
	if (g_note_ahead > 600) g_note_ahead = 600;
	if (g_bar_ahead > 600) g_bar_ahead = 600;
}

// ---------------------------------------------------------------- 位置
// 判定枠から見た位置。dt = 判定までの秒、db = 判定までの拍(16分音符 = 1)
// 流れる距離を、物ごとの位置(丸め) - 共通の進み(丸め) で出す(snap の時)
// 音符ごとにばらばらに丸めると、隣どうしの間隔が 1 ドット広がったり縮んだりして見えるので、
// 同じ速さの物は間隔が常に同じ整数になるようにする。ref は今の時刻(拍)
static inline double snap_dist(double ref, double d, double v) {
	return floor((ref + d) * v + 0.5) - floor(ref * v + 0.5);
}
static void obj_offset(double dt, double db, float speed, float speed_y, float bms, float bms_y, int dir, int smode, float* ox, float* oy,
	double ref_t = 0, double ref_b = 0, bool snap = false) {

	double d, dy;
	if (smode == SCROLL_NORMAL) {	// 方式は音符・小節線ごと(譜面の途中で切り替わる)
		d = snap ? snap_dist(ref_t, dt, speed) : dt * speed;
		dy = snap ? snap_dist(ref_t, dt, speed_y) : dt * speed_y;
	}
	else {
		d = snap ? snap_dist(ref_b, db, bms) : db * bms;
		dy = snap ? snap_dist(ref_b, db, bms_y) : db * bms_y;
	}
	*ox = (float)(d * DIR_X[dir & 7]);
	*oy = (float)(speed_y != 0 || bms_y != 0 ? dy : d * DIR_Y[dir & 7]);
}

// ノーツが今見えるか(#SUDDEN の出現時刻)
static inline bool note_appeared(const Note& n, double t) {
	return !(n.appear > 0 && t < n.time - n.appear);
}

// ノーツの先頭と(連打なら)終わりの画面上の位置
// #SPLITLANE: ドンは上、カッは下へずらす(OpenTaiko と同じく音符の 1/3 ほど)。0.2 秒かけて動く
#define SPLIT_DY 8.0f
static float split_amount() {
	double f = (g_now - g_split_t) / 0.2;
	if (f < 0) f = 0;
	if (f > 1) f = 1;
	return (float)(g_split_on ? f : 1 - f);
}
static float split_offset(int type) {
	if (!g_split_on && g_now - g_split_t >= 0.2) return 0;
	float a = split_amount() * SPLIT_DY;
	switch (type) {
	case NOTE_DON: case NOTE_BIG_DON: return -a;
	case NOTE_KATSU: case NOTE_BIG_KATSU: return a;
	}
	return 0;
}

static void note_pos(const Note& n, double t, float* x, float* y, float* x2, float* y2) {

	double dt = n.time - t, db = n.beat - g_beat_now;
	double dt_end = n.end_time - t, db_end = n.end_beat - g_beat_now;
	bool snap = true;
	if (n.move > 0 && dt > n.move) {
		snap = false;	// 止まっている間は、そのまま丸める(共通の進みで丸めると止まった物が震える)	// #SUDDEN: 動き出すまでは判定の move 秒前の位置で止まる
		double sdt = dt - n.move, sdb = db - n.move * n.bpm / 15.0;
		dt = n.move;
		db = n.move * n.bpm / 15.0;
		dt_end -= sdt;
		db_end -= sdb;
		(void)sdb;
	}
	float ox, oy;
	float sy = split_offset(n.type);
	obj_offset(dt, db, n.speed, n.speed_y, n.bms_speed, n.bms_speed_y, n.dir, n.smode, &ox, &oy, t, g_beat_now, snap);
	*x = g_jx + ox;
	*y = g_jy + oy + sy;
	if (x2) {
		if (n.has_end) obj_offset(dt_end, db_end, n.end_speed, n.end_speed_y, n.end_bms, n.end_bms_y, n.end_dir, n.smode, &ox, &oy, t, g_beat_now, snap);
		else obj_offset(dt_end, db_end, n.speed, n.speed_y, n.bms_speed, n.bms_speed_y, n.dir, n.smode, &ox, &oy, t, g_beat_now, snap);
		*x2 = g_jx + ox;
		*y2 = g_jy + oy + sy;
	}
}

// 横に流れる普通の配置か(ノーツの下の文字や小節線をレーンに合わせて描ける)
static inline bool is_plain_lane(int dir, float speed_y, float bms_y) {
	return dir == 0 && speed_y == 0 && bms_y == 0 && g_jy == (float)NOTES_Y;
}

// ---------------------------------------------------------------- 演出命令の進行

static void update_tempo(double t) {

	const std::vector<TempoPoint>& tp = g_chart.tempo;
	while (g_tempo_ptr < tp.size() && tp[g_tempo_ptr].time <= t) {
		const TempoPoint& p = tp[g_tempo_ptr++];
		if (p.branch == BRANCH_COMMON || p.branch == g_branch) {
			g_tempo_cur = p;
			// 負の BPM で時刻が戻った変更は、今から数え直す(OpenTaiko は通過した時に作り直す)
			if (p.bpmchange) g_anim_reset_t = (p.time > t - 0.05) ? p.time : t;
		}
	}
	if (!g_anim_bar_reset && !g_chart.bars.empty() && t >= g_chart.bars[0].time) {
		g_anim_bar_reset = true;
		if (g_chart.bars[0].time > g_anim_reset_t) g_anim_reset_t = g_chart.bars[0].time;
	}
	g_beat_now = g_tempo_cur.beat + (t - g_tempo_cur.time) * g_tempo_cur.bpm / 15.0;
}

// 判定枠の位置(画面から外れないように切り詰める前の値)。移動の起点はこちらで計算する
static double jpos_pos_at(double t, bool y) {
	double from = y ? g_jpos_fy : g_jpos_fx, to = y ? g_jpos_ty : g_jpos_tx;
	if (!g_jpos_active) return to;
	double f = g_jpos_dur > 0 ? (t - g_jpos_start) / g_jpos_dur : 1.0;
	if (f > 1) f = 1;
	if (f < 0) f = 0;
	return from + (to - from) * f;
}

static void update_jpos(double t) {

	const std::vector<JposMove>& jp = g_chart.jpos;
	while (g_jpos_ptr < jp.size() && jp[g_jpos_ptr].time <= t) {
		const JposMove& m = jp[g_jpos_ptr++];
		if (!(m.branch == BRANCH_COMMON || m.branch == g_branch)) continue;
		// 動いている途中で次が来たら、その命令の時刻での位置から動き直す(OpenTaiko と同じく、前の移動は途中で打ち切り)。
		// 同じフレームに何個来ても、前の移動(一瞬で動くものも)を取りこぼさない
		double fx = jpos_pos_at(m.time, false), fy = jpos_pos_at(m.time, true);
		g_jpos_fx = (float)fx;
		g_jpos_fy = (float)fy;
		g_jpos_tx = (float)(fx + m.dx);
		g_jpos_ty = (float)(fy + m.dy);
		g_jpos_start = m.time;
		g_jpos_dur = m.duration;
		g_jpos_active = true;
	}
	if (g_jpos_active || g_jpos_ptr > 0) {
		double x = jpos_pos_at(t, false), y = jpos_pos_at(t, true);
		if (g_jpos_active && (g_jpos_dur <= 0 || t - g_jpos_start >= g_jpos_dur)) g_jpos_active = false;
		// 画面から大きく外れないようにする(表示だけ。次の移動の起点は切り詰めない位置)
		if (x < -200) x = -200;
		if (x > TOP_WIDTH + 200) x = TOP_WIDTH + 200;
		if (y < -200) y = -200;
		if (y > TOP_HEIGHT + 200) y = TOP_HEIGHT + 200;
		g_jx = (float)x;
		g_jy = (float)y;
	}
}

static void update_lyrics(double t) {

	const std::vector<Lyric>& ly = g_chart.lyrics;
	while (g_lyric_ptr < ly.size() && ly[g_lyric_ptr].time <= t) {
		const Lyric& l = ly[g_lyric_ptr];
		if (l.branch == BRANCH_COMMON || l.branch == g_branch) g_lyric_idx = (int)g_lyric_ptr;
		g_lyric_ptr++;
	}
}

// ---------------------------------------------------------------- スコア計算(初項・公差・ゲージ)

// 魂ゲージの増え方・ノルマ・満タンの値(コースとレベルで決まる。perfect = 良1回の増え方)
static void gauge_params(int course, int level, double perfect, double* nice, double* bad, int* norma, int* soul) {

	switch (course) {
	case COURSE_EASY:
		*nice = perfect * 3 / 4;
		*bad = perfect / 2;
		if (level <= 1) { *norma = 3600; *soul = 6000; }
		else if (level <= 3) { *norma = 3800; *soul = 6333; }
		else { *norma = 4400; *soul = 7333; }
		break;
	case COURSE_NORMAL:
		*nice = perfect * 3 / 4;
		if (level <= 2) { *bad = perfect / 2; *norma = 4595; *soul = 6560; }
		else if (level == 3) { *bad = perfect / 2; *norma = 4868; *soul = 6955; }
		else if (level == 4) { *bad = perfect * 3 / 4; *norma = 4925; *soul = 7035; }
		else { *bad = perfect; *norma = 5250; *soul = 7500; }
		break;
	case COURSE_HARD:
		*nice = perfect * 3 / 4;
		if (level <= 2) { *bad = perfect / 2; *norma = 5450; *soul = 7750; }
		else if (level == 3) { *bad = perfect; *norma = 5080; *soul = 7250; }
		else if (level == 4) { *bad = perfect * 7 / 6; *norma = 4840; *soul = 6910; }
		else if (level == 5) { *bad = perfect * 5 / 4; *norma = 4724; *soul = 6750; }
		else { *bad = perfect * 5 / 4; *norma = 4812; *soul = 6875; }
		break;
	default:
		*nice = perfect / 2;
		if (level <= 7) { *bad = perfect * 8 / 5; *norma = 5660; *soul = 7075; }
		else if (level == 8) { *bad = perfect * 2; *norma = 5600; *soul = 7000; }
		else { *bad = perfect * 2; *norma = 6000; *soul = 7500; }
		break;
	}
}

static void calc_base_score() {

	const Chart& c = g_chart;
	int level = c.level > 10 ? 10 : (c.level < 0 ? 0 : c.level);

	int ceiling;
	switch (c.course) {
	case COURSE_EASY: ceiling = 280000 + level * 20000; break;
	case COURSE_NORMAL: ceiling = 350000 + level * 50000; break;
	case COURSE_HARD: ceiling = 500000 + level * 50000; break;
	default: ceiling = (level == 10) ? 1200000 : 650000 + level * 50000; break;
	}

	const int ceiling0 = ceiling;
	// 達人譜面(分岐が無ければ全体)を基準に計算
	int combo = 0, note_count = 0;
	double init_cnt = 0, diff_cnt = 0;
	bool gogo = false;
	size_t ev = 0;

	for (size_t i = 0; i < c.notes.size(); i++) {

		const Note& n = c.notes[i];
		if (n.branch != BRANCH_COMMON && n.branch != BRANCH_M) continue;

		while (ev < c.events.size() && c.events[ev].time <= n.time) {
			const ChartEvent& e = c.events[ev++];
			if (e.branch != BRANCH_COMMON && e.branch != BRANCH_M) continue;
			if (e.type == EVENT_GOGO_START) gogo = true;
			else if (e.type == EVENT_GOGO_END) gogo = false;
		}
		double gm = gogo ? 1.2 : 1.0;

		if (is_hit_note(n.type)) {
			double special = (n.type == NOTE_BIG_DON || n.type == NOTE_BIG_KATSU) ? 2.0 : 1.0;
			combo++;
			note_count++;
			init_cnt += gm * special;
			int d = 0;
			if (c.scoremode == 1) d = combo > 100 ? 10 : combo / 10;
			else if (c.scoremode == 2) {
				if (combo < 10) d = 0;
				else if (combo < 30) d = 1;
				else if (combo < 50) d = 2;
				else if (combo < 100) d = 4;
				else d = 8;
			}
			diff_cnt += d * gm * special;
		}
		else if (n.type == NOTE_BALLOON || n.type == NOTE_KUSUDAMA) {	// 導火線は割らない前提の音符なので引かない
			ceiling -= (int)((n.balloon_need * 300 + 5000) * gm);
		}
		else if (n.type == NOTE_ROLL || n.type == NOTE_BIG_ROLL) {
			int hits = (int)((n.end_time - n.time) * 12.0);	// 1秒12打で計算
			int per = (n.type == NOTE_ROLL) ? (c.scoremode == 2 ? 100 : 300) : (c.scoremode == 2 ? 200 : 360);
			ceiling -= (int)(hits * per * gm);
		}
	}

	if (c.scoremode == 0) {
		g_init = 1000;
		g_diff = 1000;
	}
	else if (!c.dan.empty() && c.dan[0].scoreinit > 0) {	// 段位道場は曲ごとの値(下で切り替える)
		g_init = c.dan[0].scoreinit;
		g_diff = c.dan[0].scorediff;
	}
	else if (c.scoreinit >= 0 && c.scorediff >= 0) {
		g_init = c.scoreinit;
		g_diff = c.scorediff;
	}
	else {
		// 風船・連打が極端に多い譜面で上限が 0 以下になり、音符の点が 0 になるのを防ぐ(音符に最低 1/4 は残す)
		if (ceiling < ceiling0 / 4) ceiling = ceiling0 / 4;
		int bonus = (c.scoremode == 2) ? (combo / 100) * 10000 : 0;
		double denom = init_cnt * 4 + diff_cnt;
		g_diff = denom > 0 ? (int)((ceiling - bonus) / denom) : 0;
		if (g_diff < 0) g_diff = 0;
		g_init = g_diff * 4;
	}

	g_base_init = g_init;
	g_base_diff = g_diff;

	{	// 真打配点: (100万 − 風船の打数×100 − 連打の秒数×16.6×100) ÷ 音符の数 を 10 点単位に切り上げ(OpenTaiko と同じ)
		int notes[SEG_MAX] = {}, balloon_hits[SEG_MAX] = {};
		double roll_sec[SEG_MAX] = {};
		for (size_t i = 0; i < c.notes.size(); i++) {
			const Note& n = c.notes[i];
			if (n.branch != BRANCH_COMMON && n.branch != BRANCH_M) continue;
			int sg = !c.dan.empty() && n.seg < SEG_MAX ? n.seg : 0;
			double dur = n.end_time - n.time;
			if (is_hit_note(n.type)) notes[sg]++;
			else if (is_balloon(n.type)) balloon_hits[sg] += std::min((int)n.balloon_need, (int)(16.6 * dur));
			else if (n.type == NOTE_ROLL || n.type == NOTE_BIG_ROLL) roll_sec[sg] += dur;
		}
		for (int sg = 0; sg < SEG_MAX; sg++) {
			if (notes[sg] == 0) { g_shin_add[sg] = 1000000; continue; }
			double v = (1000000.0 - balloon_hits[sg] * 100.0 - 16.6 * roll_sec[sg] * 100.0) / notes[sg] / 10.0;
			g_shin_add[sg] = (int)ceil(v - 1e-9) * 10;
			if (g_shin_add[sg] < 10) g_shin_add[sg] = 10;
		}
		g_shin_cur = g_shin_add[0];
	}

	// 魂ゲージ(1打の増え方の丸め方は GAUGEINCR。既定は整数に切り捨て)
	double base = note_count > 0 ? 10000.0 / note_count : 0;
	switch (c.gauge_incr) {
	case GAUGEINCR_FLOOR: base = floor(base * 100) / 100; break;
	case GAUGEINCR_ROUND: base = floor(base * 100 + 0.5) / 100; break;
	case GAUGEINCR_CEILING: base = ceil(base * 100) / 100; break;
	case GAUGEINCR_NOTFIX: break;
	default: base = floor(base); break;
	}
	g_gauge_perfect = base;
	gauge_params(c.course, level, g_gauge_perfect, &g_gauge_nice, &g_gauge_bad, &g_gauge_norma, &g_gauge_soul);
	if (c.gauge_incr == GAUGEINCR_NORMAL) {	// 今までどおり整数で計算する
		g_gauge_nice = floor(g_gauge_nice);
		g_gauge_bad = floor(g_gauge_bad);
	}
}

// ゲージの表示上の値(200 刻み)
static inline int gauge_step(double v) {
	return (int)(v / 200) * 200;
}

// 1打の点数(TJAPlayer3 と同じ計算順)。combo は加算後のコンボ数
static int note_score(bool nice, bool big, int combo) {

	if (g_opt.shinuchi) {	// 真打: 良は決まった点、可はその半分(10 点単位に切り捨て)。大音符・ゴーゴー・コンボで増えない
		return nice ? g_shin_cur / 20 * 10 : g_shin_cur;
	}
	const int mode = g_chart.scoremode;
	int add;
	if (mode == 0) {
		add = combo < 200 ? 1000 : 2000;
		if (nice) add /= 2;
		if (g_gogo) add = (int)(add * 1.2f);
	}
	else {
		int k;
		if (mode == 1) k = combo >= 100 ? 10 : combo / 10;
		else k = combo < 10 ? 0 : combo < 30 ? 1 : combo < 50 ? 2 : combo < 100 ? 4 : 8;
		add = g_init + g_diff * k;
		if (mode == 2) add = add / 10 * 10;
		if (nice) add /= 2;
		if (g_gogo) add = (int)(add * 1.2f);
		add = add / 10 * 10;
	}
	if (big) add *= 2;
	return add;
}

// タワー: 不可・見逃し・爆弾でライフが減る。当たってから 2 秒は減らない(OpenTaiko と同じ)
static void tower_damage() {
	if (!g_life_on || g_life <= 0 || g_now < g_life_inv_until) return;
	g_life--;
	g_life_hit_t = g_now;
	g_life_inv_until = g_now + 2.0;
	if (g_life <= 0) {	// ライフが無くなったら終わり
		g_tower_over = true;
		if (g_dan) g_dan_failed = true;
		music_close();
		if (g_finish_time < 0) g_finish_time = g_now;
	}
}

static void add_score(int knd) {

	const int mode = g_chart.scoremode;
	int add = 0, bonus = 0;

	switch (knd) {
	case J_PERFECT:
	case J_SPECIAL_PERFECT:
	case J_NICE:
	case J_SPECIAL_NICE: {
		bool nice = (knd == J_NICE || knd == J_SPECIAL_NICE);
		g_combo++;
		g_combo_bump_time = sys_time();
		if (g_combo == 50 || g_combo == 300) g_anim_lag_until = g_now + 0.665;	// 口パクの段階が上がった直後
		if (g_combo > g_max_combo) g_max_combo = g_combo;
		add = note_score(nice, knd == J_SPECIAL_PERFECT || knd == J_SPECIAL_NICE, g_combo);
		if (mode == 2 && !g_opt.shinuchi && g_combo % 100 == 0) { add += 10000; bonus = 10000; }	// 100コンボ毎のボーナス(別の所に出す)
		if (nice) { g_nice++; g_sec_nice++; g_gauge += g_gauge_nice; }
		else { g_perfect++; g_sec_perfect++; g_gauge += g_gauge_perfect; }
		break;
	}
	case J_BAD:
	case J_THROUGH:
		g_combo = 0; g_bad++; g_sec_bad++; g_gauge -= g_gauge_bad;
		break;
	case J_ROLL:		// 黄色連打: 旧配点 300 / 新配点 100
		add = (mode == 2) ? (g_gogo ? 120 : 100) : (g_gogo ? 360 : 300);
		g_total_roll++; g_sec_roll++;
		break;
	case J_BIG_ROLL:	// 大連打: 旧配点 360 / 新配点 200
		add = (mode == 2) ? (g_gogo ? 240 : 200) : (g_gogo ? 432 : 360);
		g_total_roll++; g_sec_roll++;
		break;
	case J_BALLOON:		// 風船は配点によらず 300。分岐の連打数には数えない(TJAPlayer3)
		add = g_gogo ? 360 : 300;
		g_total_roll++;
		break;
	case J_BALLOON_BREAK:
		add = g_gogo ? 6000 : 5000;
		break;
	case J_KUSU_BREAK:	// くす玉: 境目までに割れば 5000、過ぎたら 1000(太鼓さん次郎・OpenTaiko と同じ)
		add = g_kusu_late ? (g_gogo ? 1200 : 1000) : (g_gogo ? 6000 : 5000);
		break;
	}

	if (g_opt.shinuchi) {	// 真打: 連打・風船は 1打 100 点。割った打も 100 点で、割った時のボーナスは無し(OpenTaiko と同じ)
		if (knd == J_ROLL || knd == J_BIG_ROLL || knd == J_BALLOON || knd == J_BALLOON_BREAK || knd == J_KUSU_BREAK) add = 100;
	}
	if (g_gauge < 0) g_gauge = 0;
	if (g_gauge > 20000) g_gauge = 20000;
	g_score += add;
	g_sec_score += add;
	addpop_push(add - bonus, false);
	addpop_push(bonus, true);

	if (g_dan && g_dan_seg >= 0 && g_dan_seg < SEG_MAX) {
		SegStat& s = g_segst[g_dan_seg];
		switch (knd) {
		case J_PERFECT: case J_SPECIAL_PERFECT: s.perfect++; s.combo++; break;
		case J_NICE: case J_SPECIAL_NICE: s.nice++; s.combo++; break;
		case J_BAD: case J_THROUGH: s.bad++; s.combo = 0; break;
		case J_ROLL: case J_BIG_ROLL: case J_BALLOON: s.roll++; break;
		}
		if (s.combo > s.max_combo) s.max_combo = s.combo;
		s.score += add;
	}
	if (knd == J_BAD || knd == J_THROUGH) tower_damage();
}

static bool g_judge_face_big;	// 判定枠の顔を大きい音符のものにする(大きい音符・カドン)
static void show_judge(int knd) {
	g_judge_kind = knd;
	g_judge_time = g_now;
}

// ---------------------------------------------------------------- 分岐

static int decide_branch(const BranchPoint& bp) {

	double v = 0;
	switch (bp.condition) {
	case BRANCH_COND_ROLL: v = g_sec_roll; break;
	case BRANCH_COND_PRECISION: {
		int total = g_sec_perfect + g_sec_nice + g_sec_bad;
		v = total > 0 ? (g_sec_perfect + g_sec_nice * 0.5) * 100.0 / total : 0;
		break;
	}
	case BRANCH_COND_SCORE: v = g_sec_score; break;
	default: v = 0; break;
	}
	if (v >= bp.y) return BRANCH_M;
	if (v >= bp.x) return BRANCH_E;
	return BRANCH_N;
}

static bool roll_active_at(double t) {

	for (size_t i = g_note_ptr; i < g_chart.notes.size(); i++) {
		const Note& n = g_chart.notes[i];
		if (n.time > t) break;
		if (!visible_branch(n.branch)) continue;
		if ((n.type == NOTE_ROLL || n.type == NOTE_BIG_ROLL || is_balloon(n.type)) && n.state == NS_PENDING && t < n.end_time) return true;
	}
	return false;
}

static void process_events(double t) {

	Chart& c = g_chart;
	while (g_event_ptr < c.events.size() && c.events[g_event_ptr].time <= t) {
		const ChartEvent& e = c.events[g_event_ptr++];
		if (!visible_branch(e.branch)) continue;
		switch (e.type) {
		case EVENT_GOGO_START: if (!g_gogo) g_gogo_t = e.time; g_gogo = true; break;
		case EVENT_GOGO_END: if (g_gogo) g_gogo_t = e.time; g_gogo = false; break;
		case EVENT_SECTION:
			g_sec_roll = g_sec_perfect = g_sec_nice = g_sec_bad = g_sec_score = 0;
			break;
		case EVENT_LEVELHOLD: g_levelhold = true; break;
		case EVENT_SPLITLANE: if (!g_split_on) { g_split_on = true; g_split_t = e.time; } break;
		case EVENT_MERGELANE: if (g_split_on) { g_split_on = false; g_split_t = e.time; } break;
		case EVENT_DORON_ON: g_doron = true; break;
		case EVENT_DORON_OFF: g_doron = false; break;
		}
	}

	while (g_branch_ptr < c.branches.size() && c.branches[g_branch_ptr].judge_time <= t) {
		const BranchPoint& bp = c.branches[g_branch_ptr];
		if (!visible_branch(bp.branch)) {
			g_branch_ptr++;
			continue;
		}
		// 連打分岐は連打が終わるまで待つ(分岐開始時刻を過ぎたら待たない)
		if (bp.condition == BRANCH_COND_ROLL && t < bp.start_time && roll_active_at(t)) break;
		if (!g_levelhold) {
			int nb = decide_branch(bp);
			if (nb != g_branch) g_branch_shown = true;
			g_branch = nb;
			if (bp.condition == BRANCH_COND_ROLL) g_sec_roll = 0;	// TJAPlayer3 と同じく連打分岐の判定後に連打数を戻す
		}
		g_branch_ptr++;
	}
}

// ---------------------------------------------------------------- 叩いたノーツが飛んでいく演出

// 叩いた時のレーンの光
#define LANE_FLASH_TIME 0.10
static double g_lane_flash_t = -1e9;
static int g_lane_flash_color = 1;
static void lane_flash(int color) { g_lane_flash_t = g_now; g_lane_flash_color = color; }

#define FLY_MAX      128
// OpenTaiko の FlyingNotes と同じ動き(既定スキンの値を 3DS の画面に換算)
//   カウンタ c を 0→140 まで 4ms ごとに進める(140 で終点に着く。約 0.56 秒)
//   r = c / 140
//   X = 始点 + 横距離·r                 (同じ速さで進む)
//   Y = 始点 + 縦距離·r - sin(r·π)·Sine
#define FLY_TICK     0.004
#define FLY_END_DEG  140
#define FLY_DURATION (FLY_TICK * FLY_END_DEG)
#define FLY_START_X  ((float)NOTES_JUDGE_X)
#define FLY_START_Y  ((float)NOTES_Y)
#define FLY_END_X    385.0f		// 魂マーク
#define FLY_END_Y    75.0f		// ゲージの高さ
#define FLY_SINE     77.0f		// 1080p での 330px 相当
// 魂に着いた後(OpenTaiko の CActImplChipEffects と同じ。17ms 刻みのカウンタ 0→24)
//   音符はカウンタ 13 未満(約 0.22 秒)その場に残る
//   光(音符の形の加算): 0〜11 は黄色で濃くなり、13〜23 は白で薄くなって消える
#define FLY_FX_TICK  0.017
#define FLY_FX_END   24
#define FLY_TOTAL    (FLY_DURATION + FLY_FX_TICK * FLY_FX_END)

struct Flyer {
	int sprite;
	double start;		// 0 未満なら未使用
	float sx, sy;		// 飛び始めた位置(判定枠)
};
static Flyer g_flyers[FLY_MAX];
static int g_flyer_next = 0;

static void clear_flyers() {
	for (int i = 0; i < FLY_MAX; i++) g_flyers[i].start = -1e9;
	g_flyer_next = 0;
}

// big: 大きい音符を飛ばす  katsu: カツの色
static void spawn_flyer(bool katsu, bool big) {

	int sp = katsu ? (big ? SPRITE_BIG_KATSU : SPRITE_KATSU) : (big ? SPRITE_BIG_DON : SPRITE_DON);
	g_flyers[g_flyer_next].sprite = sp;
	g_flyers[g_flyer_next].start = g_now;
	g_flyers[g_flyer_next].sx = g_jx;
	g_flyers[g_flyer_next].sy = g_jy;
	g_flyer_next = (g_flyer_next + 1) % FLY_MAX;
}

static void spawn_flyer_note(int note_type) {
	spawn_flyer(note_type == NOTE_KATSU || note_type == NOTE_BIG_KATSU, note_type == NOTE_BIG_DON || note_type == NOTE_BIG_KATSU);
	if (note_type == NOTE_KADON) g_flyers[(g_flyer_next + FLY_MAX - 1) % FLY_MAX].sprite = SPRITE_KADON;	// 紫のまま飛ぶ
}

static void draw_flyers(double t) {

	// 魂に着いて残っている音符は、最新の 1 つだけ出す(重なって白くなりすぎないように)
	int arrived = -1;
	for (int k = 0; k < FLY_MAX; k++) {
		double e = t - g_flyers[k].start;
		if (e >= FLY_DURATION && e < FLY_TOTAL && (arrived < 0 || g_flyers[k].start > g_flyers[arrived].start)) arrived = k;
	}

	for (int k = 0; k < FLY_MAX; k++) {
		// 古いものから順に描く(新しいものが手前)
		const Flyer& f = g_flyers[(g_flyer_next + k) % FLY_MAX];
		double e = t - f.start;
		if (e < 0 || e >= FLY_TOTAL) continue;
		if (e >= FLY_DURATION) {		// 魂に着いて、少しとどまる
			if (arrived >= 0 && &f == &g_flyers[arrived] && (int)((e - FLY_DURATION) / FLY_FX_TICK) < 13) draw_sprite(f.sprite, FLY_END_X, FLY_END_Y);
			continue;
		}
		float r = (float)(int)(e / FLY_TICK) / FLY_END_DEG;	// 整数で進むカウンタ
		float x = f.sx + (FLY_END_X - f.sx) * r;
		float y = f.sy + (FLY_END_Y - f.sy) * r - sinf(r * (float)M_PI) * FLY_SINE;
		draw_sprite(f.sprite, x, y);
	}

	// 着いた音符の光(加算合成)
	bool blend_set = false;
	if (arrived >= 0) {
		const Flyer& f = g_flyers[arrived];
		double e = t - f.start - FLY_DURATION;
		int c = (int)(e / FLY_FX_TICK);
		float r = 1, g = 1, b = 1, a = 0;
		if (c < 12) { r = 1; g = 1; b = 0; a = c * (225.0f / 11) / 255.0f; }
		else if (c > 12) { r = g = b = 1; a = (255 - (c - 10) * (255.0f / 14)) / 255.0f; }
		else a = 0;
		if (a > 1) a = 1;
		if (a > 0) {
			C2D_Flush();
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_SRC_ALPHA, GPU_ONE);
			blend_set = true;
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, C2D_Color32f(r, g, b, a), 1.0f);
			C2D_SpriteSetPos(&g_sprites[f.sprite], FLY_END_X, FLY_END_Y);
			C2D_DrawSpriteTinted(&g_sprites[f.sprite], &tint);
		}
	}
	if (blend_set) {		// citro2d の普通の合成に戻す
		C2D_Flush();
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	}
}

// ---------------------------------------------------------------- 判定

// 段位道場: 叩いたノーツの曲の初項・公差を使う
static void use_note_score(const Note& n) {
	if (g_dan && n.seg < SEG_MAX) g_shin_cur = g_shin_add[n.seg];	// 真打
	if (!g_dan || g_chart.scoremode == 0) return;
	if (n.seg < g_chart.dan.size() && g_chart.dan[n.seg].scoreinit > 0) {
		g_init = g_chart.dan[n.seg].scoreinit;
		g_diff = g_chart.dan[n.seg].scorediff;
	}
	else {
		g_init = g_base_init;
		g_diff = g_base_diff;
	}
}

// アドリブ・爆弾を叩いた数(段位の条件。OpenTaiko と同じく導火線の爆発は数えない)
static void count_free_hit(bool adlib) {
	int& v = adlib ? g_adlib_hit : g_mine_hit;
	v++;
	if (g_dan && g_dan_seg >= 0 && g_dan_seg < SEG_MAX) (adlib ? g_segst[g_dan_seg].adlib : g_segst[g_dan_seg].mine)++;
}

// 爆弾を叩いた / 導火線連打が爆発した: コンボが切れて魂ゲージが 4% 減る(OpenTaiko の既定)。不可には数えない
static void bomb_explode(float x, float y) {
	tower_damage();
	if (g_dan && g_dan_seg >= 0 && g_dan_seg < SEG_MAX) g_segst[g_dan_seg].combo = 0;
	g_combo = 0;
	g_gauge -= g_gauge_soul * 0.04;
	if (g_gauge < 0) g_gauge = 0;
	g_text_judge = TJ_BOMB;
	g_text_judge_t = g_now;
	g_boom_t = g_now;
	g_boom_x = x;
	g_boom_y = y;
	se_play(SOUND_BOMB);
}

static void judge_note(Note& n, double t) {

	double dt = fabs(t - n.time);
	use_note_score(n);
	bool big = (n.type == NOTE_BIG_DON || n.type == NOTE_BIG_KATSU);
	g_judge_face_big = big || n.type == NOTE_KADON;

	n.state = NS_HIT;
	if (dt > g_opt.judge_nice) {
		add_score(J_BAD);
		show_judge(J_BAD);
		return;		// 不可は飛ばさない
	}
	spawn_flyer_note(n.type);
	if (dt <= g_opt.judge_perfect) {
		add_score(big ? J_SPECIAL_PERFECT : J_PERFECT);
		show_judge(big ? J_SPECIAL_PERFECT : J_PERFECT);
	}
	else {
		add_score(big ? J_SPECIAL_NICE : J_NICE);
		show_judge(big ? J_SPECIAL_NICE : J_NICE);
	}
}

static void balloon_hit(Note& n) {

	n.hits++;
	if (n.type == NOTE_KUSUDAMA) {
		g_kusu_hit_t = g_now;
		if (n.hits >= n.balloon_need) {
			n.state = NS_HIT;
			g_kusu_late = n.border >= 0 && g_now - n.time >= n.border;
			add_score(J_KUSU_BREAK);
			spawn_flyer(false, true);
			se_play(g_kusu_late ? SOUND_KUSU_SLOW : SOUND_KUSU_FAST);
			g_kusu_fx = KUSU_FX_BREAK;
			g_kusu_fx_t = g_now;
			g_kusu_fx_gogo = g_gogo;
		}
		else add_score(J_BALLOON);
		g_cur_balloon = 0;	// 残りの数はくす玉に出す
		return;
	}
	if (n.hits >= n.balloon_need) {
		n.state = NS_HIT;
		add_score(J_BALLOON_BREAK);
		spawn_flyer(false, true);
		se_play(SOUND_BALLOONBREAK);
		if (n.type != NOTE_FUSE) g_balloon_break_frames = 40;	// 導火線は割れた風船の絵を出さない(音だけ)
		g_cur_balloon = 0;
	}
	else {
		add_score(J_BALLOON);
		g_cur_balloon = n.balloon_need - n.hits;
	}
}

// 連打・風船を1打。処理したら true
static bool roll_hit(Note& n, int color) {

	if (n.type == NOTE_ROLL || n.type == NOTE_BIG_ROLL) {
		n.hits++;
		add_score(n.type == NOTE_ROLL ? J_ROLL : J_BIG_ROLL);
		spawn_flyer(color == 2, n.type == NOTE_BIG_ROLL);
		g_cur_roll = n.hits;
		g_roll_disp_until = n.end_time + 0.3;
		return true;
	}
	if (is_balloon(n.type)) {
		if (color == 1) balloon_hit(n);	// 風船はドンのみ
		return true;
	}
	return false;
}

// 叩いた時の処理。color: 1=ドン 2=カツ
// TJAPlayer3 と同じく、連打中なら連打に、そうでなければ同じ色の一番近いノーツを判定する(色違いは判定しない)
#ifdef SYNC_LOG
// 実機での音ズレ調査用の記録(make SYNCLOG=1)。曲を始めるたびに書き直す
static FILE* g_sync_lf = NULL;
static FILE* sync_log_fp() { return g_sync_lf; }
#endif

static void on_hit(int color, double t) {

	lane_flash(color);
	Chart& c = g_chart;
	const double bad = g_opt.judge_bad;

	// 連打・風船
	for (size_t i = g_note_ptr; i < c.notes.size(); i++) {
		Note& n = c.notes[i];
		if (n.time > t) break;
		if (n.state != NS_PENDING || !visible_branch(n.branch) || is_hit_note(n.type) || t >= n.end_time) continue;
		if (roll_hit(n, color)) return;
	}

	// 判定範囲内の同じ色のノーツ: 過去側で一番早いもの。それが「不可」の範囲で、未来側に「可」以上があれば未来側
	Note* past = NULL;
	Note* future = NULL;
	for (size_t i = g_note_ptr; i < c.notes.size(); i++) {
		Note& n = c.notes[i];
		if (n.time > t + bad) break;
		if (n.state != NS_PENDING || !visible_branch(n.branch) || !is_hit_note(n.type)) continue;
		bool don = (n.type == NOTE_DON || n.type == NOTE_BIG_DON);
		if (n.type != NOTE_KADON && don != (color == 1)) continue;	// 紫音符はどちらでもよい
		if (fabs(t - n.time) > bad) continue;
		if (n.time <= t) { if (past == NULL) past = &n; }
		else { future = &n; break; }
	}
	Note* target = past;
	if (past == NULL) target = future;
	else if (future != NULL && fabs(t - past->time) > g_opt.judge_nice && fabs(t - future->time) <= g_opt.judge_nice) target = future;
#ifdef SYNC_LOG
	// H 音符の時刻 叩いた時刻のずれ(+ は遅い)
	if (target && sync_log_fp()) fprintf(sync_log_fp(), "H %.4f %+.4f\n", target->time, t - target->time);
#endif
	if (target) { judge_note(*target, t); return; }

	// 叩く音符が無ければ、近くの爆弾・アドリブ(どちらの色でも)
	Note* fr = NULL;
	for (size_t i = g_note_ptr; i < c.notes.size(); i++) {
		Note& n = c.notes[i];
		if (n.time > t + bad) break;
		if (n.state != NS_PENDING || !visible_branch(n.branch) || !is_free_note(n.type)) continue;
		if (fabs(t - n.time) > bad) continue;
		if (fr == NULL || fabs(t - n.time) < fabs(t - fr->time)) fr = &n;
	}
	if (fr == NULL) return;
	fr->state = NS_HIT;
	if (fr->type == NOTE_BOMB) { count_free_hit(false); bomb_explode(g_jx, g_jy); }
	else if (fabs(t - fr->time) <= g_opt.judge_nice) {
		count_free_hit(true);
		g_text_judge = TJ_ADLIB;
		g_text_judge_t = g_now;
		spawn_flyer(color == 2, false);
	}
}

static void update_notes(double t, int don, int katsu) {

	Chart& c = g_chart;
	const double bad = g_opt.judge_bad;

	// 見逃し・連打終了
	for (size_t i = g_note_ptr; i < c.notes.size(); i++) {
		Note& n = c.notes[i];
		if (n.time > t) break;
		if (n.state != NS_PENDING || !visible_branch(n.branch)) continue;
		if (is_free_note(n.type)) {
			// オートはアドリブだけ叩く。爆弾は避ける
			if (g_opt.autoplay && n.type == NOTE_ADLIB) {
				n.state = NS_HIT;
				count_free_hit(true);
				g_text_judge = TJ_ADLIB;
				g_text_judge_t = g_now;
				se_play(SOUND_DON);
			}
			else if (t - n.time > bad) n.state = NS_MISSED;
			continue;
		}
		if (is_hit_note(n.type)) {
			if (g_opt.autoplay) {
				n.state = NS_HIT;
				use_note_score(n);
				spawn_flyer_note(n.type);
				bool big = (n.type == NOTE_BIG_DON || n.type == NOTE_BIG_KATSU);
				g_judge_face_big = big || n.type == NOTE_KADON;
				add_score(big ? J_SPECIAL_PERFECT : J_PERFECT);
				show_judge(big ? J_SPECIAL_PERFECT : J_PERFECT);
				se_play((n.type == NOTE_DON || n.type == NOTE_BIG_DON || n.type == NOTE_KADON) ? SOUND_DON : SOUND_KATSU);
				lane_flash((n.type == NOTE_KATSU || n.type == NOTE_BIG_KATSU) ? 2 : 1);
			}
			else if (t - n.time > bad) {
				n.state = NS_MISSED;
				add_score(J_THROUGH);
			}
		}
		else if (t >= n.end_time) {
			// オート連打は終わりちょうどの 1 打も叩く(OpenTaiko と同じ。1 秒の連打なら 16 打)
			if (g_opt.autoplay && (n.type == NOTE_ROLL || n.type == NOTE_BIG_ROLL) && visible_branch(n.branch)
				&& n.hits > 0 && n.time + AUTO_ROLL_INTERVAL * n.hits <= n.end_time + 1e-6) {
				se_play(SOUND_DON);
				roll_hit(n, 1);
			}
			// オートで、1 コマより短い風船・時爆弾は割る(OpenTaiko も 1/192 小節などの短い時爆弾は割り切る。
			// 叩ける間が無いまま過ぎるので、残りをここでまとめて叩く)
			if (g_opt.autoplay && is_balloon(n.type) && visible_branch(n.branch) && n.end_time - n.time < 1.0 / 60.0) {
				se_play(SOUND_DON);
				lane_flash(1);
				while (n.state == NS_PENDING && n.hits < n.balloon_need) roll_hit(n, 1);
				if (n.state != NS_PENDING) continue;
			}
			n.state = NS_DONE;
			if (is_balloon(n.type)) g_cur_balloon = 0;
			if (n.type == NOTE_KUSUDAMA) { g_kusu_fx = KUSU_FX_MISS; g_kusu_fx_t = t; se_play(SOUND_KUSU_BAD); }
			if (n.type == NOTE_FUSE) bomb_explode(g_jx, g_jy);	// 割れずに終わった導火線連打は爆発
		}
	}

	// オート連打(連打は1秒15打、風船・くす玉・導火線は1秒30打。OpenTaiko の既定 RollsPerSec / BalloonHitsPerSec と同じ)
	if (g_opt.autoplay) {
		for (size_t i = g_note_ptr; i < c.notes.size(); i++) {
			Note& n = c.notes[i];
			if (n.time > t) break;
			if (n.state != NS_PENDING || !visible_branch(n.branch) || is_hit_note(n.type) || t >= n.end_time) continue;
			double next;
			if (is_balloon(n.type)) {
				// OpenTaiko と同じ: 1秒30打まで。余裕があれば、終わりにちょうど割れるように間を空ける
				static const Note* last_note = NULL;
				static double last_hit = 0;
				if (n.hits == 0 || last_note != &n) { last_note = &n; last_hit = n.time; }
				int remain = n.balloon_need - n.hits;
				double iv = AUTO_BALLOON_INTERVAL;
				double room = n.end_time - 1.0 / 60.0 - last_hit;	// 最後の 1 打は終わりの 1 コマ前までに(終わりちょうどでは叩けない)
				if (n.type == NOTE_KUSUDAMA && n.border >= 0)	// くす玉は境目までに割る(過ぎると加点が 1000/1200 に減る)
					room = std::min(room, n.time + n.border - 1.0 / 60.0 - last_hit);
				if (remain > 0 && room / remain > iv) iv = room / remain;
				next = n.hits == 0 ? n.time : last_hit + iv;
				if (t >= next) last_hit = next;
			}
			else next = n.time + AUTO_ROLL_INTERVAL * n.hits;
			if (t >= next || (n.hits == 0 && t >= n.time)) {
				se_play(SOUND_DON);
				lane_flash(1);
				roll_hit(n, 1);
			}
			break;
		}
	}

	if (!g_opt.autoplay) {
		for (int i = 0; i < don; i++) on_hit(1, t);
		for (int i = 0; i < katsu; i++) on_hit(2, t);
	}
	else {		// オート中に叩いても、レーンが光るだけで判定・得点・連打には影響しない
		if (katsu > 0) lane_flash(2);
		else if (don > 0) lane_flash(1);
	}

	// 処理済みのノーツを読み飛ばす
	while (g_note_ptr < c.notes.size()) {
		const Note& n = c.notes[g_note_ptr];
		double end = n.end_time > n.time ? n.end_time : n.time;
		if (end < t - 2.0 && (n.state != NS_PENDING || !visible_branch(n.branch))) g_note_ptr++;
		else break;
	}
	while (g_bar_ptr < c.bars.size() && c.bars[g_bar_ptr].time < t - 2.0) {
		const BarLine& b = c.bars[g_bar_ptr];
		if (g_beat_back && b.smode != SCROLL_NORMAL) {
			if (b.visible) g_bar_beat_past.push_back(g_bar_ptr);	// 拍が戻ると、また画面に入ってくる
		}
		// まだ画面にあるものは、画面から出るまで別に描く
		else if (g_bar_linger.size() < BAR_LINGER_MAX && draw_bar(g_bar_ptr, t, false)) g_bar_linger.push_back(g_bar_ptr);
		g_bar_ptr++;
	}
}

// ---------------------------------------------------------------- 段位道場

// 精度(%)。OpenTaiko と同じく (良×100 + 可×50) ÷ 判定した音符の数
static int accuracy(int perfect, int nice, int bad) {
	int n = perfect + nice + bad;
	return n > 0 ? (perfect * 100 + nice * 50) / n : 0;
}

static int exam_value(int type, int seg) {
	if (seg >= 0 && seg < SEG_MAX) {
		const SegStat& s = g_segst[seg];
		switch (type) {
		case EXAM_PERFECT: return s.perfect;
		case EXAM_GOOD: return s.nice;
		case EXAM_BAD: return s.bad;
		case EXAM_SCORE: return s.score;
		case EXAM_ROLL: return s.roll;
		case EXAM_HIT: return s.perfect + s.nice + s.roll;
		case EXAM_COMBO: return s.max_combo;
		case EXAM_ACCURACY: return accuracy(s.perfect, s.nice, s.bad);
		case EXAM_ADLIB: return s.adlib;
		case EXAM_MINE: return s.mine;
		}
	}
	switch (type) {
	case EXAM_GAUGE: {
		if (g_gauge_soul <= 0) return 0;
		int v = gauge_step(g_gauge) * 100 / g_gauge_soul;
		return v > 100 ? 100 : v;
	}
	case EXAM_PERFECT: return g_perfect;
	case EXAM_GOOD: return g_nice;
	case EXAM_BAD: return g_bad;
	case EXAM_SCORE: return g_score;
	case EXAM_ROLL: return g_total_roll;
	case EXAM_HIT: return g_perfect + g_nice + g_total_roll;
	case EXAM_COMBO: return g_max_combo;
	case EXAM_ACCURACY: return accuracy(g_perfect, g_nice, g_bad);
	case EXAM_ADLIB: return g_adlib_hit;
	case EXAM_MINE: return g_mine_hit;
	}
	return 0;
}

// 合格条件の今の状態(TJAPlayer3 の Dan_C / Dan_Cert と同じ決め方)。ended: 譜面が終わった
static void update_exams(bool ended) {

	const std::vector<DanExam>& ex = g_chart.exams;
	for (size_t i = 0; i < ex.size() && i < EXAM_MAX; i++) {
		const DanExam& e = ex[i];
		ExamState& s = g_exam[i];
		int seg = e.seg < SEG_MAX ? e.seg : -1;
		if (seg >= 0 && g_dan_seg < seg && !ended) continue;	// まだ始まっていない曲の条件
		int remain, combo;
		bool ended_k = ended;
		if (seg >= 0) {
			const SegStat& ss = g_segst[seg];
			remain = ss.total - (ss.perfect + ss.nice + ss.bad);
			combo = ss.combo;
			if (g_dan_seg > seg) ended_k = true;	// その曲は終わった
		}
		else {
			remain = g_dan_total - (g_perfect + g_nice + g_bad);
			combo = g_combo;
		}
		s.value = exam_value(e.type, seg);
		if (e.less) {
			s.red = s.value < e.red;
			s.gold = s.value < e.gold;
			if (!s.red) s.reached = true;
			continue;
		}
		s.red = s.value >= e.red;
		s.gold = s.value >= e.gold;
		switch (e.type) {
		case EXAM_PERFECT: case EXAM_GOOD: case EXAM_BAD:
			if (remain < e.red - s.value) s.reached = true;
			break;
		case EXAM_COMBO:
			if (remain + combo < e.red && s.value < e.red) s.reached = true;
			break;
		case EXAM_GAUGE: case EXAM_SCORE:
			if ((remain <= 0 || ended_k) && !s.red) s.reached = true;
			break;
		default:
			if (ended_k && !s.red) s.reached = true;
			break;
		}
	}
}

static bool exams_reached() {
	for (size_t i = 0; i < g_chart.exams.size() && i < EXAM_MAX; i++) if (g_exam[i].reached) return true;
	return false;
}

// 0 = 不合格、1 = 合格、2 = 金合格
static int dan_status() {
	if (g_dan_failed) return 0;
	const std::vector<DanExam>& ex = g_chart.exams;
	if (ex.empty()) return (g_gauge_soul > 0 && gauge_step(g_gauge) >= g_gauge_norma) ? 1 : 0;
	int st = 2;
	for (size_t i = 0; i < ex.size() && i < EXAM_MAX; i++) {
		if (!g_exam[i].red || g_exam[i].reached) return 0;
		if (!g_exam[i].gold) st = 1;
	}
	return st;
}

// 段位道場の k 曲目の音源を開く
static void dan_open_song(int k) {
	music_close();
	g_dan_seg = k;
	g_music_base = g_chart.dan[k].start_time;
	if (audio_available() && !g_chart.dan[k].wave.empty())
		music_open(path_join(g_song_dir, g_chart.dan[k].wave), g_opt.buffer_size, g_chart.songvol / 100.0f);
}

// 次の曲の幕が下りたら、今の曲を小さくしてから次の曲の音源に替える
static void dan_update_audio(double t) {

	if (!g_dan || g_dan_seg + 1 >= (int)g_chart.dan.size()) return;
	const DanSong& nx = g_chart.dan[g_dan_seg + 1];
	if (t < nx.curtain_time) return;
	const double FADE = 1.0;
	if (g_dan_fade < 0) {
		g_dan_fade = t;
		// TJAPlayer3 と同じく、次の曲に入る時点で合格できないことが決まっていれば終わる
		update_exams(false);
		if (exams_reached()) {
			g_dan_failed = true;
			music_close();
			if (g_finish_time < 0) g_finish_time = t;
			return;
		}
	}
	double f = (t - g_dan_fade) / FADE;
	if (f < 1.0) {
		if (music_is_open()) music_set_volume((float)(g_chart.songvol / 100.0 * (1.0 - f)));
		return;
	}
	g_dan_fade = -1;
	dan_open_song(g_dan_seg + 1);
}

// ---------------------------------------------------------------- 読み込み

static void reset_state() {

	Chart& c = g_chart;
	for (size_t i = 0; i < c.notes.size(); i++) {
		c.notes[i].state = NS_PENDING;
		c.notes[i].hits = 0;
	}
	g_note_ptr = g_bar_ptr = g_event_ptr = g_branch_ptr = 0;
	g_bar_linger.clear();
	g_bar_beat_past.clear();
	g_beat_back = false;
	for (size_t i = 0; i < g_chart.tempo.size(); i++) if (g_chart.tempo[i].bpm < 0) { g_beat_back = true; break; }
	g_branch = BRANCH_N;
	g_levelhold = false;
	g_gogo = false;
	g_gogo_t = -1e9;
	g_combo = g_max_combo = g_score = 0;
	g_anim_lag_until = 0;
	g_lane_flash_t = -1e9;
	g_combo_bump_time = -1;
	g_perfect = g_nice = g_bad = g_total_roll = 0;
	g_adlib_hit = g_mine_hit = 0;
	g_sec_roll = g_sec_perfect = g_sec_nice = g_sec_bad = g_sec_score = 0;
	g_cur_roll = g_cur_balloon = 0;
	g_roll_disp_until = -1000;
	g_gauge = 0;
	g_judge_kind = -1;
	g_judge_time = -1000;
	g_balloon_break_frames = 0;
	for (int i = 0; i < ADDPOP_MAX; i++) g_addpop[i].t = -1000;
	g_score_bump_t = -10;
	g_kusu_fx = KUSU_FX_NONE;
	g_kusu_hit_t = -10;
	g_text_judge = TJ_NONE;
	g_boom_t = -10;
	g_finish_time = -1;
	g_endfx_t = -1;
	clear_flyers();
	g_jx = (float)NOTES_JUDGE_X;
	g_jy = (float)NOTES_Y;
	g_jpos_ptr = 0;
	g_jpos_active = false;
	g_jpos_fx = g_jpos_tx = (float)NOTES_JUDGE_X;
	g_jpos_fy = g_jpos_ty = (float)NOTES_Y;
	g_tempo_ptr = 0;
	g_anim_reset_t = 0;
	g_anim_bar_reset = false;
	g_tempo_cur.time = 0;
	g_tempo_cur.beat = 0;
	g_tempo_cur.bpm = c.bpm > 0 ? c.bpm : 120;
	g_tempo_cur.branch = BRANCH_COMMON;
	if (!c.tempo.empty()) g_tempo_cur = c.tempo[0];
	g_beat_now = 0;
	g_lyric_ptr = 0;
	g_lyric_idx = -1;
	g_branch_shown = !c.hidden_branch;
	g_dan_fade = -1;
	g_dan_failed = false;
	for (int i = 0; i < EXAM_MAX; i++) { g_exam[i].value = 0; g_exam[i].red = g_exam[i].gold = g_exam[i].reached = false; }
	for (int i = 0; i < SEG_MAX; i++) {
		int tot = g_segst[i].total;
		memset(&g_segst[i], 0, sizeof(SegStat));
		g_segst[i].total = tot;
	}
	g_tower = c.course == COURSE_TOWER;
	g_life_on = g_tower || (!c.dan.empty() && c.life > 0);
	g_life_max = c.life > 0 ? c.life : 5;
	g_life = g_life_max;
	g_life_inv_until = g_life_hit_t = -100;
	g_tower_over = false;
	g_floor = 1;
	g_floor_ptr = 0;
	g_floor_t = -100;
	g_floor_total = 0;
	for (size_t i = 0; i < c.bars.size(); i++) if (c.bars[i].branch == BRANCH_COMMON || c.bars[i].branch == BRANCH_N) g_floor_total++;
	if (g_floor_total < 1) g_floor_total = 1;
	g_split_on = false;
	g_doron = false;
	g_split_t = -100;
	g_init = g_base_init;
	g_diff = g_base_diff;

	// 最初の小節線が画面右端から流れてくる時間だけ前から始める
	double travel = g_chart.first_speed > 1 ? (TOP_WIDTH - NOTES_JUDGE_X) / g_chart.first_speed : 2.0;
	if (travel > 8.0) travel = 8.0;
	double start = g_chart.first_time - travel - LEAD_IN_TIME;
	if (start > -LEAD_IN_TIME) start = -LEAD_IN_TIME;
	g_paused = false;
	clock_set(start);
	g_now = start;
}

int game_load(const SongEntry& song, int course) {

	game_unload();

	ChartOption opt;
	opt.speed = g_opt.speed;
	opt.offset = g_opt.offset;
	opt.random = g_opt.random;
	opt.swap = g_opt.swap;
	g_error_file.clear();
	if (!tja_load_chart(song, course, opt, g_chart)) return GAME_CHART_ERROR;
#ifdef SYNC_LOG
	if (g_sync_lf) fclose(g_sync_lf);
	{	// 曲・コースごとに別のファイル(sdmc:/tja_sync/曲名_コース番号.log)。同じ曲を遊び直した時だけ上書き
		mkdir("sdmc:/tja_sync", 0777);
		std::string name = song.title_base.empty() ? song.title : song.title_base;
		std::string safe;
		for (size_t i = 0; i < name.size(); i++) {
			unsigned char ch = (unsigned char)name[i];
			if (safe.size() >= 80 && (ch & 0xC0) != 0x80) break;	// 長すぎる名前は文字の切れ目で切る
			safe += (ch < 0x20 || strchr("\\/:*?\"<>|", ch)) ? '_' : (char)ch;
		}
		while (!safe.empty() && (safe[safe.size() - 1] == ' ' || safe[safe.size() - 1] == '.')) safe.erase(safe.size() - 1);
		if (safe.empty()) safe = "song";
		char path[256];
		snprintf(path, sizeof(path), "sdmc:/tja_sync/%s_%d.log", safe.c_str(), course);
		g_sync_lf = fopen(path, "w");
	}
	// 演奏中は SD カードに書かない(書き込みで 50〜130ms 止まるため)。曲を閉じる時にまとめて書く
	if (g_sync_lf) { setvbuf(g_sync_lf, NULL, _IOFBF, 256 * 1024); fprintf(g_sync_lf, "# %s course=%d\n", song.title.c_str(), course); }
#endif
#ifdef TJA_AUTOSTART	// 確認用: 解析した音符の時刻を書き出す
	if (FILE* nf = fopen("sdmc:/tja_notes.txt", "w")) {
		for (size_t i = 0; i < g_chart.notes.size(); i++) { const Note& q = g_chart.notes[i]; fprintf(nf, "%d %.6f %.6f %.3f %.3f m%d s%.2f sy%.2f b%.3f by%.3f\n", (int)q.type, q.time, q.end_time, q.beat, q.end_beat, q.smode, q.speed, q.speed_y, q.bms_speed, q.bms_speed_y); }
		for (size_t i = 0; i < g_chart.events.size(); i++) fprintf(nf, "E%d %.6f\n", (int)g_chart.events[i].type, g_chart.events[i].time);
		for (size_t i = 0; i < g_chart.bars.size(); i++) { const BarLine& b = g_chart.bars[i]; fprintf(nf, "B %.6f %.4f m%d s%.3f sy%.3f b%.4f by%.4f v%d\n", b.time, b.beat, b.smode, b.speed, b.speed_y, b.bms_speed, b.bms_speed_y, (int)b.visible); }
		for (size_t i = 0; i < g_chart.tempo.size(); i++) fprintf(nf, "T %.6f %.4f %.4f\n", g_chart.tempo[i].time, g_chart.tempo[i].beat, g_chart.tempo[i].bpm);
		for (size_t i = 0; i < g_chart.jpos.size(); i++) fprintf(nf, "J %.6f %.4f %.3f %.3f\n", g_chart.jpos[i].time, g_chart.jpos[i].duration, g_chart.jpos[i].dx, g_chart.jpos[i].dy);
		fclose(nf);
	}
#endif

	g_song_dir = song.dir;
	if (!g_chart.bgimage.empty()) bgimage_load(path_join(song.dir, g_chart.bgimage));	// 読めなければいつもの背景
	g_dan = !g_chart.dan.empty();
	if (g_dan) {
		// 段位道場: すべての曲の音源を確かめる
		g_wave_path = path_join(song.dir, g_chart.dan[0].wave);
		if (audio_available()) {
			for (size_t i = 0; i < g_chart.dan.size(); i++) {
				g_error_file = g_chart.dan[i].wave;
				int r = g_chart.dan[i].wave.empty() ? MUSIC_NOT_FOUND : music_check_file(path_join(song.dir, g_chart.dan[i].wave));
				if (r == MUSIC_NOT_FOUND) return GAME_WAVE_NOT_FOUND;
				if (r == MUSIC_NOT_OGG) return GAME_WAVE_NOT_OGG;
			}
		}
		g_dan_total = 0;
		for (int i = 0; i < SEG_MAX; i++) g_segst[i].total = 0;
		for (size_t i = 0; i < g_chart.notes.size(); i++) {
			const Note& n = g_chart.notes[i];
			if (is_hit_note(n.type) && (n.branch == BRANCH_COMMON || n.branch == BRANCH_N)) {
				g_dan_total++;
				if (n.seg < SEG_MAX) g_segst[n.seg].total++;
			}
		}
	}
	else {
		g_wave_path = g_chart.wave.empty() ? std::string() : path_join(song.dir, g_chart.wave);
		if (audio_available()) {
			g_error_file = g_chart.wave;
			int r = g_wave_path.empty() ? MUSIC_NOT_FOUND : music_check_file(g_wave_path);
			if (r == MUSIC_NOT_FOUND) return GAME_WAVE_NOT_FOUND;
			if (r == MUSIC_NOT_OGG) return GAME_WAVE_NOT_OGG;
		}
	}

	calc_base_score();
	calc_view_ahead();
	se_set_volume(g_chart.sevol / 100.0f);
	g_loaded = true;
	game_restart();
	return GAME_OK;
}

static void draw_lane_base();
static void draw_gogo_lane(float cx, float cy);
static void draw_gauge_at(float x0, float width, float soul_x, double value, int norma_value, int soul_value);
static void draw_emblem(int course);
static void draw_info_panel_ex(const std::string& title, const std::string& subtitle, int course, int level, int level_icon,
	double prog, int perfect, int nice, int bad, int roll, const std::string& credit = std::string());

// ---- 裏での読み込み(読み込み中も画面を止めない)

// 読み込み後、画面が切り替わった時点から曲の前の待ち時間を数え直す
static void game_restart_clock() {
	clock_set(g_now);
}

static Thread g_load_thread = NULL;
static volatile bool g_load_done = false;
static int g_load_result = GAME_OK;
static SongEntry g_load_song;
static int g_load_course = COURSE_ONI;
static double g_load_started = 0;

static void load_thread(void*) {

	select_preview_stop();			// 選曲画面の曲を止める(開いている最中なら終わるまで待つ)
	option_save_if_changed();
	score_loader_hold(2);			// 読み込み中は成績の読み込みを止める(SDカードを取り合わない)
	g_load_result = game_load(g_load_song, g_load_course);
	score_loader_hold(0);
	__sync_synchronize();
	g_load_done = true;
}

bool game_load_begin(const SongEntry& song, int course) {

	if (g_load_thread != NULL) return false;
	g_load_song = song;
	g_load_course = course;
	g_load_done = false;
	g_load_started = sys_time();
	// 読み込み中の画面のレーンに、前の曲の状態(ゴーゴータイムのまま終わった曲など)を出さない
	g_gogo = false;
	g_gogo_t = -1e9;
	g_lane_flash_t = -1e9;
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	g_load_thread = threadCreate(load_thread, NULL, 64 * 1024, prio + 1 < 0x3F ? prio + 1 : 0x3F, -2, false);
	if (g_load_thread == NULL) {	// スレッドが作れない時はその場で読む
		load_thread(NULL);
	}
	return true;
}

bool game_load_poll(int* result) {

	if (!g_load_done) return false;
	if (g_load_thread != NULL) {
		threadJoin(g_load_thread, U64_MAX);
		threadFree(g_load_thread);
		g_load_thread = NULL;
	}
	g_load_done = false;
	if (result) *result = g_load_result;
	if (g_load_result == GAME_OK) {
		// くす玉のある譜面だけ、くす玉の演出の画像を読む(段位道場は全曲を見る)
		bool kusu = g_dan;
		for (const Note& n : g_chart.notes) if (n.type == NOTE_KUSUDAMA) { kusu = true; break; }
		if (kusu) kusu_sheet_load();
		game_restart_clock();
	}
	return true;
}

// 読み込み中の上画面(演奏画面と同じ配置で、ノーツの代わりに「Loading...」を出す)
void game_draw_loading() {

	double t = sys_time() - g_load_started;
	draw_gradient_v(0, 0, TOP_WIDTH, TOP_HEIGHT, UI_BG_TOP, UI_BG_BOTTOM);
	draw_circle(TOP_WIDTH - 50, TOP_HEIGHT + 10, 110, 0xFFFFFF, 0.025f);
	draw_circle(TOP_WIDTH - 50, TOP_HEIGHT + 10, 70, 0xFFFFFF, 0.025f);
	draw_circle(30, 10, 60, 0xFFFFFF, 0.02f);
	draw_lane_base();
	draw_sprite(SPRITE_JUDGE_CIRCLE, NOTES_JUDGE_X, NOTES_Y);

	// 演奏開始時と同じ状態(ゲージ空・判定数 0)で、曲名・コース・エンブレム・魂ゲージを出す
	int c = g_load_course;
	if (c < 0 || c >= COURSE_NUM) c = COURSE_ONI;
	int level = g_load_song.level[c];
	int lv = level > 10 ? 10 : (level < 0 ? 0 : level);
	double nice, bad;
	int norma, soul;
	gauge_params(c, lv, 0, &nice, &bad, &norma, &soul);
	draw_info_panel_ex(g_load_song.title, g_load_song.sub_hide_cur ? std::string() : g_load_song.subtitle, c, level, g_load_song.level_icon[c], 0, 0, 0, 0, 0, song_credit(g_load_song, c));
	draw_gauge_at(123, 250, 385, 0, norma, soul);
	draw_emblem(c);

	// 回る点
	for (int i = 0; i < 8; i++) {
		float ang = (float)(i * (2 * M_PI / 8) + t * 2 * M_PI * 0.8);
		float a = 0.25f + 0.75f * (float)i / 7;
		draw_circle(TOP_WIDTH / 2 - 46 + cosf(ang) * 9, 40 + sinf(ang) * 9, 2.5f, 0xFFFFFF, a);
	}
	draw_text(TOP_WIDTH / 2 - 30, 32, 0.5f, UI_TEXT, "Loading...");
}

void game_restart() {

	if (!g_loaded) return;
	music_close();
	if (g_dan) dan_open_song(0);
	else {
		g_dan_seg = -1;
		g_music_base = 0;
		if (audio_available() && !g_wave_path.empty()) music_open(g_wave_path, g_opt.buffer_size, g_chart.songvol / 100.0f);
	}
	reset_state();
}

void game_unload() {

#ifdef SYNC_LOG
	if (g_sync_lf) { fclose(g_sync_lf); g_sync_lf = NULL; }	// ここでまとめて書く
#endif
	music_close();
	se_set_volume(1.0f);
	bgimage_free();
	kusu_sheet_free();
	g_chart = Chart();
	g_tower = false;
	g_life_on = false;
	g_gogo = false;
	g_gogo_t = -1e9;
	g_loaded = false;
}

void game_set_paused(bool paused) {

	if (paused == g_paused) return;
	if (paused) {
		g_paused_at = sys_time() - g_origin;
		g_paused = true;
	}
	else {
		g_paused = false;
		clock_set(g_paused_at);
	}
	music_set_paused(paused);
}

bool game_is_paused() {
	return g_paused;
}

// ---- 曲の終わりの演出(太鼓の達人の素材。人と扇は出さない)
#define ENDFX_X 242.0f		// レーンの判定枠より右の真ん中
#define ENDFX_Y ((float)NOTES_Y)
#define ENDFX_CONFETTI_N 28

static void start_endfx(double t) {
	GameResult r;
	game_get_result(&r);
	g_endfx_kind = !r.cleared ? ENDFX_FAILED : g_bad == 0 ? ENDFX_FULLCOMBO : ENDFX_CLEAR;
#ifdef ENDFX_FORCE
	g_endfx_kind = ENDFX_FORCE - 1;	// 確認用(make ENDFX_FORCE=1:クリア 2:フルコンボ 3:失敗)
#endif
	g_endfx_t = t;
	// フルコンボの音はクリアの音の続きまで入っている
	se_play(g_endfx_kind == ENDFX_FAILED ? SOUND_END_FAILED : g_endfx_kind == ENDFX_FULLCOMBO ? SOUND_END_FULLCOMBO : SOUND_END_CLEAR);
}

static float ease_out(float p) { if (p < 0) p = 0; if (p > 1) p = 1; return 1 - (1 - p) * (1 - p); }
static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// 「クリア成功」を一文字ずつ大きめに出して縮める(一文字ずつ分かれた太鼓の素材。位置は mkendfx.py で合わせた)
// 縮み終わった文字は、もともとの1枚の「クリア成功」の絵(その文字の範囲だけ)に切り替える。全部出たら1枚の絵そのまま
static void draw_endfx_clear_text(float e) {
	static const float CX[5] = { -57.0f, -32.0f, -5.0f, 24.0f, 56.0f }, CY[5] = { -0.5f, -0.5f, -0.5f, -0.5f, 0.0f };
	static const int B[6] = { 0, 34, 58, 87, 118, 157 };	// 1枚の絵の中の文字の境目(左から)
	const float STEP = 0.07f, POP = 0.12f, W = 159, left = ENDFX_X - W / 2;
	if (e >= 4 * STEP + POP) {
		draw_sprite(SPRITE_ENDFX_CLEAR, ENDFX_X, ENDFX_Y);
		return;
	}
	int done = 0;
	while (done < 5 && e - done * STEP >= POP) done++;
	// 縮んでいる最中の文字(出終わった文字の後ろに描いて、影が前の文字にかぶらないようにする)
	for (int k = 4; k >= done; k--) {
		float p = (e - k * STEP) / POP;
		if (p <= 0) continue;
		float s = 1 + 0.5f * (1 - ease_out(p));
		draw_sprite_ex(SPRITE_ENDFX_CHAR0 + k, ENDFX_X + CX[k], ENDFX_Y + CY[k], s, clamp01(p * 3.0f), 0.5f, 0.5f);
	}
	// 出終わった文字(1枚の絵を文字の範囲で切り抜く)
	if (done > 0) {
		float x0 = left - 4, x1 = done == 5 ? left + W + 4 : left + 1 + B[done];
		draw_clip_begin(x0, ENDFX_Y - 40, x1 - x0, 80);
		draw_sprite(SPRITE_ENDFX_CLEAR, ENDFX_X, ENDFX_Y);
		draw_clip_end();
	}
}

static void draw_endfx(double t) {
	if (g_endfx_t < 0) return;
	float e = (float)(t - g_endfx_t);
	if (g_endfx_kind == ENDFX_FAILED) {		// 少し上から薄く落ちてくる
		float p = (e - 0.25f) / 0.35f;
		if (p <= 0) return;
		float q = ease_out(p);
		draw_sprite_ex(SPRITE_ENDFX_FAIL, ENDFX_X, ENDFX_Y - 10 * (1 - q), 1.08f - 0.08f * q, clamp01(p), 0.5f, 0.5f);
		return;
	}
	if (g_endfx_kind == ENDFX_CLEAR || e < 1.40f) {
		draw_endfx_clear_text(e);
		if (g_endfx_kind == ENDFX_FULLCOMBO && e >= 1.0f)	// 白く光ってから…
			draw_sprite_alpha(SPRITE_ENDFX_CLEAR_WHITE, ENDFX_X, ENDFX_Y, (e - 1.0f) / 0.25f);
	}
	if (g_endfx_kind != ENDFX_FULLCOMBO) return;
	// 光が広がって「フルコンボ!!」に変わる
	if (e >= 1.15f && e < 2.0f) {
		float p = (e - 1.15f) / 0.85f;
		float a = p < 0.3f ? p / 0.3f : 1 - (p - 0.3f) / 0.7f;
		draw_sprite_white(SPRITE_ENDFX_GLOW, ENDFX_X, ENDFX_Y, 1.0f + 0.25f * ease_out(p), a, 1.0f);
	}
	if (e >= 1.40f) {
		float p = (e - 1.40f) / 0.25f;
		float s = 1 + 0.15f * (1 - ease_out(p));
		draw_sprite_ex(SPRITE_ENDFX_FC, ENDFX_X, ENDFX_Y, s, 1.0f, 0.5f, 0.5f);
		float w = 1 - (e - 1.40f) / 0.5f;		// 白から色が付く
		if (w > 0) draw_sprite_ex(SPRITE_ENDFX_FC_WHITE, ENDFX_X, ENDFX_Y, s, w, 0.5f, 0.5f);
		// キラキラ(文字の上で光っては消える)
		static const float SX[5] = { -78, -30, 12, 52, 86 }, SY[5] = { -14, 12, -18, 10, -10 };
		for (int i = 0; i < 5; i++) {
			float ph = (e - 1.6f - i * 0.13f) / 0.45f;
			if (ph < 0) continue;
			ph -= (int)ph;
			int cyc = (int)((e - 1.6f - i * 0.13f) / 0.45f);
			float ox = SX[i] + ((cyc * 37 + i * 11) % 17) - 8;
			float sc = sinf(ph * 3.14159f);
			draw_sprite_ex(SPRITE_ENDFX_STAR, ENDFX_X + ox, ENDFX_Y + SY[i], 0.3f + 0.5f * sc, sc, 0.5f, 0.5f);
		}
		// 紙吹雪(文字から飛び出して舞い落ちる)
		float ct = e - 1.40f;
		for (int i = 0; i < ENDFX_CONFETTI_N; i++) {
			unsigned h = (unsigned)i * 2654435761u;
			float ang = -3.14159f * (0.08f + 0.84f * ((h >> 8) % 1000) / 1000.0f);
			float sp = 90 + (float)((h >> 18) % 90);
			float x = ENDFX_X + ((int)((h >> 4) % 160) - 80) + cosf(ang) * sp * ct + sinf(ct * 6 + i) * 6;
			float y = ENDFX_Y + sinf(ang) * sp * ct + 140 * ct * ct;
			if (y > 240 + 10) continue;
			float flip = cosf(ct * (8 + i % 5) + i);	// ひらひら裏返る
			draw_sprite_xy(SPRITE_ENDFX_CONFETTI0 + i % 5, x, y, flip, 1.0f, 0.5f, 0.5f);
		}
	}
}

bool game_is_finished() {
	if (g_endfx_t >= 0 && g_now - g_endfx_t < endfx_length()) return false;	// 終わりの演出を見せてから結果へ
	return g_finish_time >= 0 && g_now - g_finish_time >= FINISH_WAIT;
}

void game_get_result(GameResult* r) {

	r->score = g_score;
	r->perfect = g_perfect;
	r->nice = g_nice;
	r->bad = g_bad;
	r->roll = g_total_roll;
	r->max_combo = g_max_combo;
	r->cleared = g_dan ? dan_status() >= 1 : g_tower ? (!g_tower_over && g_life > 0) : (g_gauge_soul > 0 && gauge_step(g_gauge) >= g_gauge_norma);
}

// ---------------------------------------------------------------- 描画

static void draw_number(int value, int sprite0, float right_x, float y, float step);
// 数字の並びを中心 cx から scale 倍に広げて描く(scale = 1 なら draw_number と同じ)
static void draw_number_pop(int value, int sprite0, float right_x, float y, float step, float cx, float scale) {
	if (scale <= 1.0f) { draw_number(value, sprite0, right_x, y, step); return; }
	if (value < 0) value = 0;
	int i = 0;
	do {
		float x = right_x - i * step;
		draw_sprite_ex(sprite0 + value % 10, cx + (x - cx) * scale, y, scale, 1.0f, 0.5f, 0.5f);
		value /= 10;
		i++;
	} while (value > 0 && i < 8);
}

static void draw_number(int value, int sprite0, float right_x, float y, float step) {

	if (value < 0) value = 0;
	int i = 0;
	do {
		draw_sprite(sprite0 + value % 10, right_x - i * step, y);
		value /= 10;
		i++;
	} while (value > 0 && i < 8);
}

static void draw_gauge_at(float x0, float width, float soul_x, double value, int norma_value, int soul_value) {

	if (soul_value <= 0) return;
	// 本家と同じく 50 マス(2%)単位で増減させ、目盛りとたまった分の端をそろえる
	const int SEGS = 50;
	int step = gauge_step(value);
	int nseg = (int)lround((double)norma_value * SEGS / soul_value);	// ノルマも目盛りの上に置く
	if (nseg < 1) nseg = 1;
	if (nseg > SEGS) nseg = SEGS;
	int seg = step >= soul_value ? SEGS : (int)((double)step * SEGS / soul_value);
	// 端数で目盛りがずれても、クリアしているかどうか(ノルマ以上か)と見た目を合わせる
	if (step >= norma_value && seg < nseg) seg = nseg;
	if (step < norma_value && seg >= nseg) seg = nseg - 1;
	double gauge = (double)seg / SEGS;
	const float y = 70, h = 12;
	float nx = x0 + width * nseg / SEGS;

	// 土台(ノルマまでは暗い赤、ノルマから先は暗い金)
	draw_round_rect(x0 - 3, y - 3, width + 6, h + 6, (h + 6) / 2, 0x000000, 0.45f);
	draw_round_rect(x0, y, width, h, h / 2, 0x3A1A22);
	draw_rect(nx, y, x0 + width - h / 2 - nx, h, 0x3D3414);
	draw_round_rect(x0 + width - h, y, h, h, h / 2, 0x3D3414);
	// たまった分
	float gw = width * (float)gauge;
	// 赤と金を一本のバーとして描く。丸めるのはゲージ全体の左端と右端だけ
	if (gw > 0) {
		const float r = h / 2;
		bool full = gauge >= 1.0;
		float ex = x0 + gw;							// たまった分の右端
		float body_end = full ? x0 + width - r : ex;	// 右端の丸みを除いた部分の終わり
		float red_end = ex < nx ? ex : nx;
		// 左端の丸み(赤)。1マス(5px)は丸みより狭いので、円を丸ごと描かずにたまった幅の分だけ縦線で描く
		for (int i = 0; i < (int)r && i < gw; i++) {
			float d = r - (i + 0.5f);
			float inset = r - sqrtf(r * r - d * d);
			float cw = gw - i < 1 ? gw - i : 1;
			draw_rect(x0 + i, y + inset, cw, h - 2 * inset, 0xF0442E);
		}
		// 赤の本体(左の丸みの中心から、ノルマか右端まで)
		float red_body_end = red_end < body_end ? red_end : body_end;
		if (red_body_end > x0 + r) draw_rect(x0 + r, y, red_body_end - (x0 + r), h, 0xF0442E);
		// 金の本体(ノルマから右端まで)
		if (ex > nx) {
			float gs = nx > x0 + r ? nx : x0 + r;
			if (body_end > gs) draw_rect(gs, y, body_end - gs, h, UI_GOLD);
		}
		// 右端の丸み(満タン時のみ)
		if (full) draw_round_rect(x0 + width - h, y, h, h, r, UI_GOLD);
		// 満タンの時は虹色(太鼓の達人の絵を 8 コマ流す)。両端の丸みは絵の端の色で塗る
		if (full) {
			static const u32 RB_CAP[8][2] = {
				{ 0xFF5599, 0xCC66FF }, { 0xFF55EE, 0x8888FF }, { 0xCC66FF, 0x77FFFF }, { 0x8888FF, 0x77FF77 },
				{ 0x77FFFF, 0xDDFF11 }, { 0x77FF77, 0xFFBB33 }, { 0xDDFF11, 0xFF5599 }, { 0xFFBB33, 0xFF55EE },
			};
			int rf = ((int)(sys_time() * 12)) & 7;
			draw_round_rect(x0, y, h, h, r, RB_CAP[rf][0]);
			draw_round_rect(x0 + width - h, y, h, h, r, RB_CAP[rf][1]);
			const C2D_Image& im = g_sprites[SPRITE_GAUGE_RAINBOW0 + rf].image;
			C2D_DrawImageAt(im, x0 + r, y, 0.0f, NULL, (width - 2 * r) / im.subtex->width, h / im.subtex->height);
		}
		// つや(バー全体で一続き)
		if (body_end > x0 + r) draw_rect(x0 + r, y + 1, body_end - (x0 + r), 3, 0xFFFFFF, full ? 0.2f : 0.3f);
	}
	// 目盛り(本家と同じく 50 マス = 2% ごとの縦線。最初と最後の1本は丸みにかかるが、そこは高さがほぼ同じなので同じ長さで引く)
	for (int i = 1; i < 50; i++) {
		float lx = x0 + width * i / 50.0f;
		draw_rect(floorf(lx), y + 1, 1, h - 2, 0x000000, 0.35f);	// 整数の位置に引かないと、線ごとに太さがばらつく
	}
	// ノルマの目印
	draw_rect(nx - 1, y - 4, 2, h + 8, 0xFFFFFF, 0.9f);

	// 満タンになった瞬間を覚えておく(炎が大きく燃え上がってから落ち着く)
	static bool s_was_full = false;
	static double s_full_t = -1e9;
	if (value <= 0) s_was_full = false;		// 演奏の始めに戻す
	if (gauge >= 1.0 && !s_was_full) s_full_t = sys_time();
	s_was_full = gauge >= 1.0;
	if (gauge >= 1.0) {
		// 魂マークの炎: 3 コマをゆっくり切り替え、大きさと濃さを少し揺らして燃えているように見せる
		double now = sys_time();
		double e = now - s_full_t;
		float sc = 0.5f + 0.03f * (float)sin(now * 9.0);
		float al = 0.8f + 0.1f * (float)sin(now * 13.0);
		if (e >= 0 && e < 0.35) {		// 満タンになった直後は大きく燃え上がる
			float k = (float)(1.0 - e / 0.35);
			sc += 0.35f * k * k;
			al = 0.8f + 0.2f * k;
		}
		draw_sprite_ex(SPRITE_SOUL_FIRE0 + ((int)(now * 8)) % 3, soul_x + 2, 88, sc, al, 0.5f, 1.0f);	// 魂マークの後ろから立ちのぼる
		draw_sprite(SPRITE_SOUL_ON, soul_x, 75);
	}
	else draw_sprite(SPRITE_SOUL_OFF, soul_x, 75);
}

static void draw_emblem(int course) {

	int c = course;
	if (c < 0 || c >= COURSE_NUM) c = COURSE_ONI;
	int col = ui_course_color(c);
	draw_rect(0, 84, 64, 60, 0x10132A);		// 左端と角の隙間から後ろの音符が見えないように塞ぐ
	draw_round_rect(2, 86, 60, 56, 8, col);
	draw_gradient_v(2, 86 + 28, 60, 26, col, 0x000000, 0.0f);
	draw_round_rect(2, 86, 60, 56, 8, 0x000000, 0.15f);
	draw_rect(10, 87, 44, 1, 0xFFFFFF, 0.35f);
	// 段位道場とタワーも他と同じく文字入りの絵(tools/effects/mkemblem.py で作る)
	if (c == COURSE_DAN) draw_sprite(SPRITE_EMBLEM_DAN, 32, 114);
	else if (c == COURSE_TOWER) draw_sprite(SPRITE_EMBLEM_TOWER, 32, 114);
	else draw_sprite(SPRITE_EMBLEM_EASY + c, 32, 114);	// 枠(x 2〜62, y 86〜142)の中心
}

// ---- タワー

static void update_floor(double t) {
	const std::vector<BarLine>& b = g_chart.bars;
	while (g_floor_ptr < b.size() && b[g_floor_ptr].time <= t) {
		const BarLine& bl = b[g_floor_ptr++];
		if (bl.branch != BRANCH_COMMON && bl.branch != BRANCH_N) continue;
		if (g_tower_over) continue;			// ライフが無くなったら上らない
		if (g_floor_ptr > 1 && g_floor < g_floor_total) { g_floor++; g_floor_t = t; }	// 最初の小節線は 1 階
	}
}

#define TOWER_X   200.0f		// 塔の中心
#define TOWER_W   76.0f
#define TOWER_FH  26.0f			// 1 階の高さ
#define TOWER_BASE 44.0f		// どんが立っている階の床の高さ

// 階の上がり具合(上がった直後 0.45 秒で次の階へ動く)
static float tower_climb(double t) {
	double e = (t - g_floor_t) / 0.45;
	if (e < 0) e = 0;
	if (e > 1) e = 1;
	return (float)(1 - (1 - e) * (1 - e));
}

// 2色の間の色(f = 0..1)
static int mix_rgb(int a, int b, float f) {
	if (f < 0) f = 0;
	if (f > 1) f = 1;
	int r = 0;
	for (int sh = 0; sh <= 16; sh += 8) {
		int ca = (a >> sh) & 0xFF, cb = (b >> sh) & 0xFF;
		r |= ((int)(ca + (cb - ca) * f + 0.5f) & 0xFF) << sh;
	}
	return r;
}

static void draw_tower_bg(double t) {

	float prog = (float)(g_floor - 1) / (g_floor_total > 1 ? g_floor_total - 1 : 1);
	// 空: 上るほど夜空に近づく
	int top = mix_rgb(0x3C6FB8, 0x1A2458, prog);
	int bottom = mix_rgb(0x8FB6E0, 0x4A3C86, prog);
	draw_gradient_v(0, 0, TOP_WIDTH, TOP_HEIGHT, top, bottom);
	for (int i = 0; i < 26; i++) {		// 星(高い所ほど見える)
		unsigned h = (unsigned)i * 2654435761u;
		float sx = (float)(h % TOP_WIDTH), sy = (float)((h >> 9) % 150);
		float tw = 0.5f + 0.5f * sinf((float)t * 2.0f + i);
		draw_circle(sx, sy, 0.8f + (h >> 20) % 2 * 0.5f, 0xFFFFFF, prog * 0.7f * tw);
	}
	// 雲(ゆっくり流れる)
	for (int i = 0; i < 4; i++) {
		float cx = fmodf((float)t * (6 + i * 2) + i * 113.0f, TOP_WIDTH + 120) - 60;
		float cy = 20.0f + i * 47.0f;
		draw_circle(cx, cy, 14, 0xFFFFFF, 0.10f);
		draw_circle(cx + 14, cy + 3, 11, 0xFFFFFF, 0.10f);
		draw_circle(cx - 13, cy + 4, 9, 0xFFFFFF, 0.10f);
	}

	// 塔: どんの立つ階が TOWER_BASE に来るよう、階が上がると下へ流れる
	float fv = (float)(g_floor - 1) - (1 - tower_climb(t));	// 今いる階(途中も)
	if (fv < 0) fv = 0;
	const float x0 = TOWER_X - TOWER_W / 2;
	int k0 = (int)fv - 8, k1 = (int)fv + 3;
	for (int k = k0; k <= k1; k++) {
		float y = TOWER_BASE - (k + 1 - fv) * TOWER_FH;		// k 階の上端
		if (y > TOP_HEIGHT || y + TOWER_FH < 0) continue;
		if (k < 0) {	// 地面
			draw_rect(0, y, TOP_WIDTH, TOWER_FH, k == -1 ? 0x4E9A3A : 0x3A6E2A);
			if (k == -1) draw_rect(0, y, TOP_WIDTH, 3, 0x7CCB5A);
			continue;
		}
		if (k >= g_floor_total) {	// 屋上: 屋根と旗
			if (k == g_floor_total) {
				for (int r = 0; r < 6; r++) {
					float w = TOWER_W + 10 - r * 14;
					draw_rect(TOWER_X - w / 2, y + TOWER_FH - (r + 1) * 4, w, 4, r % 2 ? 0xB33224 : 0xC8402E);
				}
				draw_rect(TOWER_X - 1, y - 12, 2, 18, 0x5A4030);
				float wave = sinf((float)t * 6) * 2;
				draw_rect(TOWER_X + 1, y - 12, 14, 8 + wave * 0.3f, 0xFFE14A);
			}
			continue;
		}
		int stone = k % 2 ? 0x8A7E6E : 0x958977;
		draw_rect(x0, y, TOWER_W, TOWER_FH, stone);
		draw_rect(x0, y, TOWER_W, 1.5f, 0x5E5446);						// 目地
		float off = (k % 2) ? 0 : 9;
		for (float bx = x0 + off; bx < x0 + TOWER_W; bx += 18) draw_rect(bx, y + 1.5f, 1, TOWER_FH / 2 - 1.5f, 0x6E6454);
		draw_rect(x0, y + TOWER_FH / 2, TOWER_W, 1, 0x6E6454);
		draw_round_rect(TOWER_X - 7, y + 6, 14, 16, 6, 0x2A2238);			// 窓
		if ((k + 1) % 10 == 0 || k + 1 == g_floor_total) {					// 10 階ごとの印
			char buf[12];
			snprintf(buf, sizeof(buf), "%dF", k + 1);
			draw_text(x0 + TOWER_W - 4, y + 7, 0.32f, 0xFFFFFF, buf, ALIGN_RIGHT);
		}
		draw_rect(x0 - 3, y, 3, TOWER_FH, 0x6A604F);							// 縁
		draw_rect(x0 + TOWER_W, y, 3, TOWER_FH, 0x6A604F);
	}

	draw_rect(0, 204, TOP_WIDTH, TOP_HEIGHT - 204, 0x000000, 0.45f);	// 判定数が明るい空の上でも読めるよう暗くする
	// どん(塔の前の足場に立つ。階が上がる時は跳ねて上る。疲れている時はゆっくり揺れる)
	bool tired = !(g_life / (float)g_life_max >= 0.2f && !(g_life == 1 && g_life_max != 1));
	float ce = (float)((t - g_floor_t) / 0.45);
	float hop = (ce >= 0 && ce < 1) ? sinf(ce * 3.14159f) * 12 : 0;
	float sway = tired ? sinf((float)t * 3) * 1.5f : 0;
	float bob = (!tired && hop == 0) ? fabsf(sinf((float)t * 4)) * 1.0f : 0;
	draw_rect(TOWER_X - 24, TOWER_BASE, 48, 4, 0x5E5446);			// 足場
	draw_rect(TOWER_X - 24, TOWER_BASE, 48, 1, 0xB8AC98);
	float cx = TOWER_X + sway, cy = TOWER_BASE - 13 - hop - bob;
	float a = g_tower_over ? 0.45f : 1.0f;
	draw_circle(TOWER_X, TOWER_BASE + 1, 8 - hop * 0.3f, 0x000000, 0.25f);	// 影
	draw_circle(cx - 5, cy + 11, 3, 0x2A1810, a);						// 足
	draw_circle(cx + 5, cy + 11, 3, 0x2A1810, a);
	draw_circle(cx - 11, cy + 2 + (hop > 0 ? -4 : 0), 2.5f, 0xF0442E, a);	// 手
	draw_circle(cx + 11, cy + 2 + (hop > 0 ? -4 : 0), 2.5f, 0xF0442E, a);
	draw_circle(cx, cy, 11, 0x2A1810, a);								// 胴(太鼓)
	draw_circle(cx, cy, 10, 0xFFFFFF, a);
	draw_circle(cx, cy, 8.5f, 0xF0442E, a);
	draw_rect(cx - 4.5f, cy - 3, 2, tired ? 1.2f : 3, 0x1A0A0A, a);		// 目
	draw_rect(cx + 2.5f, cy - 3, 2, tired ? 1.2f : 3, 0x1A0A0A, a);
	draw_circle(cx, cy + 3, tired ? 1.2f : 2.2f, 0x6A1010, a);			// 口
	draw_circle(cx - 6, cy + 1, 1.6f, 0xFF9AA8, a * 0.8f);				// ほっぺ
	draw_circle(cx + 6, cy + 1, 1.6f, 0xFF9AA8, a * 0.8f);
	if (tired && !g_tower_over) draw_circle(cx + 10, cy - 9 + fmodf((float)t * 8, 6), 2, 0x8FD0FF);	// 汗
}

static void draw_floor_counter() {
	char buf[24];
	draw_round_rect(6, 4, 96, 22, 11, 0x000000, 0.45f);
	snprintf(buf, sizeof(buf), "%d", g_floor);
	draw_text(48, 5, 0.6f, 0xFFE14A, buf, ALIGN_RIGHT);
	snprintf(buf, sizeof(buf), "F / %dF", g_floor_total);
	draw_text(50, 9, 0.42f, 0xFFFFFF, buf);
}

// 背景(上画面全体)。ゴーゴータイムは暖色に光らせる
static void draw_stage_bg(double t) {

	if (g_tower && !bgimage_ready()) draw_tower_bg(t);
	else if (bgimage_ready()) {
		// BGIMAGE: 画像の上に薄く暗い色をかけて、文字やノーツを見やすくする
		bgimage_draw(1.0f);
		draw_rect(0, 0, TOP_WIDTH, TOP_HEIGHT, 0x000000, 0.25f);
	}
	else {
		draw_gradient_v(0, 0, TOP_WIDTH, TOP_HEIGHT, UI_BG_TOP, UI_BG_BOTTOM);
		draw_circle(TOP_WIDTH - 50, TOP_HEIGHT + 10, 110, 0xFFFFFF, 0.025f);
		draw_circle(TOP_WIDTH - 50, TOP_HEIGHT + 10, 70, 0xFFFFFF, 0.025f);
		draw_circle(30, 10, 60, 0xFFFFFF, 0.02f);
	}
	if (g_gogo) {
		float pulse = 0.5f + 0.5f * sinf((float)(t * 2 * M_PI * 2));
		draw_gradient_v(0, 0, TOP_WIDTH, 86, 0xFF7A1A, 0xFF7A1A, 0.0f);
		draw_rect(0, 0, TOP_WIDTH, 86, 0xFF8A2A, 0.10f + 0.06f * pulse);
		draw_rect(0, 142, TOP_WIDTH, TOP_HEIGHT - 142, 0xFF8A2A, 0.06f + 0.04f * pulse);
	}
}

// レーンの土台(分岐レーンの画像はこの上に重ねる)
static void draw_lane_base() {

	const float x = 64, y = 86, w = TOP_WIDTH - 64, h = 46;
	draw_rect(x - 2, y - 2, w + 2, h + 4 + SENOTE_BAND_H, 0x000000, 0.5f);
	draw_gradient_v(x, y, w, h, 0x1A1F3A, 0x10132A);
	draw_rect(x, y, w, 1, 0xFFFFFF, 0.12f);
	// レーン下の帯(ノーツの文字を出す所)
	draw_gradient_v(x, y + h, w, SENOTE_BAND_H, 0x2A3260, 0x1B2146);
	draw_rect(x, y + h, w, 1, 0xFFFFFF, 0.18f);
	draw_gogo_lane(x + w / 2, y + h / 2);	// ゴーゴータイムのレーン(太鼓の達人の絵)
	// 叩いた時のレーンの光(ドンは赤、カッは青。判定枠の側から右へ薄くなる)
	double fe = g_now - g_lane_flash_t;
	if (g_lane_flash_t > -1e8 && fe >= 0 && fe < LANE_FLASH_TIME) {
		C2D_Sprite* sp = &g_sprites[g_lane_flash_color == 2 ? SPRITE_LANE_FLASH_KATSU : SPRITE_LANE_FLASH_DON];
		C2D_ImageTint tint;
		C2D_AlphaImageTint(&tint, (float)(1.0 - fe / LANE_FLASH_TIME) * 0.3f);	// 本家くらいの控えめな光
		C2D_DrawImageAt(sp->image, x, y, 0.0f, &tint, w / sp->image.subtex->width, h / sp->image.subtex->height);
	}
}

// 下側の情報(曲名・コース・進み具合・判定数)。読み込み中の画面からも使う
static void draw_info_panel_ex(const std::string& title, const std::string& subtitle, int course, int level, int level_icon,
	double prog, int perfect, int nice, int bad, int roll, const std::string& credit) {

	// 曲名
	std::string sub = subtitle;
	bool show_sub = !sub.empty() && sub.compare(0, 2, "--") != 0;
	if (sub.compare(0, 2, "++") == 0 || sub.compare(0, 2, "--") == 0) sub = sub.substr(2);
	std::string cr;
	if (!credit.empty()) cr = std::string(tr(TEXT_CHARTER)) + ": " + credit;
	bool row2 = show_sub || !cr.empty();
	float py = 156;
	char buf[48];
	if (g_opt.disp_title) {
		draw_round_rect(8, py, TOP_WIDTH - 16, row2 ? 46 : 34, 10, UI_PANEL, 0.85f);
		draw_rect(8, py + 8, 3, (row2 ? 46 : 34) - 16, ui_course_color(course >= 0 && course < COURSE_NUM ? course : COURSE_ONI));
		// コースとレベル(長い曲名は、この下に隠れて画面の外へ続く)
		static const int names[COURSE_NUM] = { TEXT_EASY, TEXT_NORMAL, TEXT_HARD, TEXT_ONI, TEXT_EDIT, TEXT_DAN, TEXT_TOWER };
		int c = course;
		if (c < 0 || c >= COURSE_NUM) c = COURSE_ONI;
		snprintf(buf, sizeof(buf), "%s  %d%s", tr(names[c]), level, ui_level_suffix(level_icon));
		float bw, bh;
		text_size(buf, 0.42f, &bw, &bh);
		bw += 12;
		float badge_l = TOP_WIDTH - 18 - bw - 14 - 1.5f;
		float title_r = badge_l - 1;
		if (!cr.empty() && g_info_hide_credit) {	// 歌詞で2行目が隠れる時は、譜面の作者をバッジの左に出す
			float cw1, ch1;
			text_size(cr.c_str(), 0.36f, &cw1, &ch1);
			float maxw = (badge_l - 20) * 0.4f;
			if (cw1 > maxw) cw1 = maxw;
			draw_text_fit(badge_l - 6, py + 10, 0.36f, UI_TEXT_SUB, cr.c_str(), maxw, ALIGN_RIGHT);
			title_r = badge_l - 6 - cw1 - 6;
		}
		draw_clip_begin(0, py, title_r, 24);
		draw_text_fit(20, py + 6, 0.62f, UI_TEXT, title.c_str(), title_r - 20 < TOP_WIDTH - 130 ? title_r - 20 : TOP_WIDTH - 130, ALIGN_LEFT, TITLE_MIN_SCALE);
		draw_clip_end();
		float cw = 0;
		if (!cr.empty() && !g_info_hide_credit) {	// 譜面の作者は右下
			float ch;
			text_size(cr.c_str(), 0.36f, &cw, &ch);
			float maxw = show_sub ? (TOP_WIDTH - 40) * 0.45f : TOP_WIDTH - 40;
			if (cw > maxw) cw = maxw;
			draw_text_fit(TOP_WIDTH - 20, py + 29, 0.36f, UI_TEXT_SUB, cr.c_str(), maxw, ALIGN_RIGHT);
			cw += 10;
		}
		if (show_sub) draw_text_fit(20, py + 27, 0.42f, UI_TEXT_SUB, sub.c_str(), TOP_WIDTH - 40 - cw, ALIGN_LEFT, TITLE_MIN_SCALE);

		draw_round_rect(TOP_WIDTH - 18 - bw - 14 - 1.5f, py + 6.5f, bw + 17, 20, 10, 0x000000, 0.45f);	// 曲名に重なっても見えるよう縁取り
		draw_round_rect(TOP_WIDTH - 18 - bw - 14, py + 8, bw + 14, 17, 8.5f, ui_course_color(c));
		draw_text(TOP_WIDTH - 25 - bw, py + 9.5f, 0.42f, UI_TEXT, tr(names[c]));
		ui_star_number(TOP_WIDTH - 25, py + 9.5f, 0.42f, UI_TEXT, level, level_icon);
	}

	// 進み具合
	float by = 214, bx = 12, bwid = TOP_WIDTH - 24;
	if (g_opt.disp_progress) {
		if (prog < 0) prog = 0;
		if (prog > 1) prog = 1;
		draw_round_rect(bx, by, bwid, 5, 2.5f, 0x000000, 0.45f);
		if (prog > 0) draw_round_rect(bx, by, bwid * (float)prog > 5 ? bwid * (float)prog : 5, 5, 2.5f, UI_ACCENT2);
	}

	// 判定数
	if (!g_opt.disp_judge_count) return;
	struct { int col; int text; int v; } items[4] = {
		{ UI_PERFECT, TEXT_PERFECT, perfect }, { 0xFFFFFF, TEXT_NICE, nice },
		{ UI_ACCENT2, TEXT_BAD, bad }, { UI_ROLL, TEXT_ROLLCOUNT, roll },
	};
	float iw = bwid / 4;
	for (int i = 0; i < 4; i++) {
		float ix = bx + iw * i;
		draw_circle(ix + 6, 230, 3, items[i].col);
		draw_text_fit(ix + 13, 223, 0.38f, UI_TEXT_SUB, tr(items[i].text), iw - 50);
		snprintf(buf, sizeof(buf), "%d", items[i].v);
		draw_text(ix + iw - 8, 223, 0.42f, UI_TEXT, buf, ALIGN_RIGHT);
	}
}

// タワー: ライフ(魂ゲージの右上)
static void draw_lives(double t) {
	float x = TOP_WIDTH - 116, y = 50;
	bool blink = t < g_life_inv_until && fmod(t - g_life_hit_t, 0.2) > 0.1;	// 減ったばかりのライフを点滅させる
	draw_round_rect(x - 2, y - 2, 110, 18, 9, 0x000000, 0.45f);
	draw_text(x + 4, y, 0.38f, 0xFFFFFF, "LIFE");
	if (g_life_max <= 7) {
		for (int i = 0; i < g_life_max; i++) {
			bool on = i < g_life || (blink && i == g_life);
			float cx = x + 38 + i * 10.5f, cy = y + 7;
			if (i == g_life && t - g_life_hit_t < 0.4) {	// 減ったばかりのライフは弾ける
				float f = (float)((t - g_life_hit_t) / 0.4);
				draw_circle(cx, cy, 4 + f * 5, 0xF0442E, 1 - f);
			}
			draw_circle(cx, cy, 4, on ? 0xF0442E : 0x3A3F66);
			if (on) draw_circle(cx - 1.2f, cy - 1.2f, 1.3f, 0xFFFFFF, 0.6f);
		}
	}
	else {
		char buf[24];
		snprintf(buf, sizeof(buf), "%d / %d", g_life, g_life_max);
		draw_text(x + 100, y, 0.42f, blink ? 0x888888 : 0xF0442E, buf, ALIGN_RIGHT);
	}
}

// 段位道場: 今の曲(幕が下りたら次の曲)
static int dan_song_at(double t) {
	int k = 0;
	for (size_t i = 0; i < g_chart.dan.size(); i++) if (t >= g_chart.dan[i].curtain_time) k = (int)i;
	return k;
}

static int exam_text(int type) {
	switch (type) {
	case EXAM_PERFECT: return TEXT_EXAM_PERFECT;
	case EXAM_GOOD: return TEXT_EXAM_GOOD;
	case EXAM_BAD: return TEXT_EXAM_BAD;
	case EXAM_SCORE: return TEXT_EXAM_SCORE;
	case EXAM_ROLL: return TEXT_EXAM_ROLL;
	case EXAM_HIT: return TEXT_EXAM_HIT;
	case EXAM_COMBO: return TEXT_EXAM_COMBO;
	case EXAM_ACCURACY: return TEXT_EXAM_ACCURACY;
	case EXAM_ADLIB: return TEXT_EXAM_ADLIB;
	case EXAM_MINE: return TEXT_EXAM_MINE;
	default: return TEXT_EXAM_GAUGE;
	}
}

// 合格条件を1行で描く(演奏画面・成績画面)
static void draw_exam_row(float x, float y, float w, const DanExam& e, const ExamState& s, float size) {

	char buf[64];
	int col = s.reached ? 0x8A8FB5 : s.gold ? UI_GOLD : s.red ? 0xFF6A4A : 0xFFFFFF;
	if (e.seg >= 0) {	// その曲だけの条件は「曲2 良の数」のように
		snprintf(buf, sizeof(buf), "%s%d %s", tr(TEXT_EXAM_SONG), e.seg + 1, tr(exam_text(e.type)));
		draw_text_fit(x, y, size, col, buf, w * 0.3f);
	}
	else draw_text_fit(x, y, size, col, tr(exam_text(e.type)), w * 0.3f);
	// 棒: 金合格の値を右端にして、合格の値に印を付ける
	float bx = x + w * 0.31f, bw = w * 0.38f, by = y + 4, bh = 6;
	int full = e.gold > e.red ? e.gold : e.red;
	if (full <= 0) full = 1;
	float f = (float)s.value / full;
	if (f > 1) f = 1;
	if (f < 0) f = 0;
	draw_round_rect(bx, by, bw, bh, 3, 0x000000, 0.5f);
	if (f > 0) draw_round_rect(bx, by, bw * f > 6 ? bw * f : 6, bh, 3, s.reached ? 0x5A5F80 : e.less ? 0x3FA2E0 : (s.gold ? UI_GOLD : 0xF0442E));
	float rx = bx + bw * (float)e.red / full;
	if (rx <= bx + bw) draw_rect(rx - 1, by - 2, 2, bh + 4, 0xFFFFFF, 0.9f);
	snprintf(buf, sizeof(buf), "%d%s / %s%d", s.value, (e.type == EXAM_GAUGE || e.type == EXAM_ACCURACY) ? "%" : "", e.less ? "<" : "", e.red);
	draw_text_fit(x + w, y, size, col, buf, w * 0.3f, ALIGN_RIGHT);
}

// 見せる合格条件を選ぶ。song >= 0: 全体の条件とその曲の条件。song < 0(成績画面): 全体、届かなかった曲の条件、残りの順
static size_t exam_pick(int song, int* out, size_t max) {
	const std::vector<DanExam>& ex = g_chart.exams;
	size_t n = 0;
	for (int pass = 0; pass < 3 && n < max; pass++) {
		for (size_t i = 0; i < ex.size() && i < EXAM_MAX && n < max; i++) {
			bool global = ex[i].seg < 0;
			bool failed = g_exam[i].reached || !g_exam[i].red;
			bool take;
			if (song >= 0) take = pass == 0 && (global || ex[i].seg == song);
			else take = pass == 0 ? global : pass == 1 ? (!global && failed) : (!global && !failed);
			if (take) out[n++] = (int)i;
		}
	}
	return n;
}

static void draw_dan_panel(double t) {

	if (!g_opt.disp_title) return;
	int k = dan_song_at(t);
	const DanSong& d = g_chart.dan[k];
	int pick[4];
	size_t ne = exam_pick(k, pick, 4);
	const float py = 156, rh = 12;
	float h = 20 + rh * ne;
	if (h < 34) h = 34;
	// 条件が4つの時は進み具合バーの所まで伸びるので、透けないようにする
	draw_round_rect(8, py, TOP_WIDTH - 16, h, 10, UI_PANEL, py + h > 212 ? 1.0f : 0.85f);
	draw_rect(8, py + 6, 3, h - 12, ui_course_color(COURSE_DAN));
	char buf[32];
	snprintf(buf, sizeof(buf), "%d/%d", k + 1, (int)g_chart.dan.size());
	draw_round_rect(16, py + 4, 30, 14, 7, ui_course_color(COURSE_DAN));
	draw_text(31, py + 4.5f, 0.38f, UI_TEXT, buf, ALIGN_CENTER);
	draw_text_fit(52, py + 3, 0.5f, UI_TEXT, d.title.c_str(), TOP_WIDTH - 150);
	draw_text_fit(TOP_WIDTH - 20, py + 4, 0.4f, UI_TEXT_SUB, g_chart.title.c_str(), 90, ALIGN_RIGHT);
	for (size_t i = 0; i < ne; i++) draw_exam_row(20, py + 19 + rh * i, TOP_WIDTH - 44, g_chart.exams[pick[i]], g_exam[pick[i]], 0.36f);
}

// 段位道場: 幕が下りている間(次の曲の前)に曲名を出す
static void draw_dan_curtain(double t) {

	for (size_t i = 0; i < g_chart.dan.size(); i++) {
		const DanSong& d = g_chart.dan[i];
		if (t < d.curtain_time || t >= d.start_time - 0.3) continue;
		double e = t - d.curtain_time;
		float a = e < 0.3 ? (float)(e / 0.3) : 1.0f;
		draw_rect(64, 86, TOP_WIDTH - 64, 60, 0x101330, 0.92f * a);
		char buf[64];
		 snprintf(buf, sizeof(buf), tr(TEXT_DAN_SONG_NO), (int)i + 1, (int)g_chart.dan.size());
		draw_text(TOP_WIDTH / 2 + 32, 89, 0.4f, UI_GOLD, buf, ALIGN_CENTER);
		draw_text_fit(TOP_WIDTH / 2 + 32, 102, 0.62f, UI_TEXT, d.title.c_str(), TOP_WIDTH - 90, ALIGN_CENTER);
		std::string sub = d.subtitle;
		if (!d.genre.empty()) sub += sub.empty() ? d.genre : "  /  " + d.genre;
		draw_text_fit(TOP_WIDTH / 2 + 32, 126, 0.4f, UI_TEXT_SUB, sub.c_str(), TOP_WIDTH - 90, ALIGN_CENTER);
	}
}

static void draw_info_panel(double t) {
	double len = g_chart.last_time > 0 ? g_chart.last_time : 1;
	if (g_dan) {
		// 曲名の欄の代わりに、今の曲と合格条件を出す
		bool keep = g_opt.disp_title;
		g_opt.disp_title = false;
		draw_info_panel_ex(g_chart.title, g_chart.subtitle, g_chart.course, g_chart.level, g_chart.level_icon, t / len,
			g_perfect, g_nice, g_bad, g_total_roll);
		g_opt.disp_title = keep;
		draw_dan_panel(t);
		return;
	}
	// 譜面作者は歌詞が出ていても右下のまま(歌詞の帯が上に重なってもよい。位置が動くと気が散る)
	draw_info_panel_ex(g_chart.title, g_chart.subtitle, g_chart.course, g_chart.level, g_chart.level_icon, t / len,
		g_perfect, g_nice, g_bad, g_total_roll, g_chart.designer.empty() ? g_chart.maker : g_chart.designer);
}

static void draw_lane() {

	if (g_chart.has_branch && g_branch_shown) {
		switch (g_branch) {
		case BRANCH_E:
			draw_sprite(SPRITE_LANE_EXPERT, 233, 109);
			draw_sprite(SPRITE_CHART_EXPERT, 350, 110);
			break;
		case BRANCH_M:
			draw_sprite(SPRITE_LANE_MASTER, 233, 109);
			draw_sprite(SPRITE_CHART_MASTER, 350, 110);
			break;
		default:
			draw_sprite(SPRITE_CHART_NORMAL, 350, 110);
			break;
		}
	}
	draw_sprite(SPRITE_JUDGE_CIRCLE, g_jx, g_jy);
}

// ゴーゴータイムの判定枠の炎(魂ゲージより手前に出す)。4 コマを 1 秒に 15 回切り替えて揺らす
// ---- ゴーゴータイムの判定枠の炎とレーン(太鼓の達人3DSの lane.anm の gogo_start / gogo_loop / gogo_end と同じ動き)
// 1コマ = 2/60秒。炎の絵(SPRITE_GOGO_FIRE0〜7)を判定枠の中心からの矩形(左,右,上,下)に引き伸ばして描く
struct GogoFireKey { signed char img; short x0, x1, y0, y1; unsigned char a; unsigned char lane_h, lane_a; };
static const GogoFireKey GOGO_START[] = {	// 小さい炎が大きく燃え上がって、いつもの大きさに戻る。レーンは上下に開く
	{0, -6, 8, -9, 6, 0x80, 2, 0x33}, {0, -25, 31, -33, 22, 0x9f, 2, 0x66}, {1, -43, 54, -58, 39, 0xbf, 2, 0x99},
	{1, -62, 77, -83, 56, 0xdf, 2, 0xcc}, {2, -80, 180, -188, 73, 0xff, 7, 0xba}, {2, -77, 173, -180, 70, 0xff, 11, 0xa8},
	{3, -74, 167, -173, 67, 0xff, 15, 0x96}, {3, -71, 160, -166, 64, 0xff, 20, 0x84}, {4, -68, 136, -142, 62, 0xff, 24, 0x72},
	{4, -65, 130, -136, 59, 0xff, 24, 0x72}, {5, -62, 93, -114, 56, 0xff, 24, 0x72}, {5, -59, 89, -109, 53, 0xff, 24, 0x72},
	{6, -56, 70, -89, 51, 0xff, 24, 0x72}, {6, -53, 66, -84, 48, 0xff, 24, 0x72}, {7, -50, 63, -67, 45, 0xff, 24, 0x72},
	{0, -47, 59, -63, 43, 0xff, 24, 0x72}, {0, -44, 55, -59, 40, 0xff, 24, 0x72}, {1, -41, 51, -55, 37, 0xff, 24, 0x72},
	{1, -38, 48, -51, 34, 0xff, 24, 0x72}, {2, -35, 79, -82, 32, 0xff, 24, 0x72}, {2, -32, 72, -75, 29, 0xff, 24, 0x72},
	{3, -33, 74, -78, 30, 0xff, 24, 0x72}, {3, -34, 77, -80, 31, 0xff, 24, 0x72}, {4, -35, 70, -74, 32, 0xff, 24, 0x72},
	{4, -34, 68, -71, 31, 0xff, 24, 0x72}, {5, -33, 49, -61, 30, 0xff, 24, 0x72},
};
static const GogoFireKey GOGO_LOOP[] = {	// 大小の炎を繰り返す
	{0, -32, 40, -43, 29, 0xff, 24, 0x72}, {0, -32, 40, -43, 29, 0xff, 24, 0x72}, {1, -32, 40, -43, 29, 0xff, 24, 0x72},
	{1, -32, 40, -43, 29, 0xff, 24, 0x72}, {2, -32, 72, -75, 29, 0xff, 24, 0x72}, {2, -32, 72, -75, 29, 0xff, 24, 0x72},
	{3, -32, 72, -75, 29, 0xff, 24, 0x72}, {3, -32, 72, -75, 29, 0xff, 24, 0x72}, {4, -32, 64, -67, 29, 0xff, 24, 0x72},
	{4, -32, 64, -67, 29, 0xff, 24, 0x72}, {5, -32, 48, -59, 29, 0xff, 24, 0x72}, {5, -32, 48, -59, 29, 0xff, 24, 0x72},
	{6, -32, 40, -51, 29, 0xff, 24, 0x72}, {6, -32, 40, -51, 29, 0xff, 24, 0x72}, {7, -32, 40, -43, 29, 0xff, 24, 0x72},
};
static const GogoFireKey GOGO_END[] = {		// 炎が縮んで消え、レーンも消える
	{0, -32, 40, -43, 29, 0xff, 24, 0xcc}, {0, -25, 31, -33, 22, 0xbf, 24, 0x99}, {1, -18, 22, -24, 16, 0x7f, 24, 0x66},
	{-1, 0, 0, 0, 0, 0, 24, 0x33},
};
#define GOGO_TICK (2.0 / 60.0)

// 今のコマ(無ければ NULL)
static const GogoFireKey* gogo_key() {
	double e = g_now - g_gogo_t;
	if (e < 0) return NULL;
	const int NS = sizeof(GOGO_START) / sizeof(GOGO_START[0]), NL = sizeof(GOGO_LOOP) / sizeof(GOGO_LOOP[0]);
	const int NE = sizeof(GOGO_END) / sizeof(GOGO_END[0]);
	if (!g_gogo) return e < NE * GOGO_TICK ? &GOGO_END[(int)(e / GOGO_TICK)] : NULL;
	if (e < NS * GOGO_TICK) return &GOGO_START[(int)(e / GOGO_TICK)];
	return &GOGO_LOOP[(int)(fmod(e - NS * GOGO_TICK, NL * GOGO_TICK) / GOGO_TICK) % NL];
}

// 絵を矩形に引き伸ばして半透明で描く
static void draw_sprite_rect(int id, float x0, float y0, float x1, float y1, float alpha) {
	if (id < 0 || id >= SPRITES_NUMBER || alpha <= 0) return;
	const C2D_Image& img = g_sprites[id].image;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha > 1 ? 1 : alpha);
	C2D_DrawImageAt(img, x0, y0, 0.0f, &tint, (x1 - x0) / img.subtex->width, (y1 - y0) / img.subtex->height);
}

static void draw_gogo_lane(float cx, float cy) {
	const GogoFireKey* k = gogo_key();
	if (k == NULL) return;
	// レーンの濃さは元の 0x72 をいつもの濃さ(1.0)として、出入りの時だけ薄くする
	float a = k->lane_a / (float)0x72, hh = k->lane_h / 24.0f * 23.0f;
	const C2D_Image& img = g_sprites[SPRITE_LANE_GOGO].image;
	float w = img.subtex->width;
	draw_sprite_rect(SPRITE_LANE_GOGO, cx - w / 2, cy - hh, cx + w / 2, cy + hh, a);
}

static void draw_gogo_fire() {
	const GogoFireKey* k = gogo_key();
	if (k == NULL || k->img < 0) return;
	// 大きさは lane.anm のまま。始まりの燃え上がりだけ高さ 150 までに抑える(元の大きさだと画面の半分を覆う)
	float sc = 1.0f, h = (float)(k->y1 - k->y0);
	if (h > 150) sc *= 150 / h;
	draw_sprite_rect(SPRITE_GOGO_FIRE0 + k->img, g_jx + k->x0 * sc, g_jy + k->y0 * sc, g_jx + k->x1 * sc, g_jy + k->y1 * sc, k->a / 255.0f);
	draw_sprite_alpha(SPRITE_JUDGE_CIRCLE, g_jx, g_jy, 0.55f);	// 判定枠は炎の上に透かして重ねる(炎で橙色に光って見える)
}

static void draw_roll_body(int body_sprite, int end_sprite, float x1, float y1, float x2, float y2) {

	C2D_Sprite& s = g_sprites[body_sprite];
	float w = s.image.subtex->width;
	if (y1 == y2) {
		if (x2 > TOP_WIDTH + 40) x2 = TOP_WIDTH + 40;
		if (x2 > x1 && w > 0) {
			// 帯は1枚の画像を横に引き伸ばして描く
			C2D_DrawImageAt(s.image, x1, y1 - s.image.subtex->height / 2.0f, 0.0f, NULL, (x2 - x1) / w, 1.0f);
		}
		else if (x2 < x1 && w > 0) {	// 左から流れてくる時(#DIRECTION 5 や負の SCROLL)
			C2D_DrawImageAtRotated(s.image, (x1 + x2) / 2, y1, 0.0f, (float)M_PI, NULL, (x1 - x2) / w, 1.0f);
		}
	}
	else {
		// 斜め・縦: 帯を回して描く(長すぎる時は画面に入る分まで)
		float dx = x2 - x1, dy = y2 - y1;
		float len = sqrtf(dx * dx + dy * dy);
		if (len > 900) {
			x2 = x1 + dx * 900 / len;
			y2 = y1 + dy * 900 / len;
			len = 900;
		}
		if (len > 0.5f && w > 0) C2D_DrawImageAtRotated(s.image, (x1 + x2) / 2, (y1 + y2) / 2, 0.0f, atan2f(dy, dx), NULL, len / w, 1.0f);
	}
	// 終わりの丸い所は帯と同じ向きに回す(OpenTaiko と同じ。左から流れてくる時は左を向く)
	float dx = x2 - x1, dy = y2 - y1;
	if (dy == 0 && dx >= 0) {
		// 終わりの絵は左半分が四角(帯の続き)。とても短い連打では、その四角が頭より左へはみ出して
		// 頭の円の外に角が見えるので、頭の中心より左の部分は切って描く
		const C2D_Image& e = g_sprites[end_sprite].image;
		float ew = e.subtex->width, eh = e.subtex->height;
		int cut = (int)ceilf(x1 - (x2 - ew / 2));
		if (cut <= 0) draw_sprite(end_sprite, x2, y2);
		else if (cut < (int)ew) {
			Tex3DS_SubTexture st = *e.subtex;
			st.left = e.subtex->left + (e.subtex->right - e.subtex->left) * cut / ew;
			st.width = (u16)(ew - cut);
			C2D_Image im = { e.tex, &st };
			C2D_DrawImageAt(im, floorf(x2 - ew / 2 + cut + 0.5f), floorf(y2 - eh / 2 + 0.5f), 0.0f, NULL, 1.0f, 1.0f);
		}
	}
	else {
		const C2D_Image& e = g_sprites[end_sprite].image;
		C2D_DrawImageAtRotated(e, x2, y2, 0.0f, atan2f(dy, dx), NULL, 1.0f, 1.0f);
	}
}

// ---- くす玉

// くす玉の演出の画像(gfx/kusu.t3s。tools/taiko_ext/mkkusu.py で作る)。くす玉のある譜面の時だけ読み込む
enum {
	KI_BALL, KI_OPEN0, KI_NUM0 = KI_OPEN0 + 4, KI_SPARK0 = KI_NUM0 + 10,
	KI_LINES0 = KI_SPARK0 + 13, KI_GLOW = KI_LINES0 + 3, KI_NUMBER
};
static C2D_SpriteSheet g_kusu_sheet = NULL;

static void kusu_sheet_load() {
	if (g_kusu_sheet) return;
	g_kusu_sheet = C2D_SpriteSheetLoad("romfs:/gfx/kusu.t3x");
	if (g_kusu_sheet && C2D_SpriteSheetCount(g_kusu_sheet) < KI_NUMBER) { C2D_SpriteSheetFree(g_kusu_sheet); g_kusu_sheet = NULL; }
}
static void kusu_sheet_free() {
	if (g_kusu_sheet) { C2D_SpriteSheetFree(g_kusu_sheet); g_kusu_sheet = NULL; }
}
// (x, y) に画像の (cx, cy) の点を合わせて描く
static void draw_ki(int id, float x, float y, float scale = 1.0f, float alpha = 1.0f, float cx = 0.5f, float cy = 0.5f) {
	if (!g_kusu_sheet || alpha <= 0) return;
	if (alpha > 1) alpha = 1;
	C2D_Image img = C2D_SpriteSheetGetImage(g_kusu_sheet, id);
	float w = img.subtex->width * scale, h = img.subtex->height * scale;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha);
	C2D_DrawImageAt(img, x - w * cx, y - h * cy, 0.0f, alpha < 1 ? &tint : NULL, scale, scale);
}

// 画面の上の大きいくす玉(本家 3DS と同じく、元の大きさで画面の真ん中に出す)
#define KUSU_X ((float)(TOP_WIDTH / 2))
#define KUSU_Y 76.0f			// 玉の中心
#define KUSU_BALL_CY 192.0f		// 閉じた絵の中での玉の中心の高さ(px)
#define KUSU_OPEN_TOP (-44.0f)	// 開いた絵の上端
#define KUSU_BREAK_TIME 1.3
#define KUSU_MISS_TIME 0.7

// 叩いた数が増えると出る集中線(左半分の絵を反転して右にも出す)
static void draw_kusu_lines(double t, float a) {
	int f = (int)(t * 15) % 3;
	draw_ki(KI_LINES0 + f, 0, 0, 1.0f, a, 0, 0);
	// 右半分は、左半分を画面の中心で 180 度回して描く(放射状の線なので自然につながる。左右反転は描かれない)
	if (g_kusu_sheet && a > 0) {
		C2D_Image img = C2D_SpriteSheetGetImage(g_kusu_sheet, KI_LINES0 + f);
		C2D_ImageTint tint;
		C2D_AlphaImageTint(&tint, a > 1 ? 1 : a);
		C2D_DrawImageAtRotated(img, TOP_WIDTH - img.subtex->width / 2.0f, img.subtex->height / 2.0f, 0.0f, (float)M_PI, a < 1 ? &tint : NULL, 1.0f, 1.0f);
	}
}

static void draw_kusu_count(float cx, float cy, int v, float scale = 1.0f) {
	char buf[8];
	snprintf(buf, sizeof(buf), "%d", v < 0 ? 0 : v);
	int n = (int)strlen(buf);
	const float step = 44.0f * scale;
	float x = cx - step * (n - 1) / 2;
	for (int i = 0; i < n; i++) draw_ki(KI_NUM0 + (buf[i] - '0'), x + step * i, cy, scale);
}

static void draw_kusu_break(double e) {

	float a = e < 0.95 ? 1.0f : (float)((KUSU_BREAK_TIME - e) / (KUSU_BREAK_TIME - 0.95));
	// 割れた瞬間の光
	if (e < 0.3) draw_ki(KI_GLOW, KUSU_X, KUSU_Y, 1.0f + (float)e * 2, (float)(1.0 - e / 0.3) * 0.9f);
	// 開いていくくす玉(最後は「祝」の垂れ幕が下りた絵)
	int stage = e < 0.07 ? 0 : e < 0.14 ? 1 : e < 0.21 ? 2 : 3;
	static const float OY[4] = { 0, 0, -4, 0 };	// 半球の上端がそろうように
	draw_ki(KI_OPEN0 + stage, KUSU_X, KUSU_OPEN_TOP + OY[stage], 1.0f, a, 0.5f, 0.0f);
	// 光の粒(位置は時刻から決めるので、ポーズしても乱れない)
	for (int i = 0; i < 6; i++) {
		double se = e - 0.1 - i * 0.08;
		if (se < 0 || se >= 13 / 30.0) continue;
		unsigned h = (unsigned)(i + 1) * 2654435761u;
		float x = KUSU_X + (float)((int)(h % 300) - 150);
		float y = 20 + (float)((h >> 9) % 160);
		draw_ki(KI_SPARK0 + (int)(se * 30), x, y, 2.0f, a);
	}
	// 点数(遅れて割ると 1000 点)。本家の動画を 1コマずつ測った流れ:
	// 小さく出て一気に拡大(〜0.13秒) → 大きいまま少し(〜0.2秒) → 等倍へ縮む(〜0.33秒)
	// → 白く光る(〜0.5秒) → そのまま → 拡大しながら薄くなって消える(0.83〜1.0秒)
	if (!g_opt.shinuchi) {	// 真打は割った時の点が無い
		int pid = g_kusu_late ? (g_kusu_fx_gogo ? SPRITE_KUSU_1200 : SPRITE_KUSU_1000) : (g_kusu_fx_gogo ? SPRITE_KUSU_6000 : SPRITE_KUSU_5000);
		float se = (float)(e - 0.05);
		if (se >= 0 && se < 1.0f) {
			float sc, pa = 1.0f, wh = 0.0f;
			if (se < 0.13f) sc = 0.6f + 1.25f * (se / 0.13f);
			else if (se < 0.2f) sc = 1.85f;
			else if (se < 0.33f) { float r = (se - 0.2f) / 0.13f; sc = 1.85f - 0.85f * r * (2 - r); }
			else if (se < 0.83f) sc = 1.0f;
			else { float r = (se - 0.83f) / 0.17f; sc = 1.0f + 0.6f * r; pa = 1.0f - r; }
			if (se < 0.05f) pa = se / 0.05f;
			if (se >= 0.33f && se < 0.5f) wh = 0.85f * sinf((se - 0.33f) / 0.17f * (float)M_PI);
			draw_sprite_white(pid, KUSU_X, KUSU_Y + 50, sc, pa, wh);
		}
	}
}

// 叩いている間 / 割れた / 割れなかった
static void draw_kusudama_big(double t) {

	if (!g_kusu_sheet) return;
	// 叩いている途中のくす玉
	const Chart& c = g_chart;
	const Note* act = NULL;
	for (size_t i = g_note_ptr; i < c.notes.size(); i++) {
		const Note& n = c.notes[i];
		if (n.time > t) break;
		if (n.type == NOTE_KUSUDAMA && n.state == NS_PENDING && visible_branch(n.branch) && t < n.end_time) { act = &n; break; }
	}
	if (act) {
		double e = t - act->time;
		float drop = e < 0.2 ? (float)((1.0 - e / 0.2) * (1.0 - e / 0.2)) * 160 : 0;
		// 叩いている間は、玉が少し膨らんだり縮んだりする(本家を測ると、幅が 3% ほど、約 0.13 秒周期。上端を基準にする)
		float sc = 1.0f;
		double he = t - g_kusu_hit_t;
		if (he >= 0 && he < 0.2) sc = 1.0f + 0.016f * (1.0f - cosf((float)(t * 2 * M_PI * 7.5)));
		// 集中線は叩くほど少しずつ濃くなる(本家と同じく、1 割を過ぎたころから出始め、9 割で一番濃い)
		float lr = act->balloon_need > 0 ? (float)act->hits / act->balloon_need : 0;
		if (lr > 0.1f) draw_kusu_lines(t, lr < 0.9f ? (lr - 0.1f) / 0.8f : 1.0f);
		float cy = KUSU_Y - drop;
		const float r = 85.0f;	// 玉の半径
		draw_ki(KI_BALL, KUSU_X, cy - r, sc, 1.0f, 0.5f, (KUSU_BALL_CY - r) / 282.0f);	// 玉の上端を基準に拡大縮小
		draw_kusu_count(KUSU_X, cy + 32, act->balloon_need - act->hits);	// 数字は拡大しない。本家と同じく玉の中心より下(半径の 4 割ほど)	// 残りの数だけ出す(「連タッチ!!」の文字は出さない)
		return;
	}

	double e = t - g_kusu_fx_t;
	if (g_kusu_fx == KUSU_FX_BREAK && e >= 0 && e < KUSU_BREAK_TIME) {
		draw_kusu_break(e);
		return;
	}
	if (g_kusu_fx == KUSU_FX_MISS && e >= 0 && e < KUSU_MISS_TIME) {
		float fe = (float)e;
		float a = (float)(1.0 - e / KUSU_MISS_TIME);
		draw_ki(KI_BALL, KUSU_X, KUSU_Y + 300.0f * fe * fe, 1.0f, a, 0.5f, KUSU_BALL_CY / 282.0f);
	}
}

// ---- OpenTaiko の音符

// 爆弾。remain >= 0 なら残りの数を出す(導火線連打)
static void draw_bomb(float x, float y, float r, int remain) {
	draw_sprite_ex(SPRITE_BOMB, x + 1, y - 2, r / 12.0f);
	if (remain >= 0) {
		char buf[8];
		snprintf(buf, sizeof(buf), "%d", remain);
		draw_text(x, y - 5, 0.5f, 0xFFFFFF, buf, ALIGN_CENTER);
	}
}

// 導火線連打(OpenTaiko の D)。紫の時計の頭と、終わりまで続く紫の帯(OpenTaiko の見た目に合わせる)
static void draw_fuse(float x, float y, float x2, float y2, bool active, double t) {	// 残りの数は風船と同じ吹き出しに出る
	const float r = 13.0f;
	if (x2 > x + 1 && fabsf(y2 - y) < 1) {		// 帯(横に流れる時)
		draw_rect(x, y - r - 1.5f, x2 - x, 2 * r + 3, 0x1E2A50);
		draw_circle(x2, y, r + 1.5f, 0x1E2A50);
		draw_rect(x, y - r, x2 - x, 2 * r, 0x8E8CF2);
		draw_circle(x2, y, r, 0x8E8CF2);
		draw_rect(x, y - r + 2, x2 - x, 3, 0xC4C2FF);
	}
	else if (fabsf(x2 - x) + fabsf(y2 - y) > 1) {	// 斜め・縦に流れる時も、終わりまで帯を描く(OpenTaiko と同じ)
		C2D_DrawLine(x, y, color_rgb(0x1E2A50), x2, y2, color_rgb(0x1E2A50), 2 * r + 3, 0.0f);
		draw_circle(x2, y2, r + 1.5f, 0x1E2A50);
		C2D_DrawLine(x, y, color_rgb(0x8E8CF2), x2, y2, color_rgb(0x8E8CF2), 2 * r, 0.0f);
		draw_circle(x2, y2, r, 0x8E8CF2);
	}
	if (active) {	// 叩いている間は導火線に火が付く
		float fx = x + 9, fy = y - 15;
		C2D_DrawLine(x + 5, y - 11, color_rgb(0xD8CBB0), fx, fy, color_rgb(0xD8CBB0), 2.5f, 0.0f);
		float fl = 2.2f + 0.8f * sinf((float)t * 40);
		draw_circle(fx + 1, fy - 1, fl + 1, 0xFF7A1A);
		draw_circle(fx + 1, fy - 1, fl * 0.5f, 0xFFF4C0);
	}
	draw_circle(x, y, r + 2.0f, 0x1E1A50);			// 縁
	draw_circle(x, y, r + 0.5f, 0x6A5ADC);			// 紫の枠
	draw_circle(x, y, r - 3.0f, 0xFFFDF2);			// 文字盤
	float a = active ? (float)t * 6.0f : 2.2f;		// 叩いている間は針が回る
	C2D_DrawLine(x, y, color_rgb(0x2A2A3A), x + cosf(a) * 4.5f, y + sinf(a) * 4.5f, color_rgb(0x2A2A3A), 1.6f, 0.0f);
	C2D_DrawLine(x, y, color_rgb(0x2A2A3A), x, y - 7.5f, color_rgb(0x2A2A3A), 1.2f, 0.0f);
	draw_circle(x, y, 1.3f, 0xD03030);
}

// 紫音符(ドンでもカッでもよい)
// OpenTaiko と同じく大音符の大きさ。大きいドンと同じく 2 コマで口パクする
static void draw_kadon(float x, float y, int fr) {
	draw_sprite(fr ? SPRITE_KADON_ANIM : SPRITE_KADON, x, y);
}

// 爆発・アドリブの文字
static void draw_text_judge(double t) {

	double e = t - g_boom_t;
	if (e >= 0 && e < 0.45) {
		float k = (float)(e / 0.45);
		draw_circle(g_boom_x, g_boom_y, 12 + 30 * k, 0xFF7A1A, 0.7f * (1 - k));
		draw_circle(g_boom_x, g_boom_y, 6 + 20 * k, 0xFFE14A, 0.8f * (1 - k));
	}
	e = t - g_text_judge_t;
	if (g_text_judge == TJ_NONE || e < 0 || e >= 0.5) return;
	// OpenTaiko と同じく、良・可・不可と同じ所(判定枠の上)に同じ動きで出す
	static int id_adlib = -1, id_bomb = -1;
	if (id_adlib < 0) { id_adlib = text_cache_add("ADLIB"); id_bomb = text_cache_add("BOMB"); }
	float y = (float)(73 + e * 140);
	if (y > 80) y = 80;
	y += g_jy - (float)NOTES_Y;
	bool ad = g_text_judge == TJ_ADLIB;
	draw_text_cached(ad ? id_adlib : id_bomb, g_jx, y - 8, 0.42f, ad ? 0x6FE0FF : 0xFF5A3A, ALIGN_CENTER, 0x000000);
}

// ノーツの口パク(TJAPlayer3 と同じ。オプションで止められる)
// 0: いつもの絵 1: もう1コマ(小さい音符は口を開け、大きい音符は閉じる) 2: 興奮した顔(小さい音符だけ)
//   〜49 コンボ: 動かない
//   50〜: 1拍の前半だけ 1
//   150〜: 1/4拍ごとに 0 と 1
//   300〜: 1/4拍ごとに 0 と 2
// 50 と 300 コンボに届いてから 0.665 秒は、1つ前の段階の動きのまま
// OpenTaiko と同じく、今の BPM の 1/4 拍ごとに 0〜3 を数える(時間で進める。譜面の拍の位置ではない)。
// 数え始めは、始まり・最初の小節線・#BPMCHANGE のたび(同じ BPM への変更でも 0 から)。BPM 0 なら動かない
static int note_anim_frame() {
	if (!g_opt.note_anim) return 0;
	double bpm = fabs(g_tempo_cur.bpm);
	int step = 0;
	if (bpm > 1e-6) {
		double e = (g_now - g_anim_reset_t) * bpm / 15.0;	// 1/4 拍がいくつ過ぎたか
		if (e > 0) step = (int)(((long long)floor(e)) & 3);
	}
	bool lag = g_now < g_anim_lag_until;
	if (g_combo >= 300) return (step & 1) ? (lag ? 1 : 2) : 0;
	if (g_combo >= 150) return (step & 1) ? 1 : 0;
	if (g_combo >= 50) return (!lag && step <= 1) ? 1 : 0;
	return 0;
}

static void draw_note(const Note& n, double t) {

	float x, y, x2, y2;
	note_pos(n, t, &x, &y, &x2, &y2);
	const int fr = note_anim_frame();
	const bool af = fr != 0;	// 大きい音符と風船は 2 コマだけ

	switch (n.type) {
	case NOTE_DON: draw_sprite(fr == 2 ? SPRITE_DON_EX : af ? SPRITE_DON_ANIM : SPRITE_DON, x, y); break;
	case NOTE_KATSU: draw_sprite(fr == 2 ? SPRITE_KATSU_EX : af ? SPRITE_KATSU_ANIM : SPRITE_KATSU, x, y); break;
	case NOTE_BIG_DON: draw_sprite(af ? SPRITE_BIG_DON_ANIM : SPRITE_BIG_DON, x, y); break;
	case NOTE_BIG_KATSU: draw_sprite(af ? SPRITE_BIG_KATSU_ANIM : SPRITE_BIG_KATSU, x, y); break;
	case NOTE_ROLL:
	case NOTE_BIG_ROLL: {
		bool big = n.type == NOTE_BIG_ROLL;
		draw_roll_body(big ? SPRITE_BIG_ROLL_INT : SPRITE_ROLL_INT, big ? SPRITE_BIG_ROLL_END : SPRITE_ROLL_END, x, y, x2, y2);
		draw_sprite(big ? (af ? SPRITE_BIG_ROLL_START_ANIM : SPRITE_BIG_ROLL_START) : (fr == 2 ? SPRITE_ROLL_START_EX : af ? SPRITE_ROLL_START_ANIM : SPRITE_ROLL_START), x, y);
		break;
	}
	case NOTE_KUSUDAMA:
		if (t >= n.time) break;		// 叩き始めたら、大きいくす玉を画面の上に出す
		draw_sprite_ex(SPRITE_KUSU_NOTE, floorf(x + 0.5f), floorf(y + 0.5f));	// ドットに合わせる(細かい模様がちらつかないように)
		break;
	case NOTE_BOMB:
		draw_bomb(x, y, 12, -1);
		break;
	case NOTE_FUSE: {
		if (t >= n.time && t < n.end_time) {	// 判定枠で止まる。叩くと揺れる
			x = g_jx; y = g_jy;
			if (n.hits > 0) x += sinf((float)t * 80) * 1.5f;
		}
		bool active = t >= n.time && t < n.end_time;
		draw_fuse(x, y, x2, y2, active, t);
		break;
	}
	case NOTE_KADON:
		draw_kadon(x, y, fr);
		break;
	case NOTE_ADLIB:
		break;		// 見えない音符
	case NOTE_BALLOON: {
		if (t >= n.time && t < n.end_time) { x = g_jx; y = g_jy; }	// 判定枠で止まる
		int sp = SPRITE_BALLOON;
		if (n.hits > 0 && n.balloon_need > 0) {
			int stage = 1 + (n.hits * 5 - 1) / n.balloon_need;	// 1..5
			if (stage > 5) stage = 5;
			sp = SPRITE_BALLOON + stage;
		}
		if (sp != SPRITE_BALLOON) { draw_sprite(sp, x, y); break; }
		// 叩く前: 太鼓の素材の顔とゴムの部分。ゴムは拍に合わせて横に伸び縮みし(付け根を基準)、顔は他の音符と同じく口パク
		float bx = floorf(x + 0.5f), by = floorf(y + 0.5f);
		float sx = 1.0f, sy = 1.0f;
		if (g_opt.note_anim && fabs(g_tempo_cur.bpm) <= 600) {
			double ph = g_beat_now / 4.0;	// 1拍で 1周(g_beat_now は 1拍 = 4)
			float s = (float)sin((ph - floor(ph)) * 2 * M_PI);
			sx = 1.0f + 0.10f * s;
			sy = 1.0f - 0.08f * s;
		}
		draw_sprite_xy(SPRITE_BALLOON_BODY, bx + 15, by, sx, sy, 0.0f, 0.5f);
		draw_sprite(fr == 2 ? SPRITE_BALLOON_FACE_EX : af ? SPRITE_BALLOON_FACE_ANIM : SPRITE_BALLOON_FACE, bx + 2, by);
		break;
	}
	}
}

// ---- ノーツの下の文字(ドン・ド・コ・カッ・カ など)
#define SENOTE_LANE_X0  64.0f		// レーンの左端(これより左には出さない)

static int g_senote_text[SENOTE_NUM];
static int g_senote_roll_end = -1;	// 連打の終わりの「っ!!」
static bool g_senote_ready = false;

static void senote_init() {

	if (g_senote_ready) return;
	// OpenTaiko の SENotes_ja.png / SENotes_Extension_ja.png と同じ文字
	static const char* const label[SENOTE_NUM] = {
		"ドン", "ド", "コ", "カッ", "カ", "ドン(大)", "カッ(大)", "連打", "連打(大)", "ふうせん", "くす玉", "カドン", "時爆弾", "爆弾",
	};
	for (int i = 0; i < SENOTE_NUM; i++) g_senote_text[i] = text_cache_add(label[i]);
	g_senote_roll_end = text_cache_add("っ!!");
	g_senote_ready = true;
}

static void draw_senote(const Note& n, double t) {

	senote_init();
	if (n.senote >= SENOTE_NUM) return;
	float x, y, x2, y2;
	if (n.type == NOTE_KUSUDAMA && t >= n.time) return;	// 叩いている間は大きいくす玉だけ
	note_pos(n, t, &x, &y, &x2, &y2);
	if (is_balloon(n.type) && t >= n.time && t < n.end_time) { x = g_jx; y = g_jy; }

	if (!is_plain_lane(n.dir, n.speed_y, n.bms_speed_y)) {
		// 縦・斜めに流れる時はノーツのすぐ下に文字だけ出す
		float ty = y + (SENOTE_Y - (float)NOTES_Y);
		if (x < -20 || x > TOP_WIDTH + 20 || ty < -20 || ty > TOP_HEIGHT) return;
		draw_text_cached(g_senote_text[n.senote], x, ty, SENOTE_SIZE, 0xFFFFFF, ALIGN_CENTER, 0x000000);
		return;
	}

	if (n.type == NOTE_ROLL || n.type == NOTE_BIG_ROLL) {
		// 「連打」…線…「っ!!」
		if (x2 < SENOTE_LANE_X0) return;
		float lx1 = x + 14, lx2 = x2 - 10;
		if (lx1 < SENOTE_LANE_X0) lx1 = SENOTE_LANE_X0;
		if (lx2 > TOP_WIDTH) lx2 = TOP_WIDTH;
		if (lx2 > lx1) {
			draw_rect(lx1, SENOTE_Y + 5, lx2 - lx1, 3, 0x000000);
			draw_rect(lx1, SENOTE_Y + 6, lx2 - lx1, 1, 0xFFFFFF);
		}
		if (x >= SENOTE_LANE_X0) draw_text_cached(g_senote_text[n.senote], x, SENOTE_Y, SENOTE_SIZE, 0xFFFFFF, ALIGN_CENTER, 0x000000);
		if (x2 <= TOP_WIDTH + 20) draw_text_cached(g_senote_roll_end, x2 - 10, SENOTE_Y, SENOTE_SIZE, 0xFFFFFF, ALIGN_LEFT, 0x000000);
		return;
	}
	if (x < SENOTE_LANE_X0 || x > TOP_WIDTH + 20) return;
	draw_text_cached(g_senote_text[n.senote], x, SENOTE_Y, SENOTE_SIZE, 0xFFFFFF, ALIGN_CENTER, 0x000000);
}

// 1フレームに描く数の上限。citro2d の頂点バッファ(C2D_Init の最大数)を超えると、画像のメモリが
// 壊れて以後ずっと表示が乱れる。1小節に何千個もノーツがある譜面や、SCROLL がとても小さく
// 全ノーツが画面に重なる譜面でも超えないよう、判定枠に近いものから描く
#define DRAW_NOTES_MAX   800	// ノーツ(連打は3個分ほど使う)
#define DRAW_SENOTE_MAX  200	// ノーツの下の文字(縁取りで1文字5回描く)
#define DRAW_BARS_MAX    300	// 小節線
// 一番多い時の目安(画像1枚 = 1個): ノーツ 800×3 + 文字 200×3文字×5 + 小節線 300 + 飛ぶ音符 128 + 画面の他の部分 約2000
// = 約7800。C2D_Init は 16384(main.cpp)

// 小節線を1本描く。画面に入っていれば true
static bool draw_bar(size_t i, double t, bool draw) {

	const BarLine& b = g_chart.bars[i];
	if (!b.visible || !visible_branch(b.branch)) return false;
	float ox, oy;
	obj_offset(b.time - t, b.beat - g_beat_now, b.speed, b.speed_y, b.bms_speed, b.bms_speed_y, b.dir, b.smode, &ox, &oy, t, g_beat_now, true);
	float x = g_jx + ox, y = g_jy + oy;
	if (is_plain_lane(b.dir, b.speed_y, b.bms_speed_y)) {
		if (x < 62 || x > TOP_WIDTH) return false;
		if (draw) draw_rect(x, 86, 1, 46, 0xFFFFFF);
	}
	else {
		// OpenTaiko と同じく、流れる向きに垂直な線にする(縦に流れる時は横線、斜めの時は斜めの線)
		if (x < -23 || x > TOP_WIDTH + 23 || y < -23 || y > TOP_HEIGHT + 23) return false;
		if (!draw) return true;
		float vx, vy;
		obj_velocity(b.speed, b.speed_y, b.bms_speed, b.bms_speed_y, g_chart.bpm > 0 ? (float)g_chart.bpm : 120.0f, b.dir, b.smode, &vx, &vy);
		float len = sqrtf(vx * vx + vy * vy);
		float px = 0, py = 1;					// 線の向き(動きに垂直)
		if (len > 0.0001f) { px = -vy / len; py = vx / len; }
		u32 col = color_rgb(0xFFFFFF);
		C2D_DrawLine(x - px * 23, y - py * 23, col, x + px * 23, y + py * 23, col, 1.0f, 0.0f);
	}
	return true;
}

static void draw_notes(double t) {

	Chart& c = g_chart;

	// 小節線
	int bars = 0;
	for (size_t i = 0; i < g_bar_beat_past.size() && bars < DRAW_BARS_MAX; i++) if (draw_bar(g_bar_beat_past[i], t)) bars++;
	for (size_t i = 0; i < g_bar_linger.size() && bars < DRAW_BARS_MAX; ) {	// 時刻は過ぎたが、まだ画面にある小節線
		if (draw_bar(g_bar_linger[i], t)) { bars++; i++; }
		else g_bar_linger.erase(g_bar_linger.begin() + i);
	}
	for (size_t i = g_bar_ptr; i < c.bars.size() && bars < DRAW_BARS_MAX; i++) {
		const BarLine& b = c.bars[i];
		if (b.time - t > g_bar_ahead) break;
		if (b.time - t > g_bar_ahead_v[i]) continue;
		if (draw_bar(i, t)) bars++;
	}

	if (g_opt.stealth) return;

	// 後のノーツから描いて、先のノーツが上に来るようにする
	g_draw_list.clear();
	for (size_t i = g_note_ptr; i < c.notes.size() && g_draw_list.size() < DRAW_NOTES_MAX; i++) {
		const Note& n = c.notes[i];
		if (n.time - t > g_note_ahead) break;
		if (n.time - t > g_note_ahead_v[i]) continue;
		if (!visible_branch(n.branch) || n.state == NS_HIT) continue;
		if (n.state == NS_DONE && !(n.type == NOTE_ROLL || n.type == NOTE_BIG_ROLL)) continue;
		if (!note_appeared(n, t)) continue;
		float x, y, x_end, y_end;
		note_pos(n, t, &x, &y, &x_end, &y_end);
		if (!(n.type == NOTE_ROLL || n.type == NOTE_BIG_ROLL)) { x_end = x; y_end = y; }
		if (is_balloon(n.type) && t >= n.time && t < n.end_time) { x = x_end = g_jx; y = y_end = g_jy; }
		float lo = x < x_end ? x : x_end, hi = x < x_end ? x_end : x;
		if (hi < -40 || lo > TOP_WIDTH + 40) continue;
		lo = y < y_end ? y : y_end; hi = y < y_end ? y_end : y;
		if (hi < -40 || lo > TOP_HEIGHT + 40) continue;
		g_draw_list.push_back((int)i);
	}
	// 叩いて膨らんでいる途中の風船は、ノーツの下の文字より上に描く(大きくなって文字に重なるため)
	auto inflating = [](const Note& n) { return is_balloon(n.type) && n.type != NOTE_KUSUDAMA && n.state == NS_PENDING && n.hits > 0; };
	for (int k = (int)g_draw_list.size() - 1; k >= 0; k--) {
		const Note& n = c.notes[g_draw_list[k]];
		if (g_doron) continue;	// #ENABLEDORON: 音符は見せない(文字は出す。OpenTaiko と同じく時刻で切り替え、書いた位置より前の音符も隠す)
		if (inflating(n)) continue;
		draw_note(n, t);
	}
	if (g_opt.disp_senote) {
		int ns = (int)g_draw_list.size() < DRAW_SENOTE_MAX ? (int)g_draw_list.size() : DRAW_SENOTE_MAX;
		for (int k = ns - 1; k >= 0; k--) draw_senote(c.notes[g_draw_list[k]], t);
	}
	for (int k = (int)g_draw_list.size() - 1; k >= 0; k--) {
		const Note& n = c.notes[g_draw_list[k]];
		if (!g_doron && inflating(n)) draw_note(n, t);
	}

	// 割れた風船
	if (g_balloon_break_frames > 0) {
		draw_sprite_alpha(SPRITE_BALLOON_6, g_jx, g_jy, g_balloon_break_frames / 40.0f);
		if (!g_paused) g_balloon_break_frames--;
	}
}

// 判定の光(text = false)と良・可・不可の文字(text = true)。OpenTaiko と同じく、飛んでいく音符は光より上・文字より下
static void draw_judge(double t, bool text) {

	double el = t - g_judge_time;
	if (g_judge_kind < 0 || el < 0 || el >= JUDGE_DISP_TIME) return;

	float y = (float)(73 + el * 140);
	if (y > 80) y = 80;
	float alpha = (float)(1.0 - el / (JUDGE_DISP_TIME * 0.66));
	// #JPOSSCROLL で判定枠が動いている時は一緒に動かす
	float jx = g_jx, jy = g_jy;
	y += g_jy - (float)NOTES_Y;

	switch (g_judge_kind) {
	case J_PERFECT:
		if (!text) draw_sprite_alpha(SPRITE_EFFECT_PERFECT, jx, jy, alpha);
		if (text) draw_sprite(SPRITE_JUDGE_PERFECT, jx, y);
		break;
	case J_SPECIAL_PERFECT:
		if (!text) draw_sprite_alpha(SPRITE_EFFECT_SPECIAL_PERFECT, jx, jy, alpha);
		if (text) draw_sprite(SPRITE_JUDGE_PERFECT, jx, y);
		break;
	case J_NICE:
		if (!text) draw_sprite_alpha(SPRITE_EFFECT_NICE, jx, jy, alpha);
		if (text) draw_sprite(SPRITE_JUDGE_NICE, jx, y);
		break;
	case J_SPECIAL_NICE:
		if (!text) draw_sprite_alpha(SPRITE_EFFECT_SPECIAL_NICE, jx, jy, alpha);
		if (text) draw_sprite(SPRITE_JUDGE_NICE, jx, y);
		break;
	case J_BAD:
		if (text) draw_sprite(SPRITE_JUDGE_BAD, jx - 1, y);
		break;
	}

	// 判定枠に出る顔(アーケード版と同じく、0.18 秒はそのまま、0.28 秒で消える。光の上・流れてくる音符と飛んでいく音符の下)
	if (!text && g_judge_kind <= J_SPECIAL_NICE && el < 0.28) {
		bool good = g_judge_kind == J_PERFECT || g_judge_kind == J_SPECIAL_PERFECT;
		bool big = g_judge_face_big;
		float fa = el < 0.18 ? 1.0f : (float)((0.28 - el) / 0.10);
		int spr = big ? (good ? SPRITE_JUDGE_FACE_BIG_PERFECT : SPRITE_JUDGE_FACE_BIG_NICE) : (good ? SPRITE_JUDGE_FACE_PERFECT : SPRITE_JUDGE_FACE_NICE);
		draw_sprite_alpha(spr, jx, jy, fa);
	}
}

// #LYRIC(曲名の欄に重ねて出す)
static void draw_lyric() {

	if (g_lyric_idx < 0 || g_lyric_idx >= (int)g_chart.lyrics.size()) return;
	const std::string& s = g_chart.lyrics[g_lyric_idx].text;
	if (s.empty()) return;
	if (s.find('\x01') == std::string::npos) {
		const float y = 180, h = 22;
		draw_round_rect(8, y, TOP_WIDTH - 16, h, 8, 0x000000, 0.78f);
		draw_text_fit(TOP_WIDTH / 2, y + 3, 0.52f, 0xFFFFFF, s.c_str(), TOP_WIDTH - 32, ALIGN_CENTER);
		return;
	}
	// ルビ付き("\x01漢字\x02かんじ\x03"): 欄を少し高くして、漢字の上に小さく読みを描く
	struct Piece { std::string base, ruby; float w; };
	Piece ps[48];
	int n = 0;
	size_t i = 0;
	while (i < s.size() && n < 48) {
		Piece& p = ps[n];
		p.base.clear(); p.ruby.clear(); p.w = 0;
		if (s[i] == '\x01') {
			size_t a = s.find('\x02', i + 1), b = a == std::string::npos ? a : s.find('\x03', a + 1);
			if (b == std::string::npos) { p.base = s.substr(i + 1); i = s.size(); }	// 閉じていない時は読み無し
			else { p.base = s.substr(i + 1, a - i - 1); p.ruby = s.substr(a + 1, b - a - 1); i = b + 1; }
		}
		else {
			size_t e = s.find('\x01', i);
			if (e == std::string::npos) e = s.size();
			p.base = s.substr(i, e - i);
			i = e;
		}
		for (size_t k = 0; k < p.base.size(); k++) if (p.base[k] == '\x02' || p.base[k] == '\x03') p.base[k] = ' ';
		n++;
	}
	const float size = 0.52f, rsize = 0.34f, max_w = TOP_WIDTH - 32;
	float total = 0, th;
	for (int k = 0; k < n; k++) { text_size(ps[k].base.c_str(), size, &ps[k].w, &th); total += ps[k].w; }
	float f = total > max_w ? max_w / total : 1.0f;
	const float y = 172, h = 30;
	draw_round_rect(8, y, TOP_WIDTH - 16, h, 8, 0x000000, 0.78f);
	float x = TOP_WIDTH / 2 - total * f / 2;
	for (int k = 0; k < n; k++) {
		float w = ps[k].w * f;
		if (!ps[k].base.empty()) draw_text_fit(x, y + 11, size, 0xFFFFFF, ps[k].base.c_str(), w + 0.5f, ALIGN_LEFT, 0.3f);
		if (!ps[k].ruby.empty()) draw_text_fit(x + w / 2, y + 2, rsize, 0xFFFFFF, ps[k].ruby.c_str(), w * 1.6f + 8, ALIGN_CENTER);
		x += w;
	}
}

// スコア(音符より下に出す)
static void draw_score_number() {
	// 点が入った直後は数字を縦に少し伸ばす(1 → 1.125 → 1、約0.16秒。下端は固定)
	float sy = 1.0f;
	double be = g_now - g_score_bump_t;
	if (be >= 0 && be < 0.156) sy = 1.0f + 0.125f * (float)sin(be / 0.156 * M_PI);
	if (g_score > 0) {
		int v = g_score, i = 0;
		do {
			if (sy == 1.0f) draw_sprite(SPRITE_SCORE_0 + v % 10, 80 - i * 12, 70);	// ふだんは今までと同じ(ドットにそろえる)
			else draw_sprite_xy(SPRITE_SCORE_0 + v % 10, 80 - i * 12, 80, 1.0f, sy, 0.5f, 1.0f);
			v /= 10; i++;
		} while (v > 0 && i < 8);
	}
	// 足した点数: 右から滑り込みながら出る(〜0.16秒) → 少し浮いて戻る → 下がりながら消える(0.38〜0.42秒)
	for (int k = 0; k < ADDPOP_MAX; k++) {
		const AddPop& p = g_addpop[k];
		double e = g_now - p.t;
		if (e < 0 || e >= 0.42) continue;
		float v = (float)(e / 0.002);	// OpenTaiko のカウンター(2ms で 1)
		float dx = 0, dy = 0, a = 1.0f;
		if (v < 40) dx = 6.0f - 8.5f * (v / 40);
		else if (v < 80) dx = -2.5f + 2.5f * ((v - 40) / 40);
		if (v < 80) a = (150 + 105 * v / 80) / 255.0f;
		if (v >= 120 && v < 180) dy = -2.0f * sinf((v - 120) / 60 * (float)M_PI);
		if (v >= 190) { float r = (v - 190) / 20; dy = 1.0f + 4.0f * r; a = 1.0f - r; }
		float y = (p.bonus ? 35 : 51) + dy;
		int val = p.value, i = 0;
		do {
			draw_sprite_alpha(SPRITE_ADDSCORE_0 + val % 10, 80 + dx - i * 10, y, a);
			val /= 10; i++;
		} while (val > 0 && i < 7);
	}
}

static void draw_score_area(double t) {

	// コンボ(10以上)
	if (g_combo >= 10) {
		int digits = 0;
		for (int v = g_combo; v > 0; v /= 10) digits++;
		int sp = g_combo >= 100 ? SPRITE_COMBO_0_RED : SPRITE_COMBO_0;
		// 更新直後に数字を縦へ少し伸ばし、すぐ元に戻す(下端は固定)
		const double BUMP_TIME = 0.12;
		float sy = 1.0f;
		double dt = sys_time() - g_combo_bump_time;
		if (g_combo_bump_time >= 0 && dt >= 0 && dt < BUMP_TIME) sy = 1.0f + 0.25f * (float)(1.0 - dt / BUMP_TIME);
		int value = g_combo;
		float right_x = 24 + digits * 8;	// 数字の並びの中心を枠の中心(x=32)に
		for (int i = 0; i < 8; i++) {
			C2D_Sprite& s = g_sprites[sp + value % 10];
			float h = s.image.subtex->height;
			C2D_SpriteSetScale(&s, 1.0f, sy);
			C2D_SpriteSetPos(&s, right_x - i * 16, 110 - h * (sy - 1.0f) / 2.0f);
			C2D_DrawSprite(&s);
			C2D_SpriteSetScale(&s, 1.0f, 1.0f);
			value /= 10;
			if (value == 0) break;
		}
	}

	// 連打数(数が増えた瞬間だけ数字が少し大きくなる。太鼓の達人3DSと同じ)
	static int s_roll_last = 0;
	static double s_roll_pop_t = -1;
	int roll_now = (g_cur_roll > 0 && t < g_roll_disp_until) ? g_cur_roll : g_cur_balloon;
	if (roll_now != s_roll_last) {
		if (roll_now > s_roll_last) s_roll_pop_t = t;
		s_roll_last = roll_now;
	}
	const double ROLL_POP = 0.08;
	float rs = 1.0f;
	if (s_roll_pop_t >= 0 && t - s_roll_pop_t >= 0 && t - s_roll_pop_t < ROLL_POP) rs = 1.0f + 0.25f * (float)(1.0 - (t - s_roll_pop_t) / ROLL_POP);
	if (g_cur_roll > 0 && t < g_roll_disp_until) {
		int digits = 0;
		for (int v = g_cur_roll; v > 0; v /= 10) digits++;
		draw_sprite(SPRITE_ROLL_COUNT, 110, 35);
		draw_number_pop(g_cur_roll, SPRITE_ROLL_0, 99 + digits * 10, 29, 20, 109, rs);	// 星形の絵の中心(x=109)にそろえる
	}
	else if (g_cur_balloon > 0) {
		int digits = 0;
		for (int v = g_cur_balloon; v > 0; v /= 10) digits++;
		draw_sprite(SPRITE_BALLOON_COUNT, 110, 35);
		draw_number_pop(g_cur_balloon, SPRITE_ROLL_0, 98 + digits * 10, 28, 20, 108, rs);	// 吹き出しの楕円の中心(108, 28)にそろえる
	}
}


void game_update(int don, int katsu) {

	if (!g_loaded) return;

	double t = clock_now();

	if (!g_paused) {
		// 音楽の開始
		dan_update_audio(t);
		if (music_is_open() && !music_is_started() && t >= g_music_base && !g_dan_failed) {
			music_start();
			clock_set(g_music_base);
			t = g_music_base;
		}
		// 音楽の再生位置に時計を合わせる(ずれが大きければ即座に、小さければ少しずつ)
		if (music_is_started() && !music_is_finished()) {
			double mt = music_time();
			if (mt > 0) {
				mt += g_music_base;
				double err = mt - t;
#ifdef SYNC_LOG
				{	// S 時計 再生位置 ずれ 前のフレームからの実時間(ms)
					static int fr = 0;
					static double s_prev = 0;
					double now = sys_time(), dt = s_prev > 0 ? (now - s_prev) * 1000 : 0;
					s_prev = now;
					FILE* lf = sync_log_fp();
					if (lf && (++fr % 10 == 0 || fabs(err) > 0.02 || dt > 25)) fprintf(lf, "S %.4f %.4f %+.4f %.1f\n", t, mt, err, dt);
				}
#endif
				// 再生位置の読み取りは時々1フレームだけ跳ねるので、同じ向きのずれが続いた時だけ補正する
				static int s_out_cnt = 0;
				if (fabs(err) > 0.015) s_out_cnt++;
				else s_out_cnt = 0;
				if (fabs(err) > 0.1 && s_out_cnt >= 3) clock_set(mt);
				else if (fabs(err) <= 0.015 || s_out_cnt >= 3) g_origin -= err * 0.1;
				t = clock_now();
			}
		}
		g_now = t;

		process_events(t);
		if (g_tower) update_floor(t);
		update_jpos(t);
		update_lyrics(t);
		update_notes(t, don, katsu);
		if (g_dan) update_exams(g_finish_time >= 0 || t > g_chart.last_time + 0.5);

		if (g_finish_time < 0 && t > g_chart.last_time + 0.5 && (!music_is_open() || music_is_finished())) g_finish_time = t;
		if (g_endfx_t < 0 && !g_chart.notes.empty() && (t > g_chart.last_time + 0.4 || g_finish_time >= 0)) start_endfx(t);
	}
	g_now = t;
	update_tempo(t);

	// ---- 描画
	draw_stage_bg(t);
	draw_lane_base();
	draw_info_panel(t);
	draw_lyric();
	draw_lane();
	draw_gauge_at(123, 250, 385, g_gauge, g_gauge_norma, g_gauge_soul);
	if (g_life_on) draw_lives(t);
	if (g_tower) draw_floor_counter();
	draw_gogo_fire();
	draw_score_number();	// スコアは音符より下
	if (g_dan) {	// 曲の切り替わりの曲名の帯は音符の下(次の曲の最初の音符が隠れないように)
		draw_dan_curtain(t);
	}
	draw_judge(t, false);	// 判定の光と判定枠の顔は流れてくる音符より下(アーケード版と同じ)
	draw_notes(t);
	draw_emblem(g_chart.course);
	draw_score_area(t);
	draw_kusudama_big(t);
	draw_flyers(t);		// 飛んでいく音符は、良・可・不可の文字より下(OpenTaiko と同じ)
	draw_judge(t, true);
	draw_text_judge(t);	// ADLIB・BOMB はスコアより手前
	draw_endfx(t);		// 曲の終わりの演出はいちばん手前
}

static int course_text_id(int c) {
	switch (c) {
	case COURSE_EASY: return TEXT_EASY;
	case COURSE_NORMAL: return TEXT_NORMAL;
	case COURSE_HARD: return TEXT_HARD;
	case COURSE_EDIT: return TEXT_EDIT;
	case COURSE_DAN: return TEXT_DAN;
	case COURSE_TOWER: return TEXT_TOWER;
	default: return TEXT_ONI;
	}
}

static int g_res_crown = 0;
static bool g_res_new_record = false, g_res_saved = false;

void game_set_result_info(int crown, bool new_record, bool saved) {
	g_res_crown = crown;
	g_res_new_record = new_record;
	g_res_saved = saved;
}

void game_draw_result() {

	GameResult r;
	game_get_result(&r);
	char buf[48];

	ui_background(TOP_WIDTH, TOP_HEIGHT);
	ui_header(TOP_WIDTH, "RESULT", NULL);

	// 曲名とコース
	int c = g_chart.course;
	if (c < 0 || c >= COURSE_NUM) c = COURSE_ONI;
	std::string sub = g_chart.subtitle;
	if (sub.compare(0, 2, "--") == 0 || sub.compare(0, 2, "++") == 0) sub = sub.substr(2);
	draw_round_rect(12, 32, TOP_WIDTH - 24, sub.empty() ? 30 : 42, 8, UI_PANEL);
	snprintf(buf, sizeof(buf), "%s  %d%s", tr(course_text_id(c)), g_chart.level, ui_level_suffix(g_chart.level_icon));
	float bw, bh;
	text_size(buf, 0.42f, &bw, &bh);
	bw += 12;
	draw_clip_begin(0, 32, TOP_WIDTH - 20 - bw - 14 - 1.5f - 1, 24);	// 長い曲名は難易度の下に隠れる
	draw_text_fit(22, 38, 0.6f, UI_TEXT, g_chart.title.c_str(), TOP_WIDTH - 150, ALIGN_LEFT, TITLE_MIN_SCALE);
	draw_clip_end();
	if (!sub.empty()) draw_text_fit(22, 56, 0.4f, UI_TEXT_SUB, sub.c_str(), TOP_WIDTH - 50, ALIGN_LEFT, TITLE_MIN_SCALE);
	draw_round_rect(TOP_WIDTH - 20 - bw - 14 - 1.5f, 37.5f, bw + 17, 20, 10, 0x000000, 0.45f);	// 曲名に重なっても見えるよう縁取り
	draw_round_rect(TOP_WIDTH - 20 - bw - 14, 39, bw + 14, 17, 8.5f, ui_course_color(c));
	draw_text(TOP_WIDTH - 27 - bw, 40.5f, 0.42f, UI_TEXT, tr(course_text_id(c)));
	ui_star_number(TOP_WIDTH - 27, 40.5f, 0.42f, UI_TEXT, g_chart.level, g_chart.level_icon);

	// ゲージ
	float gy = sub.empty() ? 72 : 84;
	const float gx = 22, gw = TOP_WIDTH - 44 - 70;
	double gauge = 0, norma = 0.8;
	if (g_gauge_soul > 0) {
		gauge = (double)gauge_step(g_gauge) / g_gauge_soul;
		if (gauge > 1.0) gauge = 1.0;
		norma = (double)g_gauge_norma / g_gauge_soul;
	}
	float cy;
	if (g_dan && !g_chart.exams.empty()) {
		// 段位道場: ゲージの代わりに合格条件と 合格/金合格/不合格
		int st = dan_status();
		int pick[4];
		size_t ne = exam_pick(-1, pick, 4);
		for (size_t i = 0; i < ne; i++) draw_exam_row(gx, gy - 3 + 13 * i, gw, g_chart.exams[pick[i]], g_exam[pick[i]], 0.38f);
		const char* cl = tr(st == 2 ? TEXT_DAN_GOLD : st == 1 ? TEXT_DAN_PASS : TEXT_DAN_FAIL);
		draw_round_rect(gx + gw + 8, gy - 3, 62, 18, 9, st == 2 ? UI_GOLD : st == 1 ? 0xF0442E : 0x4A5185);
		draw_text_fit(gx + gw + 39, gy - 1.5f, 0.45f, st == 2 ? UI_BG_BOTTOM : UI_TEXT, cl, 58, ALIGN_CENTER);
		cy = gy + 13 * ne + 6;
	}
	else {
		if (!g_tower) {
			draw_round_rect(gx, gy, gw, 12, 6, 0x15183A);
			if (gauge > 0) draw_round_rect(gx, gy, gw * gauge < 12 ? 12 : gw * gauge, 12, 6, gauge >= norma ? UI_GOLD : UI_ACCENT);
			draw_rect(gx + gw * norma, gy - 3, 2, 18, 0xFFFFFF, 0.8f);
		}
		else {	// タワー: ゲージの代わりに上った階
			double fp = (double)g_floor / g_floor_total;
			draw_round_rect(gx, gy, gw, 12, 6, 0x15183A);
			draw_round_rect(gx, gy, gw * fp < 12 ? 12 : gw * (float)fp, 12, 6, r.cleared ? UI_GOLD : 0x2E9C8A);
			char fb[32];
			snprintf(fb, sizeof(fb), "%dF / %dF", g_floor, g_floor_total);
			draw_text(gx + gw - 4, gy - 1, 0.4f, 0xFFFFFF, fb, ALIGN_RIGHT);
		}
		const char* cl = r.cleared ? "CLEAR" : "FAILED";
		if (g_dan) cl = tr(r.cleared ? TEXT_DAN_PASS : TEXT_DAN_FAIL);
		draw_round_rect(gx + gw + 8, gy - 3, 62, 18, 9, r.cleared ? UI_GOLD : 0x4A5185);
		draw_text_fit(gx + gw + 39, gy - 1.5f, 0.45f, r.cleared ? UI_BG_BOTTOM : UI_TEXT_SUB, cl, 58, ALIGN_CENTER);
		cy = gy + 24;
	}

	// スコア
	float ch = TOP_HEIGHT - 26 - cy;
	draw_round_rect(12, cy, 180, ch, 8, UI_PANEL);
	draw_text(24, cy + 10, 0.45f, UI_TEXT_SUB, tr(TEXT_SCORE));
	snprintf(buf, sizeof(buf), "%d", r.score);
	{	// 段位で条件の行が多いと枠が低くなるので、最大コンボ数と重ならないよう数字を小さくする
		float ss = 1.2f, sy = cy + 34, avail = ch - 46;	// 見出し(24)と最大コンボ数(22)を除いた高さ
		if (avail < 37) {
			ss = avail / 31.0f;
			if (ss < 0.6f) ss = 0.6f;
			sy = cy + 23 + (avail - ss * 31.0f) / 2;
		}
		draw_text_fit(180, sy, ss, UI_TEXT, buf, 160, ALIGN_RIGHT);
	}
	snprintf(buf, sizeof(buf), "%s %d", tr(TEXT_MAXCOMBO), r.max_combo);
	draw_text_fit(180, cy + ch - 22, 0.45f, UI_TEXT_SUB, buf, 156, ALIGN_RIGHT);
	{	// 王冠は「スコア」の見出しの右隣(数字と重ならないように)
		float lw, lh;
		text_size(tr(TEXT_SCORE), 0.45f, &lw, &lh);
		ui_crown(24 + lw + 16, cy + 17, 8, g_res_crown);
	}
	if (g_res_new_record) {
		draw_round_rect(98, cy + 7, 84, 16, 8, UI_ACCENT);
		draw_text_fit(140, cy + 8.5f, 0.4f, UI_TEXT, "NEW RECORD", 78, ALIGN_CENTER);
	}
	else if (!g_res_saved) {
		draw_text(180, cy + 9, 0.4f, UI_TEXT_SUB, "AUTO", ALIGN_RIGHT);
	}

	// 判定の内訳
	draw_round_rect(200, cy, TOP_WIDTH - 212, ch, 8, UI_PANEL);
	const int labels[4] = { TEXT_PERFECT, TEXT_NICE, TEXT_BAD, TEXT_ROLLCOUNT };
	const int values[4] = { r.perfect, r.nice, r.bad, r.roll };
	const int colors[4] = { UI_PERFECT, 0xFFFFFF, UI_ACCENT2, UI_ROLL };
	float step = (ch - 12) / 4;
	for (int i = 0; i < 4; i++) {
		float y = cy + 6 + step * i;
		draw_circle(214, y + step / 2, 4, colors[i]);
		draw_text_fit(224, y + step / 2 - 8, 0.5f, UI_TEXT, tr(labels[i]), 90);
		snprintf(buf, sizeof(buf), "%d", values[i]);
		draw_text(TOP_WIDTH - 24, y + step / 2 - 8, 0.55f, UI_TEXT, buf, ALIGN_RIGHT);
		if (i < 3) draw_rect(212, y + step, TOP_WIDTH - 236, 1, 0xFFFFFF, 0.06f);
	}

	ui_footer_begin(TOP_WIDTH, TOP_HEIGHT);
	ui_hint(8, TOP_HEIGHT - 17, "A", tr(TEXT_HINT_BACK));
}
