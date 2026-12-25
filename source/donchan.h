#pragma once
// 演奏中のキャラクター(ドンちゃん。上画面の左上)。絵と動きは character.txt(形式は anmset.h)
// 本体のものは romfs:/character/、追加のスキンは sdmc:/tjafiles/theme2/character/<フォルダ>/(設定で選ぶ)
#include <string>
#include <vector>
#include "anmset.h"

void donchan_list_skins();							// スキンの一覧を作り直す
const std::vector<SkinEntry>& donchan_skins();
bool donchan_load(const std::string& id);			// id のスキン(無ければ一覧のはじめ)を読む
void donchan_free();
bool donchan_ready();
const std::string& donchan_error();					// 選んだスキンを読めなかった理由(読めたら空)
const std::string& donchan_loaded_id();
int donchan_anim(const char* name);		// 動きの番号(無ければ -1)
int donchan_frames(int anim);			// コマ数
bool donchan_loop(int anim);
float donchan_frames_per_beat();		// 1 拍のコマ数
bool donchan_anim_at_balloon(int anim);	// 風船の位置で描く動きか
bool donchan_anim_at_kusudama(int anim);
void donchan_balloon_mouth(float* x, float* y);	// 風船の口の位置
void donchan_draw(int anim, int frame, float alpha = 1.0f);
