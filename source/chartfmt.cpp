// TJA 以外の譜面ファイル
//  OpenTaiko: .tci(曲の情報 + osu!taiko 譜面) / .tcm(段位道場) / .tct(タワー)
//  太鼓さん次郎: .tjc(コース。ほかの曲を続けて遊ぶ)
#include "tja.h"
#include "util.h"
#include "option.h"
#include <jansson.h>
#include <algorithm>
#include <math.h>
#include <string.h>
#include <stdio.h>

#define MAX_JSON_SIZE (256 * 1024)
#define MAX_OSU_SIZE (4 * 1024 * 1024)
#define MAX_TJC_SONGS 64

static bool ends_ci(const std::string& s, const char* suf) {
	size_t n = strlen(suf);
	return s.size() > n && strcasecmp(s.c_str() + s.size() - n, suf) == 0;
}

int chart_format(const std::string& file) {
	if (ends_ci(file, ".tja") || ends_ci(file, ".tjf")) return FMT_TJA;
	if (ends_ci(file, ".tci") || ends_ci(file, ".optktci")) return FMT_TCI;
	if (ends_ci(file, ".tcm") || ends_ci(file, ".optktcm")) return FMT_TCM;
	if (ends_ci(file, ".tct") || ends_ci(file, ".optktct")) return FMT_TCT;
	if (ends_ci(file, ".tjc")) return FMT_TJC;
	return FMT_NONE;
}

static std::string base_no_ext(const std::string& file) {
	size_t dot = file.rfind('.');
	return dot == std::string::npos ? file : file.substr(0, dot);
}

// ---------------------------------------------------------------- JSON

static json_t* load_json(const std::string& path) {
	std::string raw;
	if (!read_whole_file(path, raw, MAX_JSON_SIZE)) return NULL;
	size_t skip = (raw.size() >= 3 && (unsigned char)raw[0] == 0xEF && (unsigned char)raw[1] == 0xBB && (unsigned char)raw[2] == 0xBF) ? 3 : 0;
	json_error_t err;
	json_t* root = json_loadb(raw.data() + skip, raw.size() - skip, 0, &err);
	if (root && !json_is_object(root)) { json_decref(root); root = NULL; }
	return root;
}

static std::string jstr(json_t* o, const char* key, const std::string& def = std::string()) {
	json_t* v = json_object_get(o, key);
	if (json_is_string(v)) return json_string_value(v);
	if (json_is_array(v) && json_array_size(v) > 0 && json_is_string(json_array_get(v, 0))) return json_string_value(json_array_get(v, 0));
	return def;
}

static double jnum(json_t* o, const char* key, double def) {
	json_t* v = json_object_get(o, key);
	if (json_is_number(v)) return json_number_value(v);
	if (json_is_string(v)) return parse_double(json_string_value(v), def);
	return def;
}

// 文字列か {"ja": "…", "en": "…", "default": "…"} の言語別の文字列
static std::string jloc(json_t* o, const char* key) {
	json_t* v = json_object_get(o, key);
	if (json_is_string(v)) return json_string_value(v);
	if (!json_is_object(v)) return std::string();
	const char* fb = lang_code_fallback();
	const char* order[] = { lang_code(), fb ? fb : "default", "default", "en", "ja" };
	for (int i = 0; i < 5; i++) {
		json_t* s = json_object_get(v, order[i]);
		if (json_is_string(s) && json_string_length(s) > 0) return json_string_value(s);
	}
	const char* k;
	json_t* s;
	json_object_foreach(v, k, s) if (json_is_string(s)) return json_string_value(s);
	return std::string();
}

// jloc と同じ形の値の、言語の指定の無いもの(default → en → ja → 最初のもの)を返し、言語別のものは loc に入れる
static std::string jloc_all(json_t* o, const char* key, char kind, std::string& loc) {
	json_t* v = json_object_get(o, key);
	if (json_is_string(v)) return json_string_value(v);
	if (!json_is_object(v)) return std::string();
	const char* k;
	json_t* s;
	json_object_foreach(v, k, s) if (json_is_string(s) && json_string_length(s) > 0 && strcmp(k, "default") != 0) loc_add(loc, kind, k, json_string_value(s));
	const char* order[] = { "default", "en", "ja" };
	for (int i = 0; i < 3; i++) {
		json_t* x = json_object_get(v, order[i]);
		if (json_is_string(x) && json_string_length(x) > 0) return json_string_value(x);
	}
	json_object_foreach(v, k, s) if (json_is_string(s) && json_string_length(s) > 0) return json_string_value(s);
	return std::string();
}

