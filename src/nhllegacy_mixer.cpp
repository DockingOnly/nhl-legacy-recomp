// nhllegacy - ReXGlue Recompiled Project
//
// Check volume: raises the body checks in the game's own mixer, nothing else.
//
// The game's sound runs on an EA audio script whose mixer has 295 levels, each 0-32767: buses
// (sm_*), voices (ch_*) and the skate layers (skt_*_vol). Every level the game sets goes through
// sub_82D6D670(index, value), a switch that clamps the value and hands it to the script's global
// variable for that index (sub_8256F140). The names come from the game's own table at 83A48728
// (name, script id), used for its error messages.
//
// The game sets every level once, at boot (sub_82D81440, from its tuning), and only the effects
// master (m_sfx_v) moves after that, with the SFX Volume setting. Body checks play through
// sm_playerCollision_v (32767) > sm_bodyCollision_v (22500) > five impact voices: ch_hardImpact_v
// (7500), ch_mediumImpact_v (9600), ch_hFImpact_v (10000), ch_contactMedium_v (12000) and
// ch_sharpContact_v (15000); the audio data routes sfx_impactFall that way. The body bus also
// carries contact and jostle foley and the stick's hits on boards, glass and ice, and boards,
// puck and fights have buses of their own. So only the five impact voices are scaled: checks get
// louder and every other sound stays where the game put it. Their low levels leave room for
// about 2x (sharp contact reaches the cap at 218%, the others past 300%).
//
// --nhllegacy.check_volume scales those five levels as the game sets them, up to the cap.
// --nhllegacy.mixer_log logs every level the game sets, by name.
// ---------------------------------------------------------------------------------------------

#include "generated/default/nhllegacy_funcs.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include "nhllegacy_settings.h"

namespace {

// ch_hardImpact_v, ch_mediumImpact_v, ch_contactMedium_v, ch_hFImpact_v, ch_sharpContact_v.
bool IsCheckImpact(u32 index) {
  return index == 179 || index == 180 || index == 187 || index == 188 || index == 189;
}
constexpr u32 kMixerLevels = 295;
constexpr u32 kLevelMax = 32767;

// Names for the log, from the switch's error path (each case names its table entry). Only the
// buses and the levels near the checks; the rest log by index.
const char* LevelName(u32 index) {
  switch (index) {
    case 0: return "sm_anger_v";
    case 2: return "sm_crowdAmbience_v";
    case 3: return "sm_crowdReactions_v";
    case 4: return "m_crowd_v";
    case 5: return "m_music_v";
    case 6: return "m_playerCalls_v";
    case 7: return "sm_fighting_v";
    case 8: return "sm_boardCollision_v";
    case 9: return "sm_bodyCollision_v";
    case 10: return "sm_grunts_v";
    case 11: return "sm_playerCollision_v";
    case 24: return "sm_puckCollision_v";
    case 27: return "sm_shotsAndPasses_v";
    case 28: return "sm_skates_v";
    case 29: return "sm_bench_v";
    case 30: return "m_sfx_v";
    case 120: return "m_goalHorn_v";
    case 121: return "m_periodHorn_v";
    case 179: return "ch_hardImpact_v";
    case 180: return "ch_mediumImpact_v";
    case 185: return "ch_contactFoley_v";
    case 187: return "ch_contactMedium_v";
    case 188: return "ch_hFImpact_v";
    case 189: return "ch_sharpContact_v";
    case 292: return "ch_ionaudioevents_v";
    case 293: return "ch_speech_v";
    default: return "";
  }
}

std::array<std::atomic<int32_t>, kMixerLevels> g_last{};  // last level logged per index

}  // namespace

REX_HOOK_RAW(sub_82D6D670) {
  const u32 index = ctx.r3.u32;
  const int32_t asked = static_cast<int32_t>(ctx.r4.u32);
  int32_t value = asked;
  if (IsCheckImpact(index)) {
    const u32 percent = nhllegacy::GetSettings().check_volume.Get();
    if (percent != 100 && value > 0) {
      const int64_t scaled = static_cast<int64_t>(value) * percent / 100;
      value = static_cast<int32_t>(std::clamp<int64_t>(scaled, 0, kLevelMax));
      ctx.r4.u64 = static_cast<u32>(value);
    }
  }
  static const bool log = nhllegacy::GetSettings().mixer_log.Get();
  if (log && index < kMixerLevels && g_last[index].exchange(value) != value) {
    REXLOG_INFO("nhllegacy: mixer level {} {} = {} (asked {}, caller {:08X})", index,
                LevelName(index), value, asked, static_cast<u32>(ctx.lr));
  }
  __imp__sub_82D6D670(ctx, base);
}
