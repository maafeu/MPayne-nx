#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// The renderer's HLSL (the SDK's translated shaders and the full screen passes) to SPIR-V with glslang, and a cache
// of the results on disk: compiling is slow on a phone and the same shaders come back every run.
// Bindings, one descriptor set: b0 and b1 at 0 and 1, t0 to t3 at 2 to 5, s0 to s3 at 6 to 9.
namespace vkshader {

constexpr uint32_t kBindingConstants = 0;  // b0
constexpr uint32_t kBindingTextures = 2;   // t0
constexpr uint32_t kBindingSamplers = 6;   // s0
constexpr uint32_t kBindings = 10;

enum class Stage { Vertex, Pixel };

// the cache's files: read and written; or only written (a test that compiles every shader again and writes them as a
// first run would); or none (the Switch's deko3d renderer keeps its compiled shaders in its own pack)
enum class Files { ReadWrite, WriteOnly, None };
void Init(const std::filesystem::path& cache_dir, Files files = Files::ReadWrite);
// the time spent writing cache files since the last call, in ns
uint64_t TakeStoreNs();
// the SPIR-V of hlsl's entry point, named "main" in the module; false after logging why
bool Compile(const std::string& hlsl, const char* entry, Stage stage, uint64_t hash, std::vector<uint32_t>& spirv);

}  // namespace vkshader
