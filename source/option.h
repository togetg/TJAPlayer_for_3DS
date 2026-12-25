#pragma once
#include "common.h"

enum LANG_KND {
	LANG_JP = 0,
	LANG_EN,
	LANG_ES,
	LANG_FR,
	LANG_DE,
	LANG_IT,
	LANG_PT,
	LANG_NL,
	LANG_RU,
	LANG_ZH,		// 中国語(簡体字)
	LANG_TW,		// 中国語(繁体字)
	LANG_KO,
	LANG_NUM,
};

enum KEYMAP_VALUE {
	KEYMAP_NONE = 0,
	KEYMAP_DON,
	KEYMAP_KATSU,
};

enum KEYMAP_ID {
	KM_A = 0, KM_B, KM_X, KM_Y, KM_R, KM_ZR, KM_L, KM_ZL,
	KM_DUP, KM_DDOWN, KM_DRIGHT, KM_DLEFT,
	KM_CPAD_UP, KM_CPAD_DOWN, KM_CPAD_RIGHT, KM_CPAD_LEFT,
	KM_CSTICK_UP, KM_CSTICK_DOWN, KM_CSTICK_RIGHT, KM_CSTICK_LEFT,
	KEYMAP_NUM,
};

// とくしゅ
enum SPECIAL_MODE {
	SPECIAL_NONE = 0,
	SPECIAL_TOKKUN,		// とっくん: 不可を出すと最初からやり直し
	SPECIAL_KANPEKI,	// かんぺき: 不可を出すとそこで終わり(クリア失敗)
	SPECIAL_DORON,		// ドロン: 音符を隠す(ドン・カツの文字は出す)
	SPECIAL_STEALTH,	// ステルス: 音符も文字も隠す
	// ここから OpenTaiko の MOD
	SPECIAL_HIDDEN,		// ヒドゥン: 判定枠に近づくと音符が消えていく
	SPECIAL_FLASHLIGHT,	// フラッシュライト: 判定枠のまわりの光の輪の中だけ見える(コンボで輪が小さくなる)
	SPECIAL_TIMED,		// タイマー: 音符が流れている間に時間が減り、良い演奏で戻る。0 で失敗
	SPECIAL_TIMED_HARD,	// タイマー(激辛)
	SPECIAL_JUST,		// 厳密: 可が不可になる
	SPECIAL_SAFE,		// 無難: 可が良になる
	SPECIAL_AVALANCHE,	// 雪崩: 音符ごとに流れる速さがばらばら
	SPECIAL_MINESWEEPER,	// 掃海: 一部の音符が爆弾になる
	SPECIAL_DYNAMIC_BEAT,	// ダイナミックビート: うまく叩くと曲が速くなり、ミスすると遅くなる
	SPECIAL_TIGHT,		// タイト: 音符の無い所で叩くと不可
	SPECIAL_PRACTICE,	// れんしゅう: OpenTaiko の特訓モード(小節の移動・曲の速さ・しおり・分岐の固定)
	SPECIAL_NUM,
};
// とくしゅは重ねて選べる(SPECIAL_MODE の番号のビット)。同じ組(とっくん・かんぺき / タイマー / 見え方 / 判定)の中は 1 つだけ
#define SONG_SPEED_MAX 3.0	// 曲のはやさの上限(ダイナミックビートと掛けても、これを超えない)
#define SPECIAL_BIT(m) (1u << (m))
#define SPECIAL_ALL ((1u << SPECIAL_NUM) - 2u)
int special_group(int m);						// 組(-1 = 組なし)
unsigned special_toggle(unsigned mask, int m);	// m を入れる・外す(入れる時は同じ組の他を外す)
unsigned special_sanitize(unsigned mask);		// 同じ組に 2 つ以上あれば 1 つにする

// 選曲画面の並べ替え(ジャンルのフォルダの中で並べ替える)
enum SORT_KND {
	SORT_FOLDER = 0,	// フォルダとファイルの名前の順
	SORT_TITLE,
	SORT_SUBTITLE,
	SORT_LEVEL_DESC,
	SORT_LEVEL_ASC,
	SORT_NUM,
};

