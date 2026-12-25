#include "tone.h"
#include "audio.h"
#include "option.h"

static std::vector<SkinEntry> g_tones;
static std::string g_tone_id;	// 今の音色("" = 通常)

void tone_list() { skin_list("tone", "tone.txt", g_tones, "don.ogg", "ka.ogg"); }
const std::vector<SkinEntry>& tones() { return g_tones; }

bool tone_apply(bool draw) {
	std::string id;
	if (g_opt.tone_on && !g_tones.empty()) {
		if (!g_opt.tone_random) id = g_opt.tone;
		else {
			// 抽選し直さない時は、今のものが抽選の中にあればそのまま
			bool keep = false;
			if (!draw) for (const std::string& p : g_opt.tone_pool) if (p == g_tone_id) keep = true;
			id = keep ? g_tone_id : skin_pick(g_tones, g_opt.tone_pool, g_tone_id);
		}
	}
	const SkinEntry* s = id.empty() ? NULL : skin_find(g_tones, id);	// 消した音色を選んだままなら通常の音
	g_tone_id = s ? s->id : "";
	return audio_set_tone(s ? s->dir : "") || !s;
}
