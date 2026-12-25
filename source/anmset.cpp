// 絵と動きのセット(キャラクター・踊り子のスキン)。形式は anmset.h
#include "anmset.h"
#include "bgimage.h"
#include "common.h"
#include "option.h"
#include "util.h"
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>

#define PAGE_H 512

static inline u32 morton8(u32 x, u32 y) {
	x = (x | (x << 2)) & 0x33; x = (x | (x << 1)) & 0x55;
	y = (y | (y << 2)) & 0x33; y = (y | (y << 1)) & 0x55;
	return x | (y << 1);
}

static int pow2_at_least(int v) { int p = 8; while (p < v) p <<= 1; return p; }

bool AnmSet::fail(int line, const std::string& jp, const std::string& en) {
	const std::string msg = g_opt.lang == LANG_JP ? jp : en;
	std::string where = m_txt;
	if (line > 0) where += (g_opt.lang == LANG_JP ? " " + std::to_string(line) + "行目" : " line " + std::to_string(line));
	free();
	m_error = where + ": " + msg;
	return false;
}

bool AnmSet::load_image(const std::string& path, int page_h) {
	int w, h;
	unsigned char* img = image_load_rgba(path.c_str(), &w, &h);
	if (!img) return false;
	if (w > 1024 || h > 4096) { image_free(img); return false; }
	m_img_w = w; m_img_h = h;
	m_tex_w = pow2_at_least(w);
	for (int y0 = 0; y0 < h; y0 += page_h) {
		int ph = h - y0 < page_h ? h - y0 : page_h;
		int th = pow2_at_least(ph);
		C3D_Tex tex;
		if (!C3D_TexInit(&tex, m_tex_w, th, GPU_RGBA8)) { image_free(img); return false; }
		memset(tex.data, 0, tex.size);
		u32* dst = (u32*)tex.data;
		for (int y = 0; y < ph; y++) {
			const unsigned char* p = img + ((size_t)(y0 + y) * w) * 4;
			for (int x = 0; x < w; x++, p += 4) {
				u32 off = (((y >> 3) * (m_tex_w >> 3) + (x >> 3)) << 6) + morton8(x & 7, y & 7);
				dst[off] = ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
			}
		}
		C3D_TexFlush(&tex);
		C3D_TexSetFilter(&tex, GPU_LINEAR, GPU_LINEAR);
		C3D_TexSetWrap(&tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
		m_pages.push_back(tex);
		m_page_h.push_back(th);
	}
	image_free(img);
	return true;
}

// 数として読む(nan・inf や大きすぎる値は 0)
static float num(const std::string& s) {
	const double v = atof(s.c_str());
	return v > -1e6 && v < 1e6 ? (float)v : 0;
}

#define TXT_MAX (1024 * 1024)
static bool read_all(const std::string& path, std::string& all) {
	FILE* f = fopen(path.c_str(), "rb");
	if (!f) return false;
	char buf[4096];
	size_t n;
	while (all.size() < TXT_MAX && (n = fread(buf, 1, sizeof(buf), f)) > 0) all.append(buf, n);
	fclose(f);
	return true;
}

// 1 行を空白で区切る
static void split(const std::string& line, std::vector<std::string>& tok) {
	tok.clear();
	for (size_t i = 0; i < line.size();) {
		while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) i++;
		size_t j = i;
		while (j < line.size() && line[j] != ' ' && line[j] != '\t') j++;
		if (j > i) tok.push_back(line.substr(i, j - i));
		i = j;
	}
}

// name / name_<言語> の行か(言語は小文字にして返す。name だけなら空)
static bool is_name_key(const std::string& key, std::string* lang) {
	if (key.compare(0, 4, "name") != 0 || (key.size() > 4 && key[4] != '_')) return false;
	lang->clear();
	for (size_t i = 5; i < key.size(); i++) *lang += key[i] == '-' ? '_' : (char)tolower((unsigned char)key[i]);
	return true;
}

