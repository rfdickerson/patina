#include "dds.hpp"

#include <bit>
#include <cstring>
#include <thread>
#include <bc7enc/bc7enc.h>
#define BCDEC_IMPLEMENTATION
#include <bcdec/bcdec.h>
#define STB_DXT_IMPLEMENTATION
#include <stb_dxt.h>

namespace patina {
namespace {
// DXGI format codes written to DDS_HEADER_DXT10.
enum class DxgiFormat : uint32_t { Bc5Unorm = 83, Bc7Unorm = 98, Bc7UnormSrgb = 99 };

DxgiFormat format(Texture kind) {
    if (kind == Texture::Normal)
        return DxgiFormat::Bc5Unorm;
    return kind == Texture::Orm ? DxgiFormat::Bc7Unorm : DxgiFormat::Bc7UnormSrgb;
}

// BC5 stores unsigned +X and +Y. Recover the positive hemisphere, including
// the case where endpoint quantization pushed a grazing normal outside it.
void decode(const uint8_t *block, bool normal, Image &out, int left, int top) {
    alignas(16) uint8_t pixels[64];
    if (normal)
        bcdec_bc5(block, pixels, 8);
    else
        bcdec_bc7(block, pixels, 16);
    for (int j = 0; j < 4 && top + j < out.height; ++j)
        for (int i = 0; i < 4 && left + i < out.width; ++i) {
            auto dst = out.at(left + i, top + j);
            const int k = 4 * j + i;
            if (!normal) {
                std::copy_n(pixels + 4 * k, 3, dst);
                continue;
            }
            float x = pixels[2 * k] / 127.5f - 1, y = pixels[2 * k + 1] / 127.5f - 1;
            auto n = normalize({x, y, std::sqrt(std::max(0.f, 1 - x * x - y * y))});
            auto pack = [](float v) { return uint8_t(sat(.5f * v + .5f) * 255 + .5f); };
            dst[0] = pack(n.x);
            dst[1] = pack(n.y);
            dst[2] = pack(n.z);
        }
}
} // namespace

const char *textureName(Texture kind) {
    switch (kind) {
    case Texture::Base:
        return "baseColor";
    case Texture::Orm:
        return "orm";
    case Texture::Normal:
        return "normal";
    case Texture::Emissive:
        return "emissive";
    }
    throw std::logic_error("Unknown texture");
}

const char *formatName(Texture kind) {
    switch (format(kind)) {
    case DxgiFormat::Bc5Unorm:
        return "BC5_UNORM";
    case DxgiFormat::Bc7Unorm:
        return "BC7_UNORM";
    default:
        return "BC7_UNORM_SRGB";
    }
}

size_t blockBytes(int size) {
    size_t blocks = (size + 3) / 4;
    return blocks * blocks * 16;
}

Bytes ddsHeader(Texture kind, int size) {
    static_assert(std::endian::native == std::endian::little);
    // DDS magic, 124-byte DDS_HEADER and 20-byte DDS_HEADER_DXT10.
    std::array<uint32_t, ddsHeaderBytes / sizeof(uint32_t)> words{};
    words[0] = 0x20534444; // "DDS "
    words[1] = 124;
    words[2] = 0xA1007; // caps, width, height, pixel format, linear size, mip count
    words[3] = words[4] = size;
    words[5] = uint32_t(blockBytes(size));
    words[7] = std::bit_width(unsigned(size));
    words[19] = 32;         // DDS_PIXELFORMAT
    words[20] = 4;          // DDPF_FOURCC
    words[21] = 0x30315844; // "DX10"
    words[27] = 0x401008;   // texture, complex, mipmap
    words[32] = static_cast<uint32_t>(format(kind));
    words[33] = 3; // TEXTURE2D
    words[35] = 1; // one slice
    words[36] = 3; // opaque
    size_t total = sizeof(words);
    for (int side = size; side > 0; side /= 2)
        total += blockBytes(side);
    Bytes bytes;
    bytes.reserve(total);
    bytes.resize(sizeof(words));
    std::memcpy(bytes.data(), words.data(), sizeof(words));
    return bytes;
}

void compressLevel(const Image &src, Texture kind, Bytes &bytes, Image *decoded) {
    static const bool initialized = [] {
        bc7enc_compress_block_init();
        return true;
    }();
    (void)initialized;
    const bool normal = kind == Texture::Normal;
    bc7enc_compress_block_params params{};
    bc7enc_compress_block_params_init(&params);
    // Every packed channel has independent meaning. Avoid perceptual weighting
    // for ORM so that occlusion and metal detail get equal precision.
    if (kind == Texture::Orm)
        bc7enc_compress_block_params_init_linear_weights(&params);
    const int n = src.width, blocks = (n + 3) / 4;
    const size_t start = bytes.size();
    bytes.resize(start + blockBytes(n));
    if (decoded)
        *decoded = Image(n, n);
    int jobs = std::min(int(std::clamp(std::thread::hardware_concurrency(), 1u, 8u)), 1 + blocks / 16);
    auto rows = [&](int first) {
        for (int by = first; by < blocks; by += jobs)
            for (int bx = 0; bx < blocks; ++bx) {
                // Repeat the last texel at a partial block edge. The 2x2 and
                // 1x1 levels each occupy one physical 4x4 block.
                color_rgba rgba[16];
                uint8_t xy[32];
                for (int j = 0; j < 4; ++j)
                    for (int i = 0; i < 4; ++i) {
                        const auto p = src.at(std::min(n - 1, 4 * bx + i), std::min(n - 1, 4 * by + j));
                        int k = 4 * j + i;
                        if (normal) {
                            xy[2 * k] = p[0];
                            xy[2 * k + 1] = p[1];
                        } else
                            rgba[k] = {{p[0], p[1], p[2], 255}};
                    }
                // DX10 headers leave payload addresses 4-byte aligned. Some
                // codec paths cast the block to a pair of 64-bit integers.
                alignas(16) uint8_t block[16];
                if (normal)
                    stb_compress_bc5_block(block, xy);
                else
                    bc7enc_compress_block(block, rgba, &params);
                std::memcpy(bytes.data() + start + 16 * (by * blocks + bx), block, 16);
                if (decoded)
                    decode(block, normal, *decoded, bx * 4, by * 4);
            }
    };
    std::vector<std::jthread> workers;
    for (int i = 1; i < jobs; ++i)
        workers.emplace_back(rows, i);
    rows(0);
}
} // namespace patina
