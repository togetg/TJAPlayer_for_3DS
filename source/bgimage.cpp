#include "bgimage.h"
#include <citro2d.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_BMP
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#pragma GCC diagnostic ignored "-Wsign-compare"
#include "stb_image.h"
#pragma GCC diagnostic pop

#define BG_W TOP_WIDTH			// 400
#define BG_H TOP_HEIGHT			// 240
#define BG_TW 512
#define BG_TH 256
#define BG_MAX_PIXELS (4096 * 4096)

static C3D_Tex g_tex;
static Tex3DS_SubTexture g_sub;
static bool g_ready = false;

// 8x8 タイル内の並び(Z 字)
static inline u32 morton8(u32 x, u32 y) {
	x = (x | (x << 2)) & 0x33; x = (x | (x << 1)) & 0x55;
	y = (y | (y << 2)) & 0x33; y = (y | (y << 1)) & 0x55;
	return x | (y << 1);
}

bool bgimage_load(const std::string& path) {

	bgimage_free();
	if (path.empty()) return false;
	FILE* fp = fopen(path.c_str(), "rb");
	if (!fp) return false;
	int w, h, comp;
	if (!stbi_info_from_file(fp, &w, &h, &comp) || w <= 0 || h <= 0 || (long long)w * h > BG_MAX_PIXELS) {
		fclose(fp);
		return false;
	}
	unsigned char* img = stbi_load_from_file(fp, &w, &h, &comp, 3);
	fclose(fp);
	if (!img) return false;

	if (!C3D_TexInit(&g_tex, BG_TW, BG_TH, GPU_RGBA8)) {
		stbi_image_free(img);
		return false;
	}
	memset(g_tex.data, 0, g_tex.size);

	// 上画面(5:3)を覆うように拡大縮小して、はみ出す所は真ん中で切る
	double sc = (double)w / BG_W;
	if ((double)h / BG_H < sc) sc = (double)h / BG_H;
	double ox = (w - BG_W * sc) / 2, oy = (h - BG_H * sc) / 2;
	u32* dst = (u32*)g_tex.data;
	for (int y = 0; y < BG_H; y++) {
		int y0 = (int)(oy + y * sc), y1 = (int)(oy + (y + 1) * sc);
		if (y1 <= y0) y1 = y0 + 1;
		if (y1 > h) y1 = h;
		if (y0 >= h) y0 = h - 1;
		int ystep = (y1 - y0 + 3) / 4;	// 1 画素に使う元の画素は縦横 4 つまで(重くならないよう間引く)
		for (int x = 0; x < BG_W; x++) {
			int x0 = (int)(ox + x * sc), x1 = (int)(ox + (x + 1) * sc);
			if (x1 <= x0) x1 = x0 + 1;
			if (x1 > w) x1 = w;
			if (x0 >= w) x0 = w - 1;
			int xstep = (x1 - x0 + 3) / 4;
			u32 r = 0, g = 0, b = 0, n = 0;
			for (int sy = y0; sy < y1; sy += ystep) {
				const unsigned char* p = img + ((size_t)sy * w + x0) * 3;
				for (int sx = x0; sx < x1; sx += xstep, p += xstep * 3) {
					r += p[0]; g += p[1]; b += p[2]; n++;
				}
			}
			if (n == 0) n = 1;
			u32 off = (((y >> 3) * (BG_TW >> 3) + (x >> 3)) << 6) + morton8(x & 7, y & 7);
			dst[off] = ((r / n) << 24) | ((g / n) << 16) | ((b / n) << 8) | 0xFF;
		}
	}
	stbi_image_free(img);
	C3D_TexFlush(&g_tex);
	C3D_TexSetFilter(&g_tex, GPU_LINEAR, GPU_LINEAR);

	g_sub.width = BG_W;
	g_sub.height = BG_H;
	g_sub.left = 0.0f;
	g_sub.top = 1.0f;
	g_sub.right = (float)BG_W / BG_TW;
	g_sub.bottom = 1.0f - (float)BG_H / BG_TH;
	g_ready = true;
	return true;
}

void bgimage_free() {
	if (g_ready) C3D_TexDelete(&g_tex);
	g_ready = false;
}

bool bgimage_ready() {
	return g_ready;
}

void bgimage_draw(float alpha) {

	if (!g_ready) return;
	C2D_Image im = { &g_tex, &g_sub };
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha);
	C2D_DrawImageAt(im, 0, 0, 0.0f, alpha < 1.0f ? &tint : NULL, 1.0f, 1.0f);
}

unsigned char* image_load_rgba(const char* path, int* w, int* h) {
	int comp;
	return stbi_load(path, w, h, &comp, 4);
}

bool image_size(const char* path, int* w, int* h) {
	int comp;
	return stbi_info(path, w, h, &comp) != 0;
}

void image_free(unsigned char* p) {
	if (p) stbi_image_free(p);
}