bool AnmSet::load(const std::string& dir, const char* txt) {
	free();
	m_txt = txt;
	std::string all;
	if (!read_all(dir + txt, all)) return fail(0, "ファイルがありません", "file not found");
	if (all.compare(0, 3, "\xEF\xBB\xBF") == 0) all.erase(0, 3);	// BOM
	std::string image;
	float grid[4] = { 0, 0, 0, 0 };	// マスの大きさと原点
	int line_no = 0;
	std::vector<int> anim_line;
	std::vector<std::string> tok;
	size_t a = 0;
	while (a < all.size()) {
		size_t b = all.find('\n', a);
		if (b == std::string::npos) b = all.size();
		std::string line = all.substr(a, b - a);
		a = b + 1;
		line_no++;
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (line.empty() || line[0] == '#') continue;
		split(line, tok);
		if (tok.empty()) continue;
		const std::string& k = tok[0];
		std::string lang;
		if (is_name_key(k, &lang)) continue;	// 名前は一覧を作る時に読む(read_names)
		if (k == "image" && tok.size() >= 2) image = tok[1];
		else if (k == "beat" && tok.size() >= 2) { m_fpb = num(tok[1]); if (m_fpb <= 0) m_fpb = 40; }
		else if (k == "grid" && tok.size() >= 3) {
			grid[0] = (float)atoi(tok[1].c_str()); grid[1] = (float)atoi(tok[2].c_str());
			if (grid[0] < 1 || grid[1] < 1 || grid[1] > PAGE_H) return fail(line_no, "grid の大きさが正しくありません(高さは 512 まで)", "bad grid size (height max 512)");
			grid[2] = tok.size() >= 5 ? num(tok[3]) : grid[0] / 2;
			grid[3] = tok.size() >= 5 ? num(tok[4]) : grid[1];
		}
		else if (k == "pos" && tok.size() >= 4) {
			// 同じ名前があれば書き換える(anim の行が先にあると、(0, 0) で登録済みになっている)
			size_t p = 0;
			while (p < m_pos_names.size() && m_pos_names[p] != tok[1]) p++;
			if (p == m_pos_names.size()) { m_pos_names.push_back(tok[1]); m_pos_xy.push_back(0); m_pos_xy.push_back(0); }
			m_pos_xy[p * 2] = num(tok[2]);
			m_pos_xy[p * 2 + 1] = num(tok[3]);
		}
		else if (k == "quad" && tok.size() >= 12) {
			int id = atoi(tok[1].c_str());
			if (id < 0 || id > 200000) continue;
			if ((int)m_quads.size() <= id) m_quads.resize(id + 1, AnmQuad{ -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 });
			AnmQuad& q = m_quads[id];
			float v[10];
			for (int i = 0; i < 10; i++) v[i] = num(tok[2 + i]);
			q.page = 0; q.u = v[0]; q.v = v[1]; q.w = v[2]; q.h = v[3];
			q.ax = v[4]; q.ay = v[5]; q.bx = v[6]; q.by = v[7]; q.cx = v[8]; q.cy = v[9];
			if (tok.size() >= 13) q.alpha = num(tok[12]);
		}
		else if (k == "anim" && tok.size() >= 5) {
			AnmAnim an;
			an.name = tok[1];
			an.pos = -1;
			for (size_t i = 0; i < m_pos_names.size(); i++) if (m_pos_names[i] == tok[2]) an.pos = (int)i;
			if (an.pos < 0) {	// 位置が書かれていなければ (0, 0)
				m_pos_names.push_back(tok[2]); m_pos_xy.push_back(0); m_pos_xy.push_back(0);
				an.pos = (int)m_pos_names.size() - 1;
			}
			an.loop = atoi(tok[3].c_str()) != 0;
			an.fx = -1;
			for (size_t i = 4; i < tok.size(); i++) {
				an.start.push_back((int)m_frame_quads.size());
				int c = 0;
				if (tok[i] != "-") {
					const char* s = tok[i].c_str();
					while (*s) {
						m_frame_quads.push_back(atoi(s));
						c++;
						while (*s && *s != '+') s++;
						if (*s == '+') s++;
					}
				}
				an.count.push_back(c);
			}
			m_anims.push_back(an);
			anim_line.push_back(line_no);
		}
		else if (k == "image" || k == "beat" || k == "pos" || k == "grid" || k == "quad" || k == "anim") return fail(line_no, k + " の行の項目が足りません", "too few values for " + k);
		else {
			std::vector<float> v;
			for (size_t i = 1; i < tok.size(); i++) v.push_back(num(tok[i]));
			m_values.push_back(std::make_pair(k, v));
		}
	}
	if (image.empty()) return fail(0, "image の行がありません", "no image line");
	if (m_anims.empty()) return fail(0, "anim の行がありません", "no anim line");
	// grid では、マスが境目をまたがないように絵を分ける高さを決める
	const int page_h = grid[1] > 0 ? (int)(PAGE_H / (int)grid[1]) * (int)grid[1] : PAGE_H;
	if (!load_image(dir + image, page_h)) return fail(0, image + " を読めません(PNG か、幅 1024・高さ 4096 以下か)", "cannot read " + image + " (PNG, max 1024x4096)");
	if (grid[1] > 0) {	// マスを quad にする
		if (!m_quads.empty()) return fail(0, "grid と quad は一緒に使えません", "grid and quad cannot be used together");
		const int cols = m_img_w / (int)grid[0], rows = m_img_h / (int)grid[1];
		if (cols < 1 || rows < 1) return fail(0, "grid が絵より大きいです", "grid is larger than the image");
		if (cols * rows > 16384) return fail(0, "grid が小さすぎます(マスは 16384 個まで)", "grid is too small (max 16384 cells)");
		for (int i = 0; i < cols * rows; i++) {
			const float l = -grid[2], t = -grid[3];
			m_quads.push_back(AnmQuad{ 0, (i % cols) * grid[0], (i / cols) * grid[1], grid[0], grid[1], l, t, l + grid[0], t, l, t + grid[1], 1 });
		}
	}
	// 絵の範囲がどの 512 行の絵にあるか
	for (size_t i = 0; i < m_quads.size(); i++) {
		AnmQuad& q = m_quads[i];
		if (q.page < 0) continue;
		if (q.u < 0 || q.v < 0 || q.u + q.w > m_img_w || q.v + q.h > m_img_h) return fail(0, "quad " + std::to_string(i) + " が絵からはみ出しています", "quad " + std::to_string(i) + " is outside the image");
		int p = (int)(q.v / page_h);
		if (q.h > 0 && (int)((q.v + q.h - 1) / page_h) != p) return fail(0, "quad " + std::to_string(i) + " が 512 行の境目をまたいでいます", "quad " + std::to_string(i) + " crosses a 512-row boundary");
		q.page = p;
		q.v -= p * page_h;
	}
	for (size_t i = 0; i < m_anims.size(); i++) {
		for (size_t f = 0; f < m_anims[i].start.size(); f++) for (int k = 0; k < m_anims[i].count[f]; k++) {
			int id = m_frame_quads[m_anims[i].start[f] + k];
			if (id < 0 || id >= (int)m_quads.size() || m_quads[id].page < 0) return fail(anim_line[i], "コマの番号 " + std::to_string(id) + " がありません", "frame " + std::to_string(id) + " does not exist");
		}
	}
	for (AnmAnim& an : m_anims) {
		std::string fx = an.name + "_fx";
		for (size_t i = 0; i < m_anims.size(); i++) if (m_anims[i].name == fx) an.fx = (int)i;
	}
	m_ready = true;
	return true;
}

