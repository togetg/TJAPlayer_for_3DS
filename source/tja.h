#pragma once
#include "common.h"

// 選曲リスト用の曲情報
struct SongEntry {
	std::string dir;		// 曲フォルダ(例: sdmc:/tjafiles/foo)
	std::string file;		// TJAファイル名
	std::string title;
	std::string subtitle;
	bool sub_hide = false;	// SUBTITLE: が "--" 付き
	bool sub_hide_cur = false;	// 今の言語の副題をロード画面・演奏画面で出さない(SUBTITLE: か、使う言語別の副題が "--" 付き。演奏画面の譜面読み込みと同じ決め方)
	std::string wave;		// UTF-8に変換済みの音源ファイル名
	double demostart = 0;	// 選曲画面で流し始める位置(秒)
	int level[COURSE_NUM];
	uint8_t level_icon[COURSE_NUM] = {};	// LEVEL の小数: 0 なし、1 = -(.5 未満)、2 = +(.5 以上)。OpenTaiko と同じ
	bool course[COURSE_NUM];
	int genre;				// -1 = ジャンルなし
	std::string genre_name;	// TJA の GENRE:(ジャンルのフォルダに入っていない時に使う)
	std::string maker;		// MAKER:(譜面の作者)
	std::string designer[COURSE_NUM];	// NOTESDESIGNERn:(コースごとの譜面の作者)
	std::string uid;		// OpenTaiko の uniqueID.json の id(.tcm/.tct から曲を探すのに使う)
	// 言語別の曲名。言語を変えた時に読み直さずに title / subtitle を入れ替えられるよう、全部の言語のものを持っておく
	std::string title_base, subtitle_base;	// 言語の指定の無い曲名(TITLE: / SUBTITLE:)
	std::string loc;		// 言語別の曲名: 'T'(曲名) か 'S'(副題) + 言語(JA, EN, ZH_TW …) + '\x1f' + 値 + '\x1e' を並べたもの
};

// 言語別の名前(SongEntry::loc / Genre::name_loc の形式)
// LEVEL の値から小数の記号を決める(小数が書いてあれば .5 以上は +、未満は -。OpenTaiko と同じ)
int tja_level_icon(const std::string& value);
int tja_level_icon(double value);
void loc_add(std::string& loc, char kind, const std::string& code, const std::string& value);
// 設定の言語のもの → (繁体字なら)簡体字 → base の順に選ぶ。empty_ok: 空の値も「指定あり」として使う
std::string loc_pick(const std::string& loc, char kind, const std::string& base, bool empty_ok);
// 設定の言語に合わせて title / subtitle を入れ替える
void song_localize(SongEntry& s);

enum NOTE_TYPE {
	NOTE_NONE = 0,
	NOTE_DON,
	NOTE_KATSU,
	NOTE_BIG_DON,
	NOTE_BIG_KATSU,
	NOTE_ROLL,
	NOTE_BIG_ROLL,
	NOTE_BALLOON,
	NOTE_ROLL_END,		// 解析中にのみ使用
	NOTE_KUSUDAMA,		// 9: くす玉(昔の呼び名はイモ連打)。風船と同じく数だけ叩くと割れる
	// ここから OpenTaiko の拡張
	NOTE_BOMB,			// C: 爆弾。叩くとコンボが切れて魂ゲージが減る。叩かなければ何もない
	NOTE_FUSE,			// D: 導火線連打。風船と同じだが、割れずに終わると爆発する(爆弾と同じ)
	NOTE_ADLIB,			// F: アドリブ。見えない音符。叩けば「ADLIB」、叩かなくても何もない
	NOTE_KADON,			// G: 紫音符(カドン)。ドンでもカッでも叩ける
};

// 連打の仲間(8 で終わるもの)
static inline bool note_is_roll(int t) {
	return t == NOTE_ROLL || t == NOTE_BIG_ROLL || t == NOTE_BALLOON || t == NOTE_KUSUDAMA || t == NOTE_FUSE;
}

enum BRANCH_KND {
	BRANCH_COMMON = 0,	// 分岐していない部分
	BRANCH_N,
	BRANCH_E,
	BRANCH_M,
};

enum NOTE_STATE {
	NS_PENDING = 0,
	NS_HIT,				// 叩いた / 風船を割った(描画しない)
	NS_MISSED,			// 見逃し(描画は続ける)
	NS_DONE,			// 連打/風船終了
};

