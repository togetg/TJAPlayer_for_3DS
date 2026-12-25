#pragma once
// 背景のスキン。sdmc:/tjafiles/theme2/bg/<フォルダ>/ の PNG(形式は docs/SKIN.md)
//   bg.png(上画面の全体)・up.png(上の帯。横に流れる)・up2.png(その手前で流れる飾り)・down.png(下の帯)・bottom.png(下画面)
//   それぞれ _clear を付けた絵はノルマに届いている間、_gogo を付けた絵はゴーゴータイムの間に出す
#include "anmset.h"

void bgskin_list();
const std::vector<SkinEntry>& bg_skins();
void bgskin_apply(bool draw = false, bool reload = false);	// note_apply と同じ
const std::string& bgskin_error();
bool bgskin_top_ready();	// 上画面の絵がある
void bgskin_reset();		// 曲の始めの状態(ノルマ前)に戻す
void bgskin_state(bool clear, bool gogo);	// 毎フレーム、今の状態を伝える
void bgskin_draw_top();
bool bgskin_draw_bottom();	// 下画面の絵が無ければ何も描かずに false
void bgskin_draw_preview(float x, float y, float h, float screen_w);	// 設定画面の小さい見本(上画面の形。幅は h * 5 / 3)
