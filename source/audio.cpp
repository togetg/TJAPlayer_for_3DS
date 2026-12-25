#include "audio.h"
#include <tremor/ivorbisfile.h>
#include "dr_mp3.h"
#include "dr_wav.h"
#include "dr_flac.h"
#include <vector>
#include <string>

#define MUSIC_CHANNEL   8
// 効果音は 1つの音に複数のチャンネル(声)を持ち、順番に使う。前の音を止めずに次の音をすぐ鳴らせる
// (止めてから鳴らすと、エミュレータでは前の音が終わるまで次が鳴らないことがある)
#define SE_MAX_VOICES   4
#define MUSIC_NBUF      4
#define THREAD_STACK    (64 * 1024)

static bool g_dsp_ok = false;

// ---------------------------------------------------------------- デコーダ(Ogg Vorbis / MP3 / WAV / AIFF / FLAC)
// TJAPlayer3(BASS)が読める ogg / mp3 / wav に加え、aiff と flac も読める。形式は拡張子ではなく中身で判別する

enum DEC_KIND { DEC_NONE = 0, DEC_OGG, DEC_MP3, DEC_WAV, DEC_FLAC };

struct Decoder {
	int kind;
	int channels;
	u32 rate;
	OggVorbis_File vf;
	drmp3 mp3;
	drwav wav;
	drflac* flac;
	FILE* mp3_fp;		// 途中から開いた MP3 のファイル(drmp3 は閉じないので自分で閉じる)
	long mp3_base;		// そのファイル内での開始バイト位置
};

// ---- MP3 を途中から開く
// drmp3 の位置指定はその位置まで全部デコードするので遅い。ビットレートから位置を概算して、
// そのバイト位置を先頭とみなして開く(drmp3 が次のフレームの頭を探して同期する)

static size_t mp3w_read(void* u, void* out, size_t n) {
	Decoder* d = (Decoder*)u;
	return fread(out, 1, n, d->mp3_fp);
}

static drmp3_bool32 mp3w_seek(void* u, int offset, drmp3_seek_origin origin) {
	Decoder* d = (Decoder*)u;
	int r;
	if (origin == DRMP3_SEEK_SET) r = fseek(d->mp3_fp, d->mp3_base + offset, SEEK_SET);
	else if (origin == DRMP3_SEEK_CUR) r = fseek(d->mp3_fp, offset, SEEK_CUR);
	else r = fseek(d->mp3_fp, offset, SEEK_END);
	return r == 0;
}

static drmp3_bool32 mp3w_tell(void* u, drmp3_int64* cur) {
	Decoder* d = (Decoder*)u;
	long p = ftell(d->mp3_fp);
	if (p < 0) return DRMP3_FALSE;
	*cur = p - d->mp3_base;
	return DRMP3_TRUE;
}

// 先頭のフレームからバイト/秒を求め、start_sec 秒の位置(ファイル内のバイト位置)を返す。分からなければ -1
static long mp3_estimate_offset(FILE* fp, double start_sec) {

	static const int br_v1l3[16] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 };
	static const int br_v2l3[16] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 };
	static const int sr_tab[3] = { 44100, 48000, 32000 };

	if (fseek(fp, 0, SEEK_END) != 0) return -1;
	long size = ftell(fp);
	unsigned char b[64];
	long pos = 0;
	fseek(fp, 0, SEEK_SET);
	if (fread(b, 1, 10, fp) == 10 && memcmp(b, "ID3", 3) == 0) {
		pos = 10 + (((long)(b[6] & 127) << 21) | ((long)(b[7] & 127) << 14) | ((b[8] & 127) << 7) | (b[9] & 127));
		if (b[5] & 0x10) pos += 10;
	}
	// 最初のフレームヘッダを探す
	for (int tries = 0; tries < 64 * 1024; tries++, pos++) {
		if (fseek(fp, pos, SEEK_SET) != 0 || fread(b, 1, 4, fp) != 4) return -1;
		if (b[0] != 0xFF || (b[1] & 0xE0) != 0xE0) continue;
		int ver = (b[1] >> 3) & 3;		// 3 = MPEG1, 2 = MPEG2, 0 = MPEG2.5
		int layer = (b[1] >> 1) & 3;	// 1 = Layer III
		int bri = (b[2] >> 4) & 15, sri = (b[2] >> 2) & 3;
		if (ver == 1 || layer != 1 || bri == 0 || bri == 15 || sri == 3) continue;
		int rate = sr_tab[sri] >> (ver == 3 ? 0 : (ver == 2 ? 1 : 2));
		int kbps = (ver == 3) ? br_v1l3[bri] : br_v2l3[bri];
		bool mono = ((b[3] >> 6) & 3) == 3;
		int side = (ver == 3) ? (mono ? 17 : 32) : (mono ? 9 : 17);
		int spf = (ver == 3) ? 1152 : 576;
		double bytes_per_sec = kbps * 1000.0 / 8.0;

		// VBR(Xing / Info ヘッダ)なら総フレーム数と総バイト数から求める
		if (fseek(fp, pos + 4 + side, SEEK_SET) == 0 && fread(b, 1, 16, fp) == 16 &&
			(memcmp(b, "Xing", 4) == 0 || memcmp(b, "Info", 4) == 0)) {
			u32 flags = ((u32)b[4] << 24) | ((u32)b[5] << 16) | ((u32)b[6] << 8) | b[7];
			if (flags & 1) {
				u32 frames = ((u32)b[8] << 24) | ((u32)b[9] << 16) | ((u32)b[10] << 8) | b[11];
				u32 bytes = (u32)(size - pos);
				if (flags & 2) bytes = ((u32)b[12] << 24) | ((u32)b[13] << 16) | ((u32)b[14] << 8) | b[15];
				double dur = (double)frames * spf / rate;
				if (dur > 0) bytes_per_sec = bytes / dur;
			}
		}
		long off = pos + (long)(start_sec * bytes_per_sec);
		if (off >= size - 4096) return -1;
		return off;
	}
	return -1;
}