struct Note {
	double time;		// 判定時刻(秒, 音源の再生位置基準)
	double end_time;	// 連打・風船の終了時刻
	float speed;		// px/秒 (BPM・SCROLL・はやさ を反映)
	uint8_t type;
	uint8_t branch;
	uint8_t state;
	uint16_t balloon_need;
	uint16_t hits;
	float border;		// くす玉: この秒数(time から)までに割るとボーナスが大きい(-1 = 未設定)
	uint8_t senote;		// ノーツの下に出す文字(SENOTE_KND)
	float bpm;			// 文字を決めるための情報(解析時のみ使用)
	float scroll;
	double beat;		// 譜面の先頭からの位置(16分音符 = 1)
	double end_beat;	// 連打の終わりの位置(BMSCROLL/HBSCROLL 用)
	float speed_y;		// 縦の速さ px/秒(#SCROLL の虚数部。正なら下から上へ流れる。TJAPlayer3 と同じ)
	float bms_speed;	// BMSCROLL/HBSCROLL の時の px/16分音符
	float bms_speed_y;	// 同じく縦(#SCROLL の虚数部)
	float appear;		// #SUDDEN: 判定の何秒前に現れるか(0 = 常に見える)
	float move;			// #SUDDEN: 判定の何秒前から動き出すか(0 = 常に動く)
	uint8_t dir;		// #DIRECTION 0〜7
	uint8_t senote_fix;	// #SENOTECHANGE で固定した文字(0xFF = 自動)
	uint8_t seg;		// 段位道場: 何曲目のノーツか(#NEXTSONG ごと)
	uint8_t flags;		// NF_*
	uint8_t smode = 0;	// この音符を書いた所のスクロールの方式(SCROLL_MODE。#NMSCROLL などは譜面の途中でも切り替わる)
	// 連打の終わり(8)の所の速さと向き。OpenTaiko と同じく、終わりの位置は終わりの所の SCROLL・BPM・#DIRECTION で出す
	// (先頭と終わりの間で SCROLL が変わると帯が伸び縮みし、斜めの角度も先頭と終わりで別になる)
	bool has_end = false;
	uint8_t end_dir = 0;
	float end_speed = 0, end_speed_y = 0, end_bms = 0, end_bms_y = 0;
};

enum NOTE_FLAG {
	NF_DORON = 1,		// OpenTaiko #ENABLEDORON: 音符を見せない(文字は見せる)
};

// ノーツの下に出す文字(TJAPlayer3 の SENotes と同じ決め方)
enum SENOTE_KND {
	SENOTE_DON = 0,		// ドン
	SENOTE_DO,			// ド
	SENOTE_KO,			// コ
	SENOTE_KATSU,		// カッ
	SENOTE_KA,			// カ
	SENOTE_BIG_DON,		// ドン(大)
	SENOTE_BIG_KATSU,	// カッ(大)
	SENOTE_ROLL,		// 連打ーっ!!
	SENOTE_BIG_ROLL,	// 連打ーっ!!(大)
	SENOTE_BALLOON,		// ふうせん
	SENOTE_KUSUDAMA,	// くす玉
	SENOTE_KADON,		// カドン(紫音符)
	SENOTE_FUSE,		// 時爆弾(導火線連打。OpenTaiko の Fuseroll)
	SENOTE_BOMB,		// 爆弾(OpenTaiko の Bomb)
	SENOTE_NUM,
};

struct BarLine {
	double time;
	double beat;
	float speed;
	float speed_y;
	float bms_speed;
	float bms_speed_y;
	uint8_t branch;
	uint8_t dir;
	bool visible;
	uint8_t smode = 0;	// SCROLL_MODE(音符と同じ)
};

// BPM の変わり目(BMSCROLL/HBSCROLL で今の位置を求めるのに使う)
struct TempoPoint {
	double time;
	double beat;
	double bpm;
	uint8_t branch;
	bool bpmchange = false;	// 譜面の始まりと #BPMCHANGE(ノーツの口パクをここから数え直す。OpenTaiko と同じ)
};

// #JPOSSCROLL(判定枠の移動)
struct JposMove {
	double time;
	float duration;		// 秒
	float dx, dy;		// 3DS の画面での移動量(px)
	uint8_t branch;
};

// #LYRIC
struct Lyric {
	double time;
	std::string text;
	uint8_t branch;
};

// 段位道場(#NEXTSONG)の1曲
struct DanSong {
	std::string title, subtitle, genre, wave;
	int scoreinit, scorediff;
	double curtain_time;	// 幕が下りる時刻(#NEXTSONG の位置)
	double start_time;		// 音源を鳴らし始める時刻(幕の 6.2 秒 + 1 秒後。TJAPlayer3 と同じ)
};