// "easy" / "oni" / "tower" / "0"〜"6"
static int jcourse(json_t* o, const char* key, int def) {
	json_t* v = json_object_get(o, key);
	if (json_is_integer(v)) { int c = (int)json_integer_value(v); return c >= 0 && c < COURSE_NUM ? c : -1; }
	if (!json_is_string(v)) return def;
	return tja_parse_course(json_string_value(v));
}

// ---------------------------------------------------------------- osu!taiko → TJA

namespace {

struct OsuTP { double off, mpb; int meter; };
struct OsuEv {
	double t;
	int order;			// 同じ時刻なら 命令(0) → 連打の終わり(1) → 音符(2)
	char c;				// 0 = 命令
	int balloon;
	std::string cmd;
};

struct OsuFile {
	std::string title, title_u, artist, creator, version, audio;
	int preview;
	double od, slider_mult;
	bool valid;
	std::vector<OsuTP> tps;
	std::vector<std::pair<double, double> > sv;		// (時刻, 倍率)。赤線で 1.0 に戻る
	std::vector<OsuEv> ev;
};

bool ev_less(const OsuEv& a, const OsuEv& b) {
	if (a.t != b.t) return a.t < b.t;
	return a.order < b.order;
}

double osu_range(double od, double mn, double md, double mx) {
	return od <= 5 ? md + (md - mn) * (od - 5) / 5 : md + (mx - md) * (od - 5) / 5;
}

}

static bool parse_osu(const std::string& path, OsuFile& o, bool meta_only) {

	o = OsuFile();
	o.preview = -1;
	o.od = 5;
	o.slider_mult = 1.4;
	o.valid = false;
	std::string raw;
	if (!read_whole_file(path, raw, MAX_OSU_SIZE)) return false;
	std::string text = decode_text(raw);
	raw.clear();
	std::vector<std::string> lines;
	split_lines(text, lines);
	text.clear();

	std::string sec;
	std::vector<std::vector<std::string> > objs;
	std::vector<std::pair<double, double> > inh;		// 緑線(時刻, 倍率)
	for (size_t i = 0; i < lines.size(); i++) {
		std::string l = trim(lines[i]);
		if (l.empty() || l.compare(0, 2, "//") == 0) continue;
		if (l[0] == '[' && l[l.size() - 1] == ']') {
			sec = l;
			if (meta_only && sec == "[HitObjects]") break;
			continue;
		}
		if (sec == "[General]" || sec == "[Metadata]" || sec == "[Difficulty]") {
			size_t c = l.find(':');
			if (c == std::string::npos) continue;
			std::string k = trim(l.substr(0, c)), v = trim(l.substr(c + 1));
			if (k == "Mode") { int m = parse_int(v, -1); o.valid = m == 0 || m == 1; }
			else if (k == "AudioFilename") o.audio = v;
			else if (k == "PreviewTime") o.preview = parse_int(v, -1);
			else if (k == "Title") o.title = v;
			else if (k == "TitleUnicode") o.title_u = v;
			else if (k == "Artist") o.artist = v;
			else if (k == "Creator") o.creator = v;
			else if (k == "Version") o.version = v;
			else if (k == "OverallDifficulty") o.od = parse_double(v, 5);
			else if (k == "SliderMultiplier") { double m = parse_double(v, 1.4); if (m > 0) o.slider_mult = m; }
		}
		else if (sec == "[TimingPoints]") {
			std::vector<std::string> p = split(l, ',');
			if (p.size() < 2) continue;
			double off = parse_double(trim(p[0]), 0);
			double bl = parse_double(trim(p[1]), 0);
			bool unin = p.size() < 7 || trim(p[6]) == "1";
			if (unin) {
				if (bl <= 0) continue;
				int meter = p.size() >= 3 ? parse_int(trim(p[2]), 4) : 4;
				if (meter <= 0 || meter > 32) meter = 4;
				OsuTP tp = { off, bl, meter };
				o.tps.push_back(tp);
				o.sv.push_back(std::make_pair(off, 1.0));
			}
			else if (bl < 0) {
				double m = -100.0 / bl;
				if (m < 0.1) m = 0.1;
				if (m > 10) m = 10;
				inh.push_back(std::make_pair(off, m));
			}
		}
		else if (sec == "[HitObjects]") {
			std::vector<std::string> p = split(l, ',');
			if (p.size() >= 5) objs.push_back(p);
		}
	}
	// 同じ時刻なら赤線(1.0)の後に緑線
	for (size_t i = 0; i < inh.size(); i++) o.sv.push_back(inh[i]);
	std::stable_sort(o.sv.begin(), o.sv.end(), [](const std::pair<double, double>& a, const std::pair<double, double>& b) { return a.first < b.first; });
	std::stable_sort(o.tps.begin(), o.tps.end(), [](const OsuTP& a, const OsuTP& b) { return a.off < b.off; });
	if (meta_only || !o.valid || o.tps.empty()) return o.valid;

	for (size_t i = 0; i < objs.size(); i++) {
		const std::vector<std::string>& p = objs[i];
		double t = parse_double(trim(p[2]), 0);
		int type = parse_int(trim(p[3]), 0);
		int hs = parse_int(trim(p[4]), 0);
		bool kat = (hs & 2) || (hs & 8), big = (hs & 4) != 0;
		OsuEv e;
		e.t = t;
		e.order = 2;
		e.balloon = 0;
		if (type & 1) {
			e.c = kat ? (big ? '4' : '2') : (big ? '3' : '1');
			o.ev.push_back(e);
		}
		else if ((type & 2) && p.size() >= 8) {
			double mpb = o.tps[0].mpb, sv = 1.0;
			for (size_t k = 0; k < o.tps.size() && o.tps[k].off <= t; k++) mpb = o.tps[k].mpb;
			for (size_t k = 0; k < o.sv.size() && o.sv[k].first <= t; k++) sv = o.sv[k].second;
			int slides = parse_int(trim(p[6]), 1);
			double len = parse_double(trim(p[7]), 0);
			double dur = slides * len / (o.slider_mult * sv * 100.0) * mpb;
			if (!(dur >= 1)) dur = 1;
			e.c = big ? '6' : '5';
			o.ev.push_back(e);
			e.t = t + dur; e.c = '8'; e.order = 1;
			o.ev.push_back(e);
		}
		else if (type & 8) {
			double et = p.size() >= 6 ? parse_double(trim(p[5]), t) : t;
			double dur = et - t > 1 ? et - t : 1;
			int hits = (int)(dur / 1000.0 * osu_range(o.od, 3, 5, 7.5) * 1.65);
			e.c = '7';
			e.balloon = hits > 1 ? hits : 1;
			o.ev.push_back(e);
			OsuEv f = e;
			f.t = t + dur; f.c = '8'; f.order = 1; f.balloon = 0;
			o.ev.push_back(f);
		}
	}
	// 緑線は #SCROLL にする(変わった時だけ)
	double cur = -1;
	for (size_t i = 0; i < o.sv.size(); i++) {
		if (fabs(o.sv[i].second - cur) < 1e-6) continue;
		cur = o.sv[i].second;
		OsuEv e;
		e.t = o.sv[i].first;
		e.order = 0;
		e.c = 0;
		e.balloon = 0;
		char b[48];
		snprintf(b, sizeof(b), "#SCROLL %.6g", cur);
		e.cmd = b;
		o.ev.push_back(e);
	}
	std::stable_sort(o.ev.begin(), o.ev.end(), ev_less);
	return true;
}

