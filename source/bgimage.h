#pragma once
#include "common.h"
#include <string>

// 演奏画面の背景画像(TJA の BGIMAGE:)。PNG / JPEG / BMP を上画面いっぱいに切り抜いて使う
bool bgimage_load(const std::string& path);	// 読めなければ false(背景はいつもの絵のまま)
void bgimage_free();
bool bgimage_ready();
void bgimage_draw(float alpha);
