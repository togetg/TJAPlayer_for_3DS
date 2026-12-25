#pragma once
#include "common.h"
#include "tja.h"
#include "game.h"

// スコアの記録。TJAPlayer3 と同じく、TJA の隣の「<TJAファイル名>.score.ini」(Shift_JIS)に書く
//   [HiScore.Drums] の HiScore1〜6 がコース(かんたん/ふつう/むずかしい/おに/裏/段位)ごとのハイスコア
//   王冠は TJAPlayer3 に無いので、同じセクションに Crown1〜6 を追加する(TJAPlayer3 は知らない項目を無視する)

enum CROWN_KND {
	CROWN_NONE = 0,
	CROWN_CLEAR,		// 銀
	CROWN_FULLCOMBO,	// 金
	CROWN_DONDAFULL,	// 虹(全て良)
};

struct SongScore {
	volatile bool loaded;
	int hiscore[COURSE_NUM];
	int crown[COURSE_NUM];
};

void score_reset(size_t song_count);		// 曲リストを作り直した時に呼ぶ(読み込みスレッドは止めておくこと)
// 全曲のスコアファイルを裏のスレッドで読む(選曲画面の描画を止めないため)
void score_start_loader();
void score_enable_loader(bool on);	// false の間は score_start_loader しても読まない(曲リストを少しずつ作っている間)
void score_stop_loader();
void score_loader_hold(int level);	// 0 = 普通、1 = 控えめに読む、2 = 読まない(曲を開いている間)
void score_loader_pause(bool pause);	// 演奏中は成績の読み込みを止める
int score_loader_hold_level();	// 今の score_loader_hold の値(裏の曲リスト確認も同じように控える)
const SongScore* score_peek(int song_id);	// まだ読めていなければ NULL
int score_crown_of(const GameResult& r);
// 演奏結果を記録する。戻り値はハイスコアを更新したか
bool score_record(int song_id, int course, const GameResult& r);
