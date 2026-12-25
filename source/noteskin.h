#pragma once
// ノーツのスキン。sdmc:/tjafiles/theme2/note/<フォルダ>/ の PNG で、同じ名前の絵(gfx/ の don.png など)だけを差し替える
#include "anmset.h"
#include <citro2d.h>

void note_list();	// SD の一覧を作り直す
const std::vector<SkinEntry>& note_skins();
// 設定(g_opt.note_on / note_skin / note_random / note_pool)のスキンにする。draw = true なら、ランダムの時に抽選し直す
// reload = true なら、同じスキンでも読み直す
void note_apply(bool draw = false, bool reload = false);
bool note_custom(int sprite);	// この絵(SPRITE_KND)がスキンのものか
// 叩いている間の大きいくす玉などの絵(gfx/kusu.t3s の順の番号)。大きいので、くす玉のある譜面の時だけ読む
void note_kusu_load();
void note_kusu_free();
// スキンの絵があれば返す(無ければ NULL)。cx, cy: 基準点(玉の中心)の、絵の中での割合
const C2D_Image* note_kusu(int i, float* cx = NULL, float* cy = NULL);
const std::string& note_error();	// 読めなかった理由(空なら問題なし)