// osu の譜面を TJA の本文にする。小節線は赤線の拍子から作り、音符は 1/48 拍の格子に置く
static bool osu_to_tja(const OsuFile& o, std::string& body, std::string& balloon, double& offset) {

	body.clear();
	balloon.clear();
	if (o.tps.empty()) return false;
	double first = 1e30, last = -1e30;
	for (size_t i = 0; i < o.ev.size(); i++) {
		if (o.ev[i].c == 0) continue;
		first = std::min(first, o.ev[i].t);
		last = std::max(last, o.ev[i].t);
	}
	if (last < first) return false;
	for (size_t i = 0; i < o.ev.size(); i++) {
		if (o.ev[i].c != '7') continue;
		if (!balloon.empty()) balloon += ",";
		balloon += std::to_string(o.ev[i].balloon);
	}

	// 最初の赤線より前に音符があれば、小節を前に足す
	double start = o.tps[0].off;
	double mlen0 = o.tps[0].mpb * o.tps[0].meter;
	for (int guard = 0; start > first + 0.5 && guard < 1000; guard++) start -= mlen0;
	offset = -start / 1000.0;

	char b[96];
	size_t ei = 0;
	double cursor = start;
	int last_div = -1;
	for (size_t s = 0; s < o.tps.size(); s++) {
		const OsuTP& tp = o.tps[s];
		double ss = s == 0 ? start : tp.off;
		double se = s + 1 < o.tps.size() ? o.tps[s + 1].off : last + tp.mpb * tp.meter + 1;
		double slot = tp.mpb / 48.0;
		if (se - ss < slot * 0.5) continue;		// 同じ時刻の赤線は後のものを使う
		if (fabs(ss - cursor) > 0.01) {
			snprintf(b, sizeof(b), "#DELAY %.6f\n", (ss - cursor) / 1000.0);
			body += b;
		}
		cursor = ss;
		snprintf(b, sizeof(b), "#BPMCHANGE %.10g\n", 60000.0 / tp.mpb);
		body += b;
		int full = tp.meter * 48;
		for (int guard = 0; cursor < se - slot * 0.5 && guard < 100000; guard++) {
			int div = (int)floor((se - cursor) / slot + 0.5);
			if (div > full) div = full;
			if (div <= 0) break;
			if (div != last_div) {
				snprintf(b, sizeof(b), "#MEASURE %d/192\n", div);
				body += b;
				last_div = div;
			}
			std::vector<char> cells(div, '0');
			std::vector<std::vector<std::string> > cmds(div);
			double lim = cursor + div * slot - slot * 0.5;
			for (; ei < o.ev.size() && (o.ev[ei].t < lim || (s + 1 == o.tps.size() && cursor + div * slot >= se - slot * 0.5)); ei++) {
				const OsuEv& e = o.ev[ei];
				int idx = (int)floor((e.t - cursor) / slot + 0.5);
				if (idx < 0) idx = 0;
				if (idx >= div) idx = div - 1;
				if (e.c == 0) { cmds[idx].push_back(e.cmd); continue; }
				if (e.c == '8') {	// 連打の終わりが次の音符と重なったら1つ前に置く
					while (idx > 0 && cells[idx] != '0') idx--;
					if (cells[idx] == '0') cells[idx] = '8';
					continue;
				}
				if (cells[idx] == '0' || cells[idx] == '8') {
					if (cells[idx] == '8' && idx > 0 && cells[idx - 1] == '0') cells[idx - 1] = '8';
					cells[idx] = e.c;
				}
			}
			for (int k = 0; k < div; k++) {
				if (!cmds[k].empty()) {
					body += "\n";
					for (size_t c = 0; c < cmds[k].size(); c++) { body += cmds[k][c]; body += "\n"; }
				}
				body += cells[k];
			}
			body += ",\n";
			cursor += div * slot;
		}
	}
	return true;
}

