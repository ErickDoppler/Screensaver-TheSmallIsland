#include "gfx/mesh.hpp"

#include <cstddef>
#include <cstring>
#include <algorithm>
#include <atomic>
#include <deque>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

#include "core/jobs.hpp"

namespace mc::gfx {
namespace {

const Attribute kBasicAttribs[] = {
    {0, 3, GL_FLOAT, false, offsetof(BasicVertex, pos)},
    {1, 3, GL_FLOAT, false, offsetof(BasicVertex, normal)},
    {2, 2, GL_FLOAT, false, offsetof(BasicVertex, uv)},
};

const Attribute kSurfaceAttribs[] = {
    {0, 3, GL_FLOAT, false, offsetof(SurfaceVertex, pos)},
    {1, 3, GL_FLOAT, false, offsetof(SurfaceVertex, normal)},
    {2, 2, GL_FLOAT, false, offsetof(SurfaceVertex, uv)},
    {3, 4, GL_UNSIGNED_BYTE, true, offsetof(SurfaceVertex, colour)},
    {4, 4, GL_UNSIGNED_BYTE, true, offsetof(SurfaceVertex, params)},
};

void setAttributes(const Attribute* attributes, int count, GLsizei stride) {
    for (int i = 0; i < count; ++i) {
        const Attribute& a = attributes[i];
        glEnableVertexAttribArray(a.index);
        glVertexAttribPointer(a.index, a.components, a.type, a.normalized ? GL_TRUE : GL_FALSE,
                              stride, reinterpret_cast<const void*>(static_cast<std::uintptr_t>(a.offset)));
    }
}

struct Waiting {
    Mesh* mesh = nullptr;
    std::vector<SurfaceVertex> vertices;
    std::vector<std::uint32_t> indices;
    bool dynamic = false;
};
std::atomic<bool> gThreadKnown{false};
std::thread::id gGlThread;
std::mutex gWaitLock;
std::deque<Waiting> gWaiting;
std::vector<GLuint> gOldBuffers, gOldArrays;
bool elsewhere() { return gThreadKnown.load(std::memory_order_acquire) && std::this_thread::get_id() != gGlThread; }

}  // namespace

int pumpMeshes(int most) {
    if (!gThreadKnown.load()) {
        gGlThread = std::this_thread::get_id();
        gThreadKnown.store(true, std::memory_order_release);
    }
    std::vector<GLuint> buffers, arrays;
    {
        std::lock_guard<std::mutex> hold(gWaitLock);
        buffers.swap(gOldBuffers);
        arrays.swap(gOldArrays);
    }
    if (!buffers.empty()) glDeleteBuffers(static_cast<GLsizei>(buffers.size()), buffers.data());
    if (!arrays.empty()) glDeleteVertexArrays(static_cast<GLsizei>(arrays.size()), arrays.data());
    for (int i = 0; i < most; ++i) {
        std::lock_guard<std::mutex> hold(gWaitLock);   // (held over the upload: its mesh may not go meanwhile)
        if (gWaiting.empty()) return 0;
        Waiting w = std::move(gWaiting.front());
        gWaiting.pop_front();
        w.mesh->createSurface(w.vertices, w.indices, w.dynamic);
    }
    std::lock_guard<std::mutex> hold(gWaitLock);
    return static_cast<int>(gWaiting.size());
}

// ------------------------------------------------------------------ mesh --

Mesh::~Mesh() { destroy(); }

Mesh& Mesh::operator=(Mesh&& other) noexcept {
    if (this != &other) {
        destroy();
        vao_ = other.vao_;
        vbo_ = other.vbo_;
        ebo_ = other.ebo_;
        indexCount_ = other.indexCount_;
        vertexCapacity_ = other.vertexCapacity_;
        indexCapacity_ = other.indexCapacity_;
        layout_ = std::move(other.layout_);
        stride_ = other.stride_;
        other.vao_ = other.vbo_ = other.ebo_ = 0;
        other.indexCount_ = other.vertexCapacity_ = other.indexCapacity_ = 0;
    }
    return *this;
}

void Mesh::destroy() {
    if (elsewhere()) {
        std::lock_guard<std::mutex> hold(gWaitLock);
        gWaiting.erase(std::remove_if(gWaiting.begin(), gWaiting.end(), [this](const Waiting& w) { return w.mesh == this; }), gWaiting.end());
        for (GLuint b : {ebo_, vbo_})
            if (b) gOldBuffers.push_back(b);
        if (vao_) gOldArrays.push_back(vao_);
        vao_ = vbo_ = ebo_ = 0;
        indexCount_ = vertexCapacity_ = indexCapacity_ = 0;
        return;
    }
    if (ebo_) glDeleteBuffers(1, &ebo_);
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    vao_ = vbo_ = ebo_ = 0;
    indexCount_ = vertexCapacity_ = indexCapacity_ = 0;
}

void Mesh::create(const void* vertices, std::size_t vertexBytes, const std::uint32_t* indices,
                  std::size_t indexCount, const Attribute* attributes, int attributeCount,
                  GLsizei stride, bool dynamic) {
    if (!vao_) glGenVertexArrays(1, &vao_);
    if (!vbo_) glGenBuffers(1, &vbo_);
    if (!ebo_) glGenBuffers(1, &ebo_);
    GLenum usage = dynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW;

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertexBytes), vertices, usage);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(indexCount * sizeof(std::uint32_t)), indices, usage);
    setAttributes(attributes, attributeCount, stride);
    glBindVertexArray(0);
    layout_.assign(attributes, attributes + attributeCount);
    stride_ = stride;

    indexCount_ = indexCount;
    vertexCapacity_ = vertexBytes;
    indexCapacity_ = indexCount;
}

