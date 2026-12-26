#pragma once
// 紹介動画を撮るための裏機能(make DEMO=1 の時だけ。ふつうのビルドには入らない)
// 曲フォルダの demo.txt に従って、演奏中にスキン・とくしゅを切り替える。スキンは曲を読み込む時に全部読んでおくので、切り替えで止まらない
//   load <char|dancer|note|bg|tone> <枠 1〜3> <id>    枠に読んでおく(枠 0 は設定で選んでいるもの)
//   <歌詞の先頭>|<その歌詞が出てからの秒>|<命令>
//     命令: char・dancer・note・bg・tone <枠> / special <SPECIAL_BIT の値> / dyn <曲の速さ>
//           mine <秒> <%> / aval <秒>(その間の音符だけ、掃海・雪崩にする)
//           view <0 = 元に戻す / 1 = 段位道場 / 2 = タワー>(画面の表示だけをそれぞれのものにする)
#ifdef TJA_DEMO
#define DEMO_BANK 4
#include <string>
void draw_demo_fonts();	// 中国語・韓国語の文字も読んでおく(歌詞で多言語を見せるため)
void donchan_demo_load(int slot, const std::string& id);
void donchan_demo_set(int slot);
void dancer_demo_load(int slot, const std::string& id);
void dancer_demo_set(int slot);
void note_demo_load(int slot, const std::string& id);
void note_demo_set(int slot);
void bgskin_demo_load(int slot, const std::string& id);
void bgskin_demo_set(int slot);
void audio_demo_load(int slot, const std::string& dir);
void audio_demo_set(int slot);
#endif