// ---------------------------------------------------------------- 曲を探す・まとめる

static std::string slashes(const std::string& p) {
	std::string r = p;
	for (size_t i = 0; i < r.size(); i++) if (r[i] == '\\') r[i] = '/';
	while (r.compare(0, 2, "./") == 0) r = r.substr(2);
	return r;
}

static std::string parent_dir(const std::string& d) {
	size_t s = d.rfind('/');
	if (s == std::string::npos || s == 0) return std::string();
	if (d[s - 1] == ':') return std::string();
	return d.substr(0, s);
}

// .tjc の SONG: のパス(太鼓さん次郎では taikojiro.exe からの相対パス)を探す
static bool resolve_song_path(const std::string& base_dir, const std::string& p0, std::string& out) {
	std::string p = slashes(trim(p0));
	if (p.empty()) return false;
	if (p.find(":/") != std::string::npos && file_exists(p)) { out = p; return true; }
	std::vector<std::string> dirs;
	for (std::string d = base_dir; !d.empty() && dirs.size() < 16; d = parent_dir(d)) dirs.push_back(d);
	dirs.push_back(song_root_dir());
	for (std::string q = p; !q.empty();) {
		for (size_t i = 0; i < dirs.size(); i++) {
			std::string c = path_join(dirs[i], q);
			if (file_exists(c)) { out = c; return true; }
		}
		size_t s = q.find('/');
		if (s == std::string::npos) break;
		q = q.substr(s + 1);
	}
	return false;
}

static bool make_entry(const std::string& path, SongEntry& s) {
	size_t sl = path.rfind('/');
	if (sl == std::string::npos) return false;
	s = SongEntry();
	s.dir = path.substr(0, sl);
	s.file = path.substr(sl + 1);
	int f = chart_format(s.file);
	if (f != FMT_TJA && f != FMT_TCI) return false;
	s.genre = -1;
	return tja_scan(s);
}

static std::string abs_path(const std::string& dir, const std::string& name) {
	return name.empty() ? name : path_join(dir, name);
}

static double beat_at(const std::vector<TempoPoint>& tp, double t, double defbpm) {
	if (tp.empty()) return t * defbpm / 15.0;
	size_t k = 0;
	for (size_t i = 0; i < tp.size() && tp[i].time <= t; i++) k = i;
	return tp[k].beat + (t - tp[k].time) * tp[k].bpm / 15.0;
}