void Mesh::createBasic(const std::vector<BasicVertex>& vertices,
                       const std::vector<std::uint32_t>& indices) {
    create(vertices.data(), vertices.size() * sizeof(BasicVertex), indices.data(), indices.size(),
           kBasicAttribs, 3, sizeof(BasicVertex), false);
}

void Mesh::createSurface(const std::vector<SurfaceVertex>& vertices,
                         const std::vector<std::uint32_t>& indices, bool dynamic) {
    if (elsewhere()) {
        std::lock_guard<std::mutex> hold(gWaitLock);
        gWaiting.push_back({this, vertices, indices, dynamic});
        return;
    }
    create(vertices.data(), vertices.size() * sizeof(SurfaceVertex), indices.data(),
           indices.size(), kSurfaceAttribs, 5, sizeof(SurfaceVertex), dynamic);
}

void Mesh::updateSurface(const std::vector<SurfaceVertex>& vertices,
                         const std::vector<std::uint32_t>& indices) {
    if (!vao_) {
        createSurface(vertices, indices, true);
        return;
    }
    std::size_t vertexBytes = vertices.size() * sizeof(SurfaceVertex);
    std::size_t indexBytes = indices.size() * sizeof(std::uint32_t);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    if (vertexBytes > vertexCapacity_) {
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertexBytes), vertices.data(),
                     GL_DYNAMIC_DRAW);
        vertexCapacity_ = vertexBytes;
        // A fresh store needs the attribute pointers set again.
        setAttributes(kSurfaceAttribs, 5, sizeof(SurfaceVertex));
    } else if (vertexBytes > 0) {
        glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(vertexBytes), vertices.data());
    }
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    if (indices.size() > indexCapacity_) {
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indexBytes), indices.data(),
                     GL_DYNAMIC_DRAW);
        indexCapacity_ = indices.size();
    } else if (indexBytes > 0) {
        glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(indexBytes),
                        indices.data());
    }
    glBindVertexArray(0);
    indexCount_ = indices.size();
}

void Mesh::drawRanges(const std::vector<std::pair<std::uint32_t, std::uint32_t>>& ranges) const {
    if (!valid()) return;
    glBindVertexArray(vao_);
    for (const auto& r : ranges)
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(r.second), GL_UNSIGNED_INT, reinterpret_cast<const void*>(static_cast<std::uintptr_t>(r.first) * sizeof(std::uint32_t)));
}

void Mesh::draw() const {
    if (!valid()) return;
    glBindVertexArray(vao_);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(indexCount_), GL_UNSIGNED_INT, nullptr);
}

void Mesh::drawInstanced(GLsizei instanceCount) const {
    if (!valid() || instanceCount <= 0) return;
    glBindVertexArray(vao_);
    glDrawElementsInstanced(GL_TRIANGLES, static_cast<GLsizei>(indexCount_), GL_UNSIGNED_INT,
                            nullptr, instanceCount);
}

