#pragma once
#include "common.h"
#include <string>

// 演奏画面の背景画像(TJA の BGIMAGE:)。PNG / JPEG / BMP を上画面いっぱいに切り抜いて使う
bool bgimage_load(const std::string& path);	// 読めなければ false(背景はいつもの絵のまま)
void bgimage_free();
bool bgimage_ready();
void bgimage_draw(float alpha);

// PNG などを RGBA(1 画素 4 バイト)で読む(ドンちゃんのスキンなど)。使い終わったら image_free
unsigned char* image_load_rgba(const char* path, int* w, int* h);
bool image_size(const char* path, int* w, int* h);	// 大きさだけを調べる(絵として読めなければ false)
void image_free(unsigned char* p);