void AnmSet::free() {
	for (C3D_Tex& t : m_pages) C3D_TexDelete(&t);
	m_pages.clear(); m_page_h.clear(); m_quads.clear(); m_frame_quads.clear(); m_anims.clear();
	m_pos_names.clear(); m_pos_xy.clear(); m_values.clear();
	m_error.clear();
	m_fpb = 40;
	m_ready = false;
}

int AnmSet::anim(const char* nm) const {
	for (size_t i = 0; i < m_anims.size(); i++) if (m_anims[i].name == nm) return (int)i;
	return -1;
}
int AnmSet::frames(int a) const { return a >= 0 && a < (int)m_anims.size() ? (int)m_anims[a].start.size() : 0; }
bool AnmSet::loop(int a) const { return a >= 0 && a < (int)m_anims.size() && m_anims[a].loop; }
const char* AnmSet::pos_name_of(int a) const { return a >= 0 && a < (int)m_anims.size() ? m_pos_names[m_anims[a].pos].c_str() : ""; }
bool AnmSet::pos(const char* nm, float* x, float* y) const {
	for (size_t i = 0; i < m_pos_names.size(); i++) if (m_pos_names[i] == nm) { *x = m_pos_xy[i * 2]; *y = m_pos_xy[i * 2 + 1]; return true; }
	return false;
}
const std::vector<float>* AnmSet::value(const char* key) const {
	for (const auto& kv : m_values) if (kv.first == key) return &kv.second;
	return NULL;
}