GLuint Mesh::makeInstancedVao(GLuint buffer, const Attribute* attributes, int attributeCount, GLsizei stride) const {
    if (!vao_ || layout_.empty()) return 0;
    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    setAttributes(layout_.data(), static_cast<int>(layout_.size()), stride_);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    for (int i = 0; i < attributeCount; ++i) {
        const Attribute& a = attributes[i];
        glEnableVertexAttribArray(a.index);
        if (a.type == GL_UNSIGNED_INT || a.type == GL_INT) {
            glVertexAttribIPointer(a.index, a.components, a.type, stride, reinterpret_cast<const void*>(static_cast<std::uintptr_t>(a.offset)));
        } else {
            glVertexAttribPointer(a.index, a.components, a.type, a.normalized ? GL_TRUE : GL_FALSE, stride,
                                  reinterpret_cast<const void*>(static_cast<std::uintptr_t>(a.offset)));
        }
        glVertexAttribDivisor(a.index, 1);
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return vao;
}

void Mesh::attachInstanceBuffer(GLuint buffer, const Attribute* attributes, int attributeCount,
                                GLsizei stride) const {
    if (!vao_) return;
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    for (int i = 0; i < attributeCount; ++i) {
        const Attribute& a = attributes[i];
        glEnableVertexAttribArray(a.index);
        if (a.type == GL_UNSIGNED_INT || a.type == GL_INT) {
            glVertexAttribIPointer(a.index, a.components, a.type, stride,
                                   reinterpret_cast<const void*>(static_cast<std::uintptr_t>(a.offset)));
        } else {
            glVertexAttribPointer(a.index, a.components, a.type, a.normalized ? GL_TRUE : GL_FALSE,
                                  stride,
                                  reinterpret_cast<const void*>(static_cast<std::uintptr_t>(a.offset)));
        }
        glVertexAttribDivisor(a.index, 1);
    }
    glBindVertexArray(0);
}

// -------------------------------------------------------- instance buffer --

InstanceBuffer::~InstanceBuffer() { destroy(); }

void InstanceBuffer::create() {
    if (!buffer_) glGenBuffers(1, &buffer_);
}

void InstanceBuffer::destroy() {
    if (buffer_) glDeleteBuffers(1, &buffer_);
    buffer_ = 0;
    capacity_ = 0;
}

void InstanceBuffer::upload(const void* data, std::size_t bytes) {
    if (!buffer_) create();
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    if (bytes > capacity_) {
        // Grow in steps rather than to the exact size, so a slowly rising
        // instance count does not reallocate every single frame.
        std::size_t want = capacity_ ? capacity_ : 1u << 16;
        while (want < bytes) want *= 2;
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(want), nullptr, GL_STREAM_DRAW);
        capacity_ = want;
    } else {
        // Orphan: the driver hands back fresh storage instead of waiting for
        // the GPU to finish reading last frame's.
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(capacity_), nullptr,
                     GL_STREAM_DRAW);
    }
    if (bytes > 0) {
        // A big list is copied into the mapped buffer by the workers, a slice each (one thread's memcpy of 20 MB a frame was 3 ms of the main
        // thread); the map and the unmap stay here, with the GL context. A small one, or no mapping, goes the plain way.
        void* into = bytes >= (4u << 20) ? glMapBufferRange(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytes), GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT) : nullptr;
        if (into) {
            JobPool& pool = JobPool::instance();
            const std::size_t slices = pool.workers() >= 3 ? std::min<std::size_t>(static_cast<std::size_t>(pool.workers()), bytes / (1u << 20)) : 1;
            const std::size_t per = ((bytes / slices) + 63u) & ~static_cast<std::size_t>(63u);
            std::vector<std::future<void>> jobs;
            for (std::size_t s = 1; s < slices; ++s) {
                const std::size_t from = per * s;
                if (from >= bytes) break;
                const std::size_t n = std::min(per, bytes - from);
                jobs.push_back(pool.submit([into, data, from, n] { std::memcpy(static_cast<char*>(into) + from, static_cast<const char*>(data) + from, n); }, true));
            }
            std::memcpy(into, data, std::min(per, bytes));
            for (std::future<void>& job : jobs) job.get();
            if (!glUnmapBuffer(GL_ARRAY_BUFFER)) glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytes), data);   // (the store was lost: again)
        } else {
            glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytes), data);
        }
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// ---------------------------------------------------------------- shapes --