// 概算では VBR の曲などで数秒ずれることもあるので、練習モードなど譜面と合わせる時は、フレームの頭の位置を
// 数えて正確な位置から始める。位置の表は最後に使った 1 曲分を覚えておく(1 回目だけ、始める所までファイルを読む)
struct Mp3Index {
	std::string path;
	long size;
	u32 delay;			// 曲の始めに捨てる長さ(エンコーダーの遅れ)。頭から流す時は drmp3 が捨てる
	u32 rate, spf;		// 1 フレームの長さ
	std::vector<u32> off;	// フレームの頭のファイル内の位置
	long next;			// 次に調べる位置
	bool end;			// 最後まで数えた
};
static Mp3Index g_mp3_index;

// b から始まる 4 バイトが、同じ種類の Layer III のフレームの頭ならその長さ。違えば 0
static u32 mp3_frame_bytes(const u8* b, u32 rate) {
	static const u16 br1[16] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 };
	static const u16 br2[16] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 };
	static const int sr[3] = { 44100, 48000, 32000 };
	if (b[0] != 0xFF || (b[1] & 0xE0) != 0xE0) return 0;
	const int ver = (b[1] >> 3) & 3, bri = b[2] >> 4, sri = (b[2] >> 2) & 3;
	if (ver == 1 || ((b[1] >> 1) & 3) != 1 || bri == 0 || bri == 15 || sri == 3) return 0;
	const u32 r = sr[sri] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2);
	if (r != rate) return 0;
	return (ver == 3 ? 144000u * br1[bri] : 72000u * br2[bri]) / r + ((b[2] >> 1) & 1);
}

// want 番目のフレームまで数える
static void mp3_index_scan(FILE* fp, u32 want) {
	Mp3Index& x = g_mp3_index;
	static u8 buf[32 * 1024];
	long base = 0, len = 0;		// buf に入っている範囲
	long pos = x.next;
	int junk = 0;
	while (!x.end && x.off.size() <= want) {
		if (pos + 4 > base + len || pos < base) {
			base = pos;
			len = fseek(fp, pos, SEEK_SET) == 0 ? (long)fread(buf, 1, sizeof(buf), fp) : 0;
			if (len < 4) { x.end = true; break; }
		}
		const u32 n = mp3_frame_bytes(buf + (pos - base), x.rate);
		if (n == 0) {	// フレームでない所(曲の後ろのタグなど)は 1 バイトずつ飛ばして探す
			pos++;
			if (++junk > 256 * 1024) x.end = true;
			continue;
		}
		if (pos + (long)n > x.size) { x.end = true; break; }	// 途中で切れている
		junk = 0;
		x.off.push_back((u32)pos);
		pos += n;
	}
	x.next = pos;
}

static bool mp3_open_exact(Decoder& d, const char* path, double start_sec) {

	Mp3Index& x = g_mp3_index;
	FILE* fp = fopen(path, "rb");
	if (fp == NULL) return false;
	fseek(fp, 0, SEEK_END);
	const long size = ftell(fp);
	if (x.path != path || x.size != size) {
		x.path.clear();
		x.off.clear();
		if (!drmp3_init_file(&d.mp3, path, NULL)) { fclose(fp); return false; }
		x.delay = d.mp3.delayInPCMFrames;
		x.rate = d.mp3.sampleRate;
		x.spf = d.mp3.sampleRate >= 32000 ? 1152 : 576;
		x.next = (long)d.mp3.streamStartOffset;	// ID3 と Xing / Info のフレームの後ろ
		x.size = size;
		x.end = false;
		drmp3_uninit(&d.mp3);
		x.path = path;
	}
	const u64 raw = (u64)(start_sec * x.rate + 0.5) + x.delay;	// 捨てる分も含めて、頭から何サンプル目か
	const u32 want = (u32)(raw / x.spf);
	mp3_index_scan(fp, want);
	const u32 n = (u32)x.off.size();
	if (n < 2) { fclose(fp); return false; }
	// 前のフレームに置かれたデータも使うので、少し前からデコードして捨てる
	u32 first = want < n ? want : n - 1;
	first = first > 12 ? first - 12 : 0;
	d.mp3_fp = fp;
	d.mp3_base = (long)x.off[first];
	fseek(fp, d.mp3_base, SEEK_SET);
	if (!drmp3_init(&d.mp3, mp3w_read, mp3w_seek, mp3w_tell, NULL, &d, NULL)) {
		fclose(fp);
		d.mp3_fp = NULL;
		return false;
	}
	// 始めの何フレームかは、前のデータが足りずに飛ばされる。今デコードされているのが何番目かは、読み終えた位置でわかる
	const u32 used = (u32)(d.mp3_base + (long)(d.mp3.streamCursor - d.mp3.dataSize));
	u32 k = first;
	while (k + 1 < n && x.off[k + 1] < used) k++;
	u64 skip = raw > (u64)k * x.spf ? raw - (u64)k * x.spf : 0;
	static int16_t tmp[1152 * 2];
	while (skip > 0) {	// 曲の終わりより後ろなら、最後まで捨てて無音になる
		const u64 r = drmp3_read_pcm_frames_s16(&d.mp3, skip < 1152 ? skip : 1152, tmp);
		if (r == 0) break;
		skip -= r;
	}
	return true;
}