struct SubSong { SongEntry song; int course; };

// 複数の曲を1つの段位道場の譜面にまとめる(#NEXTSONG と同じく、幕 6.2 秒 + 1 秒を空ける)
static bool merge_songs(const std::vector<SubSong>& list, const ChartOption& opt, Chart& out) {

	double cur = 0;
	for (size_t k = 0; k < list.size() && k < 64; k++) {
		Chart c;
		if (!tja_load_chart(list[k].song, list[k].course, opt, c)) return false;
		if (k == 0) {
			out.bpm = c.bpm;
			out.songvol = c.songvol;
			out.sevol = c.sevol;
			out.scoremode = c.scoremode;
			out.scroll_mode = c.scroll_mode;
			out.headscroll = c.headscroll;
		}
		double pre = 0;
		if (!c.notes.empty() && c.notes[0].time < 0) pre = -c.notes[0].time;
		if (!c.bars.empty() && c.bars[0].time < 0) pre = std::max(pre, -c.bars[0].time);
		double start = cur + 6.2 + 1.0 + pre;

		DanSong d;
		d.title = c.title;
		d.subtitle = c.subtitle;
		d.genre = list[k].song.genre_name;
		d.wave = abs_path(list[k].song.dir, c.wave);
		d.scoreinit = c.scoreinit;
		d.scorediff = c.scorediff;
		d.curtain_time = cur;
		d.start_time = start;
		out.dan.push_back(d);

		double db = beat_at(out.tempo, start, out.bpm) - beat_at(c.tempo, 0, c.bpm);
		for (size_t i = 0; i < c.notes.size(); i++) {
			Note n = c.notes[i];
			n.time += start; n.end_time += start;
			n.beat += db; n.end_beat += db;
			n.seg = (uint8_t)k;
			out.notes.push_back(n);
		}
		for (size_t i = 0; i < c.bars.size(); i++) { BarLine b = c.bars[i]; b.time += start; b.beat += db; out.bars.push_back(b); }
		for (size_t i = 0; i < c.events.size(); i++) { ChartEvent e = c.events[i]; e.time += start; out.events.push_back(e); }
		for (size_t i = 0; i < c.branches.size(); i++) {
			BranchPoint b = c.branches[i];
			b.judge_time += start; b.start_time += start;
			out.branches.push_back(b);
		}
		for (size_t i = 0; i < c.tempo.size(); i++) { TempoPoint t = c.tempo[i]; t.time += start; t.beat += db; out.tempo.push_back(t); }
		for (size_t i = 0; i < c.jpos.size(); i++) { JposMove j = c.jpos[i]; j.time += start; out.jpos.push_back(j); }
		for (size_t i = 0; i < c.lyrics.size(); i++) { Lyric l = c.lyrics[i]; l.time += start; out.lyrics.push_back(l); }
		if (c.has_branch) out.has_branch = true;

		double end = c.last_time;
		cur = start + end + 1.0;
	}
	return !out.dan.empty();
}

static void init_chart(Chart& c, const SongEntry& song, int course) {
	c = Chart();
	c.title = song.title;
	c.subtitle = song.subtitle;
	c.bpm = 120;
	c.offset = 0;
	c.songvol = c.sevol = 100;
	c.scoreinit = c.scorediff = -1;
	c.scoremode = 2;
	c.course = course;
	c.level = course >= 0 && course < COURSE_NUM ? song.level[course] : 0;
	c.level_icon = course >= 0 && course < COURSE_NUM ? song.level_icon[course] : 0;
	c.life = 0;
	c.has_branch = c.hidden_branch = false;
	c.scroll_mode = SCROLL_NORMAL;
	c.gauge_incr = GAUGEINCR_NORMAL;
	c.headscroll = 1.0;
	c.maker = song.maker;
}

// ---------------------------------------------------------------- 段位道場の条件(.tcm)

static int exam_type(const std::string& t0) {
	std::string t = to_upper(t0);
	if (t == "G" || t == "GAUGE") return EXAM_GAUGE;
	if (t == "JP" || t == "JUDGEPERFECT") return EXAM_PERFECT;
	if (t == "JG" || t == "JUDGEGOOD") return EXAM_GOOD;
	if (t == "JB" || t == "JUDGEBAD") return EXAM_BAD;
	if (t == "S" || t == "SCORE") return EXAM_SCORE;
	if (t == "R" || t == "ROLL") return EXAM_ROLL;
	if (t == "H" || t == "HIT") return EXAM_HIT;
	if (t == "C" || t == "COMBO") return EXAM_COMBO;
	if (t == "A" || t == "ACCURACY") return EXAM_ACCURACY;
	if (t == "JA" || t == "JUDGEADLIB") return EXAM_ADLIB;
	if (t == "JM" || t == "JUDGEMINE") return EXAM_MINE;
	return -1;
}

