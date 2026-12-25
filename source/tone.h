#pragma once
// 音色(ドン・カツの音)の選択
// 追加の音色は sdmc:/tjafiles/theme2/tone/<フォルダ>/ の don.ogg / ka.ogg(名前は tone.txt の name の行。無ければフォルダ名)
#include "anmset.h"

void tone_list();	// SD の音色の一覧を作り直す
const std::vector<SkinEntry>& tones();
// 設定(g_opt.tone_on / tone / tone_random / tone_pool)の音色にする。draw = true なら、ランダムの時に抽選し直す
// 戻り値は、選んだ音色の音が 1 つも読めなかった時だけ false
bool tone_apply(bool draw = false);
