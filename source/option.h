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

struct Options {
	int lang;
	int buffer_size;
	bool autoplay;
	bool stealth;
	bool swap;
	bool disp_fps;
	bool preview;		// 選曲画面で曲を流す
	bool disp_title;	// 演奏画面: 曲名・コースのパネル
	bool disp_progress;	// 演奏画面: 進み具合のバー
	bool disp_judge_count;	// 演奏画面: 良・可・不可・連打数
	bool disp_senote;		// 演奏画面: ノーツの下のドン・カツの文字
	bool note_anim;			// 演奏画面: ノーツの口を拍に合わせてパクパクさせる
	bool shinuchi;			// 真打配点(OpenTaiko の既定と同じ。全部良で約100万点)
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
extern const u32 KEYMAP_MASK[KEYMAP_NUM];

void option_init_default();
void option_load();
void option_save_if_changed();

// 下画面のオプション画面(タッチ操作)
void option_draw(const touchPosition& tp, u32 kDown);
bool option_handle_input();	// 数値入力のキーボード(描画フレームの外で呼ぶ)。開いたら true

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
	TEXT_NUM,
};

const char* tr(int id);
// 設定の言語のコード("ja" "en" … "zh" "zh_tw" "ko")。OpenTaiko の TITLEJA や <lang ja> などに使う
const char* lang_code();
// 設定の言語のものが無い時に次に探すコード(繁体字 → 簡体字)。無ければ NULL
const char* lang_code_fallback();
// 曲名などの言語別の命令名(prefix + 大文字のコード。例: "TITLE" → "TITLEZH_TW")。fallback が true なら次に探す方(無ければ "")
std::string lang_key(const char* prefix, bool fallback = false);