static bool jpair(json_t* v, int& r, int& g) {
	if (!json_is_array(v) || json_array_size(v) == 0) return false;
	json_t* a = json_array_get(v, 0);
	json_t* b = json_array_size(v) > 1 ? json_array_get(v, 1) : a;
	if (!json_is_number(a) || !json_is_number(b)) return false;
	r = (int)json_number_value(a);
	g = (int)json_number_value(b);
	return true;
}

static void tcm_exams(json_t* root, int charts, std::vector<DanExam>& out) {
	json_t* ex = json_object_get(root, "exams");
	if (!json_is_array(ex)) return;
	for (size_t i = 0; i < json_array_size(ex) && out.size() < 32; i++) {
		json_t* e = json_array_get(ex, i);
		if (!json_is_object(e)) continue;
		int type = exam_type(jstr(e, "type"));
		json_t* val = json_object_get(e, "value");
		if (type < 0 || !json_is_array(val) || json_array_size(val) == 0) continue;
		DanExam d;
		d.type = type;
		d.less = equals_ci(jstr(e, "range"), "less");
		d.seg = -1;
		json_t* v0 = json_array_get(val, 0);
		bool per = false;
		for (size_t k = 0; k < json_array_size(val); k++) {
			json_t* x = json_array_get(val, k);
			if (json_is_array(x) || json_is_null(x)) per = true;
		}
		if (!per) {
			if (!json_is_number(v0)) continue;
			if (!jpair(val, d.red, d.gold)) continue;
			out.push_back(d);
		}
		else {
			for (size_t k = 0; k < json_array_size(val) && (int)k < charts && out.size() < 32; k++) {
				if (!jpair(json_array_get(val, k), d.red, d.gold)) continue;
				d.seg = (int)k;
				out.push_back(d);
			}
		}
	}
}

// ---------------------------------------------------------------- 選曲リスト用の情報

