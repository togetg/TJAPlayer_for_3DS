#pragma once
// PNG を 3DS のテクスチャにする共通の処理(ノーツ・背景のスキン)
#include <3ds.h>
#include <citro2d.h>

int tex_pow2(int v);	// v 以上の 2 の累乗(8 以上)
// RGBA(1 画素 4 バイト)の絵を、テクスチャの (x, y) に書く。まわり 1 画素も端の色で埋める(拡大した時に隣の色がにじまないように)
void tex_blit(C3D_Tex* tex, int x, int y, const unsigned char* img, int w, int h);
void tex_sub(const C3D_Tex* tex, int x, int y, int w, int h, Tex3DS_SubTexture* sub);
