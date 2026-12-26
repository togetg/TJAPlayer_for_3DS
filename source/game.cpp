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
#include "donchan.h"
#include "tone.h"
#include "noteskin.h"
#include "bgskin.h"
#include "dancer.h"
#include <algorithm>
#include <math.h>
#include <string.h>

#define AUTO_ROLL_INTERVAL  (1.0 / 15.0)	// オート時の連打間隔(秒)。TJAPlayer3 と同じ 1秒15打
#define AUTO_BALLOON_INTERVAL (1.0 / 30.0)	// オート時の風船を叩く最短の間隔(秒)。OpenTaiko と同じ 1秒30打
#define LEAD_IN_TIME        1.0				// 最初のノーツが流れてくるまでの余裕(秒)
#define JUDGE_DISP_TIME     0.5
#define FINISH_WAIT         1.0
#define ENDFX_DELAY         2.0		// 曲が終わってから、クリアなどの演出が始まるまでに足す秒数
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
// 譜面の時刻 = g_clk_t0 + (sys_time() - g_clk_s0) × g_speed(曲の速さ。れんしゅう・ダイナミックビートで変わる)
static double g_clk_t0, g_clk_s0;
static double g_speed = 1.0;
static bool g_auto;				// オート(れんしゅうでは演奏中に切り替えられるので、設定とは別に持つ)
static unsigned g_spm;				// とくしゅ(SPECIAL_BIT の組み合わせ。段位道場・タワーでは れんしゅう を使わない)
static inline bool spm(int m) { return (g_spm & SPECIAL_BIT(m)) != 0; }
static bool g_paused;
static double g_paused_at;
static double g_now;
static double g_finish_time;	// 終了条件を満たした時刻(-1 = 未)
// 曲の終わりの演出(クリア成功・フルコンボ・クリア失敗)
enum { ENDFX_CLEAR, ENDFX_FULLCOMBO, ENDFX_FAILED };
static double g_endfx_t;		// 始まった時刻(-1 = まだ)
static int g_endfx_kind;
// 終わりの演出と結果へ移るまでの待ちは、曲のはやさ・ダイナミックビートによらず実時間で進める(譜面の時刻は曲のはやさの倍率で進む)
static double g_finish_real;	// 終了条件を満たしてからの実時間(秒)
static double g_endfx_real;		// 演出が始まってからの実時間(秒)
static double g_real_last;		// 上の 2 つを前に進めた時の譜面の時刻
// 演出のSEが鳴り終わるまで待つ(end_fullcombo.ogg は 5.5 秒、end_clear.wav は 3.7 秒、end_failed.wav は 1.3 秒ほど音が出る)
static double endfx_length() { return g_endfx_kind == ENDFX_FULLCOMBO ? 5.7 : g_endfx_kind == ENDFX_CLEAR ? 3.9 : 2.6; }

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
// 大きい音符(大ドン・大カツ・手つなぎ)だけの集計と、風船の打数(分岐の P, PP, JP, JG, JB, R, rb, RB)
static int g_sec_perfect_big, g_sec_nice_big, g_sec_bad_big, g_sec_roll_big, g_sec_balloon, g_sec_balloon_big;
static bool g_score_big;	// add_score(J_BAD / J_THROUGH) の音符が大きい音符か
static void reset_sec_counts() {
	g_sec_roll = g_sec_perfect = g_sec_nice = g_sec_bad = g_sec_score = 0;
	g_sec_perfect_big = g_sec_nice_big = g_sec_bad_big = g_sec_roll_big = g_sec_balloon = g_sec_balloon_big = 0;
}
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
static bool g_title_keep_bottom = false;	// 上に譜面分岐ガイドを出している間は下に置く
static bool g_info_life = false;			// 右上にライフの表示がある(進み具合と判定数は、その左まで)
static bool g_life_on;		// ライフ制(タワー・LIFE: のある .tjc のコース)
static int g_life, g_life_max;
static double g_life_inv_until = -100;	// 当たってから少しの間は減らない
static double g_life_hit_t = -100;
static bool g_tower_over;				// ライフが無くなって終わった
static bool g_special_over;				// とくしゅ「かんぺき」で不可を出して終わった
static bool g_special_restart;			// とくしゅ「とっくん」で不可を出した(次のフレームで最初から)
// 階(OpenTaiko と同じく小節線を 1 本越えるごとに 1 階上がる。最上階 = 小節の数)
static int g_floor, g_floor_total;
static size_t g_floor_ptr;
static double g_floor_t = -100;			// 最後に階が上がった時刻

// ---- #SPLITLANE(OpenTaiko)
static bool g_split_on;
static bool g_doron;		// #ENABLEDORON の時刻を過ぎた(OpenTaiko と同じく、その間は流れている音符をすべて隠す)
static double g_split_t = -100;

static void endfx_load();
static void kusu_sheet_load();
static void kusu_sheet_free();
static void tower_sheet_load();
static void tower_sheet_free();

// ---- 演出
static int g_judge_kind;
static double g_judge_time;
static int g_balloon_break_frames;

// ---- ドンちゃん(上画面の左上。動きは character.txt。読むのは donchan.cpp)
static int g_don_shot = -1;			// 1 回だけの動き(10 コンボ・風船を割った など)。終わればふだんの動きに戻る
static double g_don_shot_beat = 0;	// その始まり(g_don_beat)
static double g_don_beat = 0;		// 拍を数える(BPM が 0 や負でも進むよう、自分で足していく)
static double g_don_last_t = -1;
static double g_dancer_beat = 0, g_dancer_last_t = -1;	// 踊り子の出入りの動きを進める拍
static bool g_don_clear = false;	// 魂ゲージ満タンの踊りをしている(原作: 満タンの間は振り向いてから踊る。ゴーゴー中はゴーゴーの動き)
static bool g_don_miss = false;		// 最後の判定が不可(むっとした顔。原作では次に叩くか、くす玉・曲の終わりまで続く)
static const Note* g_don_balloon = NULL;	// ドンちゃんがふくらませている風船(この風船はレーンの判定枠ではなく口の所に描く)
// カドン(紫音符): ドンとカツの両方で叩く。片方を叩いたら、もう片方を待つ(OpenTaiko と同じ 0.05 秒)
#define KADON_WAIT 0.05
static Note* g_kadon = NULL;		// 待っている音符
static double g_kadon_t = 0;		// 1 打目の時刻(判定はこちらで決める)
static int g_kadon_color = 0;		// 1 打目の色
static bool don_on() { return g_opt.disp_don && donchan_ready(); }
static void don_shot(const char* name) {
	if (!don_on()) return;
	int a = donchan_anim(name);
	if (a < 0) return;
	if (g_don_shot >= 0 && g_don_shot == donchan_anim("clear_turn")) g_don_clear = false;	// 振り向きの途中で跳ねたら、後でもう一度振り向く(原作)
	g_don_shot = a;
	g_don_shot_beat = g_don_beat;
}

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
	return g_paused ? g_paused_at : g_clk_t0 + (sys_time() - g_clk_s0) * g_speed;
}

