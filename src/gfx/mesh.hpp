// Meshes, instance buffers and the handful of base shapes the city is built
// from.
//
// Every base shape is in the same canonical space: x and z span [-1, 1] and y
// spans [0, 1], so a shape sits on its own base. A building mass is then one
// instance of a shape with a position, two horizontal half-extents, a height,
// a yaw and a taper, and the vertex shader does the rest. A box with taper 0
// is a pyramid and a cylinder with taper 0 is a cone, which is why there are
// so few shapes here for so many silhouettes.
#pragma once

#include <cstdint>
#include <vector>

#include "core/mathx.hpp"
#include "gfx/gl.hpp"

namespace mc::gfx {

struct BasicVertex {
    Vec3 pos;
    Vec3 normal;
    Vec2 uv;
};

// Roads, ground, terrain and the wall are built as plain triangle soup with a
// baked colour and a few per-vertex parameters, rather than instanced.
struct SurfaceVertex {
    Vec3 pos;
    Vec3 normal;
    Vec2 uv;
    std::uint32_t colour = 0xFFFFFFFFu;
    // x: material id, y: wetness response, z: emission, w: wear
    std::uint32_t params = 0;
};

// One vertex attribute, as glVertexAttribPointer wants it.
struct Attribute {
    GLuint index;
    GLint components;
    GLenum type;
    bool normalized;
    GLuint offset;
};

// A mesh made on a worker (a city being built in the background) is put on the GPU by the GL thread later, and one let go of there is deleted
// by it: this does the next `most` of them and says how many are left. The first call says which thread the GL one is.
int pumpMeshes(int most);

class Mesh {
public:
    Mesh() = default;
    ~Mesh();
    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    Mesh(Mesh&& other) noexcept { *this = static_cast<Mesh&&>(other); }
    Mesh& operator=(Mesh&& other) noexcept;

    // `dynamic` picks GL_DYNAMIC_DRAW, for buffers rewritten as chunks stream.
    void create(const void* vertices, std::size_t vertexBytes, const std::uint32_t* indices,
                std::size_t indexCount, const Attribute* attributes, int attributeCount,
                GLsizei stride, bool dynamic = false);
    void createBasic(const std::vector<BasicVertex>& vertices,
                     const std::vector<std::uint32_t>& indices);
    void createSurface(const std::vector<SurfaceVertex>& vertices,
                       const std::vector<std::uint32_t>& indices, bool dynamic = false);
    // Replaces the contents of a mesh made with dynamic = true. The buffer
    // grows when it has to; it never shrinks, so a chunk that comes and goes
    // does not churn allocations.
    void updateSurface(const std::vector<SurfaceVertex>& vertices,
                       const std::vector<std::uint32_t>& indices);
    void destroy();

    bool valid() const { return vao_ != 0 && indexCount_ > 0; }
    GLuint vao() const { return vao_; }
    std::size_t indexCount() const { return indexCount_; }

    void draw() const;
    // Parts of it: first index and count each.
    void drawRanges(const std::vector<std::pair<std::uint32_t, std::uint32_t>>& ranges) const;
    void drawInstanced(GLsizei instanceCount) const;

    // A VAO of its own, over this mesh's vertices and indices, whose instance attributes read `buffer` (the caller deletes it). Null for a mesh
    // made with no layout.
    GLuint makeInstancedVao(GLuint buffer, const Attribute* attributes, int attributeCount, GLsizei stride) const;

    // Points attribute slots at `buffer` with divisor 1, so this mesh's VAO
    // reads one record per instance. Call once per instance buffer.
    void attachInstanceBuffer(GLuint buffer, const Attribute* attributes, int attributeCount,
                              GLsizei stride) const;

private:
    GLuint vao_ = 0, vbo_ = 0, ebo_ = 0;
    std::vector<Attribute> layout_;   // the vertex layout it was made with
    GLsizei stride_ = 0;
    std::size_t indexCount_ = 0;
    std::size_t vertexCapacity_ = 0, indexCapacity_ = 0;
};

// A GPU buffer the renderer refills each frame with whatever is visible.
class InstanceBuffer {
public:
    InstanceBuffer() = default;
    ~InstanceBuffer();
    InstanceBuffer(const InstanceBuffer&) = delete;
    InstanceBuffer& operator=(const InstanceBuffer&) = delete;

    void create();
    void destroy();
    GLuint id() const { return buffer_; }

    // Orphans the old storage and uploads the new contents, which lets the
    // driver keep drawing from the previous frame's data while this one is
    // written rather than stalling until the GPU catches up.
    void upload(const void* data, std::size_t bytes);

private:
    GLuint buffer_ = 0;
    std::size_t capacity_ = 0;
};

// ------------------------------------------------------------- the shapes --

enum ShapeId {
    kShapeBox = 0,       // a prism on a square base; taper 0 makes a pyramid
    kShapeCylinder = 1,  // 20 sides; taper 0 makes a cone
    kShapeHexPrism = 2,
    kShapeOctPrism = 3,
    kShapeDome = 4,
    kShapeSphere = 5,
    kShapeTorus = 6,  // lying flat, outer radius 1, in y = [0, 1]
    // The viewer's shuttle, lofted in its own metres (world/shuttle.cpp).
    kShapeHullBody = 7,
    kShapeHullGlass = 8,
    kShapeHullTrim = 9,
    kShapeHullAccent = 10,
    kShapeHullLights = 11,
    // The vehicles' lofted shells and their segments, four parts each
    // (world/vehicle_shell.hpp): a block of slots after the fixed shapes.
    // A light seen as a light: a quad facing the eye, drawn in its own
    // additive pass with its glare (shaders/sprite.vert), not as a mass.
    kShapeLightSprite = 12,
    kShapeShellFirst = 13,
    kShellSlots = 312,
    // The trash assets (world/trashshapes.hpp): custom static meshes in slots of their own.
    kShapeTrashFirst = kShapeShellFirst + kShellSlots,
    kTrashSlots = 64,
    // The spaceport's ships: lofted parts in slots of their own (world/ships_mesh.cpp), each in the unit frame of its own box.
    // The plants (world/plants.hpp): species by level of detail by part.
    kShapePlantFirst = kShapeTrashFirst + kTrashSlots,
    kPlantSlots = 448,
    kShapeShipFirst = kShapePlantFirst + kPlantSlots,
    kShipSlots = 128,
    kShapeCount = kShapeShipFirst + kShipSlots
};

// Builds the city's shapes above (the shuttle's are world::buildShuttleShapes).
// Index with ShapeId.
void buildShapeLibrary(Mesh* out);

// A single triangle covering the viewport, for the post-process passes. It
// has no vertex buffer at all: the vertex shader derives its corners from
// gl_VertexID, so there is nothing to bind but the (empty) VAO.
class ScreenTriangle {
public:
    void create();
    void destroy();
    void draw() const;

private:
    GLuint vao_ = 0;
};

}  // namespace mc::gfx