void AnmSet::draw(int a, int frame, float dx, float dy, float alpha) const {
	if (!m_ready || a < 0 || a >= (int)m_anims.size()) return;
	draw_one(a, frame, dx, dy, alpha);
	const int fx = m_anims[a].fx;	// 一緒に手前へ描く動き(終わったら出さない)
	if (fx >= 0 && fx != a && frame >= 0 && frame < (int)m_anims[fx].start.size()) draw_one(fx, frame, dx, dy, alpha);
}

void AnmSet::draw_one(int a, int frame, float dx, float dy, float alpha) const {
	const AnmAnim& an = m_anims[a];
	int nf = (int)an.start.size();
	if (nf == 0) return;
	if (an.loop) frame = ((frame % nf) + nf) % nf;	// 曲の始まる前(拍が負)も回す
	else frame = frame < 0 ? 0 : frame >= nf ? nf - 1 : frame;
	const float ox = m_pos_xy[an.pos * 2] + dx, oy = m_pos_xy[an.pos * 2 + 1] + dy;
	for (int k = 0; k < an.count[frame]; k++) {
		const AnmQuad& q = m_quads[m_frame_quads[an.start[frame] + k]];
		if (q.page < 0 || q.w <= 0 || q.h <= 0) continue;
		Tex3DS_SubTexture sub;
		const float tw = (float)m_tex_w, th = (float)m_page_h[q.page];
		sub.width = (u16)q.w; sub.height = (u16)q.h;
		sub.left = q.u / tw; sub.right = (q.u + q.w) / tw;
		sub.top = 1.0f - q.v / th; sub.bottom = 1.0f - (q.v + q.h) / th;
		C2D_Image im = { (C3D_Tex*)&m_pages[q.page], &sub };
		// 左上の角を中心に回す。幅は左上→右上、高さは左上→左下の長さ(裏返っていれば高さを負に)
		float ux = q.bx - q.ax, uy = q.by - q.ay, vx = q.cx - q.ax, vy = q.cy - q.ay;
		float w = sqrtf(ux * ux + uy * uy), h = sqrtf(vx * vx + vy * vy);
		const bool flip = ux * vy - uy * vx < 0;	// citro2d は高さが負だと、位置はそのままで絵だけ上下を返す。なので左下の角を基準にする
		if (flip) h = -h;
		C2D_DrawParams p;
		p.pos.x = ox + (flip ? q.cx : q.ax); p.pos.y = oy + (flip ? q.cy : q.ay); p.pos.w = w; p.pos.h = h;
		p.center.x = 0; p.center.y = 0;
		p.depth = 0.0f;
		p.angle = atan2f(uy, ux);
		const float al = alpha * q.alpha;
		C2D_ImageTint tint;
		if (al < 1.0f) C2D_AlphaImageTint(&tint, al);
		C2D_DrawImage(im, &p, al < 1.0f ? &tint : NULL);
	}
}

// テキストの name の行だけ読む(はじめの方にある)
static void read_names(const std::string& path, SkinEntry& e) {
	FILE* f = fopen(path.c_str(), "rb");
	if (!f) return;
	char line[512];
	for (int i = 0; i < 60 && fgets(line, sizeof(line), f); i++) {
		std::string s(line), lang;
		if (i == 0 && s.compare(0, 3, "\xEF\xBB\xBF") == 0) s.erase(0, 3);	// BOM
		if (!is_valid_utf8(s.data(), s.size())) s = decode_text(s);	// Shift_JIS で保存した時
		size_t k0 = s.find_first_not_of(" \t");
		if (k0 == std::string::npos) continue;
		size_t k1 = s.find_first_of(" \t\r\n", k0);
		if (k1 == std::string::npos) k1 = s.size();
		const std::string key = s.substr(k0, k1 - k0);
		if (key == "quad") break;
		if (!is_name_key(key, &lang)) continue;
		size_t v0 = s.find_first_not_of(" \t\r\n", k1);
		if (v0 == std::string::npos) continue;	// 名前が空の行は無いものとする
		e.names.push_back(std::make_pair(lang, s.substr(v0, s.find_last_not_of(" \t\r\n") + 1 - v0)));
	}
	fclose(f);
}