struct Options {
	int lang;
	int song_sort;		// 選曲画面の並べ替え(SORT_KND)
	int buffer_size;
	bool autoplay;
	bool swap;
	bool disp_fps;
	bool preview;		// 選曲画面で曲を流す
	double song_speed;	// 曲のはやさ(0.5〜3.0。小数第三位まで)
	bool disp_key_guide;	// 選曲画面の上画面の下に、ボタンの説明(操作ガイド)を出す
	bool exse;			// 効果音の差し替え(TJAP と同じ "exse"。sdmc:/tjafiles/theme2/ の音を使う)
	bool resume_count;	// ポーズから再開する時に 3 秒のカウントダウンを入れる
	bool disp_title;	// 演奏画面: 曲名・コースのパネル
	bool title_top;		//   それを上(ゲージの上)に置く
	bool disp_progress;	// 演奏画面: 進み具合のバー
	bool progress_top;	//   それを上(ゲージの上)に置く
	bool disp_judge_count;	// 演奏画面: 良・可・不可・連打数
	bool judge_top;		//   それを上(曲名と進み具合の間)に置く
	bool disp_senote;		// 演奏画面: ノーツの下のドン・カツの文字
	bool disp_don;			// 演奏画面: キャラクター(ドンちゃん)を出す
	std::string char_skin;	// キャラクターのスキン("romfs:" = 本体、"sd:<フォルダ>")
	bool disp_dancer;		// 演奏画面: 踊り子を出す
	std::string dancer_skin;	// 踊り子のスキン
	bool char_random, dancer_random;	// 曲ごとに、下の中から抽選する
	std::vector<std::string> char_pool, dancer_pool;	// 抽選に入れるスキンの id
	bool tone_on;			// 音色を選んでいる(false = 通常)
	std::string tone;		//   音色("sd:<フォルダ>")
	bool tone_random;		//   曲ごとに tone_pool の中から抽選する
	std::vector<std::string> tone_pool;
	bool note_on;			// ノーツのスキンを選んでいる(false = 通常)
	std::string note_skin;
	bool note_random;
	std::vector<std::string> note_pool;
	bool bg_on;				// 背景のスキンを選んでいる(false = 通常)
	std::string bg_skin;
	bool bg_random;
	std::vector<std::string> bg_pool;
	bool note_anim;			// 演奏画面: ノーツの口を拍に合わせてパクパクさせる
	bool shinuchi;			// 真打配点(OpenTaiko の既定と同じ。全部良で約100万点)
	unsigned special;		// とくしゅ(SPECIAL_BIT の組み合わせ。0 = なし。れんしゅうのビットは使わず practice で持つ)
	bool practice;			// れんしゅう(OpenTaiko の特訓モード)
	bool branch_guide;		// 演奏画面: 譜面分岐ガイド(分岐の条件の値・次の分岐)
	int player;				// 1P / 2P(STYLE:Double の譜面で #START P1 / P2 のどちらを遊ぶか)
	double random;
	double speed;
	double offset;
	double judge_perfect;
	double judge_nice;
	double judge_bad;
	int keymap[KEYMAP_NUM];
	std::string last_song;	// 前回選んでいた曲(TJA のパス)。ジャンル見出しなら "genre:" + フォルダのパス
};

extern Options g_opt;
// 曲のはやさの表示(x1.0 / x1.25 / x1.234 のように、小数は 1〜3 桁)
std::string song_speed_text(double v);
extern const u32 KEYMAP_MASK[KEYMAP_NUM];

void option_init_default();
void option_load();
void option_save_if_changed();

// 下画面のオプション画面(タッチ操作)
void option_draw(const touchPosition& tp, u32 kDown);
bool option_handle_input();
bool option_calib_requested();
bool option_input_pending();	// 数値入力のキーボードを開く予定がある	// オフセット調整の開始がタッチされた(読むと戻る)	// 数値入力のキーボード(描画フレームの外で呼ぶ)。開いたら true