static void clock_set(double t) {
	g_clk_t0 = t;
	g_clk_s0 = sys_time();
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
		if (n.move != 0) a = 600;			// 動き出すまで画面内で止まっている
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
	return !(n.appear != 0 && t < n.time - n.appear);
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
	if (n.move != 0 && dt > n.move) {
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

// ---- キャラクター・踊り子の動きを進める拍
// ふつうは譜面の拍に合わせる。一瞬だけ BPM を極端に変えるような譜面では、拍の位置が飛んだり止まったりするので、
// 同じ BPM が続いている所だけに合わせ、その間は直前の BPM のまま滑らかに進める
#define ANIM_STEADY_TIME 0.5	// この長さ(秒)以上続く BPM に合わせる
static double g_anim_beat;		// 今の拍(1 拍 = 1)
static double g_anim_bpm;		// 今の速さ
static double g_anim_last_t;	// 前に進めた時刻
static bool g_anim_started, g_anim_steady;
static size_t g_anim_seg_ptr;	// g_anim_steady を調べた時の g_tempo_ptr
static double g_anim_seg_t;		// 同じ BPM が続いている始まりの時刻
static double g_anim_seg_bpm;

static void anim_beat_reset() {
	g_anim_started = g_anim_steady = false;
	g_anim_beat = 0;
	g_anim_bpm = 0;
	g_anim_seg_ptr = (size_t)-1;
	g_anim_seg_t = -1e9;
	g_anim_seg_bpm = 0;
}

static bool anim_bpm_ok(double bpm) { return bpm >= 30 && bpm <= 500; }

// 今の BPM が、続けて ANIM_STEADY_TIME 以上変わらない所か
static bool anim_steady_now() {
	const std::vector<TempoPoint>& tp = g_chart.tempo;
	const TempoPoint& c = g_tempo_cur;
	if (g_tempo_ptr != g_anim_seg_ptr) {
		if (c.bpm != g_anim_seg_bpm || g_tempo_ptr < g_anim_seg_ptr) { g_anim_seg_t = g_anim_seg_ptr == (size_t)-1 ? -1e9 : c.time; g_anim_seg_bpm = c.bpm; }
		g_anim_seg_ptr = g_tempo_ptr;
		g_anim_steady = false;
		if (anim_bpm_ok(c.bpm)) {
			g_anim_steady = true;
			for (size_t i = g_tempo_ptr; i < tp.size(); i++) {
				if (tp[i].time >= g_anim_seg_t + ANIM_STEADY_TIME) break;
				if ((tp[i].branch == BRANCH_COMMON || tp[i].branch == g_branch) && tp[i].bpm != c.bpm) { g_anim_steady = false; break; }
			}
		}
	}
	return g_anim_steady;
}

static void update_anim_beat(double t) {
	const bool steady = anim_steady_now();
	const double beat = g_beat_now / 4.0;	// g_beat_now は 16 分音符 = 1
	if (steady) g_anim_bpm = g_tempo_cur.bpm;
	else if (g_anim_bpm <= 0) {	// 始めから BPM が極端な譜面: 見出しの BPM を使う
		double b = fabs(g_chart.bpm);
		g_anim_bpm = anim_bpm_ok(b) ? b : 120;
	}
	const double dt = t - g_anim_last_t;
	g_anim_last_t = t;
	if (!g_anim_started || dt < -0.02 || dt > 0.5) {	// 始め・小節を飛んだ時
		g_anim_started = true;
		if (steady) g_anim_beat = beat;
		return;
	}
	if (dt > 0) g_anim_beat += dt * g_anim_bpm / 60.0;
	if (steady) {	// 拍の頭が合うように寄せる(何拍目かは気にしない。ふつうの譜面ではずれないので何も起きない)
		double e = beat - g_anim_beat;
		e -= floor(e + 0.5);
		const double lim = dt > 0 ? 0.4 * dt * g_anim_bpm / 60.0 : 0;	// 戻ったり速すぎたりしないように、少しずつ
		if (fabs(e) > 0.002) { e *= dt > 0 ? dt * 8 : 0; e = e > lim ? lim : e < -lim ? -lim : e; }
		g_anim_beat += e;
	}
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
	// TOTAL: 全部良で満タンの TOTAL% だけ増えるようにする。可・不可は同じ割合で増減させる
	if (c.total >= 0 && note_count > 0 && g_gauge_perfect > 0) {
		double perfect = g_gauge_soul * (c.total / 100.0) / note_count;
		double k = perfect / g_gauge_perfect;
		g_gauge_perfect = perfect;
		g_gauge_nice *= k;
		g_gauge_bad *= k;
	}
#ifdef TJA_AUTOSTART	// 確認用
	if (FILE* f = fopen("sdmc:/tja_debug.txt", "w")) { fprintf(f, "GAUGE init=%d diff=%d total=%g notes=%d perfect=%g nice=%g bad=%g norma=%d soul=%d\n", g_init, g_diff, c.total, note_count, g_gauge_perfect, g_gauge_nice, g_gauge_bad, g_gauge_norma, g_gauge_soul); fclose(f); }
#endif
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

// ================================================================ OpenTaiko の MOD(とくしゅ)

// かんぺき・タイマー: そこで演奏を終わる(クリア失敗)
static void special_fail() {
	if (g_special_over) return;
	g_special_over = true;
	if (g_dan) g_dan_failed = true;
	se_play(SOUND_FAILED);	// 差し替えの failed.ogg がある時だけ鳴る
	music_close();
	if (g_finish_time < 0) g_finish_time = g_now;
}

// ---- タイマー / タイマー(激辛)。OpenTaiko の TimedMod と同じ(時間は譜面の ms)
#define TM_LIMIT        25000	// ここまで数えると失敗
#define TM_NEAR         2000	// この先に音符があれば時間が減る
#define TM_AHEAD        5000	// この先に音符が無ければ止まる
#define TM_EVAL_FROM    20000
#define TM_BONUS_FROM   24000
#define TM_BETWEEN      11000
#define TM_JUDGING      2000
#define TM_SHOW_ADDED   1000
#define TM_MAX_BONUS    4
#define TM_BREAK_SEC    15.0
struct TimedRow { double bound, sec; };
struct TimedTable { const TimedRow* r; int n; };
#define TT(a) { a, (int)(sizeof(a) / sizeof(a[0])) }
#define TBEYOND 1e30
static const TimedRow TN_ACC[] = { {90,5},{70,4.5},{60,3},{50,1},{30,0} };
static const TimedRow TN_MIN[] = { {5,4},{10,3.5},{20,3},{50,1.5},{80,-1},{TBEYOND,-1} };
static const TimedRow TN_MAX[] = { {50,2},{60,1.5},{80,0.5},{90,0},{100,-1},{TBEYOND,-1} };
static const TimedRow TN_COMBO[] = { {98,3.5},{80,1},{50,0.5},{35,-1.5},{0,-1.5} };
static const TimedRow TN_MISS[] = { {0,2},{20,1},{50,-0.5},{TBEYOND,-0.5} };
static const TimedRow TN_TACC[] = { {90,3.5},{70,2.5},{60,1},{50,0.5},{30,-0.5},{0,-0.5} };
static const TimedRow TN_TMAX[] = { {50,4.2},{60,3.6},{80,2},{90,-0.5},{100,-1},{TBEYOND,-1} };
static const TimedRow TN_TCOMBO[] = { {98,3},{80,2.5},{50,0.5} };
static const TimedRow TN_TMISS[] = { {0,2},{20,1.5},{50,0.5},{70,-0.5},{TBEYOND,-0.5} };
static const TimedRow TH_ACC[] = { {100,3},{95,2},{90,1},{70,-2},{50,-4},{0,-10} };
static const TimedRow TH_MIN[] = { {0,2},{3,1},{5,-2},{10,-3},{30,-3},{108,-4} };
static const TimedRow TH_MAX[] = { {3,3.5},{10,2},{15,1},{20,0},{50,-2},{108,-5} };
static const TimedRow TH_COMBO[] = { {100,1},{50,0.5},{0,-5} };
static const TimedRow TH_MISS[] = { {0,1},{100,-5} };
static const TimedRow TH_TACC[] = { {100,5},{99,4},{90,1.5},{80,1},{50,-1},{30,-3},{0,-4.5} };
static const TimedRow TH_TMAX[] = { {20,3},{30,1.5},{50,1},{80,0},{108,-2.5} };
static const TimedRow TH_TCOMBO[] = { {100,1},{0,-2} };
static const TimedRow TH_TMISS[] = { {0,1},{100,-2} };
static const TimedRow TX_ACC[] = { {100,3},{95,2},{88,1},{80,-3},{50,-6},{0,-10} };	// 激辛で ★10 以上
static const TimedRow TX_MAX[] = { {2,4},{10,1},{30,0},{50,-1},{70,-3},{108,-5} };
static const TimedRow TX_COMBO[] = { {100,1},{0,-6} };
static const TimedRow TX_MISS[] = { {0,1},{100,-6} };
static const TimedRow TX_TMAX[] = { {20,3},{60,1},{108,-5} };
static const TimedRow TX_TCOMBO[] = { {100,1},{0,-5} };
static const TimedRow TX_TMISS[] = { {0,1},{100,-5} };
struct TimedTables { TimedTable acc, min_gap, max_gap, combo, miss, tacc, tmax, tcombo, tmiss; bool strict; };
static const TimedTables T_NORMAL = { TT(TN_ACC), TT(TN_MIN), TT(TN_MAX), TT(TN_COMBO), TT(TN_MISS), TT(TN_TACC), TT(TN_TMAX), TT(TN_TCOMBO), TT(TN_TMISS), false };
static const TimedTables T_HARD = { TT(TH_ACC), TT(TH_MIN), TT(TH_MAX), TT(TH_COMBO), TT(TH_MISS), TT(TH_TACC), TT(TH_TMAX), TT(TH_TCOMBO), TT(TH_TMISS), false };
static const TimedTables T_HARD_TOP = { TT(TX_ACC), TT(TH_MIN), TT(TX_MAX), TT(TX_COMBO), TT(TX_MISS), TT(TH_TACC), TT(TX_TMAX), TT(TX_TCOMBO), TT(TX_TMISS), true };

struct TimedSection { int perfect, good, poor, miss, notes, combo, max_combo, min_gap, max_gap; };
static struct {
	const TimedTables* tb;
	TimedSection sec;
	int passed, total_max_gap, bonus_count;
	bool bonus_tried;
	long long last_eval, clock;
	bool has_clock;
	int judging_left, added_left, added_sec;
	int elapsed;
	bool started, running, judging;
} g_tm;
static double g_first_hit_time;	// 最初の叩く音符の時刻(タイマーはここから動き出せる)

static inline bool sp_timed() { return spm(SPECIAL_TIMED) || spm(SPECIAL_TIMED_HARD); }	// オートでも出して数える(0 になっても失敗にはしない)
static void tsec_clear(TimedSection& s) { memset(&s, 0, sizeof(s)); s.min_gap = s.max_gap = -1; }

static void timed_reset() {
	memset(&g_tm, 0, sizeof(g_tm));
	g_tm.tb = spm(SPECIAL_TIMED_HARD) ? (g_chart.level >= 10 ? &T_HARD_TOP : &T_HARD) : &T_NORMAL;
	tsec_clear(g_tm.sec);
	g_tm.total_max_gap = -1;
}

static double tm_lookup(const TimedTable& t, double v, bool higher_better) {
	for (int i = 0; i < t.n; i++) if (higher_better ? v >= t.r[i].bound : v <= t.r[i].bound) return t.r[i].sec;
	return 0;
}
static double tm_percent(int count, int of) { return of > 0 ? 100.0 * count / of : NAN; }

static double tm_regular_seconds() {
	const TimedTables& tb = *g_tm.tb;
	const TimedSection& s = g_tm.sec;
	if (s.notes == 0) return TM_BREAK_SEC;
	double sec = 0;
	if (s.perfect != 0) sec += tm_lookup(tb.acc, tm_percent(s.perfect, s.notes), true);
	if (s.min_gap != -1) sec += tm_lookup(tb.min_gap, s.min_gap, false);
	if (s.max_gap != -1) sec += tm_lookup(tb.max_gap, s.max_gap, false);
	if (s.max_combo != 0) sec += tm_lookup(tb.combo, tm_percent(s.max_combo, s.notes), true);
	sec += tm_lookup(tb.miss, tm_percent(s.poor + s.miss, s.notes), false);
	int pok = g_perfect + g_nice;
	if (pok != 0) sec += tm_lookup(tb.tacc, tm_percent(pok, g_tm.passed), true);
	if (g_tm.total_max_gap != -1) sec += tm_lookup(tb.tmax, g_tm.total_max_gap, false);
	if (g_max_combo != 0) sec += tm_lookup(tb.tcombo, tm_percent(g_max_combo, g_tm.passed), true);
	sec += tm_lookup(tb.tmiss, tm_percent(g_bad, g_tm.passed), false);
	return sec > 0 ? sec : 0;
}

static double tm_bonus_seconds() {
	const TimedSection& s = g_tm.sec;
	double sec = 0;
	if (s.perfect != 0 && tm_percent(s.perfect, s.notes) >= (g_tm.tb->strict ? 95.0 : 98.0)) sec += 6;
	if (s.min_gap != -1 && s.min_gap <= 5) sec += 6;
	if (s.max_gap != -1 && s.max_gap <= 30) sec += 6;
	if (tm_percent(s.poor + s.miss, s.notes) >= 5.0) sec -= 2;
	return sec > 0 ? sec : 0;
}

static void tm_extend(double sec) {
	if (sec <= 0) return;
	g_tm.added_sec = (int)sec;
	g_tm.added_left = 0;
	g_tm.judging = true;
	g_tm.judging_left = TM_JUDGING;
	g_tm.elapsed -= (int)(sec * 1000);
}

static void tm_evaluate(long long now) {
	if (g_tm.last_eval + TM_BETWEEN <= now) {
		double sec = tm_regular_seconds();
		g_tm.last_eval = now;
		g_tm.bonus_tried = false;
		tsec_clear(g_tm.sec);
		tm_extend(sec);
	}
	else if (g_tm.elapsed >= TM_BONUS_FROM) {	// 2回の評価の間に1回だけ
		if (g_tm.bonus_count >= TM_MAX_BONUS || g_tm.bonus_tried) return;
		g_tm.bonus_tried = true;
		if (g_tm.tb->strict && g_tm.sec.poor + g_tm.sec.miss > 0) return;
		g_tm.bonus_count++;
		double sec = tm_bonus_seconds();
		g_tm.last_eval = now;
		tsec_clear(g_tm.sec);
		if (sec > 5) tm_extend(sec);
	}
}

static void tm_advance(long long now) {
	long long before = g_tm.has_clock ? g_tm.clock : now;
	g_tm.clock = now > before ? now : before;
	g_tm.has_clock = true;
	long long d = g_tm.clock - before;
	int ms = (int)(d < TM_LIMIT ? d : TM_LIMIT);
	if (g_tm.judging) {
		g_tm.judging_left -= ms;
		if (g_tm.judging_left <= 0) {
			g_tm.judging = false;
			g_tm.added_left = TM_SHOW_ADDED;
		}
	}
	else {
		g_tm.added_left = g_tm.added_left - ms > 0 ? g_tm.added_left - ms : 0;
		if (g_tm.running) g_tm.elapsed = std::min(TM_LIMIT, g_tm.elapsed + ms);
	}
	if (g_tm.elapsed >= TM_EVAL_FROM && g_tm.elapsed < TM_LIMIT) tm_evaluate(g_tm.clock);
}

// kind: 0 = 良, 1 = 可, 2 = 不可(叩いた), 3 = 見逃し
static void timed_judge(int kind, double lag_sec, double t) {
	if (!sp_timed() || g_special_over) return;
	tm_advance((long long)(t * 1000));
	g_tm.started = true;
	TimedSection& s = g_tm.sec;
	s.notes++;
	g_tm.passed++;
	switch (kind) { case 0: s.perfect++; break; case 1: s.good++; break; case 2: s.poor++; break; default: s.miss++; break; }
	if (kind <= 1) {
		s.combo++;
		if (s.combo > s.max_combo) s.max_combo = s.combo;
		int gap = (int)(fabs(lag_sec) * 1000);
		if (gap > s.max_gap) s.max_gap = gap;
		if (gap > g_tm.total_max_gap) g_tm.total_max_gap = gap;
		s.min_gap = s.min_gap == -1 ? gap : std::min(s.min_gap, gap);
	}
	else s.combo = 0;
}

// t から range 秒先までに、まだ叩いていない音符があるか
static bool pending_hit_within(double t, double range) {
	const Chart& c = g_chart;
	for (size_t i = g_note_ptr; i < c.notes.size(); i++) {
		const Note& n = c.notes[i];
		if (n.time > t + range) break;
		if (n.state != NS_PENDING || !visible_branch(n.branch) || !is_hit_note(n.type)) continue;
		if (n.time >= t - g_opt.judge_bad) return true;
	}
	return false;
}

static void timed_frame(double t) {
	if (!sp_timed() || g_special_over) return;
	if (!g_tm.started && t >= g_first_hit_time) g_tm.started = true;
	tm_advance((long long)(t * 1000));
	bool near = pending_hit_within(t, TM_NEAR / 1000.0), ahead = near || pending_hit_within(t, TM_AHEAD / 1000.0);
	if (g_tm.running && (!ahead || g_tm.judging)) g_tm.running = false;
	if (!g_tm.running && !g_tm.judging && g_tm.started && near) g_tm.running = true;
	if (g_tm.elapsed >= TM_LIMIT && !g_auto) special_fail();
}

// ---- ダイナミックビート: うまく叩くと曲が速くなり、ミスすると遅くなる(OpenTaiko と同じく 1 倍より遅くはしない)
#define DYN_MAX 2.0		// 3DS で音源のデコードが追いつく速さまで
static double g_dyn = 1.0;			// 今の倍率
static double g_dyn_sec_t = -1e9;	// 今の区間の始まり(譜面の時刻)
static int g_dyn_notes, g_dyn_perfect, g_dyn_bad;
static double g_pr_speed = 1.0;		// れんしゅうの曲の速さ
static bool g_pr = false;			// れんしゅう中
static int g_pr_branch = -1;		// れんしゅうで固定している分岐(-1 = 自動)
static bool g_ff = false;			// れんしゅうの位置合わせで、譜面を早送りしている
static void apply_speed();
static void dyn_apply(double d) {
	if (!spm(SPECIAL_DYNAMIC_BEAT)) return;
	double f = g_dyn + d;
	if (f < 1.0) f = 1.0;
	if (f > DYN_MAX) f = DYN_MAX;
	if (fabs(f - g_dyn) < 1e-9) return;
	g_dyn = f;
	apply_speed();
}
static void dyn_reset() { g_dyn = 1.0; g_dyn_sec_t = -1e9; g_dyn_notes = g_dyn_perfect = g_dyn_bad = 0; }
// kind: 0 = 良, 1 = 可, 2 = 不可
static void dyn_judge(int kind) {
	if (!spm(SPECIAL_DYNAMIC_BEAT)) return;
	g_dyn_notes++;
	if (kind == 0) g_dyn_perfect++;
	else if (kind == 2) g_dyn_bad++;
}
static double dyn_threshold(double f) {
	return f < 1.05 ? 50 : f < 1.10 ? 70 : f < 1.20 ? 80 : f < 1.30 ? 90 : f < 1.40 ? 92 : f < 1.50 ? 95 : 98;
}
static void dyn_frame(double t) {	// 2 秒ごとにまとめて評価する
	if (!spm(SPECIAL_DYNAMIC_BEAT)) return;
	if (g_dyn_sec_t < -1e8) { g_dyn_sec_t = t; return; }
	if (t - g_dyn_sec_t < 2.0) return;
	if (g_dyn_notes > 0) {
		if (g_dyn_bad > 0) dyn_apply(-0.05);
		else if (g_dyn_perfect * 100.0 / g_dyn_notes >= dyn_threshold(g_dyn)) dyn_apply(+0.05);
	}
	g_dyn_notes = g_dyn_perfect = g_dyn_bad = 0;
	g_dyn_sec_t = t;
}

// 曲の速さ(れんしゅうの速さ × ダイナミックビート)を時計と音源に反映する
static void apply_speed() {
	double s = g_pr_speed * g_dyn;
	if (s > SONG_SPEED_MAX) s = SONG_SPEED_MAX;	// 音源のデコードが追いつくところまで
	if (fabs(s - g_speed) < 1e-9) return;
	double t = clock_now();
	g_speed = s;
	clock_set(t);
	music_set_speed((float)s);
}

#ifdef TJA_AUTOSTART
// 確認用: sdmc:/tja_dbg_bad.txt に秒数を書くと、オートでもとくしゅを働かせ、その時刻を過ぎた最初の音符を一度だけ見逃す
static double g_dbg_bad_t = -1;
static bool g_dbg_bad_done = false;
static int g_dbg_pass = 0;
#endif
// とくしゅ: 不可(見逃しを含む)を出した時
static void special_bad() {
#ifdef TJA_AUTOSTART
	if (g_dbg_bad_t >= 0) { if (g_special_over) return; } else
#endif
	if (g_auto || g_special_over) return;
#ifdef TJA_AUTOSTART
	if (FILE* f = fopen("sdmc:/tja_debug.txt", "a")) { fprintf(f, "SPECIAL %x bad at t=%.3f\n", g_spm, g_now); fclose(f); }
#endif
	if (spm(SPECIAL_TOKKUN)) g_special_restart = true;
	else if (spm(SPECIAL_KANPEKI)) special_fail();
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
		se_play(SOUND_FAILED);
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
		g_don_miss = false;
		g_combo_bump_time = sys_time();
		if (g_combo % 10 == 0 && !(g_don_shot >= 0 && (donchan_anim_at_balloon(g_don_shot) || donchan_anim_at_kusudama(g_don_shot)))) don_shot("combo");
		if (g_combo == 50 || g_combo == 300) g_anim_lag_until = g_now + 0.665;	// 口パクの段階が上がった直後
		if (g_combo > g_max_combo) g_max_combo = g_combo;
		add = note_score(nice, knd == J_SPECIAL_PERFECT || knd == J_SPECIAL_NICE, g_combo);
		if (mode == 2 && !g_opt.shinuchi && g_combo % 100 == 0) { add += 10000; bonus = 10000; }	// 100コンボ毎のボーナス(別の所に出す)
		if (nice) { g_nice++; g_sec_nice++; g_gauge += g_gauge_nice; }
		else { g_perfect++; g_sec_perfect++; g_gauge += g_gauge_perfect; }
		if (knd == J_SPECIAL_PERFECT) g_sec_perfect_big++;
		if (knd == J_SPECIAL_NICE) g_sec_nice_big++;
		break;
	}
	case J_BAD:
	case J_THROUGH:
		g_combo = 0; g_bad++; g_sec_bad++; g_gauge -= g_gauge_bad;
		g_don_miss = true;
		if (g_score_big) g_sec_bad_big++;
		g_score_big = false;
		break;
	case J_ROLL:		// 黄色連打: 旧配点 300 / 新配点 100
		add = (mode == 2) ? (g_gogo ? 120 : 100) : (g_gogo ? 360 : 300);
		g_total_roll++; g_sec_roll++;
		g_don_miss = false;	// 叩けたのでむっとした顔をやめる
		break;
	case J_BIG_ROLL:	// 大連打: 旧配点 360 / 新配点 200
		add = (mode == 2) ? (g_gogo ? 240 : 200) : (g_gogo ? 432 : 360);
		g_total_roll++; g_sec_roll++; g_sec_roll_big++;
		g_don_miss = false;
		break;
	case J_BALLOON:		// 風船は配点によらず 300。分岐の連打数には数えない(TJAPlayer3)
		add = g_gogo ? 360 : 300;
		g_total_roll++;
		g_sec_balloon++;
		g_don_miss = false;	// 風船を叩いた時も
		if (g_score_big) g_sec_balloon_big++;
		g_score_big = false;
		break;
	case J_BALLOON_BREAK:
		add = g_gogo ? 6000 : 5000;
		g_sec_balloon++;
		break;
	case J_KUSU_BREAK:	// くす玉: 境目までに割れば 5000、過ぎたら 1000(太鼓さん次郎・OpenTaiko と同じ)
		add = g_kusu_late ? (g_gogo ? 1200 : 1000) : (g_gogo ? 6000 : 5000);
		g_sec_balloon++; g_sec_balloon_big++;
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
	if (knd == J_BAD || knd == J_THROUGH) { tower_damage(); special_bad(); }
}

static bool g_judge_face_big;	// 判定枠の顔を大きい音符のものにする(大きい音符・カドン)
static void show_judge(int knd) {
	g_judge_kind = knd;
	g_judge_time = g_now;
}

// ---------------------------------------------------------------- 分岐

static bool branch_cmp(double v, double req, int range) {
	switch (range) {
	case BRANCH_RANGE_L: return v < req;
	case BRANCH_RANGE_LE: return v <= req;
	case BRANCH_RANGE_E: return v == req;
	case BRANCH_RANGE_MT: return v > req;
	case BRANCH_RANGE_D: return v != req;
	default: return v >= req;
	}
}

// 分岐の条件の今の値
static double branch_value(const BranchPoint& bp) {

	int p = g_sec_perfect, g = g_sec_nice, b = g_sec_bad;
	int pb = g_sec_perfect_big, gb = g_sec_nice_big, bb = g_sec_bad_big;
	double v = 0;
	switch (bp.condition) {
	case BRANCH_COND_ROLL: v = g_sec_roll; break;
	case BRANCH_COND_ROLL_BIG: v = g_sec_roll_big; break;
	case BRANCH_COND_BALLOON: v = g_sec_balloon; break;
	case BRANCH_COND_BALLOON_BIG: v = g_sec_balloon_big; break;
	case BRANCH_COND_PRECISION: v = p + g + b > 0 ? (p + g * 0.5) * 100.0 / (p + g + b) : 0; break;
	case BRANCH_COND_PRECISION_BIG: v = pb + gb + bb > 0 ? (pb + gb * 0.5) * 100.0 / (pb + gb + bb) : 0; break;
	case BRANCH_COND_PERFECT_RATE: v = p + g + b > 0 ? p * 100.0 / (p + g + b) : 0; break;
	case BRANCH_COND_PERFECT_RATE_BIG: v = pb + gb + bb > 0 ? pb * 100.0 / (pb + gb + bb) : 0; break;
	case BRANCH_COND_PERFECT: v = p; break;
	case BRANCH_COND_PERFECT_BIG: v = pb; break;
	case BRANCH_COND_NICE: v = g; break;
	case BRANCH_COND_NICE_BIG: v = gb; break;
	case BRANCH_COND_BAD: v = b; break;
	case BRANCH_COND_BAD_BIG: v = bb; break;
	case BRANCH_COND_SCORE: v = g_sec_score; break;
	default: v = 0; break;
	}
	return v;
}

// 今の値で決まる分岐
static int branch_result(const BranchPoint& bp, double v) {
	if (bp.condition == BRANCH_COND_KEEP) return g_branch;
	if (bp.range == BRANCH_RANGE_D) {	// ≠ は判定が逆(玄人の条件を満たさなければ普通、達人の条件を満たさなければ玄人)
		if (!branch_cmp(v, bp.x, bp.range)) return BRANCH_N;
		if (!branch_cmp(v, bp.y, bp.range)) return BRANCH_E;
		return BRANCH_M;
	}
	if (branch_cmp(v, bp.y, bp.range)) return BRANCH_M;
	if (branch_cmp(v, bp.x, bp.range)) return BRANCH_E;
	return BRANCH_N;
}

static int decide_branch(const BranchPoint& bp) {

	if (bp.condition == BRANCH_COND_KEEP) return g_branch;
	double v = branch_value(bp);
#ifdef TJA_AUTOSTART	// 確認用: 分岐の判定を書き出す
	if (FILE* f = fopen("sdmc:/tja_debug.txt", "a")) { fprintf(f, "BRANCH t=%.3f cond=%d range=%d x=%g y=%g v=%g\n", g_now, bp.condition, bp.range, bp.x, bp.y, v); fclose(f); }
#endif
	return branch_result(bp, v);
}

// 判定の時刻が t までの分岐を決める
static void process_branches(double t) {

	Chart& c = g_chart;
	while (g_branch_ptr < c.branches.size() && c.branches[g_branch_ptr].judge_time <= t) {
		const BranchPoint& bp = c.branches[g_branch_ptr++];
		if (!visible_branch(bp.branch) || g_levelhold) continue;
		// れんしゅう: 分岐を固定している時はその分岐。位置合わせの早送り中は今の分岐のまま
		int nb = (g_pr && g_pr_branch >= 0) ? g_pr_branch : g_ff ? g_branch : decide_branch(bp);
		if (nb != g_branch) g_branch_shown = true;
#ifdef TJA_AUTOSTART
		if (FILE* f = fopen("sdmc:/tja_debug.txt", "a")) { fprintf(f, "  -> %d\n", nb); fclose(f); }
#endif
		g_branch = nb;	// 連打数などは #SECTION でだけ 0 に戻る(OpenTaiko と同じ)
	}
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
			process_branches(e.time);	// 同じ時刻なら、分岐の判定が先(OpenTaiko と同じ。先に 0 に戻すと必ず普通譜面になる)
			reset_sec_counts();
			break;
		case EVENT_LEVELHOLD: g_levelhold = true; break;
		case EVENT_SPLITLANE: if (!g_split_on) { g_split_on = true; g_split_t = e.time; } break;
		case EVENT_MERGELANE: if (g_split_on) { g_split_on = false; g_split_t = e.time; } break;
		case EVENT_DORON_ON: g_doron = true; break;
		case EVENT_DORON_OFF: g_doron = false; break;
		}
	}

	process_branches(t);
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
	// 0 = 良, 1 = 可, 2 = 不可。厳密: 可は不可に、無難: 可は良にする(OpenTaiko の Just / Safe)
	int kind = dt <= g_opt.judge_perfect ? 0 : dt <= g_opt.judge_nice ? 1 : 2;
	if (kind == 1 && spm(SPECIAL_JUST)) kind = 2;
	if (kind == 1 && spm(SPECIAL_SAFE)) kind = 0;
	timed_judge(kind, t - n.time, t);
	dyn_judge(kind);
	if (kind == 2) {
		g_score_big = big;
		add_score(J_BAD);
		show_judge(J_BAD);
		return;		// 不可は飛ばさない
	}
	spawn_flyer_note(n.type);
	if (kind == 0) {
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
			se_play(se_loaded(SOUND_DENDENBREAK) ? SOUND_DENDENBREAK : g_kusu_late ? SOUND_KUSU_SLOW : SOUND_KUSU_FAST);
			g_kusu_fx = KUSU_FX_BREAK;
			g_kusu_fx_t = g_now;
			g_kusu_fx_gogo = g_gogo;
			don_shot("kusudama_ok");
			g_don_miss = false;
		}
		else { g_score_big = true; add_score(J_BALLOON); don_shot("kusudama_hit"); }
		g_cur_balloon = 0;	// 残りの数はくす玉に出す
		return;
	}
	if (n.hits >= n.balloon_need) {
		n.state = NS_HIT;
		add_score(J_BALLOON_BREAK);
		spawn_flyer(false, true);
		se_play(SOUND_BALLOONBREAK);
		if (n.type != NOTE_FUSE) g_balloon_break_frames = 40;	// 導火線は割れた風船の絵を出さない(音だけ)
		if (n.type == NOTE_BALLOON) don_shot("balloon_ok");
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

// タイト: 判定範囲に爆弾・アドリブがあれば、そちらを叩いたことにする
static bool tight_free_near(double t) {
	const Chart& c = g_chart;
	for (size_t i = g_note_ptr; i < c.notes.size(); i++) {
		const Note& n = c.notes[i];
		if (n.time > t + g_opt.judge_bad) break;
		if (n.state == NS_PENDING && visible_branch(n.branch) && is_free_note(n.type) && fabs(t - n.time) <= g_opt.judge_bad) return true;
	}
	return false;
}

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

	// カドンの 2 打目
	if (g_kadon && color != g_kadon_color && t - g_kadon_t < KADON_WAIT) {
		Note& n = *g_kadon;
		g_kadon = NULL;
		judge_note(n, g_kadon_t);
		return;
	}

	// 判定範囲内の同じ色のノーツ: 過去側で一番早いもの。それが「不可」の範囲で、未来側に「可」以上があれば未来側
	Note* past = NULL;
	Note* future = NULL;
	for (size_t i = g_note_ptr; i < c.notes.size(); i++) {
		Note& n = c.notes[i];
		if (n.time > t + bad) break;
		if (n.state != NS_PENDING || !visible_branch(n.branch) || !is_hit_note(n.type)) continue;
		bool don = (n.type == NOTE_DON || n.type == NOTE_BIG_DON);
		if (n.type != NOTE_KADON && don != (color == 1)) continue;	// カドンはどちらの色からでも叩き始められる
		if (&n == g_kadon) continue;	// もう片方を待っている(同じ色では叩けない)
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
	if (target && target->type == NOTE_KADON && fabs(t - target->time) <= g_opt.judge_nice) {	// 不可の範囲なら待たずに不可
		g_kadon = target;
		g_kadon_t = t;
		g_kadon_color = color;
		return;
	}
	if (target) { judge_note(*target, t); return; }
	if (spm(SPECIAL_TIGHT) && !tight_free_near(t)) {	// タイト: 音符の無い所を叩くと不可(OpenTaiko と同じ)
		g_score_big = false;
		g_judge_face_big = false;
		add_score(J_BAD);
		show_judge(J_BAD);
		return;
	}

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
	if (fr->type == NOTE_BOMB) { count_free_hit(false); bomb_explode(g_jx, g_jy); dyn_apply(-0.05); }
	else if (fabs(t - fr->time) <= g_opt.judge_nice) {
		count_free_hit(true);
		dyn_apply(+0.01);
		g_text_judge = TJ_ADLIB;
		g_text_judge_t = g_now;
		spawn_flyer(color == 2, false);
	}
}

static void skip_done(double t);
static void update_notes(double t, int don, int katsu) {

	if (g_special_over) return;	// かんぺき: 不可を出した後は判定しない
	Chart& c = g_chart;
	const double bad = g_opt.judge_bad;

	if (g_kadon && t - g_kadon_t >= KADON_WAIT) g_kadon = NULL;	// 片方だけでは叩いたことにならない(範囲内なら叩き直せる)

	// 見逃し・連打終了
	for (size_t i = g_note_ptr; i < c.notes.size(); i++) {
		Note& n = c.notes[i];
		if (n.time > t) break;
		if (n.state != NS_PENDING || !visible_branch(n.branch)) continue;
		if (is_free_note(n.type)) {
			// オートはアドリブだけ叩く。爆弾は避ける
			if (g_auto && n.type == NOTE_ADLIB) {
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
#ifdef TJA_AUTOSTART
			if (g_auto && g_dbg_bad_t >= 0 && !g_dbg_bad_done && n.time >= g_dbg_bad_t) {	// わざと見逃す
				if (t - n.time > bad) {
					g_dbg_bad_done = true;
					n.state = NS_MISSED;
					add_score(J_THROUGH);
					if (FILE* f = fopen("sdmc:/tja_debug.txt", "a")) { fprintf(f, "DBGMISS t=%.3f note=%.3f\n", t, n.time); fclose(f); }
				}
				continue;
			}
#endif
			if (g_auto) {
				n.state = NS_HIT;
				use_note_score(n);
				spawn_flyer_note(n.type);
				bool big = (n.type == NOTE_BIG_DON || n.type == NOTE_BIG_KATSU);
				g_judge_face_big = big || n.type == NOTE_KADON;
				add_score(big ? J_SPECIAL_PERFECT : J_PERFECT);
				show_judge(big ? J_SPECIAL_PERFECT : J_PERFECT);
				dyn_judge(0);
				se_play((n.type == NOTE_DON || n.type == NOTE_BIG_DON || n.type == NOTE_KADON) ? SOUND_DON : SOUND_KATSU);
				if (n.type == NOTE_KADON) se_play(SOUND_KATSU);	// 両方の音
				lane_flash((n.type == NOTE_KATSU || n.type == NOTE_BIG_KATSU) ? 2 : 1);
			}
			else if (t - n.time > bad && &n != g_kadon) {
				n.state = NS_MISSED;
				g_score_big = (n.type == NOTE_BIG_DON || n.type == NOTE_BIG_KATSU);
				timed_judge(3, 0, n.time + bad);
				dyn_apply(-0.05);
				add_score(J_THROUGH);
			}
		}
		else if (t >= n.end_time) {
			// オート連打は終わりちょうどの 1 打も叩く(OpenTaiko と同じ。1 秒の連打なら 16 打)
			if (g_auto && (n.type == NOTE_ROLL || n.type == NOTE_BIG_ROLL) && visible_branch(n.branch)
				&& n.hits > 0 && n.time + AUTO_ROLL_INTERVAL * n.hits <= n.end_time + 1e-6) {
				se_play(SOUND_DON);
				roll_hit(n, 1);
			}
			// オートで、1 コマより短い風船・時爆弾は割る(OpenTaiko も 1/192 小節などの短い時爆弾は割り切る。
			// 叩ける間が無いまま過ぎるので、残りをここでまとめて叩く)
			if (g_auto && is_balloon(n.type) && visible_branch(n.branch) && n.end_time - n.time < 1.0 / 60.0) {
				se_play(SOUND_DON);
				lane_flash(1);
				while (n.state == NS_PENDING && n.hits < n.balloon_need) roll_hit(n, 1);
				if (n.state != NS_PENDING) continue;
			}
			n.state = NS_DONE;
			if (is_balloon(n.type)) g_cur_balloon = 0;
			if (n.type == NOTE_KUSUDAMA) { g_kusu_fx = KUSU_FX_MISS; g_kusu_fx_t = t; se_play(SOUND_KUSU_BAD); don_shot("kusudama_ng"); g_don_miss = false; }
			if (n.type == NOTE_BALLOON && visible_branch(n.branch) && n.hits > 0) don_shot("balloon_ng");	// 1 回も叩いていなければ何もしない(原作)
			if (n.type == NOTE_FUSE) bomb_explode(g_jx, g_jy);	// 割れずに終わった導火線連打は爆発
		}
	}

	// オート連打(連打は1秒15打、風船・くす玉・導火線は1秒30打。OpenTaiko の既定 RollsPerSec / BalloonHitsPerSec と同じ)
	if (g_auto) {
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
				double room = n.end_time - 3.0 / 60.0 - last_hit;	// 最後の 1 打は終わりの 3 コマ前までに(終わりちょうどでは叩けない。1 コマ前だと、少し遅れただけで間に合わない)
				if (n.type == NOTE_KUSUDAMA && n.border >= 0)	// くす玉は境目までに割る(過ぎると加点が 1000/1200 に減る)
					room = std::min(room, n.time + n.border - 3.0 / 60.0 - last_hit);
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

	if (!g_auto) {
		for (int i = 0; i < don; i++) on_hit(1, t);
		for (int i = 0; i < katsu; i++) on_hit(2, t);
	}
	else {		// オート中に叩いても、レーンが光るだけで判定・得点・連打には影響しない
		if (katsu > 0) lane_flash(2);
		else if (don > 0) lane_flash(1);
	}

	skip_done(t);
}

// 処理済みのノーツ・小節線を読み飛ばす
static void skip_done(double t) {

	Chart& c = g_chart;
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
			se_play(SOUND_FAILED);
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

// 最初の小節線が画面右端から流れてくる時間だけ前から始める
static double chart_start_time() {
	double travel = g_chart.first_speed > 1 ? (TOP_WIDTH - NOTES_JUDGE_X) / g_chart.first_speed : 2.0;
	if (travel > 8.0) travel = 8.0;
	double start = g_chart.first_time - travel - LEAD_IN_TIME;
	if (start > -LEAD_IN_TIME) start = -LEAD_IN_TIME;
	return start;
}

#ifdef TJA_DEMO	// 紹介動画用の裏機能(demo.h)
#include "demo.h"
#include "tone.h"
struct DemoCmd { std::string key, op; double off, t; float a, b; };
static std::vector<DemoCmd> g_demo;
static size_t g_demo_ptr = 0;
static unsigned g_demo_spm = 0;	// 設定で選んでいたとくしゅ

// 段位道場(1)・タワー(2)の画面を映す。0 で元に戻す。表示に使う値だけ差し替え、音源と譜面はそのまま
static int g_demo_view = 0;
static double g_demo_view_t = 0;
static struct { int course; std::string title; std::vector<DanSong> dan; std::vector<DanExam> exams; bool disp_title; int seg, total, floor, floor_total; } g_demo_keep;
static void demo_view(int v, double t) {
	Chart& c = g_chart;
	if (g_demo_view) {
		c.course = g_demo_keep.course; c.title = g_demo_keep.title; c.dan = g_demo_keep.dan; c.exams = g_demo_keep.exams;
		g_opt.disp_title = g_demo_keep.disp_title;
		g_dan_seg = g_demo_keep.seg; g_dan_total = g_demo_keep.total;
		g_floor = g_demo_keep.floor; g_floor_total = g_demo_keep.floor_total;
		g_dan = g_tower = g_life_on = false;
	}
	g_demo_view = 0;
	if (v != 1 && v != 2) return;
	g_demo_keep = { c.course, c.title, c.dan, c.exams, g_opt.disp_title, g_dan_seg, g_dan_total, g_floor, g_floor_total };
	g_demo_view = v;
	g_demo_view_t = t;
	if (v == 1) {
		DanSong s = { c.title, c.subtitle.compare(0, 2, "--") ? c.subtitle : c.subtitle.substr(2), "", "", 0, 0, -100, -100 };
		c.dan.assign(3, s);
		c.dan[1].curtain_time = t; c.dan[1].start_time = t + 1.2;	// 曲の切り替わりの帯を少しだけ見せる
		c.dan[2].curtain_time = c.dan[2].start_time = 1e9;
		c.exams.clear();
		c.exams.push_back({ EXAM_GAUGE, 70, 90, false, -1 });
		c.exams.push_back({ EXAM_PERFECT, 570, 800, false, -1 });
		c.exams.push_back({ EXAM_BAD, 10, 5, true, -1 });
		memset(g_exam, 0, sizeof(g_exam));
		c.course = COURSE_DAN;
		c.title = tr(TEXT_DAN);
		g_dan = true;
		g_dan_seg = 2;		// 最後の曲にしておくと、音源を切り替えに行かない
		g_dan_total = 100000;
	}
	else {
		c.course = COURSE_TOWER;
		g_tower = g_life_on = true;
		g_life = g_life_max = 5;
		g_floor_total = 100;
		g_floor = 89;
		g_opt.disp_title = false;	// 上に置いた曲名が塔の上に重なるので隠す
	}
}

static void demo_set(const char* kind, int slot) {
	if (slot < 0 || slot >= DEMO_BANK) return;
	if (!strcmp(kind, "char")) { donchan_demo_set(slot); g_don_shot = -1; if (slot) don_shot("combo"); }
	else if (!strcmp(kind, "dancer")) dancer_demo_set(slot);
	else if (!strcmp(kind, "note")) note_demo_set(slot);
	else if (!strcmp(kind, "bg")) bgskin_demo_set(slot);
	else if (!strcmp(kind, "tone")) audio_demo_set(slot);
}

// 曲を読み始める時(設定のスキンを読む前): 枠 0 に戻す
static void demo_home() {
	static bool used = false;
	if (used) for (const char* k : { "char", "dancer", "note", "bg", "tone" }) demo_set(k, 0);
	used = true;
}

static void demo_read(const std::string& dir) {	// 設定のスキンを読んだ後
	g_demo.clear();
	g_demo_ptr = 0;
	FILE* f = fopen(path_join(dir, "demo.txt").c_str(), "rb");
	if (!f) return;
	draw_demo_fonts();
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = 0;
		char kind[16], id[64];
		int slot;
		if (sscanf(line, "load %15s %d %63s", kind, &slot, id) == 3) {
			if (slot < 1 || slot >= DEMO_BANK) continue;
			const std::string s = std::string("sd:") + id;
			if (!strcmp(kind, "char")) { if (donchan_skins().empty()) donchan_list_skins(); donchan_demo_load(slot, s); }
			else if (!strcmp(kind, "dancer")) { if (dancer_skins().empty()) dancer_list_skins(); dancer_demo_load(slot, s); }
			else if (!strcmp(kind, "note")) note_demo_load(slot, s);
			else if (!strcmp(kind, "bg")) bgskin_demo_load(slot, s);
			else if (!strcmp(kind, "tone")) { const SkinEntry* e = skin_find(tones(), s); if (e) audio_demo_load(slot, e->dir); }
			continue;
		}
		char* p = strchr(line, '|');
		char* q = p ? strchr(p + 1, '|') : NULL;
		if (!q || line[0] == '/') continue;
		*p = *q = 0;
		DemoCmd c;
		c.key = line; c.off = atof(p + 1); c.t = 1e9; c.a = c.b = 0;
		if (sscanf(q + 1, " %15s %f %f", kind, &c.a, &c.b) < 2) continue;
		c.op = kind;
		g_demo.push_back(c);
	}
	fclose(f);
	if (FILE* lf = fopen("sdmc:/tja_demo.txt", "w")) { fprintf(lf, "cmds %d linear_free %u\n", (int)g_demo.size(), (unsigned)linearSpaceFree()); fclose(lf); }
}

static void demo_resolve() {	// 譜面を読んだ後: 歌詞の時刻に合わせ、掃海・雪崩を音符に入れる
	g_demo_spm = g_spm;
	if (g_demo.empty()) return;
	srand(157);	// 何度撮っても同じ並びに
	for (DemoCmd& c : g_demo) {
		for (const Lyric& l : g_chart.lyrics) if (l.text.compare(0, c.key.size(), c.key) == 0) { c.t = l.time + c.off; break; }
		const bool mine = c.op == "mine", aval = c.op == "aval";
		if (!mine && !aval) continue;
		for (Note& n : g_chart.notes) {
			if (n.time < c.t - 0.01 || n.time >= c.t + c.a - 0.01 || !is_hit_note(n.type)) continue;
			if (aval) {
				float f = (rand() % 100 + 50) / 100.0f;
				n.speed *= f; n.speed_y *= f; n.bms_speed *= f; n.bms_speed_y *= f;
			}
			else if (rand() % 100 < c.b) { n.type = NOTE_BOMB; n.senote = SENOTE_BOMB; }
		}
	}
	std::stable_sort(g_demo.begin(), g_demo.end(), [](const DemoCmd& a, const DemoCmd& b) { return a.t < b.t; });
	if (FILE* lf = fopen("sdmc:/tja_demo.txt", "a")) { for (const DemoCmd& c : g_demo) fprintf(lf, "%.3f %s %.2f %.2f [%s]\n", c.t, c.op.c_str(), c.a, c.b, c.key.c_str()); fclose(lf); }
}

static void demo_reset() {	// 曲の始め
	if (g_demo.empty()) return;
	g_demo_ptr = 0;
	g_spm = g_demo_spm;
	demo_view(0, 0);
	demo_home();
}

static void demo_update(double t) {
	while (g_demo_ptr < g_demo.size() && g_demo[g_demo_ptr].t <= t) {
		const DemoCmd& c = g_demo[g_demo_ptr++];
		if (c.op == "special") {
			const unsigned old = g_spm;
			g_spm = (unsigned)c.a;
			const unsigned TM = SPECIAL_BIT(SPECIAL_TIMED) | SPECIAL_BIT(SPECIAL_TIMED_HARD);
			if ((g_spm & TM) && (g_spm & TM) != (old & TM)) timed_reset();
			if (!spm(SPECIAL_DYNAMIC_BEAT) && g_dyn != 1.0) { dyn_reset(); apply_speed(); }
		}
		else if (c.op == "view") demo_view((int)c.a, t);
		else if (c.op == "dyn") { g_dyn = c.a; g_dyn_sec_t = t; apply_speed(); }
		else demo_set(c.op.c_str(), (int)c.a);
	}
	if (g_demo_view == 2) {	// 0.345 秒(1 拍)ごとに 1 階。最上階で止まる
		const int f = 89 + (int)((t - g_demo_view_t) / 0.3448);
		if (f > g_floor && g_floor < g_floor_total) { g_floor++; g_floor_t = t; }
	}
}
#endif

static void reset_state() {

#ifdef TJA_DEMO
	demo_reset();
#endif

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
	reset_sec_counts();
	g_score_big = false;
	g_cur_roll = g_cur_balloon = 0;
	g_roll_disp_until = -1000;
	g_gauge = 0;
	g_judge_kind = -1;
	g_judge_time = -1000;
	g_balloon_break_frames = 0;
	g_don_shot = -1; g_don_beat = 0; g_don_last_t = -1; g_don_clear = false; g_don_miss = false; g_don_balloon = NULL; g_kadon = NULL;
	g_dancer_beat = 0; g_dancer_last_t = -1;
	anim_beat_reset();
	dancer_reset();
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
	g_special_over = false;
	g_special_restart = false;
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
	timed_reset();
	dyn_reset();
	apply_speed();

	if (g_pr && g_pr_branch >= 0) { g_branch = g_pr_branch; g_branch_shown = true; }	// れんしゅうで分岐を固定している

	double start = chart_start_time();
	g_paused = false;
	clock_set(start);
	g_now = start;
}

// ---------------------------------------------------------------- れんしゅう(OpenTaiko の特訓モード)
#define PR_LEAD 1.0		// 選んだ小節の何秒前から流すか(OpenTaiko の MusicPreTimeMs と同じ)
static std::vector<double> g_pr_bars;	// 小節の始まりの時刻(分岐していない所と普通譜面の小節線)
static std::vector<int> g_pr_marks;		// しおりを付けた小節
static int g_pr_measure = 0;			// ポーズ中に選んでいる小節(0 始まり)

static void pr_build() {
	g_pr_bars.clear();
	g_pr_marks.clear();
	g_pr_measure = 0;
	for (const BarLine& b : g_chart.bars) if (b.branch == BRANCH_COMMON || b.branch == BRANCH_N) g_pr_bars.push_back(b.time);
	std::sort(g_pr_bars.begin(), g_pr_bars.end());
	size_t k = 0;
	for (size_t i = 0; i < g_pr_bars.size(); i++) if (k == 0 || g_pr_bars[i] - g_pr_bars[k - 1] > 1e-4) g_pr_bars[k++] = g_pr_bars[i];
	g_pr_bars.resize(k);
	if (g_pr_bars.empty()) g_pr_bars.push_back(g_chart.first_time);
}

// 時刻 t を含む小節
static int pr_measure_at(double t) {
	int m = (int)(std::upper_bound(g_pr_bars.begin(), g_pr_bars.end(), t + 1e-6) - g_pr_bars.begin()) - 1;
	return m < 0 ? 0 : m;
}

// 譜面の tdisp の所で止めた状態にする。thide より前の音符は叩いたことにして消す(点数などは 0 から)
static void pr_reposition(double tdisp, double thide) {
	int keep_branch = g_branch;
	bool keep_auto = g_auto;
	reset_state();
	g_auto = keep_auto;
	g_branch = g_pr_branch >= 0 ? g_pr_branch : keep_branch;
	if (g_branch != BRANCH_N) g_branch_shown = true;
	music_close();
	g_music_base = 0;
	for (Note& n : g_chart.notes) {
		if (n.time >= thide - 1e-6) continue;
		if (n.end_time > n.time && n.end_time > thide + 1e-6) continue;	// 小節の頭をまたぐ連打・風船は残す(OpenTaiko と同じ)
		n.state = (n.type == NOTE_ROLL || n.type == NOTE_BIG_ROLL) ? NS_DONE : NS_HIT;
	}
	g_ff = true;		// 分岐は決め直さない
	process_events(tdisp);
	g_ff = false;
	update_tempo(tdisp);
	update_jpos(tdisp);
	update_lyrics(tdisp);
	g_now = tdisp;
	skip_done(tdisp);
	g_paused = true;
	g_paused_at = tdisp;
	clock_set(tdisp);
}

bool game_is_practice() { return g_loaded && g_pr; }

#ifdef TJA_PRTEST
// 確認用(make PRTEST=1): 1/60 秒ずつ進めた状態と、小節へ飛んだ状態が、すべての小節の頭で同じになるか
struct PrState { float jx, jy; int br, gogo, split, doron, lyric; double bpm, beat; size_t bar_ptr; };
static PrState pr_state() {
	PrState s = { g_jx, g_jy, g_branch, (int)g_gogo, (int)g_split_on, (int)g_doron, g_lyric_idx, g_tempo_cur.bpm, g_beat_now, g_bar_ptr };
	return s;
}
static void pr_selftest_one(int branch);
static void pr_selftest() {
	pr_selftest_one(-1);
	if (g_chart.has_branch) { pr_selftest_one(BRANCH_E); pr_selftest_one(BRANCH_M); }
	g_pr = spm(SPECIAL_PRACTICE);
	g_pr_branch = -1;
	reset_state();
}
static void pr_selftest_one(int branch) {
	FILE* f = fopen("sdmc:/tja_prtest.txt", "a");
	if (!f) return;
	g_pr = true;
	g_pr_branch = branch;
	fprintf(f, "== %s branch=%d bars=%d notes=%d\n", g_chart.title.c_str(), branch, (int)g_pr_bars.size(), (int)g_chart.notes.size());
	std::vector<PrState> inc(g_pr_bars.size());
	reset_state();
	double t = chart_start_time();
	size_t mk = 0;
	for (size_t m = 0; m < g_pr_bars.size(); m++) {
		double target = g_pr_bars[m];
		for (;;) {
			double nt = t + 1.0 / 60.0;
			if (nt > target) nt = target;
			t = nt;
			while (mk < g_chart.notes.size() && g_chart.notes[mk].time < t - 1e-6) {
				Note& n = g_chart.notes[mk++];
				n.state = (n.type == NOTE_ROLL || n.type == NOTE_BIG_ROLL) ? NS_DONE : NS_HIT;
			}
			g_ff = true; process_events(t); g_ff = false;
			update_tempo(t); update_jpos(t); update_lyrics(t); skip_done(t);
			if (t >= target) break;
		}
		inc[m] = pr_state();
	}
	int bad = 0;
	for (size_t m = 0; m < g_pr_bars.size(); m++) {
		pr_reposition(g_pr_bars[m], g_pr_bars[m]);
		PrState a = inc[m], b = pr_state();
		bool ok = fabsf(a.jx - b.jx) < 0.05f && fabsf(a.jy - b.jy) < 0.05f && a.br == b.br && a.gogo == b.gogo && a.split == b.split && a.doron == b.doron
			&& a.lyric == b.lyric && fabs(a.bpm - b.bpm) < 1e-6 && fabs(a.beat - b.beat) < 1e-3;
		if (!ok) {
			bad++;
			if (bad <= 20) fprintf(f, "DIFF m=%d t=%.4f jx %.2f/%.2f jy %.2f/%.2f br %d/%d gogo %d/%d bpm %.3f/%.3f beat %.4f/%.4f lyric %d/%d split %d/%d\n", (int)m, g_pr_bars[m],
				a.jx, b.jx, a.jy, b.jy, a.br, b.br, a.gogo, b.gogo, a.bpm, b.bpm, a.beat, b.beat, a.lyric, b.lyric, a.split, b.split);
		}
	}
	fprintf(f, "result %d / %d measures differ\n", bad, (int)g_pr_bars.size());
	fclose(f);
	reset_state();
}
#endif

#ifdef TJA_AUTOSTART
// 確認用: 小節の頭での状態(通して演奏した時と、小節を選んで止めた時で同じになるか)
static void pr_log_state(const char* tag, int m, double t) {
	int vis = 0;
	for (size_t i = g_note_ptr; i < g_chart.notes.size(); i++) {
		const Note& n = g_chart.notes[i];
		if (n.time > t + 3) break;
		if (n.state == NS_PENDING && visible_branch(n.branch) && n.time >= t - 0.001) vis++;
	}
	if (FILE* f = fopen("sdmc:/tja_debug.txt", "a")) {
		fprintf(f, "%s m=%d t=%.3f jx=%.1f jy=%.1f br=%d gogo=%d bpm=%.3f beat=%.3f split=%d doron=%d lyric=%d pend3s=%d\n", tag, m, t, g_jx, g_jy, g_branch, (int)g_gogo,
			g_tempo_cur.bpm, g_beat_now, (int)g_split_on, (int)g_doron, g_lyric_idx, vis);
		fclose(f);
	}
}
#endif

// ポーズした所の小節の頭に合わせる(OpenTaiko と同じ)
static void pr_on_pause() {
	g_pr_measure = pr_measure_at(g_paused_at);
	pr_reposition(g_pr_bars[g_pr_measure], g_pr_bars[g_pr_measure]);
}

static void pr_seek(int m) {
	if (m < 0) m = 0;
	if (m >= (int)g_pr_bars.size()) m = (int)g_pr_bars.size() - 1;
	g_pr_measure = m;
	pr_reposition(g_pr_bars[m], g_pr_bars[m]);
#ifdef TJA_AUTOSTART
	pr_log_state("SEEKSTATE", m, g_pr_bars[m]);
	if (FILE* f = fopen("sdmc:/tja_debug.txt", "a")) { fprintf(f, "PRACTICE seek m=%d/%d t=%.3f note_ptr=%u\n", m, (int)g_pr_bars.size(), g_pr_bars[m], (unsigned)g_note_ptr); fclose(f); }
#endif
}

// 再開の前(カウントダウンの前)に、選んだ小節の少し前から流せるようにする
void game_practice_prepare_resume() {
	if (!game_is_practice()) return;
	int m = g_pr_measure;
	double s = m == 0 ? chart_start_time() : g_pr_bars[m] - PR_LEAD;
	pr_reposition(s, m == 0 ? -1e9 : g_pr_bars[m]);
	if (audio_available() && !g_wave_path.empty()) {
		double ms = s > 0 ? s : 0;
		music_open(g_wave_path, g_opt.buffer_size, g_chart.songvol / 100.0f, ms);
		g_music_base = ms;
	}
#ifdef TJA_AUTOSTART
	if (FILE* f = fopen("sdmc:/tja_debug.txt", "a")) { fprintf(f, "PRACTICE resume m=%d bar=%.3f start=%.3f base=%.3f speed=%.2f branch=%d\n", m, g_pr_bars[m], s, g_music_base, g_pr_speed, g_branch); fclose(f); }
#endif
}

static bool pr_marked(int m) { return std::find(g_pr_marks.begin(), g_pr_marks.end(), m) != g_pr_marks.end(); }
static void pr_toggle_mark() {
	auto it = std::find(g_pr_marks.begin(), g_pr_marks.end(), g_pr_measure);
	if (it != g_pr_marks.end()) g_pr_marks.erase(it);
	else { g_pr_marks.push_back(g_pr_measure); std::sort(g_pr_marks.begin(), g_pr_marks.end()); }
}
static void pr_jump_mark(int dir) {	// 前(-1) / 次(+1) のしおり
	if (g_pr_marks.empty()) return;
	int to = -1;
	if (dir > 0) { for (int m : g_pr_marks) if (m > g_pr_measure) { to = m; break; } if (to < 0) to = g_pr_marks.front(); }
	else { for (int i = (int)g_pr_marks.size() - 1; i >= 0; i--) if (g_pr_marks[i] < g_pr_measure) { to = g_pr_marks[i]; break; } if (to < 0) to = g_pr_marks.back(); }
	pr_seek(to);
}

// ポーズ中の下画面(タッチ・ボタンで操作)。戻り値 0: 再開 1: はじめから 2: 曲選択へ -1: なし
int game_practice_window(const touchPosition& tp, u32 kDown, u32 kRepeat) {

	char buf[64];
	int result = -1;
	const int nbars = (int)g_pr_bars.size();
	draw_rect(0, 0, BOTTOM_WIDTH, BOTTOM_HEIGHT, 0x000000, 0.55f);
	draw_round_rect(6, 6, BOTTOM_WIDTH - 12, BOTTOM_HEIGHT - 12, 10, UI_PANEL_HI);

	// 小節
	snprintf(buf, sizeof(buf), "%s  %d / %d", tr(TEXT_PR_MEASURE), g_pr_measure + 1, nbars);
	draw_text(16, 12, 0.5f, UI_TEXT, buf);
	if (pr_marked(g_pr_measure)) draw_text(BOTTOM_WIDTH - 16, 12, 0.5f, UI_ROLL, tr(TEXT_PR_BOOKMARK), ALIGN_RIGHT);
	{
		const char* lb[6] = { "|<", "<<", "<", ">", ">>", ">|" };	// ◀▶ は本体のフォントに無い
		const int dm[6] = { -100000, -5, -1, +1, +5, +100000 };
		for (int i = 0; i < 6; i++) {
			if (ui_button(14 + i * 49, 34, 45, 28, lb[i], false, tp, kDown, 0.5f)) {
				int m = dm[i] == -100000 ? 0 : dm[i] == 100000 ? nbars - 1 : g_pr_measure + dm[i];
				pr_seek(m);
			}
		}
	}
	if (kRepeat & KEY_LEFT) pr_seek(g_pr_measure - 1);
	if (kRepeat & KEY_RIGHT) pr_seek(g_pr_measure + 1);
	if (kRepeat & KEY_L) pr_seek(g_pr_measure - 5);
	if (kRepeat & KEY_R) pr_seek(g_pr_measure + 5);

	// 曲の速さ
	draw_text_fit(16, 74, 0.46f, UI_TEXT, tr(TEXT_PR_SONG_SPEED), 128);
	int sp = (int)floor(g_pr_speed * 1000 + 0.5);	// 1/1000 単位。ボタンは 0.1 ずつ(設定で決めた端数は残す)
	bool dn = ui_button(150, 68, 40, 26, "-", false, tp, kDown, 0.55f) || (kRepeat & KEY_DOWN);
	bool up = ui_button(262, 68, 40, 26, "+", false, tp, kDown, 0.55f) || (kRepeat & KEY_UP);
	const int sp_max = (int)(SONG_SPEED_MAX * 1000 + 0.5);
	if (dn) sp = sp - 100 < 500 ? 500 : sp - 100;
	if (up) sp = sp + 100 > sp_max ? sp_max : sp + 100;
	g_pr_speed = sp / 1000.0;
	apply_speed();
	snprintf(buf, sizeof(buf), "%s", song_speed_text(g_pr_speed).c_str());
	draw_text(226, 72, 0.5f, UI_TEXT, buf, ALIGN_CENTER);

	// しおり
	draw_text_fit(16, 106, 0.46f, UI_TEXT, tr(TEXT_PR_BOOKMARK), 128);
	if (ui_button(150, 100, 40, 26, "<", false, tp, kDown, 0.5f) || (kDown & KEY_SELECT)) pr_jump_mark(-1);
	if (ui_button(196, 100, 60, 26, pr_marked(g_pr_measure) ? "★" : "☆", pr_marked(g_pr_measure), tp, kDown, 0.5f) || (kDown & KEY_X)) pr_toggle_mark();
	if (ui_button(262, 100, 40, 26, ">", false, tp, kDown, 0.5f) || (kDown & KEY_Y)) pr_jump_mark(+1);

	// 分岐(分岐の無い譜面では押せない)
	draw_text_fit(16, 138, 0.46f, g_chart.has_branch ? UI_TEXT : UI_TEXT_SUB, tr(TEXT_PR_BRANCH), 90);
	{
		const int names[4] = { TEXT_BR_AUTO, TEXT_BR_NORMAL, TEXT_BR_EXPERT, TEXT_BR_MASTER };
		const int val[4] = { -1, BRANCH_N, BRANCH_E, BRANCH_M };
		for (int i = 0; i < 4; i++) {
			float bx = 110 + i * 49;
			if (!g_chart.has_branch) {	// 分岐の無い譜面: 押せないことがわかるよう、灰色にする
				draw_round_rect(bx, 132, 45, 26, 10, 0x34364A, 0.7f);
				draw_text_fit(bx + 22.5f, 137, 0.42f, 0x70738A, tr(names[i]), 37, ALIGN_CENTER);
				continue;
			}
			bool on = g_pr_branch == val[i];
			bool hit = ui_button(bx, 132, 45, 26, tr(names[i]), on, tp, kDown, 0.42f);
			if (hit && !on) { g_pr_branch = val[i]; pr_seek(g_pr_measure); }
		}
	}

	// オート
	draw_text_fit(16, 170, 0.46f, UI_TEXT, tr(TEXT_AUTO), 128);
	if (ui_button(150, 164, 74, 26, tr(TEXT_OFF), !g_auto, tp, kDown, 0.45f)) g_auto = false;
	if (ui_button(228, 164, 74, 26, tr(TEXT_ON), g_auto, tp, kDown, 0.45f)) g_auto = true;

	// 再開・はじめから・曲選択
	const int items[3] = { TEXT_CONTINUE, TEXT_STARTOVER, TEXT_RETURNSELECT };
	for (int i = 0; i < 3; i++) if (ui_button(14 + i * 99, 200, 95, 28, tr(items[i]), false, tp, kDown, 0.4f)) result = i;
	if (kDown & (KEY_A | KEY_B)) result = 0;
	return result;
}

// ポーズ中の上画面に出す案内
static void draw_practice_info() {
	if (!g_pr) return;
	char buf[96];
	if (g_paused) {
		draw_rect(0, TOP_HEIGHT - 36, TOP_WIDTH, 36, 0x101020, 0.94f);
		snprintf(buf, sizeof(buf), "%s   %s %d / %d   %s%s", tr(TEXT_PRACTICE), tr(TEXT_PR_MEASURE), g_pr_measure + 1, (int)g_pr_bars.size(), song_speed_text(g_pr_speed).c_str(),
			pr_marked(g_pr_measure) ? "   ★" : "");
		draw_text(8, TOP_HEIGHT - 32, 0.45f, 0xFFFFFF, buf);
		draw_text_fit(8, TOP_HEIGHT - 16, 0.36f, UI_TEXT_SUB, tr(TEXT_PR_HINT), TOP_WIDTH - 16);
	}
}

// 雪崩・掃海: 読み込んだ譜面を変える(OpenTaiko の tApplyFunMods と同じ)
static void apply_chart_mods() {
	if (spm(SPECIAL_AVALANCHE)) {	// 音符ごとに流れる速さを 0.5〜1.49 倍
		for (Note& n : g_chart.notes) {
			float f = (rand() % 100 + 50) / 100.0f;
			n.speed *= f; n.speed_y *= f; n.bms_speed *= f; n.bms_speed_y *= f;
			n.end_speed *= f; n.end_speed_y *= f; n.end_bms *= f; n.end_bms_y *= f;
		}
	}
	if (spm(SPECIAL_MINESWEEPER)) {	// 叩く音符の 20% を爆弾に(OpenTaiko のキャラクターの既定 BombFactor)
		for (Note& n : g_chart.notes) {
			if (!is_hit_note(n.type) || rand() % 100 >= 20) continue;
			n.type = NOTE_BOMB;
			n.senote = SENOTE_BOMB;
		}
	}
}

static volatile bool g_load_chart_ok = false;	// 裏の読み込みで譜面(g_chart の見出し)まで読めた

int game_load(const SongEntry& song, int course) {

	game_unload();

	ChartOption opt;
	opt.speed = g_opt.speed;
	opt.offset = g_opt.offset;
	opt.random = g_opt.random;
	opt.swap = g_opt.swap;
	opt.player = g_opt.player;
	g_error_file.clear();
	srand((unsigned)(sys_time() * 1000));	// ランダム・雪崩・掃海を遊ぶたびに変える
	if (!tja_load_chart(song, course, opt, g_chart)) return GAME_CHART_ERROR;
	__sync_synchronize();
	g_load_chart_ok = true;
	g_auto = g_opt.autoplay;
	g_spm = special_sanitize(g_opt.special & ~SPECIAL_BIT(SPECIAL_PRACTICE));
	if (g_opt.practice) g_spm |= SPECIAL_BIT(SPECIAL_PRACTICE);	// れんしゅうは別の項目
#ifdef TJA_AUTOSTART
	g_dbg_bad_t = -1; g_dbg_bad_done = false; g_dbg_pass = 0;
	if (FILE* f = fopen("sdmc:/tja_dbg_bad.txt", "r")) { if (fscanf(f, "%lf", &g_dbg_bad_t) != 1) g_dbg_bad_t = -1; fclose(f); }
	if (FILE* f = fopen("sdmc:/tja_se.txt", "w")) { { unsigned m = 0; for (int i = 0; i < SOUND_NUM; i++) if (se_loaded(i)) m |= 1u << i; fprintf(f, "LOAD special=%x auto=%d exse=%d se=%x\n", g_spm, (int)g_auto, (int)g_opt.exse, m); }; fclose(f); }
#endif
	if (spm(SPECIAL_PRACTICE) && (!g_chart.dan.empty() || g_chart.course == COURSE_TOWER)) g_spm &= ~SPECIAL_BIT(SPECIAL_PRACTICE);	// 段位道場・タワーでは使えない
	// れんしゅうでは失敗させない(OpenTaiko の特訓モードと同じ): とっくん・かんぺき・タイマーは働かせない
	if (spm(SPECIAL_PRACTICE)) g_spm &= ~(SPECIAL_BIT(SPECIAL_TOKKUN) | SPECIAL_BIT(SPECIAL_KANPEKI) | SPECIAL_BIT(SPECIAL_TIMED) | SPECIAL_BIT(SPECIAL_TIMED_HARD));
	g_pr = spm(SPECIAL_PRACTICE);
	g_pr_speed = g_opt.song_speed >= 0.5 && g_opt.song_speed <= SONG_SPEED_MAX ? g_opt.song_speed : 1.0;
	g_speed = 1.0;
	music_set_speed(1.0f);	// 選曲画面の試聴の速さを引きずらない(はじめの apply_speed で決め直す)	// 曲のはやさ(れんしゅうでは、ここから変えられる)
	g_pr_branch = -1;
	apply_chart_mods();
#ifdef TJA_DEMO
	demo_resolve();
#endif
	g_first_hit_time = 1e9;
	for (const Note& n : g_chart.notes) if (is_hit_note(n.type)) { g_first_hit_time = n.time; break; }
	pr_build();
#ifdef TJA_PRTEST
	pr_selftest();
#endif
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
	g_load_chart_ok = false;
	g_load_started = sys_time();
	// 読み込み中の画面のレーンに、前の曲の状態(ゴーゴータイムのまま終わった曲など)を出さない
	g_gogo = false;
	g_gogo_t = -1e9;
	g_lane_flash_t = -1e9;
	// キャラクター・踊り子(選んだスキンを読む。出さないものは片付ける)
	endfx_load();
	static bool seeded = false;
	if (!seeded) { srand((unsigned)osGetTime()); seeded = true; }	// 起動ごとに違う抽選になるように
#ifdef TJA_DEMO
	demo_home();
#endif
	tone_apply(true);	// 音色・ノーツ・背景がランダムなら抽選
	note_apply(true);
	bgskin_apply(true);
	bgskin_reset();
	if (g_opt.disp_don) {
		if (donchan_skins().empty()) donchan_list_skins();
		donchan_load(g_opt.char_random ? skin_pick(donchan_skins(), g_opt.char_pool, donchan_loaded_id()) : g_opt.char_skin);
	}
	else donchan_free();
	if (g_opt.disp_dancer) {
		if (dancer_skins().empty()) dancer_list_skins();
		dancer_load(g_opt.dancer_random ? skin_pick(dancer_skins(), g_opt.dancer_pool, dancer_loaded_id()) : g_opt.dancer_skin);
	}
	else dancer_free();
	dancer_shuffle();
	dancer_reset();
#ifdef TJA_DEMO
	demo_read(song.dir);
#endif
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
#ifdef TJA_DEMO
		if (FILE* lf = fopen("sdmc:/tja_demo.txt", "a")) { fprintf(lf, "loaded linear_free %u\n", (unsigned)linearSpaceFree()); fclose(lf); }
#endif
		// くす玉のある譜面だけ、くす玉の演出の画像を読む(段位道場は全曲を見る)
		bool kusu = g_dan;
		for (const Note& n : g_chart.notes) if (n.type == NOTE_KUSUDAMA) { kusu = true; break; }
		if (kusu) kusu_sheet_load();
		if (g_chart.course == COURSE_TOWER) tower_sheet_load();
#ifdef TJA_DEMO
		if (!g_demo.empty()) tower_sheet_load();
#endif
		game_restart_clock();
	}
	return true;
}

// 背景の絵: 譜面の BGIMAGE、背景のスキン、いつもの背景の順(演奏画面とロード画面)
static void draw_back_picture(bool skin) {
	if (bgimage_ready()) {
		// BGIMAGE: 画像の上に薄く暗い色をかけて、文字やノーツを見やすくする
		bgimage_draw(1.0f);
		draw_rect(0, 0, TOP_WIDTH, TOP_HEIGHT, 0x000000, 0.25f);
	}
	else if (skin && bgskin_top_ready()) bgskin_draw_top();
	else {
		draw_gradient_v(0, 0, TOP_WIDTH, TOP_HEIGHT, UI_BG_TOP, UI_BG_BOTTOM);
		draw_circle(TOP_WIDTH - 50, TOP_HEIGHT + 10, 110, 0xFFFFFF, 0.025f);
		draw_circle(TOP_WIDTH - 50, TOP_HEIGHT + 10, 70, 0xFFFFFF, 0.025f);
		draw_circle(30, 10, 60, 0xFFFFFF, 0.02f);
	}
}

// 読み込み中の上画面(演奏画面と同じ配置で、ノーツの代わりに「Loading...」を出す)
static void draw_flashlight_dark_at(float cx, float cy, float r, float dark);
static void draw_timed_face(int sec, bool dim, bool judging, int added);
static void draw_dyn_box(double f);

void game_draw_loading() {

	double t = sys_time() - g_load_started;
	const bool tower = g_load_course == COURSE_TOWER;	// タワーは専用の背景なので、スキンは出さない
	draw_back_picture(!tower);
	if (g_opt.disp_don && donchan_ready()) donchan_draw(donchan_anim("normal"), 0);
	draw_lane_base();
	draw_sprite(SPRITE_JUDGE_CIRCLE, NOTES_JUDGE_X, NOTES_Y);

	// 演奏開始時と同じ状態(ゲージ空・判定数 0)で、曲名・コース・エンブレム・魂ゲージを出す
	int c = g_load_course;
	if (c < 0 || c >= COURSE_NUM) c = COURSE_ONI;
	// 譜面を読めたら、演奏画面と同じ g_chart の見出しを出す(選曲リストのキャッシュが古い時も、演奏画面と表示がそろうように)
	const bool from_chart = g_load_chart_ok;
	int level = from_chart ? g_chart.level : g_load_song.level[c];
	int lv = level > 10 ? 10 : (level < 0 ? 0 : level);
	double nice, bad;
	int norma, soul;
	gauge_params(c, lv, 0, &nice, &bad, &norma, &soul);
	g_title_keep_bottom = false;
	g_info_life = false;
	if (from_chart) draw_info_panel_ex(g_chart.title, g_chart.subtitle, c, level, g_chart.level_icon, 0, 0, 0, 0, 0, g_chart.designer.empty() ? g_chart.maker : g_chart.designer);
	else draw_info_panel_ex(g_load_song.title, g_load_song.sub_hide_cur ? std::string() : g_load_song.subtitle, c, level, g_load_song.level_icon[c], 0, 0, 0, 0, 0, song_credit(g_load_song, c));
	draw_gauge_at(123, 250, 385, 0, norma, soul);
	// とくしゅで、譜面が無くても決まっているもの(演奏の始めと同じ形)
	const unsigned sp = special_sanitize(g_opt.special);
	const bool pr = g_opt.practice;	// れんしゅうではタイマーは出さない
	if (sp & SPECIAL_BIT(SPECIAL_FLASHLIGHT)) draw_flashlight_dark_at(NOTES_JUDGE_X, NOTES_Y, 46 * 1.05f, 1);	// コンボ 0 の大きさ
	if ((sp & (SPECIAL_BIT(SPECIAL_TIMED) | SPECIAL_BIT(SPECIAL_TIMED_HARD))) && !pr) draw_timed_face(25, false, false, 0);
	if (sp & SPECIAL_BIT(SPECIAL_DYNAMIC_BEAT)) draw_dyn_box(1.0);
	draw_emblem(c);

	// 回る点(曲名を上に置く時は、空いた下に出す)
	const float load_y = g_opt.disp_title && g_opt.title_top ? 172 : 32;
	if (bgimage_ready() || (!tower && bgskin_top_ready())) draw_round_rect_aa(TOP_WIDTH / 2 - 64, load_y - 5, 128, 26, 13, 0x000000, 0.55f);	// 絵の上でも読めるように
	for (int i = 0; i < 8; i++) {
		float ang = (float)(i * (2 * M_PI / 8) + t * 2 * M_PI * 0.8);
		float a = 0.25f + 0.75f * (float)i / 7;
		draw_circle(TOP_WIDTH / 2 - 46 + cosf(ang) * 9, load_y + 8 + sinf(ang) * 9, 2.5f, 0xFFFFFF, a);
	}
	draw_text(TOP_WIDTH / 2 - 30, load_y, 0.5f, UI_TEXT, "Loading...");
}

void game_restart() {

	if (!g_loaded) return;
#ifdef TJA_DEMO
	demo_view(0, 0);
#endif
#ifdef TJA_AUTOSTART
	g_dbg_pass++;
	if (FILE* f = fopen("sdmc:/tja_debug.txt", "a")) { fprintf(f, "RESTART pass=%d at t=%.3f\n", g_dbg_pass, g_now); fclose(f); }
#endif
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
	tower_sheet_free();
	g_chart = Chart();
	g_tower = false;
	g_life_on = false;
	g_gogo = false;
	g_gogo_t = -1e9;
	g_loaded = false;
	g_pr = false;
	g_pr_speed = 1.0;
	g_dyn = 1.0;
	g_speed = 1.0;
	music_set_speed(1.0f);	// 選曲画面の曲はそのままの速さ
}

void game_set_paused(bool paused) {

	if (paused == g_paused) return;
	if (paused) {
		g_paused_at = clock_now();
		g_paused = true;
		if (g_pr) { music_set_paused(true); pr_on_pause(); return; }	// れんしゅう: 小節の頭に戻して止める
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

// ---- 曲の終わりの演出
static void start_endfx(double t) {
	GameResult r;
	game_get_result(&r);
	g_endfx_kind = !r.cleared ? ENDFX_FAILED : g_bad == 0 ? ENDFX_FULLCOMBO : ENDFX_CLEAR;
#ifdef TJA_AUTOSTART
	if (FILE* f = fopen("sdmc:/tja_debug.txt", "a")) { fprintf(f, "ENDFX kind=%d t=%.3f last=%.3f finish=%.3f wall=%.3f\n", g_endfx_kind, t, g_chart.last_time, g_finish_time, sys_time()); fclose(f); }
#endif
#ifdef ENDFX_FORCE
	g_endfx_kind = ENDFX_FORCE - 1;	// 確認用(make ENDFX_FORCE=1:クリア 2:フルコンボ 3:失敗)
#endif
	g_endfx_t = t;
	g_don_miss = false;	// 失敗ならふだんの動き(ゴーゴー中でも)
	// フルコンボの音はクリアの音の続きまで入っている
	se_play(g_endfx_kind == ENDFX_FAILED ? SOUND_END_FAILED : g_endfx_kind == ENDFX_FULLCOMBO ? SOUND_END_FULLCOMBO : SOUND_END_CLEAR);
}


// 動きのデータ(romfs/endfx)を 60 コマ/秒でそのまま流す。効果音とコマの 0 がそろう
static AnmSet g_endfx_set;
static void endfx_load() { if (!g_endfx_set.ready()) g_endfx_set.load("romfs:/endfx/", "endfx.txt"); }

static void draw_endfx(double t) {
	if (g_endfx_t < 0) return;
	int f = (int)(g_endfx_real * 60);
	int a = g_endfx_set.anim(g_endfx_kind == ENDFX_FAILED ? "failed" : g_endfx_kind == ENDFX_FULLCOMBO ? "fullcombo" : "clear");
	if (g_endfx_kind == ENDFX_FULLCOMBO && f >= g_endfx_set.frames(a)) {	// 終わったら紙吹雪の繰り返しへ
		f -= g_endfx_set.frames(a);
		a = g_endfx_set.anim("fullcombo_loop");
	}
	g_endfx_set.draw(a, f);
}

bool game_is_finished() {
#ifdef TJA_AUTOSTART
	{
		static bool logged = false;
		bool fin = !(g_endfx_t < 0 && !g_chart.notes.empty() && g_finish_time >= 0) && !(g_endfx_t >= 0 && g_endfx_real < endfx_length()) && g_finish_time >= 0 && g_finish_real >= FINISH_WAIT;
		if (fin && !logged) { logged = true; if (FILE* f = fopen("sdmc:/tja_debug.txt", "a")) { fprintf(f, "RESULTSCENE t=%.3f endfx=%.3f real=%.3f wall=%.3f\n", g_now, g_endfx_t, g_endfx_real, sys_time()); fclose(f); } }
	}
#endif
	if (g_endfx_t < 0 && !g_chart.notes.empty() && g_finish_time >= 0) return false;	// 終わりの演出がまだ始まっていない
	if (g_endfx_t >= 0 && g_endfx_real < endfx_length()) return false;	// 終わりの演出を見せてから結果へ
	return g_finish_time >= 0 && g_finish_real >= FINISH_WAIT;
}

void game_get_result(GameResult* r) {

	r->score = g_score;
	r->perfect = g_perfect;
	r->nice = g_nice;
	r->bad = g_bad;
	r->roll = g_total_roll;
	r->max_combo = g_max_combo;
#ifdef TJA_AUTOSTART
	static double s_logged = -1;
	if (s_logged != g_gauge && (s_logged = g_gauge, true))
	if (FILE* f = fopen("sdmc:/tja_debug.txt", "a")) { fprintf(f, "RESULT gauge=%g perfect=%d nice=%d bad=%d\n", g_gauge, g_perfect, g_nice, g_bad); fclose(f); }
#endif
	r->cleared = g_special_over ? false : g_dan ? dan_status() >= 1 : g_tower ? (!g_tower_over && g_life > 0) : (g_gauge_soul > 0 && gauge_step(g_gauge) >= g_gauge_norma);
}

// ---------------------------------------------------------------- 描画

static void draw_number(int value, int sprite0, float right_x, float y, float step);
// 数字の並びを中心 cx から scale 倍に広げて描く(scale = 1 なら draw_number と同じ)
// コンボ数と同じく、数字を縦へだけ伸ばす(下端は固定)
static void draw_number_pop(int value, int sprite0, float right_x, float y, float step, float sy) {
	if (sy <= 1.0f) { draw_number(value, sprite0, right_x, y, step); return; }
	if (value < 0) value = 0;
	int i = 0;
	do {
		C2D_Sprite& s = g_sprites[sprite0 + value % 10];
		float h = s.image.subtex->height;
		C2D_SpriteSetScale(&s, 1.0f, sy);
		C2D_SpriteSetPos(&s, right_x - i * step, y - h * (sy - 1.0f) / 2.0f);
		C2D_DrawSprite(&s);
		C2D_SpriteSetScale(&s, 1.0f, 1.0f);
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
	// 50 マス(2%)単位で増減させ、目盛りとたまった分の端をそろえる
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
		// 満タンの時は虹色(絵を 8 コマ流す)。両端の丸みは絵の端の色で塗る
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
	// 目盛り(50 マス = 2% ごとの縦線。最初と最後の1本は丸みにかかるが、そこは高さがほぼ同じなので同じ長さで引く)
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
	// 段位道場とタワーも他と同じく文字入りの絵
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
#define TOWER_FH  34.0f			// 1 階の高さ(絵と同じ)
#define TOWER_BASE 58.0f		// 登っているキャラクターの立つ階の床の高さ

// タワーの背景の絵(gfx/tower.t3s)。タワーの譜面の時だけ読み込む
enum {
	TI_FLOOR0, TI_FLOOR1, TI_TOP, TI_PLAQUE, TI_STONE, TI_MOUNTAIN, TI_TOWN, TI_CLOUD0, TI_CLOUD1, TI_SEA, TI_SUN, TI_MOON,
	TI_CLIMB0, TI_CLIMB1, TI_CLIMB2, TI_HILL, TI_FLOOR2, TI_NUMBER
};
static C2D_SpriteSheet g_tower_sheet = NULL;

static void tower_sheet_load() {
	if (g_tower_sheet) return;
	g_tower_sheet = C2D_SpriteSheetLoad("romfs:/gfx/tower.t3x");
	if (g_tower_sheet && C2D_SpriteSheetCount(g_tower_sheet) < TI_NUMBER) { C2D_SpriteSheetFree(g_tower_sheet); g_tower_sheet = NULL; }
}
static void tower_sheet_free() {
	if (g_tower_sheet) { C2D_SpriteSheetFree(g_tower_sheet); g_tower_sheet = NULL; }
}
// 左上の位置で描く。night = 夜の色へ寄せる割合
static void draw_ti(int id, float x, float y, float night = 0, float alpha = 1) {
	if (!g_tower_sheet || alpha <= 0) return;
	const C2D_Image img = C2D_SpriteSheetGetImage(g_tower_sheet, id);
	if (y >= TOP_HEIGHT || y + img.subtex->height <= 0 || x >= TOP_WIDTH || x + img.subtex->width <= 0) return;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, color_rgb(0x1A1F58, alpha), night);
	C2D_DrawImageAt(img, x, y, 0.0f, &tint, 1.0f, 1.0f);
}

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

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

static void draw_tower_bg(double t) {

	const float prog = (float)(g_floor - 1) / (g_floor_total > 1 ? g_floor_total - 1 : 1);
	const float climb = tower_climb(t);
	float fv = (float)(g_floor - 1) - (1 - climb);	// 今いる階(途中も)
	if (fv < 0) fv = 0;
	const float up = fv * TOWER_FH;		// 登った高さ(ドット)

	// 空: 昼 → 夕方 → 宵 → 夜。登るほど進む
	static const int SKY[4][2] = { { 0x4A9EE8, 0xBEE8FA }, { 0x6078CE, 0xFFBE8C }, { 0x24286E, 0x965496 }, { 0x0C1036, 0x34307A } };
	float q = prog * 3;
	int i0 = (int)q;
	if (i0 > 2) i0 = 2;
	draw_gradient_v(0, 0, TOP_WIDTH, TOP_HEIGHT, mix_rgb(SKY[i0][0], SKY[i0 + 1][0], q - i0), mix_rgb(SKY[i0][1], SKY[i0 + 1][1], q - i0));
	const float night = clamp01((prog - 0.35f) / 0.4f);
	if (night > 0) for (int i = 0; i < 30; i++) {	// 星
		unsigned h = (unsigned)i * 2654435761u;
		float sx = (float)(h % TOP_WIDTH), sy = (float)((h >> 9) % 210);
		float tw = 0.6f + 0.4f * sinf((float)t * 2.0f + i);
		draw_circle(sx, sy, 0.8f + (h >> 20) % 2 * 0.5f, 0xFFFFFF, night * tw);
	}
	draw_ti(TI_SUN, 312, 2 + prog * 90, 0, clamp01((0.55f - prog) / 0.15f));
	draw_ti(TI_MOON, 314, 24 - 20 * clamp01((prog - 0.45f) / 0.3f), 0, clamp01((prog - 0.45f) / 0.15f));

	// 遠くの景色(遠いものほどゆっくり下がる)
	const float dark = night * 0.55f;
	draw_ti(TI_MOUNTAIN, 0, 146 + prog * 100, dark);
	for (int i = 0; i < 4; i++) {	// 雲(流れながら、登ると下がって上からまた出てくる)
		const float cx = fmodf((float)t * (5 + i * 2) + i * 137.0f, TOP_WIDTH + 100) - 96;
		const float cy = fmodf(12.0f + i * 71.0f + up * (0.25f + 0.08f * i), TOP_HEIGHT + 40) - 38;
		draw_ti(TI_CLOUD0 + (i & 1), cx, cy, dark, 0.9f);
	}
	const float ground = TOWER_BASE + up + 28;	// 丘の絵の上端(石垣の下端が地面に来る)
	if (ground < TOP_HEIGHT) {
		draw_ti(TI_HILL, 0, ground, dark);
		draw_rect(0, ground + 35.5f, TOP_WIDTH, TOP_HEIGHT, 0x3E8056);
	}
	draw_ti(TI_TOWN, 0, 184 + fv * 20, dark);
	const float sea = clamp01((prog - 0.3f) * 5);	// 雲海(高い所。左右につなげて流す)
	if (sea > 0) {
		const float x = -fmodf((float)t * 7, 400);
		draw_ti(TI_SEA, x, TOP_HEIGHT - 50 * sea, dark);
		draw_ti(TI_SEA, x + 399.5f, TOP_HEIGHT - 50 * sea, dark);
	}

	// 塔: 立っている階の床が TOWER_BASE に来るよう、階が上がると下へ流れる。軒が下の階にかぶるので、下の階から描く
	if (g_tower_sheet) {
		const float x0 = TOWER_X - 74, shade = night * 0.18f;
		draw_ti(TI_STONE, TOWER_X - 88, TOWER_BASE + up, shade);
		static const int FLOOR[6] = { TI_FLOOR0, TI_FLOOR1, TI_FLOOR0, TI_FLOOR2, TI_FLOOR1, TI_FLOOR0 };	// 階の絵の並び(同じ絵が規則正しく並ばないように)
		for (int k = (int)fv - 7; k <= (int)fv + 2; k++) {
			if (k < 0 || k > g_floor_total) continue;
			const float y = TOWER_BASE - (k + 1 - fv) * TOWER_FH;	// k 階の上端
			if (k == g_floor_total) { draw_ti(TI_TOP, x0, y + 11, shade); continue; }	// 屋根(最上階の軒に重ねる)
			draw_ti(FLOOR[(unsigned)(k * 7 + k / 5) % 6], x0, y, shade);
			if ((k + 1) % 10 == 0 || k + 1 == g_floor_total) {	// 10 階ごとの額
				char buf[16];
				snprintf(buf, sizeof(buf), "%dF", k + 1);
				draw_ti(TI_PLAQUE, TOWER_X + 25, y + 15);
				draw_text_fit(TOWER_X + 42, y + 17.5f, 0.32f, 0xFFE9A0, buf, 28, ALIGN_CENTER);
			}
		}
	}

	draw_rect(0, 204, TOP_WIDTH, TOP_HEIGHT - 204, 0x000000, 0.45f);	// 判定数が明るい空の上でも読めるよう暗くする
	// 登っているキャラクター(階が上がる時は跳ねて上る。ライフが少ない時は疲れた顔)
	const bool tired = !(g_life / (float)g_life_max >= 0.2f && !(g_life == 1 && g_life_max != 1));
	const float ce = (float)((t - g_floor_t) / 0.45);
	const bool hop = ce >= 0 && ce < 1;
	const float hy = hop ? sinf(ce * 3.14159f) * 10 : 0;
	const float sway = tired ? sinf((float)t * 3) * 1.5f : 0, bob = !tired && !hop ? fabsf(sinf((float)t * 4)) * 1.5f : 0;
	draw_ti(hop && !g_tower_over ? TI_CLIMB1 : tired ? TI_CLIMB2 : TI_CLIMB0, TOWER_X - 20 + sway, TOWER_BASE - 35 - hy - bob, 0, g_tower_over ? 0.45f : 1.0f);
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

	bgskin_state(g_gauge_soul > 0 && gauge_step(g_gauge) >= g_gauge_norma, g_gogo);

	if (g_tower && !bgimage_ready()) draw_tower_bg(t);
	else draw_back_picture(true);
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
	draw_gogo_lane(x + w / 2, y + h / 2);	// ゴーゴータイムのレーン
	// 叩いた時のレーンの光(ドンは赤、カッは青。判定枠の側から右へ薄くなる)
	double fe = g_now - g_lane_flash_t;
	if (g_lane_flash_t > -1e8 && fe >= 0 && fe < LANE_FLASH_TIME) {
		C2D_Sprite* sp = &g_sprites[g_lane_flash_color == 2 ? SPRITE_LANE_FLASH_KATSU : SPRITE_LANE_FLASH_DON];
		C2D_ImageTint tint;
		C2D_AlphaImageTint(&tint, (float)(1.0 - fe / LANE_FLASH_TIME) * 0.3f);	// 控えめな光
		C2D_DrawImageAt(sp->image, x, y, 0.0f, &tint, w / sp->image.subtex->width, h / sp->image.subtex->height);
	}
}

// 下側の情報(曲名・コース・進み具合・判定数)。読み込み中の画面からも使う
// 上に置く曲名(ゲージの上の右側。原作と同じく右へ寄せる)。キャラクターの動き(右端 164)と重ならない所に収める
#define TOPINFO_X 168.0f
static void draw_title_top(const std::string& title, const std::string& sub, const std::string& cr, int c, int level, int level_icon) {
	const unsigned sp = special_sanitize(g_opt.special);
	float r = TOP_WIDTH - 5;	// 右端(タイマー・はやさの表示があれば、その左まで)
	if ((sp & (SPECIAL_BIT(SPECIAL_TIMED) | SPECIAL_BIT(SPECIAL_TIMED_HARD))) && !g_opt.practice) r = 348;
	else if (sp & SPECIAL_BIT(SPECIAL_DYNAMIC_BEAT)) r = TOP_WIDTH - 58;
	float y = 5;
	if (g_opt.disp_fps) {	// 右上の fps を避ける(すぐ下に判定数を出す時は、下げずに左へ寄せる)
		if (g_opt.disp_judge_count && g_opt.judge_top) { if (r > 346) r = 346; }
		else y = 15;
	}
	const float max_w = r - TOPINFO_X;
	char buf[48];
	snprintf(buf, sizeof(buf), "%d%s", level, ui_level_suffix(level_icon));	// コースはエンブレムと色でわかるので、★の数だけ
	float bw, th, tw, sw = 0, cw = 0;
	text_size(buf, 0.38f, &bw, &th);
	bw += 22;	// 星の分も
	text_size(title.c_str(), 0.54f, &tw, &th);
	if (tw > max_w - bw - 22) tw = max_w - bw - 22;
	if (!sub.empty()) text_size(sub.c_str(), 0.36f, &sw, &th);
	if (!cr.empty()) text_size(cr.c_str(), 0.34f, &cw, &th);
	const bool row2 = sw > 0 || cw > 0;
	const float inner = max_w - 18;
	if (cw > 0 && sw > 0 && sw + cw + 8 > inner) { if (cw > inner * 0.4f) cw = inner * 0.4f; if (sw > inner - cw - 8) sw = inner - cw - 8; }
	if (sw > inner) sw = inner;
	if (cw > inner) cw = inner;
	float w = tw + bw + 22, w2 = sw + cw + (sw > 0 && cw > 0 ? 8 : 0) + 18;
	if (w2 > w) w = w2;
	const float x = r - w, h = row2 ? 37 : 23;
	draw_round_rect(x, y, w, h, 8, UI_PANEL, 0.85f);
	draw_rect(x, y + 6, 3, h - 12, ui_course_color(c));
	draw_text_fit(x + 9, y + 3, 0.54f, UI_TEXT, title.c_str(), w - bw - 22, ALIGN_LEFT, TITLE_MIN_SCALE);
	draw_round_rect_aa(r - 6 - bw, y + 4, bw, 15, 7.5f, ui_course_color(c));
	ui_star_number(r - 12, y + 5, 0.38f, UI_TEXT, level, level_icon);
	if (sw > 0) draw_text_fit(x + 9, y + 22, 0.36f, UI_TEXT_SUB, sub.c_str(), sw + 0.5f, ALIGN_LEFT, TITLE_MIN_SCALE);
	if (cw > 0) draw_text_fit(r - 9, y + 22, 0.34f, UI_TEXT_SUB, cr.c_str(), cw + 0.5f, ALIGN_RIGHT);
}

static void draw_info_panel_ex(const std::string& title, const std::string& subtitle, int course, int level, int level_icon,
	double prog, int perfect, int nice, int bad, int roll, const std::string& credit) {

	// 曲名
	std::string sub = subtitle;
	bool show_sub = !sub.empty() && sub.compare(0, 2, "--") != 0;
	if (sub.compare(0, 2, "++") == 0 || sub.compare(0, 2, "--") == 0) sub = sub.substr(2);
	const std::string& cr = credit;	// 譜面の作者(名前だけ)
	bool row2 = show_sub || !cr.empty();
	float py = 156;
	char buf[48];
	if (g_opt.disp_title && g_opt.title_top && !g_title_keep_bottom) {
		int c = course >= 0 && course < COURSE_NUM ? course : COURSE_ONI;
		draw_title_top(title, show_sub ? sub : std::string(), cr, c, level, level_icon);
	}
	else if (g_opt.disp_title) {
		draw_round_rect(8, py, TOP_WIDTH - 16, row2 ? 46 : 34, 10, UI_PANEL, 0.85f);
		draw_rect(8, py + 8, 3, (row2 ? 46 : 34) - 16, ui_course_color(course >= 0 && course < COURSE_NUM ? course : COURSE_ONI));
		// レベル(長い曲名は、この下に隠れて画面の外へ続く)。コースはエンブレムと色でわかるので、★の数だけ
		int c = course;
		if (c < 0 || c >= COURSE_NUM) c = COURSE_ONI;
		snprintf(buf, sizeof(buf), "%d%s", level, ui_level_suffix(level_icon));
		float bw, bh;
		text_size(buf, 0.42f, &bw, &bh);
		bw += 11;	// 星の分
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

		draw_round_rect_aa(TOP_WIDTH - 18 - bw - 14 - 1.5f, py + 6.5f, bw + 17, 20, 10, 0x000000, 0.45f);	// 曲名に重なっても見えるよう縁取り
		draw_round_rect_aa(TOP_WIDTH - 18 - bw - 14, py + 8, bw + 14, 17, 8.5f, ui_course_color(c));
		ui_star_number(TOP_WIDTH - 25, py + 9.5f, 0.42f, UI_TEXT, level, level_icon);
	}

	// 進み具合
	float by = 214, bx = 12, bwid = TOP_WIDTH - 24;
	if (bgskin_top_ready() || bgimage_ready()) {	// 絵の背景では読みにくいので、進み具合と判定数の下に暗い帯を敷く
		const bool pt = g_opt.disp_progress && g_opt.progress_top, jt = g_opt.disp_judge_count && g_opt.judge_top;
		const bool pb = g_opt.disp_progress && !pt, jb = g_opt.disp_judge_count && !jt;
		if (pb || jb) draw_round_rect(5, pb ? 210 : 221, TOP_WIDTH - 10, (jb ? 238 : 223) - (pb ? 210 : 221), 6, 0x000000, 0.6f);
		if (jt) draw_round_rect(TOPINFO_X - 5, 43, (g_info_life ? TOP_WIDTH - 122 : TOP_WIDTH - 4) - TOPINFO_X + 5, 13, 5, 0x000000, 0.6f);
	}
	if (g_opt.disp_progress) {
		if (prog < 0) prog = 0;
		if (prog > 1) prog = 1;
		float x = bx, y = by, w = bwid;
		if (g_opt.progress_top) {	// ゲージのすぐ上(ライフの表示があれば、その左まで)
			x = TOPINFO_X; y = 57;
			w = (g_info_life ? TOP_WIDTH - 122 : TOP_WIDTH - 8) - x;
		}
		draw_round_rect(x, y, w, 5, 2.5f, 0x000000, 0.45f);
		if (prog > 0) draw_round_rect(x, y, w * (float)prog > 5 ? w * (float)prog : 5, 5, 2.5f, UI_ACCENT2);
	}

	// 判定数
	if (!g_opt.disp_judge_count) return;
	struct { int col; int text; int v; } items[4] = {
		{ UI_PERFECT, TEXT_PERFECT, perfect }, { 0xFFFFFF, TEXT_NICE, nice },
		{ UI_ACCENT2, TEXT_BAD, bad }, { UI_ROLL, TEXT_ROLLCOUNT, roll },
	};
	if (g_opt.judge_top) {	// 曲名と進み具合の間の 1 行(ライフ・タイマーの表示があれば、その左まで)
		const unsigned sp = special_sanitize(g_opt.special);
		const bool timed = (sp & (SPECIAL_BIT(SPECIAL_TIMED) | SPECIAL_BIT(SPECIAL_TIMED_HARD))) && !g_opt.practice;
		const float x = TOPINFO_X, y = 43.5f;
		const float cell = ((g_info_life ? TOP_WIDTH - 122 : timed ? 348 : TOP_WIDTH - 8) - x) / 4;
		for (int i = 0; i < 4; i++) {
			const float ix = x + cell * i;
			snprintf(buf, sizeof(buf), "%d", items[i].v);
			float nw, nh;
			text_size(buf, 0.38f, &nw, &nh);
			draw_circle(ix + 3, y + 6, 2.5f, items[i].col);
			const float label_w = cell - 5 - 8 - nw - 3;	// 狭い時は点の色だけで見分ける
			if (cell > 40 && label_w > 8) draw_text_fit(ix + 8, y, 0.36f, UI_TEXT_SUB, tr(items[i].text), label_w);
			draw_text_fit(ix + cell - 5, y, 0.38f, UI_TEXT, buf, cell - 12, ALIGN_RIGHT);
		}
		return;
	}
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
#ifdef TJA_DEMO
	const float py = g_demo_view ? 165 : 156, rh = 12;	// 歌詞の帯と重ならないように
#else
	const float py = 156, rh = 12;
#endif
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
	g_info_life = g_life_on;
	g_title_keep_bottom = g_opt.branch_guide && !g_auto && g_chart.has_branch;	// 上の同じ所に譜面分岐ガイドが出る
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
// ---- ゴーゴータイムの判定枠の炎とレーン(始まり・くり返し・終わり)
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
	if (id < 0 || id >= SPRITES_ALL || !g_sprites[id].image.tex || alpha <= 0) return;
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
	// 始まりの燃え上がりだけ、いつもの炎のいちばん大きいコマ(高さ 104)までに抑える
	float sc = 1.0f, h = (float)(k->y1 - k->y0);
	if (h > 104) sc *= 104 / h;
	// 炎は半透明にして、後ろのレーンや魂ゲージが透けて見えるようにする
	const float FIRE_ALPHA = 0.72f;
	draw_sprite_rect(SPRITE_GOGO_FIRE0 + k->img, g_jx + k->x0 * sc, g_jy + k->y0 * sc, g_jx + k->x1 * sc, g_jy + k->y1 * sc, k->a / 255.0f * FIRE_ALPHA);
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

// くす玉の演出の画像(gfx/kusu.t3s)。くす玉のある譜面の時だけ読み込む
enum {
	KI_BALL, KI_OPEN0, KI_NUM0 = KI_OPEN0 + 4, KI_SPARK0 = KI_NUM0 + 10,
	KI_LINES0 = KI_SPARK0 + 13, KI_GLOW = KI_LINES0 + 3, KI_NUMBER
};
static C2D_SpriteSheet g_kusu_sheet = NULL;

static void kusu_sheet_load() {
	if (g_kusu_sheet) return;
	g_kusu_sheet = C2D_SpriteSheetLoad("romfs:/gfx/kusu.t3x");
	if (g_kusu_sheet && C2D_SpriteSheetCount(g_kusu_sheet) < KI_NUMBER) { C2D_SpriteSheetFree(g_kusu_sheet); g_kusu_sheet = NULL; }
	note_kusu_load();	// スキンにある絵
}
static void kusu_sheet_free() {
	note_kusu_free();
	if (g_kusu_sheet) { C2D_SpriteSheetFree(g_kusu_sheet); g_kusu_sheet = NULL; }
}
static C2D_Image ki_image(int id) {
	const C2D_Image* c = note_kusu(id);
	return c ? *c : C2D_SpriteSheetGetImage(g_kusu_sheet, id);
}
// (x, y) に画像の (cx, cy) の点を合わせて描く
static void draw_ki(int id, float x, float y, float scale = 1.0f, float alpha = 1.0f, float cx = 0.5f, float cy = 0.5f) {
	if (!g_kusu_sheet || alpha <= 0) return;
	if (alpha > 1) alpha = 1;
	C2D_Image img = ki_image(id);
	float w = img.subtex->width * scale, h = img.subtex->height * scale;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha);
	C2D_DrawImageAt(img, x - w * cx, y - h * cy, 0.0f, alpha < 1 ? &tint : NULL, scale, scale);
}

// 画面の上の大きいくす玉(元の大きさで画面の真ん中に出す)
#define KUSU_X ((float)(TOP_WIDTH / 2))
#define KUSU_Y 76.0f			// 玉の中心
#define KUSU_BALL_CY 192.0f		// 閉じた絵の中での玉の中心の高さ(px)
#define KUSU_OPEN_TOP (-44.0f)	// 開いた絵の上端
#define KUSU_BREAK_TIME 1.3
#define KUSU_MISS_TIME 0.7

// 叩いた数が増えると出る集中線(左半分の絵を反転して右にも出す)
static void draw_kusu_lines(double t, float a) {
	if (!g_kusu_sheet || a <= 0) return;
	int f = (int)(t * 20) % 3;
	draw_ki(KI_LINES0 + f, 0, 0, 1.0f, a, 0, 0);
	// 右半分は左右を反転した絵(拡大率を負にすると描かれないので、絵の左右を入れ替えて描く)
	C2D_Image img = ki_image(KI_LINES0 + f);
	Tex3DS_SubTexture st = *img.subtex;
	st.left = img.subtex->right;
	st.right = img.subtex->left;
	img.subtex = &st;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, a > 1 ? 1 : a);
	C2D_DrawImageAt(img, TOP_WIDTH - st.width, 0, 0.0f, a < 1 ? &tint : NULL, 1.0f, 1.0f);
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
	// 集中線は、割れた後も半分の濃さで残る(遅れて割った時は、そこから濃くなっていく)
	float la = g_kusu_late ? 0.5f + 0.5f * (float)(e / 0.95) : 0.5f;
	draw_kusu_lines(g_kusu_fx_t + e, (la > 1 ? 1 : la) * a);
	// 光の粒。左右対称に、上 → 下 → 横 → 上 と 4 回はじける(遅れて割った時は出ない)
	if (!g_kusu_late) {
		static const struct { float dx, y; int start; } SP[4] = { { 138, 37, 1 }, { 115, 210, 11 }, { 161, 118, 20 }, { 149, 26, 29 } };	// start は 1/60 秒
		for (int i = 0; i < 4; i++) {
			int k = (int)(e * 60) - SP[i].start;
			if (k < 0 || k >= 13) continue;
			draw_ki(KI_SPARK0 + k, KUSU_X - SP[i].dx, SP[i].y, 2.25f);
			draw_ki(KI_SPARK0 + k, KUSU_X + SP[i].dx, SP[i].y, 2.25f);
		}
	}
	// 点数(遅れて割ると 1000 点)。流れ:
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
		// 叩いている間は、玉が少し膨らんだり縮んだりする(幅が 3% ほど、約 0.13 秒周期。上端を基準にする)
		float sc = 1.0f;
		double he = t - g_kusu_hit_t;
		if (he >= 0 && he < 0.2) sc = 1.0f + 0.016f * (1.0f - cosf((float)(t * 2 * M_PI * 7.5)));
		float cy = KUSU_Y - drop;
		const float r = 85.0f;	// 玉の半径
		float kx, ky;
		if (note_kusu(KI_BALL, &kx, &ky)) draw_ki(KI_BALL, KUSU_X, cy, sc, 1.0f, kx, ky);	// スキンの絵は大きさが違ってもよいように、玉の中心で合わせる
		else draw_ki(KI_BALL, KUSU_X, cy - r, sc, 1.0f, 0.5f, (KUSU_BALL_CY - r) / 282.0f);	// 玉の上端を基準に拡大縮小
		// 集中線は、必要な数の 1/6 を叩くごとに 20% ずつ濃くなる(最初の 1/6 は出ない)。玉の手前に描く
		int ls = act->balloon_need > 0 ? act->hits * 6 / act->balloon_need : 0;
		if (ls > 5) ls = 5;
		if (ls > 0) draw_kusu_lines(t, ls * 0.2f);
		draw_kusu_count(KUSU_X, cy + 32, act->balloon_need - act->hits);	// 数字は拡大しない。玉の中心より下(半径の 4 割ほど)	// 残りの数だけ出す(「連タッチ!!」の文字は出さない)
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
		float kx = 0.5f, ky = KUSU_BALL_CY / 282.0f;
		note_kusu(KI_BALL, &kx, &ky);
		draw_ki(KI_BALL, KUSU_X, KUSU_Y + 300.0f * fe * fe, 1.0f, a, kx, ky);
	}
}

// ---- OpenTaiko の音符

// 爆弾。remain >= 0 なら残りの数を出す(導火線連打)
static void draw_bomb(float x, float y, float r, int remain) {
	if (note_custom(SPRITE_BOMB)) draw_sprite(SPRITE_BOMB, x, y);
	else draw_sprite_ex(SPRITE_BOMB, x + 1, y - 2, r / 12.0f);
	if (remain >= 0) {
		char buf[8];
		snprintf(buf, sizeof(buf), "%d", remain);
		draw_text(x, y - 5, 0.5f, 0xFFFFFF, buf, ALIGN_CENTER);
	}
}

// 導火線連打(OpenTaiko の D)。紫の時計の頭と、終わりまで続く紫の帯(OpenTaiko の見た目に合わせる)
static void draw_fuse(float x, float y, float x2, float y2, bool active, double t) {	// 残りの数は風船と同じ吹き出しに出る
	const float r = 13.0f;
	if (note_custom(SPRITE_FUSE_INT) && note_custom(SPRITE_FUSE_END)) {	// スキンの帯(2 枚そろっている時)
		if (fabsf(x2 - x) + fabsf(y2 - y) > 1) draw_roll_body(SPRITE_FUSE_INT, SPRITE_FUSE_END, x, y, x2, y2);
	}
	else if (x2 > x + 1 && fabsf(y2 - y) < 1) {		// 帯(横に流れる時)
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
	if (note_custom(SPRITE_FUSE)) {	// スキンの頭。叩いている間は 2 コマを交互に出す
		draw_sprite(active && ((int)(t * 12) & 1) ? SPRITE_FUSE_ANIM : SPRITE_FUSE, x, y);
		return;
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

// 紫音符(ドンとカツの両方で叩く)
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
		if (&n == g_kadon) { x = g_jx; y = g_jy; }	// もう片方を待つ間は判定枠で止まる
		draw_kadon(x, y, fr);
		break;
	case NOTE_ADLIB:
		break;		// 見えない音符
	case NOTE_BALLOON: {
		if (&n == g_don_balloon) break;	// ドンちゃんの口の所に描く(draw_don)
		if (t >= n.time && t < n.end_time) { x = g_jx; y = g_jy; }	// 判定枠で止まる
		int sp = SPRITE_BALLOON;
		if (n.hits > 0 && n.balloon_need > 0) {
			int stage = 1 + (n.hits * 5 - 1) / n.balloon_need;	// 1..5
			if (stage > 5) stage = 5;
			sp = SPRITE_BALLOON + stage;
		}
		if (sp != SPRITE_BALLOON) { draw_sprite(sp, x, y); break; }
		// 叩く前: 顔とゴムの部分。ゴムは拍に合わせて横に伸び縮みし(付け根を基準)、顔は他の音符と同じく口パク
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

// ---- ヒドゥン・フラッシュライト(OpenTaiko と同じ)
#define FL_X0 62.0f		// 暗くするのはレーン(ノーツの文字の帯まで)
#define FL_Y0 86.0f
#define FL_Y1 147.0f
static float g_fl_r = 48, g_fl_dark = 1;
static void flashlight_update() {
	const float lane_h = 46;	// レーンの高さ
	g_fl_r = lane_h * (g_combo >= 200 ? 0.64f : g_combo >= 100 ? 0.82f : 1.05f);
	g_fl_dark = 1;
	if (g_endfx_t >= 0) g_fl_dark = 1 - (float)std::min(1.0, std::max(0.0, g_endfx_real / 0.6));	// 終わりの演出で明るくなる
}
static void draw_flashlight_dark_at(float cx, float cy, float r, float dark) {
	const float A = 0.94f * dark;
	if (A <= 0) return;
	const float full = r * 0.84f;
	draw_ring_in_rect(FL_X0, FL_Y0, TOP_WIDTH, FL_Y1, cx, cy, r, 1e5f, 0x000000, A);
	for (int k = 0; k < 4; k++) {	// 光の縁はなめらかに暗くする
		float a = (k + 0.5f) / 4;
		a = a * a * (3 - 2 * a);
		draw_ring_in_rect(FL_X0, FL_Y0, TOP_WIDTH, FL_Y1, cx, cy, full + (r - full) * k / 4, full + (r - full) * (k + 1) / 4, 0x000000, A * a);
	}
}
static void draw_flashlight_dark() { draw_flashlight_dark_at(g_jx, g_jy, g_fl_r, g_fl_dark); }
// 音符の不透明度(1 = そのまま)。連打は頭から終わりまでの線で一番判定枠に近い所で決める
static float mod_note_alpha(const Note& n, double t) {
	if (!spm(SPECIAL_HIDDEN) && !spm(SPECIAL_FLASHLIGHT)) return 1;
	float x, y, x2, y2;
	note_pos(n, t, &x, &y, &x2, &y2);
	if (is_balloon(n.type) && t >= n.time && t < n.end_time) { x = g_jx; y = g_jy; }
	float px = x - g_jx, py = y - g_jy;
	if (spm(SPECIAL_HIDDEN)) {	// 判定枠から 55% の所で消え始め、22% で見えなくなる
		const float lane = TOP_WIDTH - (float)NOTES_JUDGE_X;
		const float start = lane * 0.55f, end = lane * 0.22f;
		float d = sqrtf(px * px + py * py);
		return d >= start ? 1.0f : d <= end ? 0.0f : (d - end) / (start - end);
	}
	if (n.type == NOTE_ROLL || n.type == NOTE_BIG_ROLL) {
		float vx = x2 - x, vy = y2 - y, len2 = vx * vx + vy * vy;
		float k = len2 <= 0 ? 0 : std::min(1.0f, std::max(0.0f, -(px * vx + py * vy) / len2));
		px += vx * k; py += vy * k;
	}
	float d = sqrtf(px * px + py * py), full = g_fl_r * 0.84f, lit;
	if (d <= full) lit = 1;
	else if (d >= g_fl_r) lit = 0;
	else { float k = (d - full) / (g_fl_r - full); lit = 1 - k * k * (3 - 2 * k); }
	return lit + (1 - lit) * (1 - g_fl_dark);
}
static std::vector<float> g_draw_alpha;
static void draw_judge(double t, bool text);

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

	if (spm(SPECIAL_STEALTH)) return;	// とくしゅ「ステルス」: 音符も文字も出さない
	if (spm(SPECIAL_FLASHLIGHT)) {
		flashlight_update();
		draw_flashlight_dark();
		// OpenTaiko と同じく、ゴーゴーの炎と判定の光は暗がりの上(音符よりは下)
		draw_gogo_fire();
		draw_judge(t, false);
	}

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
	// ヒドゥン・フラッシュライトの不透明度(描き直しを減らすため 1/16 刻み)
	g_draw_alpha.assign(g_draw_list.size(), 1.0f);
	if (spm(SPECIAL_HIDDEN) || spm(SPECIAL_FLASHLIGHT))
		for (size_t k = 0; k < g_draw_list.size(); k++) g_draw_alpha[k] = floorf(mod_note_alpha(c.notes[g_draw_list[k]], t) * 16 + 0.5f) / 16;
	// 叩いて膨らんでいる途中の風船は、ノーツの下の文字より上に描く(大きくなって文字に重なるため)
	auto inflating = [](const Note& n) { return is_balloon(n.type) && n.type != NOTE_KUSUDAMA && n.state == NS_PENDING && n.hits > 0; };
	const bool doron = g_doron || spm(SPECIAL_DORON);	// とくしゅ「ドロン」も同じ
	for (int k = (int)g_draw_list.size() - 1; k >= 0; k--) {
		const Note& n = c.notes[g_draw_list[k]];
		if (doron) continue;	// #ENABLEDORON: 音符は見せない(文字は出す。OpenTaiko と同じく時刻で切り替え、書いた位置より前の音符も隠す)
		if (inflating(n) || g_draw_alpha[k] <= 0) continue;
		draw_set_alpha_mul(g_draw_alpha[k]);
		draw_note(n, t);
	}
	if (g_opt.disp_senote) {
		int ns = (int)g_draw_list.size() < DRAW_SENOTE_MAX ? (int)g_draw_list.size() : DRAW_SENOTE_MAX;
		for (int k = ns - 1; k >= 0; k--) {
			if (g_draw_alpha[k] <= 0) continue;
			draw_set_alpha_mul(g_draw_alpha[k]);
			draw_senote(c.notes[g_draw_list[k]], t);
		}
	}
	for (int k = (int)g_draw_list.size() - 1; k >= 0; k--) {
		const Note& n = c.notes[g_draw_list[k]];
		if (!doron && inflating(n) && g_draw_alpha[k] > 0) { draw_set_alpha_mul(g_draw_alpha[k]); draw_note(n, t); }
	}
	draw_set_alpha_mul(1);

	// 割れた風船
	if (g_balloon_break_frames > 0) {
		float bx = g_jx, by = g_jy;
		if (don_on()) donchan_balloon_mouth(&bx, &by);	// ドンちゃんがふくらませていた所
		draw_sprite_alpha(SPRITE_BALLOON_6, bx, by, g_balloon_break_frames / 40.0f);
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
// 歌詞の帯。レーンのすぐ下に置く(曲名の欄の上の方に少し重なるが、踊り子にはあまりかからない)
#define LYRIC_Y 146.0f
static void draw_lyric() {

	if (g_lyric_idx < 0 || g_lyric_idx >= (int)g_chart.lyrics.size()) return;
	const std::string& s = g_chart.lyrics[g_lyric_idx].text;
	if (s.empty()) return;
	if (s.find('\x01') == std::string::npos) {
		const float y = LYRIC_Y, h = 18;
		draw_round_rect(8, y, TOP_WIDTH - 16, h, 8, 0x000000, 0.78f);
		draw_text_fit(TOP_WIDTH / 2, y + 1, 0.52f, 0xFFFFFF, s.c_str(), TOP_WIDTH - 32, ALIGN_CENTER);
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
	const float y = LYRIC_Y, h = 29;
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

// コンボ(10以上。エンブレムの上。風船・くす玉の時のドンちゃんより奥)
static void draw_combo_number() {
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
}

static void draw_score_area(double t) {

	// 連打数(数が増えた瞬間だけ、コンボ数と同じく数字が一瞬上へ伸びる)
	static int s_roll_last = 0;
	static double s_roll_pop_t = -1;
	int roll_now = (g_cur_roll > 0 && t < g_roll_disp_until) ? g_cur_roll : g_cur_balloon;
	const bool balloon_shown = !(g_cur_roll > 0 && t < g_roll_disp_until) && g_cur_balloon > 0;
	if (roll_now != s_roll_last) {
		// 連打は数が増えた時、風船・導火線は残りが減った時(叩いた時)に伸びる
		if (balloon_shown ? (roll_now < s_roll_last) : (roll_now > s_roll_last)) s_roll_pop_t = t;
		s_roll_last = roll_now;
	}
	const double ROLL_POP = 0.12;
	float rs = 1.0f;
	if (s_roll_pop_t >= 0 && t - s_roll_pop_t >= 0 && t - s_roll_pop_t < ROLL_POP) rs = 1.0f + 0.25f * (float)(1.0 - (t - s_roll_pop_t) / ROLL_POP);
	if (g_cur_roll > 0 && t < g_roll_disp_until) {
		int digits = 0;
		for (int v = g_cur_roll; v > 0; v /= 10) digits++;
		draw_sprite(SPRITE_ROLL_COUNT, 110, 35);
		draw_number_pop(g_cur_roll, SPRITE_ROLL_0, 99 + digits * 10, 29, 20, rs);	// 星形の絵の中心(x=109)にそろえる
	}
	else if (g_cur_balloon > 0) {
		int digits = 0;
		for (int v = g_cur_balloon; v > 0; v /= 10) digits++;
		draw_sprite(SPRITE_BALLOON_COUNT, 110, 35);
		draw_number_pop(g_cur_balloon, SPRITE_ROLL_0, 98 + digits * 10, 28, 20, rs);	// 吹き出しの楕円の中心(108, 28)にそろえる
	}
}


// ---- タイマー・ダイナミックビート・譜面分岐ガイドの表示
#define TM_CX 372.0f	// タイマーの丸の中心
#define TM_CY 34.0f
// タイマーの丸(残り秒・止まっている時は薄く・判定中は「...」・増えた秒)
static void draw_timed_face(int sec, bool dim, bool judging, int added) {
	bool low = sec <= 5;
	draw_circle(TM_CX, TM_CY, 19, 0x000000, 0.65f);
	draw_circle(TM_CX, TM_CY, 17, low ? 0xC02020 : 0x2A3A70, 0.9f);
	if (!judging) {
		char buf[8];
		snprintf(buf, sizeof(buf), "%d", sec);
		draw_set_alpha_mul(dim ? 0.5f : 1.0f);
		draw_text(TM_CX, TM_CY - 11, 0.7f, 0xFFFFFF, buf, ALIGN_CENTER);
		draw_set_alpha_mul(1);
	}
	else draw_text(TM_CX, TM_CY - 9, 0.5f, 0xFFFFFF, "...", ALIGN_CENTER);
	if (added > 0) {
		char buf[12];
		snprintf(buf, sizeof(buf), "+%d", added);
		draw_text(TM_CX, TM_CY + 18, 0.5f, 0xFFE040, buf, ALIGN_CENTER);
	}
}
static void draw_timed() {
	if (!sp_timed()) return;
	int e = g_tm.elapsed;
	// 残り 3 秒からは画面を暗くする(OpenTaiko と同じ)
	float dark = e >= 24000 ? 192 : e >= 23000 ? 128 : e >= 22000 ? 64 : 0;
	if (dark > 0 && !g_special_over) draw_rect(0, 0, TOP_WIDTH, TOP_HEIGHT, 0x000000, dark / 255.0f);
	int sec = e < 1000 ? 25 : e >= TM_LIMIT ? 0 : (26000 - e) / 1000;
	draw_timed_face(sec, g_tm.started && !g_tm.running, g_tm.judging, g_tm.added_left > 0 ? g_tm.added_sec : 0);
}

static void draw_dyn_box(double f) {
	char buf[16];
	snprintf(buf, sizeof(buf), "x%.2f", f);
	draw_round_rect(TOP_WIDTH - 54, 22, 50, 18, 6, 0x000000, 0.5f);	// 右上(ゲージの上)
	draw_text(TOP_WIDTH - 29, 23, 0.45f, f > 1.001 ? 0xFFC040 : 0xFFFFFF, buf, ALIGN_CENTER);
}
static void draw_dyn() {
	if (!spm(SPECIAL_DYNAMIC_BEAT)) return;
	draw_dyn_box(g_dyn);
}

// 分岐の条件の名前。割合(%)の条件なら pct を true にする
static std::string branch_cond_name(int cond, bool* pct) {
	int id = TEXT_EXAM_ACCURACY;
	bool big = false;
	*pct = false;
	switch (cond) {
	case BRANCH_COND_ROLL: id = TEXT_EXAM_ROLL; break;
	case BRANCH_COND_ROLL_BIG: id = TEXT_BC_ROLL_BIG; break;
	case BRANCH_COND_BALLOON: id = TEXT_BC_BALLOON; break;
	case BRANCH_COND_BALLOON_BIG: id = TEXT_BC_KUSUDAMA; break;
	case BRANCH_COND_SCORE: id = TEXT_EXAM_SCORE; break;
	case BRANCH_COND_PERFECT_RATE_BIG: big = true;	// fall through
	case BRANCH_COND_PERFECT_RATE: id = TEXT_BC_PERFECT_RATE; *pct = true; break;
	case BRANCH_COND_PERFECT_BIG: big = true;	// fall through
	case BRANCH_COND_PERFECT: id = TEXT_EXAM_PERFECT; break;
	case BRANCH_COND_NICE_BIG: big = true;	// fall through
	case BRANCH_COND_NICE: id = TEXT_EXAM_GOOD; break;
	case BRANCH_COND_BAD_BIG: big = true;	// fall through
	case BRANCH_COND_BAD: id = TEXT_EXAM_BAD; break;
	case BRANCH_COND_PRECISION_BIG: big = true;	// fall through
	default: *pct = true; break;
	}
	if (!big) return tr(id);
	char b[96];
	snprintf(b, sizeof(b), tr(TEXT_BC_BIG), tr(id));
	return b;
}

// 条件の値(75% / 82.5% / 1000000)
static std::string branch_num(double v, bool pct, int digits) {
	char b[40];
	snprintf(b, sizeof(b), "%.*f", digits, v);
	std::string s = b;
	if (s.find('.') != std::string::npos) {
		while (s.back() == '0') s.pop_back();
		if (s.back() == '.') s.pop_back();
	}
	return pct ? s + "%" : s;
}

// 分岐の条件の値と比べ方(75%以上 など)
static std::string branch_req(double v, bool pct, int range) {
	char b[64];
	snprintf(b, sizeof(b), tr(TEXT_RANGE_M + (range >= 0 && range < 6 ? range : 0)), branch_num(v, pct, 3).c_str());
	return b;
}

// 譜面分岐ガイド(OpenTaiko と同じく、条件の今の値・このままなら行く分岐・次の分岐までの小節・条件を出す。オートでは出さない)
static void draw_branch_guide(double t) {
	if (!g_opt.branch_guide || g_auto || !g_chart.has_branch) return;
	const Chart& c = g_chart;
	size_t i = g_branch_ptr;
	while (i < c.branches.size() && !visible_branch(c.branches[i].branch)) i++;
	const float x = 134, y = g_opt.disp_judge_count && g_opt.judge_top ? 3 : 6, w = 206;	// スコアの右、ゲージの上の空いている所に 3 行で
	draw_round_rect(x - 5, y - 3, w + 10, y < 6 ? 42 : 44, 6, 0x000000, 0.55f);
	if (i >= c.branches.size()) { draw_text_fit(x, y + 12, 0.42f, 0xFFFFFF, tr(TEXT_BG_END), w); return; }
	const BranchPoint& bp = c.branches[i];
	const int bn[4] = { TEXT_BR_NORMAL, TEXT_BR_NORMAL, TEXT_BR_EXPERT, TEXT_BR_MASTER };
	char buf[96];
	int measures = 0;
	for (double b : g_pr_bars) if (b > t + 1e-4 && b <= bp.start_time + 1e-4) measures++;
	if (bp.condition == BRANCH_COND_KEEP || bp.condition == BRANCH_COND_NONE) {
		draw_text_fit(x, y, 0.4f, 0xFFFFFF, tr(TEXT_BG_KEEP), w);
	}
	else {
		double v = branch_value(bp);
		int r = (g_pr && g_pr_branch >= 0) ? g_pr_branch : g_levelhold ? g_branch : branch_result(bp, v);
		bool pct;
		std::string l = branch_cond_name(bp.condition, &pct);	// 精度 82.5%  →  達人
		l += " " + branch_num(v, pct, pct ? 1 : 0) + "  →  " + tr(bn[r & 3]);
		if (g_levelhold) l += std::string(" (") + tr(TEXT_BG_HOLD) + ")";
		draw_text_fit(x, y, 0.4f, 0xFFFFFF, l.c_str(), w);
		l = std::string(tr(TEXT_BR_EXPERT)) + " " + branch_req(bp.x, pct, bp.range) + " / " + tr(TEXT_BR_MASTER) + " " + branch_req(bp.y, pct, bp.range);
		draw_text_fit(x, y + 13, 0.38f, 0xD0D8F0, l.c_str(), w);
	}
	snprintf(buf, sizeof(buf), tr(TEXT_BG_NEXT), measures);
	draw_text_fit(x, y + 26, 0.38f, 0xD0D8F0, buf, w);
}

// ドンちゃんの今の動きとコマ。風船・くす玉の間はその位置へ動く
static void don_state(double t, int* anim, int* frame) {
	*anim = -1; *frame = 0;
	if (!don_on()) { g_don_balloon = NULL; return; }	// キャラクターが無ければ、風船は普通に描く
	// 1 回だけの動きを進める拍(曲の速さに合わせる。速さは 60〜320 に収める)
	if (g_don_last_t < 0) g_don_last_t = t;
	double dt = t - g_don_last_t;
	g_don_last_t = t;
	if (dt < 0 || dt > 0.5) dt = 0;		// 小節を飛んだ時など
	double bpm = g_anim_bpm;
	if (bpm < 60) bpm = 60;
	if (bpm > 320) bpm = 320;
	g_don_beat += dt * bpm / 60.0;
	const float fpb = donchan_frames_per_beat();
	const int loop_frame = (int)floor(g_anim_beat * fpb);	// 繰り返す動きは譜面の拍に合わせる

	// 叩いている途中の風船・くす玉
	const Note* bal = NULL;
	bool kusu = false;
	const Chart& c = g_chart;
	for (size_t i = g_note_ptr; i < c.notes.size(); i++) {
		const Note& n = c.notes[i];
		if (n.time > t) break;
		if (n.state != NS_PENDING || !visible_branch(n.branch) || t >= n.end_time) continue;
		if (n.type == NOTE_BALLOON) { if (n.hits > 0) bal = &n; break; }	// 叩き始めるまでは下りてこない(原作)
		if (n.type == NOTE_KUSUDAMA) { kusu = true; break; }
	}
	g_don_balloon = NULL;
	// 魂ゲージが満タンの間は踊る。満タンになった時(ゴーゴー中ならゴーゴーが終わった時)に、振り向く動きを 1 回入れる
	const bool maxed = g_gauge_soul > 0 && gauge_step(g_gauge) >= g_gauge_soul;
	const bool dance = maxed && !g_gogo && !bal && !kusu;
	if (!maxed && g_don_shot >= 0 && g_don_shot == donchan_anim("clear_turn")) g_don_shot = -1;
	if (!dance) g_don_clear = false;
	else if (!g_don_clear && g_don_shot < 0) { don_shot("clear_turn"); g_don_clear = true; }	// 10 コンボの動きの途中なら、終わってから振り向く
	if (g_don_shot >= 0) {
		int f = (int)floor((g_don_beat - g_don_shot_beat) * fpb);
		bool at_bk = donchan_anim_at_balloon(g_don_shot) || donchan_anim_at_kusudama(g_don_shot);
		if (f >= donchan_frames(g_don_shot) || ((bal || kusu) && !at_bk)) g_don_shot = -1;	// 終わった(風船・くす玉が来たら止める)
		else if (!(bal && donchan_anim_at_balloon(g_don_shot) && g_don_shot == donchan_anim("balloon_ok"))) {	// 割った後に次の風船が来たら、そちらを優先
			*anim = g_don_shot; *frame = f;
			if (bal && donchan_anim_at_balloon(g_don_shot)) g_don_balloon = bal;
			return;
		}
	}
	int a = -1;
	if (bal) { a = donchan_anim("balloon"); g_don_balloon = a >= 0 ? bal : NULL; }
	else if (kusu) a = donchan_anim("kusudama");
	else if (dance && g_don_clear) a = donchan_anim("clear_dance");
	else if (g_endfx_t >= 0) a = -1;	// 曲が終わった後はふだんの動き(ゴーゴー中でも。原作)
	else if (g_gogo) a = donchan_anim("gogo");
	else if (g_don_miss) a = donchan_anim("miss");	// 最後の判定が不可の間
	if (a < 0) a = donchan_anim("normal");
	*anim = a;
	*frame = loop_frame;
}

#ifdef TJA_AUTOSTART
// 開発用: 動きの拍を記録する(old = 前の方式)
static void anim_log(double t, int a, int f) {
	static FILE* fp = NULL;
	static double old_beat = 0, last = 0;
	if (!fp) { fp = fopen("sdmc:/tja_anim.txt", "w"); if (!fp) return; setvbuf(fp, NULL, _IOFBF, 65536); }
	double dt = t - last; last = t;
	double b = fabs(g_tempo_cur.bpm); b = b < 60 ? 60 : b > 320 ? 320 : b;
	if (dt > 0 && dt < 0.5) old_beat += dt * b / 60;
	const bool sane = g_tempo_cur.bpm > 0 && g_tempo_cur.bpm <= 1000;
	fprintf(fp, "%.4f %.6g %.4f %.4f %d %d %d %d\n", t, g_tempo_cur.bpm, sane ? g_beat_now / 4 : old_beat, g_anim_beat, (int)g_gogo, a, f, (int)g_anim_steady);
}
#endif

// 踊り子。魂ゲージがクリアの線に近づくと増える(原作)。踊りは拍に合わせる
static void draw_dancers(double t) {
	if (!g_opt.disp_dancer || !dancer_ready()) return;
	if (g_dancer_last_t < 0) g_dancer_last_t = t;
	double dt = t - g_dancer_last_t;
	g_dancer_last_t = t;
	if (dt < 0 || dt > 0.5) dt = 0;
	double bpm = g_anim_bpm;
	if (bpm < 60) bpm = 60;
	if (bpm > 320) bpm = 320;
	g_dancer_beat += dt * bpm / 60.0;
	float ratio = g_gauge_norma > 0 ? (float)gauge_step(g_gauge) / g_gauge_norma : 0;
	if (g_tower || g_dan) ratio = 0;	// 塔・段位はクリアの線が無いので 1 人だけ
	dancer_draw(g_anim_beat, g_dancer_beat, ratio);
}

// front = false: ふだんの位置(レーン・ゲージ・スコアより奥)。true: 風船・くす玉の位置(音符より手前)
static void draw_don(double t, bool front) {
	static int s_anim = -1, s_frame = 0;
	if (!front) don_state(t, &s_anim, &s_frame);	// 1 コマに 1 回
#ifdef TJA_AUTOSTART
	if (!front) anim_log(t, s_anim, s_frame);
#endif
	if (s_anim < 0) return;
	bool at_front = donchan_anim_at_balloon(s_anim) || donchan_anim_at_kusudama(s_anim);
	if (at_front != front) return;
	donchan_draw(s_anim, s_frame);
	if (front && g_don_balloon) {	// ふくらませている風船(口の所。吹いて見えるようドンちゃんより手前)
		const Note& n = *g_don_balloon;
		int stage = 1;
		if (n.hits > 0 && n.balloon_need > 0) stage = 1 + (n.hits * 5 - 1) / n.balloon_need;
		if (stage > 5) stage = 5;
		float mx, my;
		donchan_balloon_mouth(&mx, &my);
		draw_sprite(SPRITE_BALLOON + stage, mx, my);
	}
}

void game_update(int don, int katsu) {

	if (!g_loaded) return;
	if (g_special_restart && !g_paused) game_restart();	// とっくん: 不可を出したら最初から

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
				else if (fabs(err) <= 0.015 || s_out_cnt >= 3) g_clk_t0 += err * 0.1;
				t = clock_now();
			}
		}
		g_now = t;

		process_events(t);
#ifdef TJA_DEMO
		demo_update(t);
#endif
#ifdef TJA_DEMO
		if (g_tower && !g_demo_view) update_floor(t);
#else
		if (g_tower) update_floor(t);
#endif
		update_jpos(t);
		update_lyrics(t);
		update_notes(t, don, katsu);
		timed_frame(t);
		dyn_frame(t);
#ifdef TJA_AUTOSTART
		if (g_pr || spm(SPECIAL_TOKKUN)) {	// 通して演奏した時の小節の頭の状態
			static int s_m = -1;
			int m = pr_measure_at(t);
			char tag[16];
			snprintf(tag, sizeof(tag), "PLAYSTATE%d", g_dbg_pass);
			if (m != s_m && t - g_pr_bars[m] < 0.02) pr_log_state(tag, m, t);
			s_m = m;
		}
		{	// 確認用: 曲の速さ・時計と再生位置・タイマー
			static double s_last = 0;
			if (sys_time() - s_last > 1.0 && (g_pr || spm(SPECIAL_TOKKUN) || spm(SPECIAL_DYNAMIC_BEAT) || sp_timed())) {
				s_last = sys_time();
				if (FILE* f = fopen("sdmc:/tja_debug.txt", "a")) { fprintf(f, "TICK t=%.3f mt=%.3f speed=%.2f dyn=%.2f tm=%d run=%d combo=%d perf=%d nice=%d bad=%d\n", t, music_is_started() ? music_time() + g_music_base : -1.0, g_speed, g_dyn, g_tm.elapsed, (int)g_tm.running, g_combo, g_perfect, g_nice, g_bad); fclose(f); }
			}
		}
#endif
		if (g_dan) update_exams(g_finish_time >= 0 || t > g_chart.last_time + 0.5);

		if (g_finish_time < 0 && t > g_chart.last_time + 0.5 && (!music_is_open() || music_is_finished())) g_finish_time = t;
		if (g_pr && g_finish_time >= 0) {	// れんしゅう: 曲が終わったら結果へは行かず、再開した小節に戻って止める(OpenTaiko と同じく終わりの演出は出さない)
#ifdef TJA_AUTOSTART
			if (FILE* f = fopen("sdmc:/tja_debug.txt", "a")) { fprintf(f, "PRACTICE end at t=%.3f -> m=%d\n", t, g_pr_measure); fclose(f); }
#endif
			pr_seek(g_pr_measure);
			t = g_now;
		}
		// 終わりの演出は、最後の音符(または途中で終わった時)から少し間を置いて始める
		if (g_endfx_t < 0 && !g_chart.notes.empty() && !g_pr &&
			(t > g_chart.last_time + (0.4 + ENDFX_DELAY) * g_speed || (g_finish_time >= 0 && t >= g_finish_time + ENDFX_DELAY * g_speed))) start_endfx(t);
	}
	const double real_dt = t > g_real_last ? (t - g_real_last) / g_speed : 0;	// ポーズ中は譜面の時刻が止まるので進まない
	g_real_last = t;
	g_finish_real = g_finish_time >= 0 && g_finish_time < t ? g_finish_real + real_dt : 0;
	g_endfx_real = g_endfx_t >= 0 && g_endfx_t < t ? g_endfx_real + real_dt : 0;
	g_now = t;
	update_tempo(t);
	update_anim_beat(t);

	// ---- 描画
	draw_stage_bg(t);
	draw_dancers(t);	// 踊り子はレーン・曲名・進み具合より奥
	draw_don(t, false);
	draw_lane_base();
	draw_info_panel(t);
	draw_lyric();
	draw_lane();
	draw_gauge_at(123, 250, 385, g_gauge, g_gauge_norma, g_gauge_soul);
	if (g_life_on) draw_lives(t);
	if (g_tower) draw_floor_counter();
	if (!spm(SPECIAL_FLASHLIGHT)) draw_gogo_fire();	// フラッシュライトでは暗がりの上に描く(draw_notes)
	draw_score_number();	// スコアは音符より下
	if (g_dan) {	// 曲の切り替わりの曲名の帯は音符の下(次の曲の最初の音符が隠れないように)
		draw_dan_curtain(t);
	}
	if (!spm(SPECIAL_FLASHLIGHT)) draw_judge(t, false);	// 判定の光と判定枠の顔は流れてくる音符より下(アーケード版と同じ)
	draw_notes(t);
	draw_emblem(g_chart.course);
	draw_clip_begin(0, 0, 64, TOP_HEIGHT);	// 判定の光は、左のエンブレムの上にも重ねる(レーンの所は音符の下のまま)
	draw_judge(t, false);
	draw_clip_end();
	draw_combo_number();
	draw_don(t, true);	// 風船・くす玉の時のドンちゃんはエンブレムより手前(原作と同じ)
	draw_score_area(t);
	draw_kusudama_big(t);
	draw_flyers(t);		// 飛んでいく音符は、良・可・不可の文字より下(OpenTaiko と同じ)
	draw_judge(t, true);
	draw_text_judge(t);	// ADLIB・BOMB はスコアより手前
	draw_branch_guide(t);
	draw_dyn();
	draw_timed();
	draw_endfx(t);		// 曲の終わりの演出はいちばん手前
	draw_practice_info();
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
	draw_round_rect_aa(TOP_WIDTH - 20 - bw - 14 - 1.5f, 37.5f, bw + 17, 20, 10, 0x000000, 0.45f);	// 曲名に重なっても見えるよう縁取り
	draw_round_rect_aa(TOP_WIDTH - 20 - bw - 14, 39, bw + 14, 17, 8.5f, ui_course_color(c));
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
		draw_text_fit(180, cy + 9, 0.4f, UI_TEXT_SUB, g_pr ? tr(TEXT_PRACTICE) : "AUTO", 70, ALIGN_RIGHT);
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
