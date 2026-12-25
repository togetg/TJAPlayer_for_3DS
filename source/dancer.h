#pragma once
// 演奏中の踊り子(上画面の下、曲名・進み具合より奥)。絵と動きは dancer.txt(形式は anmset.h と docs/SKIN.md)
// 本体のものは romfs:/dancer/、追加のスキンは sdmc:/tjafiles/theme2/dancer/<フォルダ>/(設定で選ぶ)
#include <string>
#include <vector>
#include "anmset.h"

void dancer_list_skins();
const std::vector<SkinEntry>& dancer_skins();
bool dancer_load(const std::string& id);	// id のスキン(無ければ一覧のはじめ)を読む
void dancer_free();
bool dancer_ready();
const std::string& dancer_loaded_id();
const std::string& dancer_error();			// 選んだスキンを読めなかった理由(読めたら空)
void dancer_shuffle();						// 場所ごとの踊り子を決め直す(曲を始める時)
void dancer_reset();						// 曲の始め: だれもいない所から
// loop_beat: 踊りを合わせる拍(曲の拍)。beat: 出入りの動きを進める拍(いつも増える)。
// ratio: 魂ゲージのクリアの線に対する割合(1 = クリア)
void dancer_draw(double loop_beat, double beat, float ratio);