bool fmt_scan(SongEntry& s, int fmt) {

	for (int i = 0; i < COURSE_NUM; i++) { s.level[i] = 0; s.level_icon[i] = 0; s.course[i] = false; }
	s.title = base_no_ext(s.file);
	s.subtitle.clear();
	s.wave.clear();
	s.genre_name.clear();
	s.demostart = 0;
	std::string path = path_join(s.dir, s.file);

	if (fmt == FMT_TJC) {
		std::string raw;
		if (!read_whole_file(path, raw, MAX_JSON_SIZE)) return false;
		std::string text = decode_text(raw);
		std::vector<std::string> lines;
		split_lines(text, lines);
		int course = COURSE_ONI, songs = 0, level = 0;
		std::vector<std::string> paths;
		for (size_t i = 0; i < lines.size(); i++) {
			std::string l = trim(strip_comment(lines[i]));
			size_t c = l.find(':');
			if (c == std::string::npos) continue;
			std::string k = to_upper(trim(l.substr(0, c))), v = trim(l.substr(c + 1));
			if (k == "TITLE" && !v.empty()) s.title = v;
			else if (k == "SUBTITLE") s.subtitle = v;
			else if (k == "COURSE") { int cc = tja_parse_course(v); if (cc >= 0 && cc <= COURSE_EDIT) course = cc; }
			else if (k == "SONG" && !v.empty()) { songs++; if (paths.size() < MAX_TJC_SONGS) paths.push_back(v); }
		}
		if (songs == 0) return false;
		// レベルは曲の中で一番高いもの
		for (size_t i = 0; i < paths.size(); i++) {
			std::string p;
			SongEntry e;
			if (resolve_song_path(s.dir, paths[i], p) && make_entry(p, e) && e.course[course] && e.level[course] > level) level = e.level[course];
		}
		s.course[COURSE_DAN] = true;
		s.level[COURSE_DAN] = level;
		return true;
	}

	json_t* root = load_json(path);
	if (root == NULL) return false;
	bool ok = false;
	std::string t = jloc_all(root, "title", 'T', s.loc);
	if (!t.empty()) s.title = t;
	s.subtitle = jloc_all(root, "subtitle", 'S', s.loc);

	if (fmt == FMT_TCI) {
		s.maker = jstr(root, "creator");
		s.wave = jstr(root, "audio");
		double pv = jnum(root, "songpreview", 0);
		s.demostart = pv > 0 && pv < 3600 ? pv : 0;
		json_t* cs = json_object_get(root, "courses");
		std::string first_osu;
		for (size_t i = 0; json_is_array(cs) && i < json_array_size(cs); i++) {
			json_t* c = json_array_get(cs, i);
			int ci = jcourse(c, "difficulty", -1);
			if (ci < 0 || ci > COURSE_TOWER || ci == COURSE_DAN) continue;
			s.course[ci] = true;
			s.level[ci] = (int)jnum(c, "level", 0);
			s.level_icon[ci] = (uint8_t)tja_level_icon(jnum(c, "level", 0));
			s.designer[ci] = s.maker;
			if (first_osu.empty()) first_osu = jstr(c, "single");
			ok = true;
		}
		if (ok && (s.wave.empty() || s.title == base_no_ext(s.file)) && !first_osu.empty()) {
			OsuFile o;
			parse_osu(path_join(s.dir, first_osu), o, true);
			if (s.wave.empty()) s.wave = o.audio;
			if (t.empty() && !(o.title_u.empty() && o.title.empty())) s.title = o.title_u.empty() ? o.title : o.title_u;
			if (s.demostart == 0 && o.preview > 0) s.demostart = o.preview / 1000.0;
		}
	}
	else if (fmt == FMT_TCM) {
		json_t* ch = json_object_get(root, "charts");
		ok = json_is_array(ch) && json_array_size(ch) > 0;
		s.course[COURSE_DAN] = ok;
		s.level[COURSE_DAN] = (int)jnum(root, "level", 10);
		s.level_icon[COURSE_DAN] = (uint8_t)tja_level_icon(jnum(root, "level", 10));
		s.genre_name = "段位道場";
	}
	else if (fmt == FMT_TCT) {
		std::string id = jstr(root, "id");
		ok = !id.empty();
		s.course[COURSE_TOWER] = ok;
		s.level[COURSE_TOWER] = (int)jnum(root, "level", 0);
		s.level_icon[COURSE_TOWER] = (uint8_t)tja_level_icon(jnum(root, "level", 0));
		int diff = jcourse(root, "difficulty", COURSE_ONI);
		if (diff < 0) diff = COURSE_ONI;
		// 曲の情報(題名・音源)は走査が終わってから参照先の曲から埋める(select.cpp)
		s.uid = ">" + std::to_string(diff) + id + (t.empty() ? "" : "*");
	}
	json_decref(root);
	return ok;
}

// ---------------------------------------------------------------- 譜面の読み込み

static bool load_tci(const SongEntry& song, int course, const ChartOption& opt, Chart& chart) {

	json_t* root = load_json(path_join(song.dir, song.file));
	if (root == NULL) return false;
	json_t* cs = json_object_get(root, "courses");
	std::string osu;
	double level = 0;
	int life = 0;
	for (size_t i = 0; json_is_array(cs) && i < json_array_size(cs); i++) {
		json_t* c = json_array_get(cs, i);
		if (jcourse(c, "difficulty", -1) != course) continue;
		osu = jstr(c, "single");
		level = jnum(c, "level", 0);
		life = (int)jnum(c, "life", 5);
		break;
	}
	std::string audio = jstr(root, "audio");
	json_decref(root);
	if (osu.empty()) return false;

	OsuFile o;
	if (!parse_osu(path_join(song.dir, osu), o, false) || !o.valid) return false;
	std::string body, balloon;
	double offset = 0;
	if (!osu_to_tja(o, body, balloon, offset)) return false;
	if (audio.empty()) audio = o.audio;

	char b[64];
	std::string text;
	snprintf(b, sizeof(b), "BPM:%.10g\n", 60000.0 / o.tps[0].mpb);
	text += b;
	snprintf(b, sizeof(b), "OFFSET:%.6f\n", offset);
	text += b;
	text += "WAVE:" + audio + "\n";
	text += course == COURSE_TOWER ? std::string("COURSE:Tower\n") : "COURSE:" + std::to_string(course) + "\n";
	text += "LEVEL:" + std::to_string((int)level) + "\n";
	if (course == COURSE_TOWER) text += "LIFE:" + std::to_string(life > 0 ? life : 5) + "\n";
	if (!balloon.empty()) text += "BALLOON:" + balloon + "\n";
	text += "#START\n" + body + "#END\n";
	body.clear();

	SongEntry s = song;
	if (!o.creator.empty()) s.designer[course] = o.creator;
	if (!tja_load_text(s, text, course, opt, chart)) return false;
	chart.title = song.title;
	chart.subtitle = song.subtitle;
	return true;
}

