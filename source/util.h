#pragma once
#include <string>
#include <vector>

// ファイル全体を読み込む。max_size を超えるファイルや読み込み失敗時は false
bool read_whole_file(const std::string& path, std::string& out, size_t max_size);

// テキストを UTF-8 に変換する。BOM付きUTF-8 / UTF-8 / Shift_JIS(CP932) を自動判別
std::string decode_text(const std::string& raw);

bool is_valid_utf8(const char* s, size_t len);
std::string sjis_to_utf8(const char* s, size_t len);
std::string utf8_to_sjis(const std::string& s);	// 変換できない文字は '?'

std::string trim(const std::string& s);
// 大文字小文字を区別せず prefix で始まるか
bool starts_with_ci(const std::string& s, const char* prefix);
bool equals_ci(const std::string& a, const char* b);
std::string to_upper(const std::string& s);
// "//" 以降を削除
std::string strip_comment(const std::string& s);
// 改行(CR/LF)で分割
void split_lines(const std::string& text, std::vector<std::string>& lines);
std::vector<std::string> split(const std::string& s, char sep);

double parse_double(const std::string& s, double def);
int parse_int(const std::string& s, int def);

// JSON を読む(BOM は飛ばす)。壊れている・入れ子が深すぎる(jansson は再帰で読むのでスタックがあふれる)時は NULL
struct json_t;
json_t* json_parse_safe(const std::string& raw);
// 読めなかったファイルを <path>.bak に残す(この後、作り直して上書きする時のため)
void keep_backup(const std::string& path);

std::string path_join(const std::string& dir, const std::string& name);
bool file_exists(const std::string& path);
