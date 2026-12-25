#pragma once
#include "common.h"

// ---- 配色
#define UI_BG_TOP      0x232A4E
#define UI_BG_BOTTOM   0x0F1229
#define UI_PANEL       0x262D55
#define UI_PANEL_HI    0x353E72
#define UI_PANEL_LINE  0x3E4780
#define UI_ACCENT      0xFF5B3A	// ドンの赤
#define UI_ACCENT2     0x3CB4E6	// カツの青
#define UI_GOLD        0xFFC23D
#define UI_PERFECT     0xFF9A1F	// 良のオレンジ
#define UI_ROLL        0xFFD800	// 連打の黄色(連打ノーツの色)
#define UI_TEXT        0xFFFFFF
#define UI_TITLE2      0x66DDFF	// アプリ名の「2」の水色
#define UI_TEXT_SUB    0xA6ACD0
#define UI_TEXT_DIM    0x6C7299

int ui_course_color(int course);

void ui_background(float w, float h);
// 上部のバー。title は左、right は右に表示
#define APP_NAME "TJAPlayer for 3DS 2"
float ui_app_name(float x, float y, float size, int align = 0);	// アプリ名(「2」だけ水色)。戻り値は幅
void ui_header(float w, const char* title, const char* right);	// title が NULL ならアプリ名
// 下部のバー
void ui_footer_begin(float w, float h);
// ボタン記号とラベルを描き、次の x を返す
float ui_hint(float x, float y, const char* key, const char* label);
// ヒントを横に並べる。max_w に入らない時は間を詰め、それでも入らなければ文字を縮める
void ui_hints(float x, float y, const char* const* keys, const char* const* labels, int n, float max_w);
// 角丸ボタン。押されたら true
bool ui_button(float x, float y, float w, float h, const char* label, bool selected, const touchPosition& tp, u32 kDown,
	float size = 0.55f);

// フォントに頼らない記号
void ui_star(float cx, float cy, float r, int color);
void ui_tri_right(float x, float y, float size, int color);	// (x,y) は左上
void ui_tri_down(float x, float y, float size, int color);
// ★ + 数字。右端 right に揃えて描き、幅を返す
// 王冠。kind: 1=銀(クリア) 2=金(フルコンボ) 3=虹(ドンだフルコンボ)。s は横幅の半分
void ui_crown(float cx, float cy, float s, int kind);
void ui_heart(float cx, float cy, float r, int color);	// お気に入りの印
float ui_star_number(float right, float y, float size, int color, int value, int icon = 0);
// 並べた時に★の位置がそろうように、数字は「10+」の幅の枠に左寄せで書く(★はその左)。戻り値は全体の幅
float ui_star_number_fixed(float right, float y, float size, int color, int value, int icon = 0);
// 星の数の文字(小数の記号 +/- 付き。icon は SongEntry::level_icon)
const char* ui_level_suffix(int icon);