namespace {

// A prism with `sides` faces: x and z on the unit circle, y in [0, 1].
// `sides == 4` and a 45 degree phase gives the box, which is why the box and
// the cylinder are the same function.
void buildPrism(Mesh& mesh, int sides, float phase, bool flatTop) {
    std::vector<BasicVertex> v;
    std::vector<std::uint32_t> idx;
    // A square base is written as a unit square rather than an inscribed
    // circle, so a box instance's half-extents mean exactly what they say.
    float radius = (sides == 4) ? 1.4142136f : 1.0f;

    for (int i = 0; i < sides; ++i) {
        float a0 = phase + kTau * static_cast<float>(i) / static_cast<float>(sides);
        float a1 = phase + kTau * static_cast<float>(i + 1) / static_cast<float>(sides);
        Vec3 p0{std::cos(a0) * radius, 0.0f, std::sin(a0) * radius};
        Vec3 p1{std::cos(a1) * radius, 0.0f, std::sin(a1) * radius};
        Vec3 n = normalize(Vec3{std::cos((a0 + a1) * 0.5f), 0.0f, std::sin((a0 + a1) * 0.5f)});
        // u runs around the shape so facade patterns can be laid out by the
        // metre once the instance's own size is known in the shader.
        float u0 = static_cast<float>(i) / static_cast<float>(sides);
        float u1 = static_cast<float>(i + 1) / static_cast<float>(sides);
        auto base = static_cast<std::uint32_t>(v.size());
        v.push_back({p0, n, {u0, 0.0f}});
        v.push_back({p1, n, {u1, 0.0f}});
        v.push_back({{p1.x, 1.0f, p1.z}, n, {u1, 1.0f}});
        v.push_back({{p0.x, 1.0f, p0.z}, n, {u0, 1.0f}});
        // Counter-clockwise seen from outside: the right-hand rule on this
        // order has to point along the face normal, or the face is culled
        // and the viewer sees straight into the building.
        idx.insert(idx.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
    }

    // Caps. The top is dropped for shapes that always taper to a point, which
    // saves a degenerate fan at the apex.
    for (int cap = 0; cap < 2; ++cap) {
        if (cap == 1 && !flatTop) continue;
        float y = cap == 0 ? 0.0f : 1.0f;
        Vec3 n{0.0f, cap == 0 ? -1.0f : 1.0f, 0.0f};
        auto centre = static_cast<std::uint32_t>(v.size());
        v.push_back({{0.0f, y, 0.0f}, n, {0.5f, 0.5f}});
        for (int i = 0; i <= sides; ++i) {
            float a = phase + kTau * static_cast<float>(i) / static_cast<float>(sides);
            Vec3 p{std::cos(a) * radius, y, std::sin(a) * radius};
            v.push_back({p, n, {p.x * 0.5f + 0.5f, p.z * 0.5f + 0.5f}});
        }
        for (int i = 0; i < sides; ++i) {
            auto a = centre + 1 + static_cast<std::uint32_t>(i);
            auto b = centre + 1 + static_cast<std::uint32_t>(i + 1);
            if (cap == 0) {
                idx.insert(idx.end(), {centre, a, b});
            } else {
                idx.insert(idx.end(), {centre, b, a});
            }
        }
    }
    mesh.createBasic(v, idx);
}

// A hemisphere (or a full sphere) scaled into y = [0, 1].
void buildBall(Mesh& mesh, int rings, int segments, bool hemisphere) {
    std::vector<BasicVertex> v;
    std::vector<std::uint32_t> idx;
    float startLat = hemisphere ? 0.0f : -kPi * 0.5f;
    float endLat = kPi * 0.5f;
    for (int r = 0; r <= rings; ++r) {
        float t = static_cast<float>(r) / static_cast<float>(rings);
        float lat = lerp(startLat, endLat, t);
        float y = std::sin(lat), cr = std::cos(lat);
        for (int s = 0; s <= segments; ++s) {
            float u = static_cast<float>(s) / static_cast<float>(segments);
            float lon = u * kTau;
            Vec3 n{std::cos(lon) * cr, y, std::sin(lon) * cr};
            // y is remapped so the shape still sits in [0, 1] and an instance
            // can scale it by a height like any other.
            Vec3 p{n.x, hemisphere ? n.y : n.y * 0.5f + 0.5f, n.z};
            v.push_back({p, n, {u, t}});
        }
    }
    auto stride = static_cast<std::uint32_t>(segments + 1);
    for (int r = 0; r < rings; ++r) {
        for (int s = 0; s < segments; ++s) {
            auto a = static_cast<std::uint32_t>(r) * stride + static_cast<std::uint32_t>(s);
            auto b = a + stride;
            idx.insert(idx.end(), {a, b, a + 1, a + 1, b, b + 1});
        }
    }
    // The flat underside, so a dome sitting on a roof is not see-through.
    if (hemisphere) {
        auto centre = static_cast<std::uint32_t>(v.size());
        v.push_back({{0.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, {0.5f, 0.5f}});
        for (int s = 0; s <= segments; ++s) {
            float lon = static_cast<float>(s) / static_cast<float>(segments) * kTau;
            Vec3 p{std::cos(lon), 0.0f, std::sin(lon)};
            v.push_back({p, {0.0f, -1.0f, 0.0f}, {p.x * 0.5f + 0.5f, p.z * 0.5f + 0.5f}});
        }
        for (int s = 0; s < segments; ++s) {
            auto a = centre + 1 + static_cast<std::uint32_t>(s);
            idx.insert(idx.end(), {centre, a, a + 1});
        }
    }
    mesh.createBasic(v, idx);
}

void buildTorus(Mesh& mesh, int major, int minor, float tube) {
    std::vector<BasicVertex> v;
    std::vector<std::uint32_t> idx;
    float ring = 1.0f - tube;
    for (int i = 0; i <= major; ++i) {
        float u = static_cast<float>(i) / static_cast<float>(major);
        float a = u * kTau;
        Vec3 centre{std::cos(a) * ring, 0.0f, std::sin(a) * ring};
        Vec3 out{std::cos(a), 0.0f, std::sin(a)};
        for (int j = 0; j <= minor; ++j) {
            float w = static_cast<float>(j) / static_cast<float>(minor);
            float b = w * kTau;
            Vec3 n = out * std::cos(b) + Vec3{0.0f, std::sin(b), 0.0f};
            Vec3 p = centre + n * tube;
            // Lifted so the torus, like everything else, sits in y = [0, 1].
            v.push_back({{p.x, (p.y + tube) / (2.0f * tube), p.z}, n, {u, w}});
        }
    }
    auto stride = static_cast<std::uint32_t>(minor + 1);
    for (int i = 0; i < major; ++i) {
        for (int j = 0; j < minor; ++j) {
            auto a = static_cast<std::uint32_t>(i) * stride + static_cast<std::uint32_t>(j);
            auto b = a + stride;
            idx.insert(idx.end(), {a, a + 1, b, a + 1, b + 1, b});
        }
    }
    mesh.createBasic(v, idx);
}

}  // namespace

void buildShapeLibrary(Mesh* out) {
    // The box's phase puts its four corners on the diagonals, which is what
    // makes a "radius" of sqrt(2) come out as a unit square.
    buildPrism(out[kShapeBox], 4, kPi * 0.25f, true);
    buildPrism(out[kShapeCylinder], 20, 0.0f, true);
    buildPrism(out[kShapeHexPrism], 6, 0.0f, true);
    buildPrism(out[kShapeOctPrism], 8, kPi / 8.0f, true);
    buildBall(out[kShapeDome], 8, 20, true);
    buildBall(out[kShapeSphere], 12, 20, false);
    buildTorus(out[kShapeTorus], 28, 10, 0.22f);

}

// ------------------------------------------------------- screen triangle --

void ScreenTriangle::create() {
    if (!vao_) glGenVertexArrays(1, &vao_);
}

void ScreenTriangle::destroy() {
    if (vao_) glDeleteVertexArrays(1, &vao_);
    vao_ = 0;
}

void ScreenTriangle::draw() const {
    if (!vao_) return;
    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

}  // namespace mc::gfx
