// Diagnostic only. Count owners in the production rasterizer without attempting a bake.
// Input is a stream of native float32 UV triangle corners, in GLB draw order.
#include "uv_raster.hpp"
#include <fstream>
#include <iostream>

int main(int argc, char **argv) {
    if (argc < 3)
        return 1;
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<patina::Triangle> faces;
    std::array<float, 6> uv{};
    while (in.read(reinterpret_cast<char *>(uv.data()), sizeof(uv))) {
        auto &face = faces.emplace_back();
        for (int j = 0; j < 3; ++j)
            face.uv[j] = {uv[2 * j], uv[2 * j + 1]};
    }
    if (faces.empty() || !in.eof() || in.gcount())
        return 1;
    for (int i = 2; i < argc; ++i) {
        int n = std::stoi(argv[i]);
        if (n < 1 || n > 4096)
            return 1;
        patina::UvRaster raster(n, 0, 0, n, n);
        for (int j = 0; j < int(faces.size()); ++j)
            raster.add(faces[j], j);
        std::vector<bool> missed(faces.size(), true);
        for (int id : raster.owner)
            if (id >= 0)
                missed[id] = false;
        std::cout << std::count(missed.begin(), missed.end(), true) << '\n';
    }
}
