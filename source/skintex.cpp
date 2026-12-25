#include "skintex.h"

static inline u32 morton8(u32 x, u32 y) {
	x = (x | (x << 2)) & 0x33; x = (x | (x << 1)) & 0x55;
	y = (y | (y << 2)) & 0x33; y = (y | (y << 1)) & 0x55;
	return x | (y << 1);
}

int tex_pow2(int v) { int p = 8; while (p < v) p <<= 1; return p; }

void tex_blit(C3D_Tex* tex, int x, int y, const unsigned char* img, int w, int h) {
	u32* dst = (u32*)tex->data;
	for (int j = -1; j <= h; j++) {
		const int ty = y + j;
		if (ty < 0 || ty >= tex->height) continue;
		const int sy = j < 0 ? 0 : j >= h ? h - 1 : j;
		for (int i = -1; i <= w; i++) {
			const int tx = x + i;
			if (tx < 0 || tx >= tex->width) continue;
			const unsigned char* p = img + ((size_t)sy * w + (i < 0 ? 0 : i >= w ? w - 1 : i)) * 4;
			const u32 off = (((ty >> 3) * (tex->width >> 3) + (tx >> 3)) << 6) + morton8(tx & 7, ty & 7);
			dst[off] = ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
		}
	}
}

void tex_sub(const C3D_Tex* tex, int x, int y, int w, int h, Tex3DS_SubTexture* sub) {
	sub->width = w; sub->height = h;
	sub->left = (float)x / tex->width;
	sub->right = (float)(x + w) / tex->width;
	sub->top = 1.0f - (float)y / tex->height;
	sub->bottom = 1.0f - (float)(y + h) / tex->height;
}