static bool mp3_open_at(Decoder& d, const char* path, double start_sec) {

	d.mp3_fp = fopen(path, "rb");
	if (d.mp3_fp == NULL) return false;
	long off = mp3_estimate_offset(d.mp3_fp, start_sec);
	if (off < 0) { fclose(d.mp3_fp); d.mp3_fp = NULL; return false; }
	d.mp3_base = off;
	fseek(d.mp3_fp, off, SEEK_SET);
	if (!drmp3_init(&d.mp3, mp3w_read, mp3w_seek, mp3w_tell, NULL, &d, NULL)) {
		fclose(d.mp3_fp);
		d.mp3_fp = NULL;
		return false;
	}
	return true;
}

static int detect_kind(const char* path) {

	FILE* fp = fopen(path, "rb");
	if (fp == NULL) return -1;
	unsigned char h[12] = { 0 };
	size_t n = fread(h, 1, sizeof(h), fp);
	fclose(fp);
	if (n >= 4 && memcmp(h, "OggS", 4) == 0) return DEC_OGG;
	if (n >= 12 && (memcmp(h, "RIFF", 4) == 0 || memcmp(h, "RIFX", 4) == 0) && memcmp(h + 8, "WAVE", 4) == 0) return DEC_WAV;
	if (n >= 12 && memcmp(h, "FORM", 4) == 0 && (memcmp(h + 8, "AIFF", 4) == 0 || memcmp(h + 8, "AIFC", 4) == 0)) return DEC_WAV;
	if (n >= 4 && (memcmp(h, "RF64", 4) == 0 || memcmp(h, "riff", 4) == 0)) return DEC_WAV;
	if (n >= 4 && memcmp(h, "fLaC", 4) == 0) return DEC_FLAC;
	if (n >= 3 && memcmp(h, "ID3", 3) == 0) return DEC_MP3;
	if (n >= 2 && h[0] == 0xFF && (h[1] & 0xE0) == 0xE0) return DEC_MP3;
	return DEC_NONE;
}

static void dec_close(Decoder& d) {

	switch (d.kind) {
	case DEC_OGG: ov_clear(&d.vf); break;	// ファイルも閉じられる
	case DEC_MP3:
		drmp3_uninit(&d.mp3);
		if (d.mp3_fp) fclose(d.mp3_fp);
		d.mp3_fp = NULL;
		break;
	case DEC_WAV: drwav_uninit(&d.wav); break;
	case DEC_FLAC: drflac_close(d.flac); d.flac = NULL; break;
	}
	d.kind = DEC_NONE;
}

// 戻り値: MUSIC_OK / MUSIC_NOT_FOUND / MUSIC_NOT_OGG(未対応・壊れている)
// exact = false: MP3 は概算の位置から(選曲画面の試聴用。すぐ始められる)
static int dec_open(Decoder& d, const char* path, double start_sec = 0, bool exact = true) {

	d.kind = DEC_NONE;
	d.flac = NULL;
	d.mp3_fp = NULL;
	int kind = detect_kind(path);
	if (kind < 0) return MUSIC_NOT_FOUND;

	switch (kind) {
	case DEC_OGG: {
		FILE* fp = fopen(path, "rb");
		if (fp == NULL) return MUSIC_NOT_FOUND;
		if (ov_open(fp, &d.vf, NULL, 0) < 0) {	// 失敗時はファイルの所有権は移らない
			fclose(fp);
			return MUSIC_NOT_OGG;
		}
		d.kind = DEC_OGG;
		vorbis_info* vi = ov_info(&d.vf, -1);
		if (vi == NULL) { dec_close(d); return MUSIC_NOT_OGG; }
		d.channels = vi->channels;
		d.rate = (u32)vi->rate;
		break;
	}
	case DEC_MP3:
		if (start_sec > 0 && ((exact && mp3_open_exact(d, path, start_sec)) || mp3_open_at(d, path, start_sec))) start_sec = 0;	// 位置は開いた時点で合っている
		else if (!drmp3_init_file(&d.mp3, path, NULL)) return MUSIC_NOT_OGG;
		d.kind = DEC_MP3;
		d.channels = (int)d.mp3.channels;
		d.rate = d.mp3.sampleRate;
		break;
	case DEC_WAV:
		if (!drwav_init_file(&d.wav, path, NULL)) return MUSIC_NOT_OGG;
		d.kind = DEC_WAV;
		d.channels = (int)d.wav.channels;
		d.rate = d.wav.sampleRate;
		break;
	case DEC_FLAC:
		d.flac = drflac_open_file(path, NULL);
		if (d.flac == NULL) return MUSIC_NOT_OGG;
		d.kind = DEC_FLAC;
		d.channels = (int)d.flac->channels;
		d.rate = d.flac->sampleRate;
		break;
	default:
		return MUSIC_NOT_OGG;
	}
	if (d.channels < 1 || d.channels > 2 || d.rate < 4000 || d.rate > 192000) {
		dec_close(d);
		return MUSIC_NOT_OGG;
	}
	if (start_sec > 0) {	// 途中から(失敗しても先頭から流す)
		u64 frame = (u64)(start_sec * d.rate);
		switch (d.kind) {
		case DEC_OGG: ov_pcm_seek(&d.vf, (ogg_int64_t)frame); break;
		case DEC_WAV: {
			// ADPCM などの圧縮形式は先頭から全部デコードして進むので遅い。非圧縮の時だけ位置を合わせる
			drwav_uint16 tag = d.wav.translatedFormatTag;
			if (tag == DR_WAVE_FORMAT_PCM || tag == DR_WAVE_FORMAT_IEEE_FLOAT || tag == DR_WAVE_FORMAT_ALAW || tag == DR_WAVE_FORMAT_MULAW)
				drwav_seek_to_pcm_frame(&d.wav, frame);
			break;
		}
		case DEC_FLAC: drflac_seek_to_pcm_frame(d.flac, frame); break;
		}
	}
	return MUSIC_OK;
}