// 段位道場の合格条件(EXAM1〜)
enum EXAM_TYPE {
	EXAM_GAUGE = 0,		// g  魂ゲージ(%)
	EXAM_PERFECT,		// jp 良
	EXAM_GOOD,			// jg 可
	EXAM_BAD,			// jb 不可
	EXAM_SCORE,			// s  スコア
	EXAM_ROLL,			// r  連打数
	EXAM_HIT,			// h  叩けた数(良+可+連打)
	EXAM_COMBO,			// c  最大コンボ
	EXAM_ACCURACY,		// a  精度(%)。OpenTaiko: (良×100 + 可×50) ÷ 判定した音符の数
	EXAM_ADLIB,			// ja アドリブを叩いた数(OpenTaiko)
	EXAM_MINE,			// jm 爆弾を叩いた数(OpenTaiko)
};

struct DanExam {
	int type;
	int red, gold;		// 合格 / 金合格 の値
	bool less;			// l: 未満なら合格(既定は m: 以上なら合格)
	int seg;			// OpenTaiko: その曲だけの条件なら曲の番号(-1 = 全体)
};

enum SCROLL_MODE {
	SCROLL_NORMAL = 0,	// #NMSCROLL
	SCROLL_BM,			// #BMSCROLL(拍で位置を決め、SCROLL は無視)
	SCROLL_HB,			// #HBSCROLL(拍で位置を決め、SCROLL も使う)
};

enum GAUGE_INCR {
	GAUGEINCR_NORMAL = 0,	// 1打の増え方を整数に切り捨て(TJAPlayer3 の既定)
	GAUGEINCR_FLOOR,
	GAUGEINCR_ROUND,
	GAUGEINCR_CEILING,
	GAUGEINCR_NOTFIX,
};

enum EVENT_KND {
	EVENT_GOGO_START = 0,
	EVENT_GOGO_END,
	EVENT_SECTION,
	EVENT_LEVELHOLD,
	EVENT_SPLITLANE,	// OpenTaiko: ドンを上・カッを下に分けて流す
	EVENT_MERGELANE,
	EVENT_DORON_ON,		// OpenTaiko #ENABLEDORON: この時刻から画面の音符をすべて隠す
	EVENT_DORON_OFF,
};

struct ChartEvent {
	double time;
	uint8_t type;
	uint8_t branch;
};

// 分岐の条件(OpenTaiko と同じく、1文字目が大文字なら大きい音符だけを数える。s は大文字小文字を区別しない)
enum BRANCH_CONDITION {
	BRANCH_COND_ROLL = 0,		// r  連打の打数(風船は含めない。TJAPlayer3 と同じ)
	BRANCH_COND_PRECISION,		// p  精度(良 + 可×0.5) ÷ 音符数 (%)
	BRANCH_COND_SCORE,			// s  スコア
	BRANCH_COND_NONE,			// 使わない(常に 0)
	BRANCH_COND_KEEP,			// 条件なし(#BRANCHSTART だけ・lc: / lt など): 今の分岐のまま
	BRANCH_COND_PRECISION_BIG,	// P  大きい音符の精度
	BRANCH_COND_PERFECT_RATE,	// pp 良の割合 (%)
	BRANCH_COND_PERFECT_RATE_BIG,	// PP
	BRANCH_COND_PERFECT,		// jp 良の数
	BRANCH_COND_PERFECT_BIG,	// JP(d も OpenTaiko と同じくこれ)
	BRANCH_COND_NICE,			// jg 可の数
	BRANCH_COND_NICE_BIG,		// JG
	BRANCH_COND_BAD,			// jb 不可の数
	BRANCH_COND_BAD_BIG,		// JB
	BRANCH_COND_ROLL_BIG,		// R  大連打の打数
	BRANCH_COND_BALLOON,		// rb 風船・くす玉の打数
	BRANCH_COND_BALLOON_BIG,	// RB くす玉の打数
};

// 分岐の条件の比べ方(#BRANCHSTART の4番目)
enum BRANCH_RANGE {
	BRANCH_RANGE_M = 0,	// m / me / 省略: ≥
	BRANCH_RANGE_L,		// l: <
	BRANCH_RANGE_LE,	// le: ≤
	BRANCH_RANGE_E,		// e: =
	BRANCH_RANGE_MT,	// mt: >
	BRANCH_RANGE_D,		// d: ≠(判定が逆になる)
};

