#include "occlusion_opencl.hpp"

#define CL_HPP_ENABLE_EXCEPTIONS
#define CL_HPP_TARGET_OPENCL_VERSION 120
#define CL_HPP_MINIMUM_OPENCL_VERSION 120
#include <CL/opencl.hpp>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace patina {
namespace {
// float3 occupies 16 bytes in OpenCL. Use scalar arrays and vload3 for Patina's
// packed Vec3 data. Preserve the order of operations in Vec3 and Facet::hit.
static_assert(sizeof(Vec3) == 12 && sizeof(int) == 4);
static_assert(sizeof(LinearNode) == 32 && sizeof(RayFrame) == 52);
constexpr char source[] = R"cl(
#pragma OPENCL FP_CONTRACT OFF
typedef struct { float lo[3], hi[3]; int first, end; } Node;
typedef struct { float p[3], a[3], b[3]; int id; } Facet;
typedef struct { float origin[3]; int self; float x[3], y[3], normal[3]; } Frame;

float dot3(float3 a, float3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

float3 cross3(float3 a, float3 b) {
    return a.yzx * b.zxy - a.zxy * b.yzx;
}

float hit(global const Facet *f, float3 origin, float3 direction, float limit) {
    float3 a = vload3(0, f->a), b = vload3(0, f->b);
    float3 h = cross3(direction, b);
    float det = dot3(a, h);
    if (det == 0)
        return limit;
    float3 s = origin - vload3(0, f->p);
    float u = dot3(s, h) / det;
    if (u < 0 || u > 1)
        return limit;
    float3 q = cross3(s, a);
    float v = dot3(direction, q) / det;
    if (v < 0 || u + v > 1)
        return limit;
    float t = dot3(b, q) / det;
    return t > 0 && t < limit ? t : limit;
}

float trace(global const Node *nodes, int count, global const Facet *facets,
            float3 origin, float3 dir, int self, float limit) {
    float3 inverse = select(1.f / dir, (float3)(1.e30f), dir == 0.f);
    for (int i = 0; i < count;) {
        global const Node *node = nodes + i++;
        float3 a = (vload3(0, node->lo) - origin) * inverse;
        float3 b = (vload3(0, node->hi) - origin) * inverse;
        float3 lo = fmin(a, b), hi = fmax(a, b);
        float nearT = fmax(lo.x, fmax(lo.y, lo.z));
        float farT = fmin(hi.x, fmin(hi.y, hi.z));
        int intersects = nearT <= farT && nearT < limit && farT > 0;
        if (node->first < 0) {
            if (!intersects)
                i = node->end;
        } else if (intersects) {
            for (int j = node->first; j < node->end; ++j)
                if (facets[j].id != self)
                    limit = hit(facets + j, origin, dir, limit);
        }
    }
    return limit;
}

kernel void ambient(global const Node *nodes, int count, global const Facet *facets,
                    constant const float *rays, int samples, float radius,
                    global const Frame *frames, global float *sums) {
    size_t i = get_global_id(0);
    global const Frame *f = frames + i;
    if (f->self < 0) {
        sums[i] = 0;
        return;
    }
    float3 p = vload3(0, f->origin), x = vload3(0, f->x);
    float3 y = vload3(0, f->y), normal = vload3(0, f->normal);
    float sum = 0;
    for (int j = 0; j < samples; ++j) {
        float3 r = vload3(j, rays);
        sum += trace(nodes, count, facets, p, x * r.x + y * r.y + normal * r.z, f->self, radius);
    }
    sums[i] = sum;
}
)cl";

cl::Device selectGpu() {
    std::vector<cl::Platform> platforms;
    cl::Platform::get(&platforms);
    constexpr auto required =
        CL_FP_DENORM | CL_FP_INF_NAN | CL_FP_ROUND_TO_NEAREST | CL_FP_CORRECTLY_ROUNDED_DIVIDE_SQRT;
    constexpr bool littleEndian = std::endian::native == std::endian::little;
    for (const auto &platform : platforms) {
        std::vector<cl::Device> devices;
        platform.getDevices(CL_DEVICE_TYPE_GPU, &devices);
        for (const auto &device : devices) {
            if (bool(device.getInfo<CL_DEVICE_ENDIAN_LITTLE>()) == littleEndian &&
                device.getInfo<CL_DEVICE_AVAILABLE>() &&
                device.getInfo<CL_DEVICE_COMPILER_AVAILABLE>() &&
                (device.getInfo<CL_DEVICE_SINGLE_FP_CONFIG>() & required) == required)
                return device;
        }
    }
    throw std::runtime_error(
        "No OpenCL GPU with a compiler, FP32 denormals and correctly rounded division");
}

// Keep the compiled program across MCP calls. Per-bake buffers, arguments and
// queues stay local so a failed or concurrent job cannot reuse another's state.
struct Tracer {
    cl::Device device = selectGpu();
    cl::Context context{device};
    cl::Program program{context, source};