// frames フレームまで 16bit PCM で読む。戻り値は読めたフレーム数(0 = 終端)
static u32 dec_read(Decoder& d, int16_t* dst, u32 frames) {

	switch (d.kind) {
	case DEC_OGG: {
		size_t want = (size_t)frames * d.channels * sizeof(int16_t);
		size_t pos = 0;
		int section = 0, errors = 0;
		char* p = (char*)dst;
		while (pos < want) {
			size_t chunk = want - pos;
			if (chunk > 4096) chunk = 4096;
			long r = ov_read(&d.vf, p + pos, (int)chunk, &section);
			if (r == 0) break;
			if (r < 0) {		// 壊れたページ等は読み飛ばす
				if (++errors > 32) break;
				continue;
			}
			pos += (size_t)r;
		}
		return (u32)(pos / (d.channels * sizeof(int16_t)));
	}
	case DEC_MP3: return (u32)drmp3_read_pcm_frames_s16(&d.mp3, frames, dst);
	case DEC_WAV: return (u32)drwav_read_pcm_frames_s16(&d.wav, frames, dst);
	case DEC_FLAC: return (u32)drflac_read_pcm_frames_s16(d.flac, frames, dst);
	}
	return 0;
}

// ---------------------------------------------------------------- 効果音

struct SoundEffect {
	int16_t* data;
	u32 frames;
	u32 rate;
	int channels;
	int voices;
	int next;
	int ch[SE_MAX_VOICES];
	ndspWaveBuf wb[SE_MAX_VOICES];
};
static SoundEffect g_se[SOUND_NUM];

// 音ごとの声の数。実機では 1 声(前の音を止めて鳴らす)で問題ないので 1 のまま。
// エミュレータの遅れ対策で増やす場合は、ドン・カッを SE_MAX_VOICES にする(音が重なって鳴るようになる)
static int se_voice_count(int id) {
	(void)id;
	return 1;
}
// チャンネルを割り当てる(曲のチャンネルは飛ばす)
static void assign_se_channels() {
	int c = 0;
	for (int i = 0; i < SOUND_NUM; i++) {
		g_se[i].voices = se_voice_count(i);
		g_se[i].next = 0;
		for (int v = 0; v < g_se[i].voices; v++) {
			if (c == MUSIC_CHANNEL) c++;
			g_se[i].ch[v] = c++;
		}
	}
}
static float g_se_volume = 1.0f;

// 効果音を丸ごとデコードして linear メモリに置く
static Decoder g_se_dec;

static bool load_se(const char* path, SoundEffect& se) {

	memset(&se, 0, sizeof(se));
	Decoder& d = g_se_dec;
	if (dec_open(d, path) != MUSIC_OK) return false;

	const u32 max_frames = 10 * 48000;
	se.data = (int16_t*)linearAlloc((size_t)max_frames * d.channels * sizeof(int16_t));
	if (se.data == NULL) {
		dec_close(d);
		return false;
	}
	u32 pos = 0;
	while (pos < max_frames) {
		u32 r = dec_read(d, se.data + (size_t)pos * d.channels, max_frames - pos > 4096 ? 4096 : max_frames - pos);
		if (r == 0) break;
		pos += r;
	}
	se.rate = d.rate;
	se.channels = d.channels;
	se.frames = pos;
	dec_close(d);

	if (se.frames == 0) {
		linearFree(se.data);
		se.data = NULL;
		return false;
	}
	// 読んだ長さぶんに詰め直す(10秒ぶん確保したままだと効果音1つで約1MBの linear メモリを使う)
	size_t bytes = (size_t)se.frames * se.channels * sizeof(int16_t);
	int16_t* fit = (int16_t*)linearAlloc(bytes);
	if (fit != NULL) {
		memcpy(fit, se.data, bytes);
		linearFree(se.data);
		se.data = fit;
	}
	DSP_FlushDataCache(se.data, (size_t)se.frames * se.channels * sizeof(int16_t));
	return true;
}

