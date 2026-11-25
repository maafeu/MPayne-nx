// Max Payne (XDK 3925 DirectSound): the C wrappers the game calls that the host's sound layer has no use for, by
// address. Each one would reach the library's C++ method on an object the host never made (and the APU behind it),
// so it returns S_OK and pops what the original pops. The named ones are in config/game.toml (src/sound handles them);
// docs/MP-notes.md ("DirectSound") says how each was told apart.
#include "core/log.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {
void Ok(X86Context& ctx, uint32_t args, const char* what) {
    LOG_FIRST(4, "dsound: %s from %08X (no effect on the host)", what, R32(ctx.esp));
    Return(ctx, 0, args);
}
}  // namespace

// IDirectSound (this - 8)
// GetCaps(this, DSCAPS*): free 2D and 3D voices, free buffer SGEs, memory used (the method 0x375839 fills them)
X86_FUNC(sub_00376343) {
    uint32_t caps = R32(ctx.esp + 8);
    if (caps) {
        W32(caps, 192);       // dwFree2DBuffers
        W32(caps + 4, 64);    // dwFree3DBuffers
        W32(caps + 8, 2047);  // dwFreeBufferSGEs
        W32(caps + 12, 0);    // dwMemoryAllocated
    }
    LOG_FIRST(2, "dsound: GetCaps from %08X", R32(ctx.esp));
    Return(ctx, 0, 2);
}
X86_FUNC(sub_0037635F) { Ok(ctx, 5, "IDirectSound 0x37635F (4 arguments)"); }  // 0x375889: two listener writes
X86_FUNC(sub_00376405) { Ok(ctx, 3, "IDirectSound factor 0x376405"); }      // (float, apply) -> listener 0x378856

// IDirectSoundBuffer (this - 0x1C): the cone and the format-like one
X86_FUNC(sub_003764AE) { Ok(ctx, 4, "IDirectSoundBuffer_SetConeAngles"); }
X86_FUNC(sub_003764D2) { Ok(ctx, 5, "IDirectSoundBuffer_SetConeOrientation"); }
X86_FUNC(sub_00376507) { Ok(ctx, 3, "IDirectSoundBuffer_SetConeOutsideVolume"); }
X86_FUNC(sub_00376D00) { Ok(ctx, 2, "IDirectSoundBuffer 0x376D00"); }

// IDirectSoundStream (this + 4): the cones
X86_FUNC(sub_00376675) { Ok(ctx, 4, "IDirectSoundStream_SetConeAngles"); }
X86_FUNC(sub_0037667A) { Ok(ctx, 5, "IDirectSoundStream_SetConeOrientation"); }
X86_FUNC(sub_003766A3) { Ok(ctx, 3, "IDirectSoundStream_SetConeOutsideVolume"); }