struct BranchPoint {
	double judge_time;	// 分岐を決定する時刻(分岐の1小節前)
	double start_time;	// 分岐区間の開始時刻
	int condition;
	int range;			// BRANCH_RANGE
	double x, y;		// 玄人 / 達人 の条件値
	uint8_t branch;		// この分岐命令自体が属する分岐
};

struct Chart {
	std::string title, subtitle, wave;
	std::string maker, designer;	// MAKER: / このコースの NOTESDESIGNERn:
	std::string bgimage;		// BGIMAGE: 演奏画面の背景画像(TJA からの相対パス)
	double bpm;
	double offset;
	int songvol, sevol;
	int scoreinit, scorediff, scoremode;
	int course, level;
	std::vector<Note> notes;			// 時刻順
	std::vector<BarLine> bars;
	std::vector<ChartEvent> events;		// 時刻順
	std::vector<BranchPoint> branches;	// 時刻順
	std::vector<TempoPoint> tempo;		// 時刻順
	std::vector<JposMove> jpos;			// 時刻順
	std::vector<Lyric> lyrics;			// 時刻順
	std::vector<DanSong> dan;			// 段位道場の曲(空なら普通の譜面)
	std::vector<DanExam> exams;
	int life;			// OpenTaiko の LIFE:(タワー。0 = 既定の 5)
	bool has_branch;
	bool hidden_branch;		// HIDDENBRANCH: 最初に分岐するまで分岐を表示しない
	int scroll_mode;		// SCROLL_MODE: 譜面のどこかで BMSCROLL/HBSCROLL を使っていれば SCROLL_NORMAL 以外(方式は音符ごとの smode)
	int gauge_incr;			// GAUGE_INCR
	double total = -1;		// TOTAL: 全部良の時の魂ゲージの増え方の合計(満タン = 100)。マイナスなら既定
	int level_icon = 0;	// LEVEL の小数(SongEntry::level_icon と同じ)
	double first_time;	// 最初の小節線/ノーツの時刻
	double last_time;	// 最後のノーツの終了時刻
	float first_speed;
	// 譜面に書かれた順で最初の小節線(マイナスの BPM・拍子で時間を巻き戻す譜面では、時刻順の最初とは限らない)
	bool has_first_bar = false;
	double first_bar_time = 0;
	float first_bar_speed = 0;
	double headscroll;	// HEADSCROLL: 最初の SCROLL
};

struct ChartOption {
	double speed;		// はやさ倍率
	double offset;		// ユーザーオフセット(秒)
	double random;		// 0, 0.25, 0.5
	bool swap;			// あべこべ
	int player;			// 1 / 2: STYLE:Double の譜面で遊ぶ側(#START P1 / P2)
};

// ヘッダ部分だけを解析して選曲リスト用の情報を得る
bool tja_scan(SongEntry& song);

// 指定コースの譜面を読み込む。失敗時 false
bool tja_load_chart(const SongEntry& song, int course, const ChartOption& opt, Chart& chart);

int tja_parse_course(const std::string& value);

// 譜面ファイルの種類(拡張子で決める)
enum CHART_FMT {
	FMT_NONE = -1,
	FMT_TJA = 0,	// .tja / .tjf(太鼓さん太郎の形式。tja と同じに読む)
	FMT_TCI,		// OpenTaiko .tci / .optktci(曲の情報 JSON + osu!taiko の譜面)
	FMT_TCM,		// OpenTaiko .tcm / .optktcm(ほかの曲を並べた段位道場 JSON)
	FMT_TCT,		// OpenTaiko .tct / .optktct(ほかの曲の1コースをタワーとして遊ぶ JSON)
	FMT_TJC,		// 太鼓さん次郎 .tjc(ほかの曲を続けて遊ぶコース)
};
int chart_format(const std::string& file);
// 譜面の作者の表示用(そのコースの NOTESDESIGNER、無ければ MAKER)
inline const std::string& song_credit(const SongEntry& s, int course) {
	return course >= 0 && course < COURSE_NUM && !s.designer[course].empty() ? s.designer[course] : s.maker;
}
bool fmt_scan(SongEntry& song, int fmt);
bool fmt_load_chart(const SongEntry& song, int course, const ChartOption& opt, Chart& chart, int fmt);
// TJA の本文(UTF-8)から譜面を読む。text は中で書き換える
bool tja_load_text(const SongEntry& song, std::string& text, int course, const ChartOption& opt, Chart& chart);
void tja_finalize(Chart& chart, const ChartOption& opt);
// 選曲リストから uniqueID の曲を探す(select.cpp)
const SongEntry* song_find_by_uid(const std::string& id);
const std::string& song_root_dir();