static void setup_se_channel(int id) {

	float mix[12];
	memset(mix, 0, sizeof(mix));
	mix[0] = mix[1] = g_se_volume;
	for (int v = 0; v < g_se[id].voices; v++) {
		int ch = g_se[id].ch[v];
		ndspChnReset(ch);
		ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
		ndspChnSetRate(ch, (float)g_se[id].rate);
		ndspChnSetFormat(ch, g_se[id].channels == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
		ndspChnSetMix(ch, mix);
	}
}

static s32 g_main_prio = 0x30;	// メインスレッドの優先度(再生スレッドはこれより少し高くする)

// 効果音を読む。external なら、TJAP と同じ形式で sdmc:/tjafiles/theme2/ の
// don.ogg / ka.ogg / balloonbreak.ogg / failed.ogg / dendenbreak.ogg を使う(無いものは本体の音)。
// このアプリだけの音も、同じフォルダに同じ名前(countdown.ogg など)で置けば差し替わる
#define SE_THEME_DIR "sdmc:/tjafiles/theme2/"
static const char* g_theme_loaded[SOUND_NUM];	// 差し替えで読めたファイル名
static int g_theme_loaded_n = 0;

static std::string g_tone_dir;	// 音色のフォルダ("" = 選んでいない)
static bool g_tone_ok = false;	// 音色の音を 1 つでも読めた
static bool g_se_external = false;

// from <= i < to の音を読む
static void load_se_range(bool external, int from, int to) {
	struct { const char* romfs; const char* theme; } f[SOUND_NUM] = {
		{ "romfs:/don.ogg", "don.ogg" }, { "romfs:/katsu.ogg", "ka.ogg" }, { "romfs:/balloonbreak.ogg", "balloonbreak.ogg" },
		{ "romfs:/countdown.ogg", "countdown.ogg" }, { "romfs:/kusu_fast.ogg", "kusu_fast.ogg" }, { "romfs:/kusu_slow.ogg", "kusu_slow.ogg" },
		{ "romfs:/kusu_bad.ogg", "kusu_bad.ogg" }, { "romfs:/bomb.ogg", "bomb.ogg" }, { "romfs:/end_clear.ogg", "end_clear.ogg" },
		{ "romfs:/end_fullcombo.ogg", "end_fullcombo.ogg" }, { "romfs:/end_failed.ogg", "end_failed.ogg" },
		{ "romfs:/click.ogg", "click.ogg" },
		{ NULL, "failed.ogg" }, { NULL, "dendenbreak.ogg" },
	};
	for (int i = from; i < to; i++) {
		bool ok = false;
		if (!g_tone_dir.empty() && (i == SOUND_DON || i == SOUND_KATSU)) {	// 音色は差し替えより優先
			ok = load_se((g_tone_dir + f[i].theme).c_str(), g_se[i]);
			if (ok) g_tone_ok = true;
		}
		if (!ok && external) {
			char path[96];
			snprintf(path, sizeof(path), SE_THEME_DIR "%s", f[i].theme);
			ok = load_se(path, g_se[i]);
			if (ok) g_theme_loaded[g_theme_loaded_n++] = f[i].theme;	// 文字列は表の中のものなので消えない
		}
		if (!ok) {
			if (f[i].romfs) load_se(f[i].romfs, g_se[i]);
			else memset(&g_se[i], 0, sizeof(g_se[i]));
		}
	}
	assign_se_channels();	// load_se が中身を消すので、読んだ後に決める
	for (int i = from; i < to; i++) if (g_se[i].data != NULL) setup_se_channel(i);
}

static void load_all_se(bool external) {
	g_se_external = external;
	g_theme_loaded_n = 0;
	g_tone_ok = false;
	load_se_range(external, 0, SOUND_NUM);
}

static void free_se_range(int from, int to) {
	for (int i = from; i < to; i++)
		for (int v = 0; v < g_se[i].voices; v++) ndspChnWaveBufClear(g_se[i].ch[v]);
	svcSleepThread(20 * 1000 * 1000LL);	// DSP が使い終わるのを待つ
	for (int i = from; i < to; i++) {
		if (g_se[i].data != NULL) linearFree(g_se[i].data);
		g_se[i].data = NULL;
	}
}

void audio_reload_se(bool external_se) {
	if (!g_dsp_ok) return;
	free_se_range(0, SOUND_NUM);
	load_all_se(external_se);
}

bool audio_set_tone(const std::string& dir) {
	if (dir == g_tone_dir) return g_tone_ok;
	g_tone_dir = dir;
	g_tone_ok = false;
	if (!g_dsp_ok) return true;	// audio_init で読む
	free_se_range(SOUND_DON, SOUND_KATSU + 1);
	const int n = g_theme_loaded_n;	// 差し替えで読めたファイル名の一覧は変えない
	g_theme_loaded_n = 0;
	const char* keep[SOUND_NUM];
	memcpy(keep, g_theme_loaded, sizeof(keep));
	load_se_range(g_se_external, SOUND_DON, SOUND_KATSU + 1);
	memcpy(g_theme_loaded, keep, sizeof(keep));
	g_theme_loaded_n = n;
	return g_tone_ok;
}

int se_theme_loaded(const char** names, int max) {
	int n = g_theme_loaded_n < max ? g_theme_loaded_n : max;
	for (int i = 0; i < n; i++) names[i] = g_theme_loaded[i];
	return g_theme_loaded_n;
}

bool se_loaded(int id) {
	return g_dsp_ok && id >= 0 && id < SOUND_NUM && g_se[id].data != NULL;
}

bool audio_init(bool external_se) {

	svcGetThreadPriority(&g_main_prio, CUR_THREAD_HANDLE);
	g_dsp_ok = R_SUCCEEDED(ndspInit());
	if (!g_dsp_ok) return false;

	ndspSetOutputMode(NDSP_OUTPUT_STEREO);
	ndspSetMasterVol(1.0f);

	load_all_se(external_se);

	return true;
}

bool audio_available() {
	return g_dsp_ok;
}

void se_set_volume(float vol) {

	if (vol < 0) vol = 0;
	if (vol > 2) vol = 2;
	g_se_volume = vol;
	if (!g_dsp_ok) return;
	for (int i = 0; i < SOUND_NUM; i++) {
		if (g_se[i].data == NULL) continue;
		float mix[12];
		memset(mix, 0, sizeof(mix));
		mix[0] = mix[1] = g_se_volume;
		for (int v = 0; v < g_se[i].voices; v++) ndspChnSetMix(g_se[i].ch[v], mix);
	}
}

void se_play(int id) {

	if (!g_dsp_ok || id < 0 || id >= SOUND_NUM || g_se[id].data == NULL) return;
	SoundEffect& se = g_se[id];
	int v = se.next;
	se.next = (se.next + 1) % se.voices;
	int ch = se.ch[v];
	ndspChnWaveBufClear(ch);	// 一番古い声だけ止める
	memset(&se.wb[v], 0, sizeof(ndspWaveBuf));
	se.wb[v].data_vaddr = se.data;
	se.wb[v].nsamples = se.frames;
	se.wb[v].looping = false;
	ndspChnWaveBufAdd(ch, &se.wb[v]);
}

// ---------------------------------------------------------------- 音楽(ストリーミング再生)

struct MusicStream {
	bool open;
	Decoder dec;
	int channels;
	u32 rate;
	u32 buf_frames;
	int16_t* data[MUSIC_NBUF];
	ndspWaveBuf wb[MUSIC_NBUF];
	u64 buf_start[MUSIC_NBUF];	// 各バッファの先頭が曲の何フレーム目か
	u64 decoded_frames;
	bool eof;
	volatile bool started;
	volatile bool finished;
	volatile bool quit;
	u64 last_pos;
	int fill_buf;		// 裏で少しずつデコードしているバッファ(バッファは 0,1,2,3,0… の順に使う)
	u32 fill_pos;		// そのバッファにデコード済みのフレーム数
	Thread thread;
	LightLock lock;
};
static MusicStream g_music;
static float g_music_speed = 1.0f;
static bool g_music_lock_init = false;

// 1バッファ分デコードする。戻り値はフレーム数(0 = 終端)
static u32 decode_into(int i) {

	MusicStream& m = g_music;
	u32 pos = 0;
	while (pos < m.buf_frames) {
		u32 r = dec_read(m.dec, m.data[i] + (size_t)pos * m.channels, m.buf_frames - pos);
		if (r == 0) break;
		pos += r;
	}
	return pos;
}

// バッファ i をデコードしてキューに積む。終端なら false
static void queue_buf(int i, u32 frames) {

	MusicStream& m = g_music;
	memset(&m.wb[i], 0, sizeof(ndspWaveBuf));
	m.wb[i].data_vaddr = m.data[i];
	m.wb[i].nsamples = frames;
	m.wb[i].looping = false;
	m.buf_start[i] = m.decoded_frames;
	m.decoded_frames += frames;
	DSP_FlushDataCache(m.data[i], frames * m.channels * sizeof(int16_t));
	ndspChnWaveBufAdd(MUSIC_CHANNEL, &m.wb[i]);
}

static bool fill_and_queue(int i) {

	MusicStream& m = g_music;
	if (m.eof) return false;
	u32 frames = decode_into(i);
	if (frames == 0) {
		m.eof = true;
		return false;
	}
	queue_buf(i, frames);
	return true;
}

// 1回にデコードする量。バッファサイズを大きくしていても、まとめてデコードしてメインのスレッドを止めないように
#define MUSIC_CHUNK_FRAMES 1024

#ifdef TJA_SCANLOG
int g_music_underruns = 0;
#endif

static void music_thread(void*) {

	MusicStream& m = g_music;
	while (!m.quit) {

		if (m.started && !m.finished) {
			// 空いたバッファを順に、少しずつデコードする(デコード中はロックしない。music_time を待たせないため)
			bool decoded = false;
			int i = m.fill_buf;
			if (!m.eof && m.wb[i].status == NDSP_WBUF_DONE) {
				u32 want = m.buf_frames - m.fill_pos;
				if (want > MUSIC_CHUNK_FRAMES) want = MUSIC_CHUNK_FRAMES;
				u32 r = dec_read(m.dec, m.data[i] + (size_t)m.fill_pos * m.channels, want);
				m.fill_pos += r;
				decoded = true;
				bool end = (r == 0);
				if (end || m.fill_pos >= m.buf_frames) {
					LightLock_Lock(&m.lock);
					if (m.fill_pos > 0) queue_buf(i, m.fill_pos);
					if (end) m.eof = true;
					LightLock_Unlock(&m.lock);
					m.fill_pos = 0;
					m.fill_buf = (i + 1) % MUSIC_NBUF;
				}
			}
			LightLock_Lock(&m.lock);
			bool any_active = false;
#ifdef TJA_SCANLOG
			{	// 先読みが全部空になっていたら音切れ
				bool act = false;
				for (int i = 0; i < MUSIC_NBUF; i++) if (m.wb[i].status == NDSP_WBUF_QUEUED || m.wb[i].status == NDSP_WBUF_PLAYING) act = true;
				if (!act && !m.eof && m.decoded_frames > 0) g_music_underruns++;
			}
#endif
			for (int k = 0; k < MUSIC_NBUF; k++)
				if (m.wb[k].status == NDSP_WBUF_QUEUED || m.wb[k].status == NDSP_WBUF_PLAYING) any_active = true;
			if (m.eof && !any_active) m.finished = true;
			LightLock_Unlock(&m.lock);
			if (decoded) {
				// 先読みに余裕があれば(再生中の他にもう1つ積んである)ゆっくり、無ければ急いでデコードする。
				// ゆっくりでも再生の2倍以上の速さなので追いつく。まとめてデコードして演奏のフレームを止めないように
				int active = 0;
				for (int k = 0; k < MUSIC_NBUF; k++)
					if (m.wb[k].status == NDSP_WBUF_QUEUED || m.wb[k].status == NDSP_WBUF_PLAYING) active++;
				svcSleepThread((active >= 2 ? 8 : 1) * 1000 * 1000LL);
				continue;
			}
		}
		svcSleepThread(4 * 1000 * 1000LL);	// 4ms 必ず休む(他スレッドを止めない)
	}
}

int music_check_file(const std::string& path) {

	if (g_music.open) {		// 再生中の Decoder は使えないので中身の判別だけ
		int k = detect_kind(path.c_str());
		return k < 0 ? MUSIC_NOT_FOUND : (k == DEC_NONE ? MUSIC_NOT_OGG : MUSIC_OK);
	}
	int r = dec_open(g_music.dec, path.c_str());
	if (r == MUSIC_OK) dec_close(g_music.dec);
	return r;
}

int music_open(const std::string& path, int buffer_samples, float volume, double start_sec, bool exact) {

	music_close();
	if (!g_dsp_ok) return MUSIC_NO_DSP;

	MusicStream& m = g_music;
	if (!g_music_lock_init) {
		LightLock_Init(&m.lock);
		g_music_lock_init = true;
	}

	int r = dec_open(m.dec, path.c_str(), start_sec, exact);
	if (r != MUSIC_OK) return r;
	m.thread = NULL;
	for (int i = 0; i < MUSIC_NBUF; i++) m.data[i] = NULL;
	m.open = true;
	m.channels = m.dec.channels;
	m.rate = m.dec.rate;

	if (buffer_samples < MIN_BUFFER_SIZE) buffer_samples = MIN_BUFFER_SIZE;
	if (buffer_samples > MAX_BUFFER_SIZE) buffer_samples = MAX_BUFFER_SIZE;
	m.buf_frames = (u32)buffer_samples / m.channels;

	for (int i = 0; i < MUSIC_NBUF; i++) {
		m.data[i] = (int16_t*)linearAlloc(m.buf_frames * m.channels * sizeof(int16_t));
		memset(&m.wb[i], 0, sizeof(ndspWaveBuf));
		m.wb[i].status = NDSP_WBUF_DONE;
		m.buf_start[i] = 0;
		if (m.data[i] == NULL) {
			music_close();
			return MUSIC_NOT_OGG;
		}
	}
	m.decoded_frames = 0;
	m.eof = false;
	m.started = false;
	m.finished = false;
	m.quit = false;
	m.last_pos = 0;

	float mix[12];
	memset(mix, 0, sizeof(mix));
	if (volume < 0) volume = 0;
	if (volume > 2) volume = 2;
	mix[0] = mix[1] = volume;

	ndspChnWaveBufClear(MUSIC_CHANNEL);
	ndspChnReset(MUSIC_CHANNEL);
	ndspChnSetInterp(MUSIC_CHANNEL, NDSP_INTERP_POLYPHASE);
	ndspChnSetRate(MUSIC_CHANNEL, (float)m.rate * g_music_speed);
	ndspChnSetFormat(MUSIC_CHANNEL, m.channels == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
	ndspChnSetMix(MUSIC_CHANNEL, mix);
	ndspChnSetPaused(MUSIC_CHANNEL, true);

	// 先読み(一時停止状態でキューに積んでおく)
	for (int i = 0; i < MUSIC_NBUF; i++) fill_and_queue(i);
	m.fill_buf = 0;
	m.fill_pos = 0;

	// メインより少し高く。ただしスレッド内では必ず休む(裏のスレッドから開いても同じ優先度にする)
	s32 prio = g_main_prio;
	if (prio > 0x19) prio -= 1;
	m.thread = threadCreate(music_thread, NULL, THREAD_STACK, prio, -2, false);
	if (m.thread == NULL) {
		music_close();
		return MUSIC_NOT_OGG;
	}
	return MUSIC_OK;
}

void music_start() {

	if (!g_music.open || g_music.started) return;
	g_music.started = true;
	ndspChnSetPaused(MUSIC_CHANNEL, false);
}

void music_set_speed(float speed) {

	if (speed < 0.25f) speed = 0.25f;
	if (speed > 4.0f) speed = 4.0f;
	g_music_speed = speed;
	if (g_music.open) ndspChnSetRate(MUSIC_CHANNEL, (float)g_music.rate * speed);
}

void music_set_paused(bool paused) {

	if (!g_music.open || !g_music.started) return;
	ndspChnSetPaused(MUSIC_CHANNEL, paused);
}

void music_close() {

	MusicStream& m = g_music;
	if (!m.open) return;

	m.quit = true;
	if (m.thread != NULL) {
		threadJoin(m.thread, U64_MAX);	// スレッドは4ms毎に quit を確認するので必ず終わる
		threadFree(m.thread);
		m.thread = NULL;
	}

	ndspChnWaveBufClear(MUSIC_CHANNEL);
	ndspChnReset(MUSIC_CHANNEL);
	svcSleepThread(20 * 1000 * 1000LL);	// DSPがバッファを使い終わるのを待ってから解放

	for (int i = 0; i < MUSIC_NBUF; i++) {
		if (m.data[i] != NULL) linearFree(m.data[i]);
		m.data[i] = NULL;
	}
	dec_close(m.dec);	// ファイルもここで閉じられる
	m.open = false;
	m.started = false;
	m.finished = false;
}

void music_set_volume(float volume) {

	if (!g_music.open) return;
	if (volume < 0) volume = 0;
	if (volume > 2) volume = 2;
	float mix[12];
	memset(mix, 0, sizeof(mix));
	mix[0] = mix[1] = volume;
	ndspChnSetMix(MUSIC_CHANNEL, mix);
}

bool music_is_open() {
	return g_music.open;
}

bool music_buffers_full() {

	const MusicStream& m = g_music;
	if (!m.open || !m.started || m.eof) return true;
	for (int i = 0; i < MUSIC_NBUF; i++)
		if (m.wb[i].status != NDSP_WBUF_QUEUED && m.wb[i].status != NDSP_WBUF_PLAYING) return false;
	return true;
}

bool music_is_started() {
	return g_music.open && g_music.started;
}

bool music_is_finished() {
	return !g_music.open || g_music.finished;
}

double music_time() {

	MusicStream& m = g_music;
	if (!m.open || !m.started || m.rate == 0) return 0;

	LightLock_Lock(&m.lock);
	u16 seq = ndspChnGetWaveBufSeq(MUSIC_CHANNEL);
	u32 pos = ndspChnGetSamplePos(MUSIC_CHANNEL);
	u64 frames = m.last_pos;
	if (m.finished) frames = m.decoded_frames;
	else {
		for (int i = 0; i < MUSIC_NBUF; i++) {
			if (m.wb[i].sequence_id == seq && (m.wb[i].status == NDSP_WBUF_PLAYING || m.wb[i].status == NDSP_WBUF_QUEUED)) {
				frames = m.buf_start[i] + pos;
				break;
			}
		}
	}
	if (frames < m.last_pos) frames = m.last_pos;	// 単調増加にする
	m.last_pos = frames;
	LightLock_Unlock(&m.lock);

	return (double)frames / (double)m.rate;
}

void audio_exit() {

	music_close();
	if (!g_dsp_ok) return;

	free_se_range(0, SOUND_NUM);
	ndspExit();
	g_dsp_ok = false;
}

#ifdef TJA_SELFTEST
// 開発用: 各形式を10秒分デコードして速度を測り、PCM を書き出す
void audio_bench(const char* path, const char* dump, FILE* log, double start_sec) {

	static Decoder d;
	static int16_t buf[4096 * 2];
	double t0 = sys_time();
	int r = dec_open(d, path, start_sec);
	double t1 = sys_time();
	if (r != MUSIC_OK) { fprintf(log, "BENCH %s open_fail=%d\n", path, r); return; }
	FILE* out = dump ? fopen(dump, "wb") : NULL;
	u64 total = 0, want = (u64)d.rate * (start_sec > 0 ? 2 : 10);
	while (total < want) {
		u32 n = dec_read(d, buf, 4096);
		if (n == 0) break;
		if (out) fwrite(buf, sizeof(int16_t) * d.channels, n, out);
		total += n;
	}
	double t2 = sys_time();
	if (out) fclose(out);
	fprintf(log, "BENCH %s kind=%d ch=%d rate=%u frames=%llu open=%.3f decode=%.3f (%.1f%% of realtime)\n",
		path, d.kind, d.channels, (unsigned)d.rate, (unsigned long long)total, t1 - t0, t2 - t1, (t2 - t1) / ((double)total / d.rate) * 100.0);
	dec_close(d);
}
#endif

#ifdef TJA_DEMO
#include "demo.h"
static SoundEffect g_tone_bank[DEMO_BANK][2];
void audio_demo_load(int slot, const std::string& dir) {
	static const char* const F[2] = { "don.ogg", "ka.ogg" };
	if (!g_dsp_ok) return;
	for (int i = 0; i < 2; i++) {
		g_tone_bank[0][i] = g_se[SOUND_DON + i];
		if (g_tone_bank[slot][i].data == NULL) load_se((dir + F[i]).c_str(), g_tone_bank[slot][i]);
	}
}
void audio_demo_set(int slot) {
	if (!g_dsp_ok) return;
	for (int i = 0; i < 2; i++) {
		const SoundEffect& b = g_tone_bank[slot][i];
		SoundEffect& s = g_se[SOUND_DON + i];
		if (b.data == NULL || s.data == b.data) continue;
		for (int v = 0; v < s.voices; v++) ndspChnWaveBufClear(s.ch[v]);
		s.data = b.data; s.frames = b.frames; s.rate = b.rate; s.channels = b.channels;
		setup_se_channel(SOUND_DON + i);
	}
}
#endif
