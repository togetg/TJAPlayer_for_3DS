#pragma once
// 絵と動きのセット(キャラクター・踊り子のスキン)。テキストの形式:
//   name <表示名>                       設定で出す名前(無ければフォルダ名)
//   name_<言語> <表示名>                その言語の時の名前(name_ja, name_en, name_zh_tw など。どれも省略できる)
//   image <絵のファイル名>              テキストと同じ所の PNG(幅 1024 まで。512 行ずつに分けて読むので、1 つの絵の範囲は 512 行の境目をまたがない)
//   beat <コマ数>                       1 拍のコマ数
//   pos <名前> x y                      原点(上画面での位置)。anim で使う
//   grid w h [ox oy]                    絵を w×h のマスに区切って使う(左上から 0, 1, 2, ...)。(ox, oy) = マスの中で原点に重ねる点(既定は下の辺の中央)
//   quad <番号> u v w h ax ay bx by cx cy [不透明度 0〜1]   絵の範囲(u,v,w,h)を、原点からの左上(a)・右上(b)・左下(c)の角に描く(回転・拡大できる)
//   anim <名前> <位置の名前> <繰り返すか 0/1> <コマ> <コマ> ...   コマは quad(grid ならマス)の番号を + でつなぐ(何も描かないコマは -)
//   それ以外の「<キー> 数 数 ...」の行は value() で読める(balloon_mouth、slot など)
#include <citro2d.h>
#include <string>
#include <vector>

struct AnmQuad { int page; float u, v, w, h, ax, ay, bx, by, cx, cy, alpha; };
struct AnmAnim { std::string name; int pos; bool loop; int fx; std::vector<int> start, count; };	// fx: 一緒に手前へ描く「名前_fx」の動き

class AnmSet {
public:
	~AnmSet() { free(); }
	bool load(const std::string& dir, const char* txt);	// dir は "/" で終わる
	void free();
	bool ready() const { return m_ready; }
	const std::string& error() const { return m_error; }	// 読めなかった理由(読めたら空)
	int anim(const char* name) const;			// 動きの番号(無ければ -1)
	int frames(int a) const;
	bool loop(int a) const;
	const char* pos_name_of(int a) const;		// 動きの位置の名前
	float frames_per_beat() const { return m_fpb; }
	bool pos(const char* name, float* x, float* y) const;
	const std::vector<float>* value(const char* key) const;
	// 動き a のコマ frame を、位置 + (dx, dy) に描く(「名前_fx」の動きがあれば同じコマで手前に)
	void draw(int a, int frame, float dx = 0, float dy = 0, float alpha = 1.0f) const;
private:
	void draw_one(int a, int frame, float dx, float dy, float alpha) const;
	bool load_image(const std::string& path, int page_h);
	bool fail(int line, const std::string& jp, const std::string& en);
	std::string m_error, m_txt;
	int m_img_w = 0, m_img_h = 0;
	std::vector<C3D_Tex> m_pages;
	std::vector<int> m_page_h;
	int m_tex_w = 0;
	std::vector<AnmQuad> m_quads;
	std::vector<int> m_frame_quads;
	std::vector<AnmAnim> m_anims;
	std::vector<std::string> m_pos_names;
	std::vector<float> m_pos_xy;
	std::vector<std::pair<std::string, std::vector<float>>> m_values;
	float m_fpb = 40;
	bool m_ready = false;
};

// スキンの一覧。id は "romfs:"(本体の 1 つ)、"sd:"(theme2/<kind>/ に直接)、"sd:<フォルダ>"
struct SkinEntry {
	std::string id, dir, folder;
	std::vector<std::pair<std::string, std::string>> names;	// (言語, 名前)。言語が空 = name の行
	const std::string& name() const;	// 設定の言語の名前。無ければ 代わりの言語 → name → 英語 → 日本語 → 最初に書いたもの → フォルダ名
};
// kind: "don" や "dancer"。romfs:/<kind>/<txt>、sdmc:/tjafiles/theme2/<kind>/<txt>、sdmc:/tjafiles/theme2/<kind>/<フォルダ>/<txt>(フォルダ名の順)
// alt1・alt2 を渡すと、txt が無くてもそのどちらかのファイルがあるフォルダを一覧に入れる(音色・ノーツ・背景用。"*.png" なら PNG が 1 つでもあれば)
void skin_list(const char* kind, const char* txt, std::vector<SkinEntry>& out, const char* alt1 = NULL, const char* alt2 = NULL);
void skin_log(const std::string& path, const std::string& error);	// 読めなかったスキンを sdmc:/tjafiles/theme2/skin_log.txt に書く
std::string skin_pick(const std::vector<SkinEntry>& list, const std::vector<std::string>& pool, const std::string& last);	// pool の中から 1 つ抽選する(pool に使えるものが無ければ全部から。2 つ以上あれば last の次に同じものは出さない)
const SkinEntry* skin_find(const std::vector<SkinEntry>& list, const std::string& id);	// 無ければ NULL