    Tracer() {
        try {
            program.build("-cl-std=CL1.2 -cl-fp32-correctly-rounded-divide-sqrt");
        } catch (const cl::Error &) {
            throw std::runtime_error("OpenCL AO compilation failed: " +
                                     program.getBuildInfo<CL_PROGRAM_BUILD_LOG>(device));
        }
    }
};
} // namespace

std::vector<float> traceOpenCL(std::span<const LinearNode> nodes, std::span<const std::byte> facets,
                               std::span<const Vec3> rays, float radius, size_t pixels,
                               const PrepareFrames &prepare) try {
    static const Tracer tracer;
    cl::CommandQueue queue(tracer.context, tracer.device);
    cl::Kernel kernel(tracer.program, "ambient");
    auto upload = [&](auto data) {
        cl::Buffer buffer(tracer.context, CL_MEM_READ_ONLY, data.size_bytes());
        queue.enqueueWriteBuffer(buffer, CL_TRUE, 0, data.size_bytes(), data.data());
        return buffer;
    };
    auto bvh = upload(nodes), triangles = upload(facets), samples = upload(rays);
    std::vector<float> sums(pixels);
    // Bound input staging to 6.5 MiB even for a 4096 x 4096 bake.
    size_t capacity = std::min<size_t>(pixels, 131072);
    std::vector<RayFrame> frames(capacity);
    cl::Buffer input(tracer.context, CL_MEM_READ_ONLY, capacity * sizeof(RayFrame));
    cl::Buffer output(tracer.context, CL_MEM_WRITE_ONLY, capacity * sizeof(float));
    kernel.setArg(0, bvh);
    kernel.setArg(1, int(nodes.size()));
    kernel.setArg(2, triangles);
    kernel.setArg(3, samples);
    kernel.setArg(4, int(rays.size()));
    kernel.setArg(5, radius);
    kernel.setArg(6, input);
    kernel.setArg(7, output);
    for (size_t offset = 0; offset < sums.size(); offset += capacity) {
        size_t n = std::min(sums.size() - offset, capacity);
        prepare(offset, std::span(frames).first(n));
        queue.enqueueWriteBuffer(input, CL_TRUE, 0, n * sizeof(RayFrame), frames.data());
        queue.enqueueNDRangeKernel(kernel, cl::NullRange, cl::NDRange(n), cl::NullRange);
        queue.enqueueReadBuffer(output, CL_TRUE, 0, n * sizeof(float), sums.data() + offset);
    }
    if (const char *log = std::getenv("PATINA_AO_LOG"); log && std::string_view(log) == "1")
        std::fprintf(stderr, "Patina AO: OpenCL on %s\n",
                     tracer.device.getInfo<CL_DEVICE_NAME>().c_str());
    return sums;
} catch (const cl::Error &e) {
    if (e.err() == CL_PLATFORM_NOT_FOUND_KHR)
        throw std::runtime_error(
            "No OpenCL platform found. Install a GPU driver or use PATINA_AO_BACKEND=cpu");
    throw std::runtime_error("OpenCL AO failed in " + std::string(e.what()) + " (" +
                             std::to_string(e.err()) + ")");
}
} // namespace patina