enum TEXT_KND {
	TEXT_ON,
	TEXT_OFF,
	TEXT_EASY,
	TEXT_NORMAL,
	TEXT_HARD,
	TEXT_ONI,
	TEXT_AUTO,
	TEXT_SPEED,
	TEXT_X1,
	TEXT_X2,
	TEXT_X3,
	TEXT_X4,
	TEXT_STELTH,
	TEXT_SWAP,
	TEXT_RANDOM,
	TEXT_R25,
	TEXT_R50,
	TEXT_LANG,
	TEXT_JP,
	TEXT_EN,
	TEXT_ES,
	TEXT_BUFFERSIZE,
	TEXT_RESET,
	TEXT_DISP_FPS,
	TEXT_BUTTON_MAPPING,
	TEXT_SCORE,
	TEXT_MAXCOMBO,
	TEXT_PERFECT,
	TEXT_NICE,
	TEXT_BAD,
	TEXT_ROLLCOUNT,
	TEXT_PRESSSTART,
	TEXT_CONTINUE,
	TEXT_STARTOVER,
	TEXT_RETURNSELECT,
	TEXT_WARNING_DSP1,
	TEXT_WARNING_WAVE_NO_EXIST,
	TEXT_WARNING_WAVE_NOT_OGG,
	TEXT_EDIT,
	TEXT_LOADING,
	TEXT_WARNING_NO_SONGS,
	TEXT_WARNING_CHART_ERROR,
	TEXT_SONGS_FOUND,
	TEXT_EXIT_HINT,
	TEXT_HINT_OK,
	TEXT_HINT_BACK,
	TEXT_HINT_SKIP,
	TEXT_HINT_EXIT,
	TEXT_TAB_BASIC,
	TEXT_TAB_DETAIL,
	TEXT_TAB_JUDGE,
	TEXT_TAB_KEYS,
	TEXT_PAUSE,
	TEXT_JUDGE_HINT,
	TEXT_KEYS_HINT,
	TEXT_SEARCH,
	TEXT_SEARCH_HINT,
	TEXT_SEARCH_NOT_FOUND,
	TEXT_SEARCH_CLEAR,
	TEXT_PREVIEW,
	TEXT_TAB_DISPLAY,
	TEXT_DISP_TITLE,
	TEXT_DISP_PROGRESS,
	TEXT_DISP_JUDGE_COUNT,
	TEXT_DISP_HINT,
	TEXT_DISP_SENOTE,
	TEXT_HINT_CLOSE,	// 選曲画面: SELECT でジャンルを閉じる
	TEXT_DAN,			// 段位道場
	TEXT_DAN_PASS,
	TEXT_DAN_GOLD,
	TEXT_DAN_FAIL,
	TEXT_EXAM_GAUGE,	// 段位道場の条件(EXAM の g / jp / jg / jb / s / r / h / c)
	TEXT_EXAM_PERFECT,
	TEXT_EXAM_GOOD,
	TEXT_EXAM_BAD,
	TEXT_EXAM_SCORE,
	TEXT_EXAM_ROLL,
	TEXT_EXAM_HIT,
	TEXT_EXAM_COMBO,
	TEXT_TOWER,			// OpenTaiko のタワー
	TEXT_EXAM_SONG,		// その曲だけの条件の印
	TEXT_CHARTER,		// 譜面の作者(MAKER / NOTESDESIGNER)
	TEXT_EXAM_ACCURACY,	// 段位道場の条件(OpenTaiko の a / ja / jm)
	TEXT_EXAM_ADLIB,
	TEXT_EXAM_MINE,
	TEXT_NO_WAVE,
	TEXT_LIST_CHECKING,
	TEXT_LIST_UPDATING,
	TEXT_LIST_UPDATED,
	TEXT_SNAKE_CLEAR,	// ミニゲーム(ヘビ)
	TEXT_SNAKE_HINT,
	TEXT_SNAKE_RETRY,
	TEXT_SNAKE_BACK,
	TEXT_DAN_SHORT,		// 演奏画面の段位道場の印
	TEXT_DAN_SONG_NO,	// 段位道場の何曲目か(%d / %d)
	TEXT_DISP_NOTE_ANIM,	// ノーツの口パク
	TEXT_SCORE_MODE,	// 配点(通常 / 真打)
	TEXT_SCORE_NORMAL,
	TEXT_SCORE_SHINUCHI,
	TEXT_PLAYER,		// 1P / 2P
	TEXT_SPECIAL,		// とくしゅ(なし / とっくん / かんぺき / ドロン)
	TEXT_TOKKUN,
	TEXT_KANPEKI,
	TEXT_DORON,
	TEXT_HIDDEN,
	TEXT_FLASHLIGHT,
	TEXT_TIMED,
	TEXT_TIMED_HARD,
	TEXT_JUST,
	TEXT_SAFE,
	TEXT_AVALANCHE,
	TEXT_MINESWEEPER,
	TEXT_DYNAMIC_BEAT,
	TEXT_TIGHT,
	TEXT_PRACTICE,
	TEXT_PR_MEASURE,
	TEXT_PR_SONG_SPEED,
	TEXT_PR_BOOKMARK,
	TEXT_PR_BRANCH,
	TEXT_BR_AUTO,
	TEXT_BR_NORMAL,
	TEXT_BR_EXPERT,
	TEXT_BR_MASTER,
	TEXT_PR_HINT,
	TEXT_BRANCH_GUIDE,
	TEXT_BG_NEXT,
	TEXT_BG_KEEP,
	TEXT_CALIB,
	TEXT_CALIB_HINT,
	TEXT_CALIB_SAVE,
	TEXT_CALIB_RESULT,
	TEXT_CALIB_START,
	TEXT_SP_DESC,		// とくしゅの説明(SPECIAL_MODE の順に SPECIAL_NUM 個)
	TEXT_SP_DESC_END = TEXT_SP_DESC + SPECIAL_NUM - 1,
	TEXT_KB_OPENING,
	TEXT_RESUME_COUNT,
	TEXT_EXSE,
	TEXT_KEY_GUIDE,
	TEXT_OMAKASE,
	TEXT_ALL_SONGS,
	TEXT_EXSE_LOADED,
	TEXT_EXSE_NONE,
	TEXT_FAVORITES,
	TEXT_FAV_ADDED,
	TEXT_FAV_REMOVED,
	TEXT_DISP_DON,
	TEXT_DISP_DANCER,
	TEXT_POS_BOTTOM,
	TEXT_POS_TOP,
	TEXT_TONE,
	TEXT_NOTE_SKIN,
	TEXT_BG_SKIN,
	TEXT_CLOSE,
	TEXT_SORT,			// 選曲画面の並べ替え(SORT_KND の順)
	TEXT_SORT_FOLDER,
	TEXT_SORT_TITLE,
	TEXT_SORT_SUBTITLE,
	TEXT_SORT_LEVEL_DESC,
	TEXT_SORT_LEVEL_ASC,
	TEXT_BC_BIG,		// 分岐ガイドの条件: 大きい音符だけの時(%s = 条件の名前)
	TEXT_BC_PERFECT_RATE,
	TEXT_BC_ROLL_BIG,
	TEXT_BC_BALLOON,
	TEXT_BC_KUSUDAMA,
	TEXT_RANGE_M,		// 比べ方(BRANCH_RANGE の順。%s = 値)
	TEXT_RANGE_L,
	TEXT_RANGE_LE,
	TEXT_RANGE_E,
	TEXT_RANGE_MT,
	TEXT_RANGE_D,
	TEXT_BG_HOLD,		// #LEVELHOLD
	TEXT_BG_END,
	TEXT_NUM,
};

const char* tr(int id);
// 設定の言語のコード("ja" "en" … "zh" "zh_tw" "ko")。OpenTaiko の TITLEJA や <lang ja> などに使う
const char* lang_code();
// 設定の言語のものが無い時に次に探すコード(繁体字 → 簡体字)。無ければ NULL
const char* lang_code_fallback();
// 曲名などの言語別の命令名(prefix + 大文字のコード。例: "TITLE" → "TITLEZH_TW")。fallback が true なら次に探す方(無ければ "")
std::string lang_key(const char* prefix, bool fallback = false);
