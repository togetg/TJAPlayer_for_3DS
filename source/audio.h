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
	SOUND_CLICK,		// 設定やボタンをタッチした音
	SOUND_FAILED,		// 効果音の差し替えの failed.ogg: 段位道場の不合格・かんぺき/タイマーの失敗(無ければ鳴らさない)
	SOUND_DENDENBREAK,	// 同じく dendenbreak.ogg: くす玉を割った(無ければ kusu_fast / kusu_slow)
	SOUND_NUM,			// 効果音のチャンネルは 0..7(8 は曲)
};

// DSPの初期化と効果音の読み込み。DSPが使えない場合 false (以降の音声関数は何もしない)
#define SE_THEME_DIR "sdmc:/tjafiles/theme2/se/"
bool audio_init(bool external_se = false);
// 効果音の差し替え(sdmc:/tjafiles/theme2/se/。ドン・カツは対象外)を切り替えて読み直す
void audio_reload_se(bool external_se);
// 音色: dir(末尾は "/")の don.ogg / ka.ogg をドン・カツの音にする。"" なら戻す。無いファイルは元の音のまま
// 戻り値は、どちらかの音を読めたか(今と同じ dir なら読み直さず、前の結果)
bool audio_set_tone(const std::string& dir);
// 直前の読み込みで sdmc:/tjafiles/theme2/se/ から読めたファイル名("/" の区切りなし、読んだ順)。無ければ 0 個
int se_theme_loaded(const char** names, int max);
bool se_loaded(int id);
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
int music_open(const std::string& path, int buffer_samples, float volume, double start_sec = 0, bool exact = true);	// exact = false: MP3 の途中からの位置は概算でよい(試聴用)
void music_set_volume(float volume);
void music_start();
void music_set_paused(bool paused);
// 曲の速さ(1 = そのまま。音の高さも変わる)。開いている曲と、この後開く曲に効く
void music_set_speed(float speed);
void music_close();			// 再生スレッドを必ず停止・解放する
bool music_is_open();
bool music_buffers_full();	// 曲の先読みがすべて埋まっている(または曲を流していない)
bool music_is_started();
bool music_is_finished();	// 最後まで再生し終えた
double music_time();		// 再生位置(秒)。再生前は 0
int music_check_file(const std::string& path);	// MUSIC_OK / MUSIC_NOT_FOUND / MUSIC_NOT_OGG