const std::string& SkinEntry::name() const {
	const char* order[] = { lang_code(), lang_code_fallback(), "", "en", "ja" };
	for (const char* c : order) {
		if (!c) continue;
		for (const auto& n : names) if (n.first == c) return n.second;
	}
	return names.empty() ? folder : names[0].second;
}

static SkinEntry make_skin(const std::string& id, const std::string& dir, const char* txt, const std::string& folder) {
	SkinEntry e;
	e.id = id; e.dir = dir; e.folder = folder;
	read_names(dir + txt, e);
	return e;
}

// フォルダに name のファイルがあるか。"*.png" なら PNG が 1 つでもあればよい
static bool has_file(const std::string& dir, const char* name) {
	if (strcmp(name, "*.png")) return file_exists(dir + name);
	DIR* d = opendir(dir.c_str());
	if (!d) return false;
	bool found = false;
	while (struct dirent* e = readdir(d)) {
		size_t n = strlen(e->d_name);
		if (n > 4 && e->d_name[0] != '.' && !strcasecmp(e->d_name + n - 4, ".png")) { found = true; break; }
	}
	closedir(d);
	return found;
}

static void list_dir(const std::string& root, const char* prefix, const char* txt, std::vector<SkinEntry>& out, const char* alt1, const char* alt2) {
	DIR* d = opendir(root.c_str());
	if (!d) return;
	std::vector<std::string> names;
	while (struct dirent* e = readdir(d)) {
		if (e->d_name[0] == '.') continue;
		names.push_back(e->d_name);
	}
	closedir(d);
	std::sort(names.begin(), names.end());
	for (const std::string& n : names) {
		std::string dir = root + n + "/";
		if (!file_exists(dir + txt) && !(alt1 && has_file(dir, alt1)) && !(alt2 && has_file(dir, alt2))) continue;
		std::string disp = n;
		size_t us = disp.find('_');	// "01_normal" のような番号は表示しない
		if (us != std::string::npos && us > 0 && strspn(disp.c_str(), "0123456789") == us) disp = disp.substr(us + 1);
		out.push_back(make_skin(std::string(prefix) + n, dir, txt, disp));
	}
}

void skin_list(const char* kind, const char* txt, std::vector<SkinEntry>& out, const char* alt1, const char* alt2) {
	out.clear();
	std::string rd = std::string("romfs:/") + kind + "/";	// 本体に入れているのは 1 つだけ
	if (FILE* f = fopen((rd + txt).c_str(), "rb")) {
		fclose(f);
		out.push_back(make_skin("romfs:", rd, txt, kind));
	}
	std::string sd = std::string(TJA_ROOT_DIR "/theme2/") + kind + "/";
	if (FILE* f = fopen((sd + txt).c_str(), "rb")) {	// フォルダに直接置いたスキン
		fclose(f);
		out.push_back(make_skin("sd:", sd, txt, std::string("theme2/") + kind));
	}
	list_dir(sd, "sd:", txt, out, alt1, alt2);
}

void skin_log(const std::string& path, const std::string& error) {
	if (FILE* f = fopen(TJA_ROOT_DIR "/theme2/skin_log.txt", "wb")) {
		fprintf(f, "%s\n%s\n", path.c_str(), error.c_str());
		fclose(f);
	}
}

std::string skin_pick(const std::vector<SkinEntry>& list, const std::vector<std::string>& pool, const std::string& last) {
	std::vector<std::string> c;
	for (const SkinEntry& e : list) if (std::find(pool.begin(), pool.end(), e.id) != pool.end()) c.push_back(e.id);
	if (c.empty()) for (const SkinEntry& e : list) c.push_back(e.id);
	if (c.size() > 1) c.erase(std::remove(c.begin(), c.end(), last), c.end());
	return c.empty() ? std::string("romfs:") : c[rand() % c.size()];
}

const SkinEntry* skin_find(const std::vector<SkinEntry>& list, const std::string& id) {
	for (const SkinEntry& s : list) if (s.id == id) return &s;
	return NULL;
}
