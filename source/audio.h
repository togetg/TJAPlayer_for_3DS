#pragma once
#include "common.h"

enum SOUND_KND {
	SOUND_DON = 0,
	SOUND_KATSU,
	SOUND_BALLOONBREAK,
	SOUND_COUNTDOWN,	// ポーズ解除のカウントダウン
	SOUND_KUSU_FAST,	// くす玉を割った(早く / 遅く)
	SOUND_KUSU_SLOW,
	SOUND_KUSU_BAD,
	SOUND_BOMB,
	SOUND_END_CLEAR,	// 曲の終わりの演出(クリア成功 / フルコンボ / クリア失敗)
	SOUND_END_FULLCOMBO,
	SOUND_END_FAILED,
	SOUND_NUM,			// 効果音のチャンネルは 0..7(8 は曲)
};

// DSPの初期化と効果音の読み込み。DSPが使えない場合 false (以降の音声関数は何もしない)
bool audio_init();
void audio_exit();
bool audio_available();

void se_play(int id);
void se_set_volume(float vol);

enum MUSIC_OPEN_RESULT {
	MUSIC_OK = 0,
	MUSIC_NOT_FOUND,
	MUSIC_NOT_OGG,
	MUSIC_NO_DSP,
};

// 音源を開いて先頭を先読みする(まだ再生しない)
// start_sec: 曲のどこから再生するか(選曲画面のプレビュー用。MP3 は概算の位置になる)
int music_open(const std::string& path, int buffer_samples, float volume, double start_sec = 0);
void music_set_volume(float volume);
void music_start();
void music_set_paused(bool paused);
void music_close();			// 再生スレッドを必ず停止・解放する
bool music_is_open();
bool music_buffers_full();	// 曲の先読みがすべて埋まっている(または曲を流していない)
bool music_is_started();
bool music_is_finished();	// 最後まで再生し終えた
double music_time();		// 再生位置(秒)。再生前は 0
int music_check_file(const std::string& path);	// MUSIC_OK / MUSIC_NOT_FOUND / MUSIC_NOT_OGG
