#pragma once
#include "common.h"
#include "tja.h"

struct Genre {
	std::string name;
	std::string path;
	int color;
	int font_color;
	bool opened;
	int parent;			// 入れ子のジャンル(box.def の中の box.def)の親。-1 = 一番上
	int depth;			// 入れ子の深さ(一番上 = 0)
	std::string name_base;	// 言語の指定の無い名前(空なら name をそのまま使う)
	std::string name_loc;	// 言語別の名前(box.def の #TITLEJA など。SongEntry::loc と同じ形)
};

// 設定の言語に合わせて曲名とジャンル名を入れ替える(言語を変えた時。曲フォルダは読み直さない)
void select_relocalize();

extern std::vector<SongEntry> g_songs;
extern std::vector<Genre> g_genres;

// 曲フォルダを走査する。progress は数曲ごとに呼ばれ、false を返すと中断
typedef bool (*ScanProgressFn)(int songs_found);
void select_scan(ScanProgressFn progress, const char* root = NULL);
// キャッシュから一覧を作る(フォルダは読まない)。キャッシュが無ければ false
bool select_load_cache();
// キャッシュはあるが曲フォルダが変わっていて、読み込み画面で一覧を更新する時(select_load_cache の後で使う)
bool select_list_outdated();
// フォルダの確認を裏で始める。変化があれば select_bg_poll(選曲画面で毎フレーム)が一覧を入れ替える
void select_bg_verify_start();
// キャッシュが無い(初めての起動)・曲フォルダが変わった時: 空の一覧で選曲画面を出し、裏で読んだ曲を数秒ごとに写す。
// restore_key の曲が見つかったらカーソルを合わせる(それまでにカーソルを動かしていなければ)
void select_bg_start_initial(const std::string& restore_key);
bool select_bg_incremental();
std::string select_pending_key();	// まだ見つかっていない前回の曲(無ければ "")
bool select_bg_poll();
struct SongEntry;
const SongEntry& select_fresh_song(const SongEntry& s);	// 裏で読み直した新しい情報があればそれ(まだ一覧を入れ替えていない時)、無ければ s
bool select_bg_busy();
// 裏の曲リストの確認を止める/再開する(演奏中は止めて、演奏を重くしない)
void select_bg_pause(bool pause);
void select_bg_hold(bool hold);		// キーボードを開く間、裏の確認を止める
bool select_bg_idle();				// 裏の確認が止まっている(または終わっている)
void select_toast(const std::string& msg, double sec);	// 上画面に一時メッセージを出す(\n で改行)
void select_request_search();		// 検索のキーボードを開く(オプションの検索ボックスから)
const char* select_query();		// 今の検索の文字列(空なら検索していない)
bool select_search_pending();		// 検索のキーボードを開く予定がある
void select_bg_stop();

enum SELECT_RESULT {
	SELRESULT_NONE = 0,
	SELRESULT_START,
	SELRESULT_EXIT,
};

// 上画面に選曲リストを描画し入力を処理する
int select_update(u32 kDown, u32 kRepeat, int* song_id, int* course);
void select_reset_course_mode();
// 検索のキーボードを開く必要があれば開く(描画フレームの外で呼ぶこと)
bool select_handle_search();	// 検索のキーボード(描画フレームの外で呼ぶ)。開いたら true
void select_preview_stop();
std::string select_current_key();				// 今選んでいる曲(保存用)
void select_restore(const std::string& key);	// 保存しておいた曲にカーソルを合わせる	// 選曲画面の曲再生を止める