static bool load_tct(const SongEntry& song, const ChartOption& opt, Chart& chart) {

	json_t* root = load_json(path_join(song.dir, song.file));
	if (root == NULL) return false;
	std::string id = jstr(root, "id");
	int diff = jcourse(root, "difficulty", COURSE_ONI);
	int life = (int)jnum(root, "life", 5);
	double level = jnum(root, "level", -1);
	std::string title = jloc(root, "title"), sub = jloc(root, "subtitle");
	json_decref(root);

	const SongEntry* src = song_find_by_uid(id);
	if (src == NULL || diff < 0 || !src->course[diff]) return false;
	if (!tja_load_chart(*src, diff, opt, chart)) return false;
	chart.course = COURSE_TOWER;
	chart.life = life > 0 && life < 1000 ? life : 5;
	if (level >= 0) { chart.level = (int)level; chart.level_icon = tja_level_icon(level); }
	if (!title.empty()) { chart.title = title; chart.subtitle = sub; }
	chart.wave = abs_path(src->dir, chart.wave);
	chart.bgimage = abs_path(src->dir, chart.bgimage);
	for (size_t i = 0; i < chart.dan.size(); i++) chart.dan[i].wave = abs_path(src->dir, chart.dan[i].wave);
	return true;
}

static bool load_tcm(const SongEntry& song, const ChartOption& opt, Chart& chart) {

	json_t* root = load_json(path_join(song.dir, song.file));
	if (root == NULL) return false;
	std::vector<SubSong> list;
	json_t* ch = json_object_get(root, "charts");
	bool ok = json_is_array(ch);
	for (size_t i = 0; ok && i < json_array_size(ch) && i < 64; i++) {
		json_t* c = json_array_get(ch, i);
		const SongEntry* src = song_find_by_uid(jstr(c, "id"));
		int diff = jcourse(c, "difficulty", COURSE_ONI);
		if (src == NULL || diff < 0 || !src->course[diff] || chart_format(src->file) > FMT_TCI) { ok = false; break; }
		SubSong s = { *src, diff };
		list.push_back(s);
	}
	init_chart(chart, song, COURSE_DAN);
	if (ok) tcm_exams(root, (int)list.size(), chart.exams);
	json_decref(root);
	if (!ok || !merge_songs(list, opt, chart)) return false;
	tja_finalize(chart, opt);
	return true;
}

static bool load_tjc(const SongEntry& song, const ChartOption& opt, Chart& chart) {

	std::string raw;
	if (!read_whole_file(path_join(song.dir, song.file), raw, MAX_JSON_SIZE)) return false;
	std::string text = decode_text(raw);
	std::vector<std::string> lines;
	split_lines(text, lines);
	int course = COURSE_ONI, life = 0;
	std::vector<std::string> paths;
	for (size_t i = 0; i < lines.size(); i++) {
		std::string l = trim(strip_comment(lines[i]));
		size_t c = l.find(':');
		if (c == std::string::npos) continue;
		std::string k = to_upper(trim(l.substr(0, c))), v = trim(l.substr(c + 1));
		if (k == "COURSE") { int cc = tja_parse_course(v); if (cc >= 0 && cc <= COURSE_EDIT) course = cc; }
		else if (k == "LIFE") { int n = parse_int(v, 0); life = n > 0 && n < 1000 ? n : 0; }
		else if (k == "SONG" && !v.empty() && paths.size() < MAX_TJC_SONGS) paths.push_back(v);
	}
	std::vector<SubSong> list;
	for (size_t i = 0; i < paths.size(); i++) {
		std::string p;
		SubSong s;
		if (!resolve_song_path(song.dir, paths[i], p) || !make_entry(p, s.song)) return false;
		s.course = course;
		if (!s.song.course[course]) return false;
		list.push_back(s);
	}
	init_chart(chart, song, COURSE_DAN);
	chart.life = life;
	if (!merge_songs(list, opt, chart)) return false;
	tja_finalize(chart, opt);
	return true;
}

bool fmt_load_chart(const SongEntry& song, int course, const ChartOption& opt, Chart& chart, int fmt) {
	switch (fmt) {
	case FMT_TCI: return load_tci(song, course, opt, chart);
	case FMT_TCT: return course == COURSE_TOWER && load_tct(song, opt, chart);
	case FMT_TCM: return course == COURSE_DAN && load_tcm(song, opt, chart);
	case FMT_TJC: return course == COURSE_DAN && load_tjc(song, opt, chart);
	}
	return false;
}
