// 開発用: make 3dsx SELFTEST=1 でビルドすると、全曲・全コースの譜面を解析してSDにログを書き出して終了する
#ifdef TJA_SELFTEST
#include "common.h"
#include "select.h"
#include "tja.h"

int select_cache_hits();

void run_selftest(const char* root, const char* log_path) {

	FILE* fp = fopen(log_path, "w");
	if (fp == NULL) return;
	// 落ちた時にどの譜面かわかるように、読む前に書いておく
	FILE* tr = fopen("sdmc:/tja_selftest_trace.log", "w");
	double t0 = sys_time();
	{ extern double g_prof_open, g_prof_read; g_prof_open = g_prof_read = 0; }
	select_scan(NULL, root);
	double t1 = sys_time();
	extern double g_prof_open, g_prof_read;
	fprintf(fp, "SCAN songs=%d time=%.3f open=%.3f read=%.3f cache_hits=%d\n", (int)g_songs.size(), t1 - t0, g_prof_open, g_prof_read, select_cache_hits());

	ChartOption opt;
	opt.speed = 1.0; opt.offset = 0; opt.random = 0; opt.swap = false;
	for (size_t i = 0; i < g_songs.size(); i++) {
		const SongEntry& s = g_songs[i];
		for (int c = 0; c < COURSE_NUM; c++) {
			if (!s.course[c]) continue;
			if (tr) { fprintf(tr, "%s/%s|%d\n", s.dir.c_str(), s.file.c_str(), c); fflush(tr); }
			Chart ch;
			double a = sys_time();
			bool ok = tja_load_chart(s, c, opt, ch);
			double b = sys_time();
			int cnt[16] = { 0 };
			int bal = 0;
			double last = -1e9;
			for (size_t k = 0; k < ch.notes.size(); k++) {
				if (ch.notes[k].branch != BRANCH_COMMON && ch.notes[k].branch != BRANCH_M) continue;
				if (ch.notes[k].type < 16) cnt[ch.notes[k].type]++;
				double e = ch.notes[k].end_time > ch.notes[k].time ? ch.notes[k].end_time : ch.notes[k].time;
				if (e > last) last = e;
				bal += ch.notes[k].balloon_need;
			}
			fprintf(fp, "%s/%s|%d|ok=%d|lv=%d|n=%d,%d,%d,%d|roll=%d,%d|bal=%d,%d|sum=%d|last=%.3f|first=%.3f|bars=%d|br=%d|ev=%d|wave=%s|ms=%.1f\n",
				s.dir.c_str(), s.file.c_str(), c, ok, s.level[c], cnt[1], cnt[2], cnt[3], cnt[4], cnt[5], cnt[6], cnt[7], cnt[9], bal,
				last + ch.offset, ch.first_time + ch.offset, (int)ch.bars.size(), (int)ch.branches.size(), (int)ch.events.size(), ch.wave.c_str(), (b - a) * 1000);
			{	// 演出命令などの読み取り結果
				int ndir = 0, ny = 0, nsud = 0, nfix = 0;
				for (size_t k = 0; k < ch.notes.size(); k++) {
					const Note& n = ch.notes[k];
					if (n.dir) ndir++;
					if (n.speed_y != 0) ny++;
					if (n.appear > 0 || n.move > 0) nsud++;
					if (n.senote_fix != 0xFF) nfix++;
				}
				fprintf(fp, "  X|title=%s|sub=%s|genre=%s|bpm=%.2f|lv=%d|mode=%d|tempo=%d|jpos=%d|lyric=%d|hidbr=%d|gincr=%d|head=%.2f|dir=%d|sy=%d|sud=%d|sefix=%d|notes=%d\n",
					ch.title.c_str(), ch.subtitle.c_str(), s.genre_name.c_str(), ch.bpm, ch.level, ch.scroll_mode, (int)ch.tempo.size(), (int)ch.jpos.size(),
					(int)ch.lyrics.size(), ch.hidden_branch, ch.gauge_incr, ch.headscroll, ndir, ny, nsud, nfix, (int)ch.notes.size());
				{	// 読み取り結果の要約(直す前後の比較用)。hash が違えば何かが変わっている
					double ht = 0, hs = 0; long hse = 0, hb = 0, hsp = 0; double hbar = 0, hbr = 0;
					for (size_t k = 0; k < ch.notes.size(); k++) {
						const Note& n = ch.notes[k];
						ht += n.time * (n.type + 1) * (n.branch + 1) + n.end_time * 0.37; hs += n.speed * (n.type + 1); hsp += (long)(n.speed_y * 10);
						hse = (hse * 31 + n.senote) % 1000003; hb = (hb * 31 + n.balloon_need) % 1000003;
					}
					for (size_t k = 0; k < ch.bars.size(); k++) hbar += ch.bars[k].time * (ch.bars[k].branch + 1) * (ch.bars[k].visible ? 2 : 1);
					for (size_t k = 0; k < ch.branches.size(); k++) hbr += ch.branches[k].judge_time;
					fprintf(fp, "  H|t=%.2f|sp=%.0f|sy=%ld|se=%ld|bal=%ld|bar=%.2f|jt=%.3f|si=%d|sd=%d|life=%d\n", ht, hs, hsp, hse, hb, hbar, hbr, ch.scoreinit, ch.scorediff, ch.life);
				}
				if (s.dir.find("cmp") != std::string::npos) {	// 小さい確認用の譜面は全部出す
					for (size_t k = 0; k < ch.notes.size(); k++) {
						const Note& n = ch.notes[k];
						fprintf(fp, "    C t=%.3f ty=%d br=%d end=%.3f bal=%d sp=%.1f se=%d border=%.3f ap=%.2f mv=%.2f\n", n.time, n.type, n.branch, n.end_time, n.balloon_need, n.speed, n.senote, n.border, n.appear, n.move);
					}
					for (size_t k = 0; k < ch.bars.size(); k++) fprintf(fp, "    B t=%.3f br=%d vis=%d\n", ch.bars[k].time, ch.bars[k].branch, ch.bars[k].visible);
					for (size_t k = 0; k < ch.branches.size(); k++) fprintf(fp, "    P judge=%.3f start=%.3f cond=%d\n", ch.branches[k].judge_time, ch.branches[k].start_time, ch.branches[k].condition);
				}
				for (size_t k = 0; k < ch.dan.size(); k++)
					fprintf(fp, "    D %s|%s|%s|%s|%d,%d|curtain=%.3f start=%.3f\n", ch.dan[k].title.c_str(), ch.dan[k].subtitle.c_str(), ch.dan[k].genre.c_str(),
						ch.dan[k].wave.c_str(), ch.dan[k].scoreinit, ch.dan[k].scorediff, ch.dan[k].curtain_time, ch.dan[k].start_time);
				for (size_t k = 0; k < ch.exams.size(); k++) {
					if (ch.exams[k].seg >= 0)
						fprintf(fp, "    E type=%d red=%d gold=%d less=%d seg=%d\n", ch.exams[k].type, ch.exams[k].red, ch.exams[k].gold, ch.exams[k].less, ch.exams[k].seg);
					else fprintf(fp, "    E type=%d red=%d gold=%d less=%d\n", ch.exams[k].type, ch.exams[k].red, ch.exams[k].gold, ch.exams[k].less);
				}
				{	// OpenTaiko だけの機能
					int ndoron = 0, nsplit = 0;
					for (size_t k = 0; k < ch.notes.size(); k++) if (ch.notes[k].flags & NF_DORON) ndoron++;
					for (size_t k = 0; k < ch.events.size(); k++) if (ch.events[k].type == EVENT_SPLITLANE || ch.events[k].type == EVENT_MERGELANE) nsplit++;
					if (cnt[NOTE_BOMB] || cnt[NOTE_FUSE] || cnt[NOTE_ADLIB] || cnt[NOTE_KADON] || ndoron || nsplit || ch.life)
						fprintf(fp, "  O|bomb=%d|fuse=%d|adlib=%d|kadon=%d|doron=%d|split=%d|life=%d\n",
							cnt[NOTE_BOMB], cnt[NOTE_FUSE], cnt[NOTE_ADLIB], cnt[NOTE_KADON], ndoron, nsplit, ch.life);
				}
				if (!ch.maker.empty() || !ch.designer.empty() || !s.uid.empty())
					fprintf(fp, "  M|maker=%s|designer=%s|uid=%s\n", ch.maker.c_str(), ch.designer.c_str(), s.uid.c_str());
				if (chart_format(s.file) != FMT_TJA) {	// TJA 以外の形式は先頭のノーツを出す
					for (size_t k = 0; k < ch.notes.size() && k < 60; k++) {
						const Note& n = ch.notes[k];
						fprintf(fp, "    T t=%.4f ty=%d end=%.4f bal=%d sp=%.1f seg=%d beat=%.2f\n", n.time, n.type, n.end_time, n.balloon_need, n.speed, n.seg, n.beat);
					}
					for (size_t k = 0; k < ch.bars.size() && k < 30; k++) fprintf(fp, "    B t=%.4f sp=%.1f\n", ch.bars[k].time, ch.bars[k].speed);
				}
				for (size_t k = 0; k < ch.jpos.size() && k < 8; k++)
					fprintf(fp, "    J t=%.3f d=%.2f dx=%.1f dy=%.1f\n", ch.jpos[k].time, ch.jpos[k].duration, ch.jpos[k].dx, ch.jpos[k].dy);
				for (size_t k = 0; k < ch.lyrics.size() && k < 12; k++)
					fprintf(fp, "    L t=%.3f br=%d %s\n", ch.lyrics[k].time, ch.lyrics[k].branch, ch.lyrics[k].text.c_str());
				for (size_t k = 0; k < ch.notes.size() && k < 400; k++) {
					const Note& n = ch.notes[k];
					if (n.dir || n.speed_y != 0 || n.appear > 0 || n.move > 0 || n.senote_fix != 0xFF || n.speed <= 0)
						fprintf(fp, "    N t=%.3f ty=%d sp=%.1f sy=%.1f dir=%d ap=%.2f mv=%.2f se=%d fix=%d beat=%.2f\n", n.time, n.type, n.speed, n.speed_y, n.dir, n.appear, n.move, n.senote, n.senote_fix, n.beat);
				}
			}
		}
	}
	if (tr) { fprintf(tr, "END\n"); fclose(tr); }
	fprintf(fp, "END total=%.3f\n", sys_time() - t0);
	fclose(fp);
}
#endif
