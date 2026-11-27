#pragma once
#include <algorithm>
#include <atomic>

#include "app/app.h"
#include "common/options.h"

namespace game {

// the shape the frame is shown at (the renderers letterbox or pillarbox it over black)
inline float Aspect() {
    // MPayne-nx: Max Payne draws a 4:3 picture whatever the console reports (the PC build's frames told widescreen and told
    // 4:3 are identical, menus and play), so it is shown at 4:3: black bars on a wide screen, the game's own
    // proportions. stretch_wide = 1 fills the screen instead (stretched: a picture change, the player's choice)
    if (!Opt().stretch_wide) return 4.0f / 3.0f;
    // asked per HUD point: the desktop mode lookup only runs when the resolution setting changes
    static std::atomic<uint64_t> key{~0ull};
    static std::atomic<float> aspect{16.0f / 9.0f};
    const app::Settings& s = app::Get();
    uint64_t k = uint64_t(s.width) << 32 | s.height;
    if (key.exchange(k) != k) {
        app::Mode m = app::Output();
        aspect = std::max(float(m.width) / std::max(m.height, 1u), 4.0f / 3.0f);
    }
    return aspect;
}
// the share of the frame's width a 4:3 picture takes
inline float Narrow() { return 4.0f / 3.0f / Aspect(); }
inline bool Wide() { return Aspect() > 1.34f; }

}  // namespace game
