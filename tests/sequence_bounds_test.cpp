// How far a model reaches during one animation: what the web viewer frames.

#include "io/m3/m3_model_adapter.h"
#include "m3_anim_builders.h"
#include "renderer/animation/sequence_bounds.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <vector>

using namespace whiteout;
using namespace whiteout::flakes;
using namespace whiteout::flakes::io;
using Catch::Approx;
using renderer::animation::BoneExtents;
using renderer::animation::SequenceBounds;

namespace {

constexpr u32 kPosAnim = 7;
constexpr std::size_t kStride = 32; // 24 + one UV + tangent

struct Vertex {
    Vector3f position;
    u8 slot; // into the bone lookup {1, 2}
};

// "body" stands still; "arm" slides 10 along x over the one-second "Reach".
M3ModelAdapter Model(const std::vector<Vertex>& vertices, bool lookupTooShort = false) {
    m3fix::ModelBuilder mb;
    mb.StaticBone("root", -1);
    mb.StaticBone("body", 0);
    mb.Bone("arm", 0, m3fix::Ref<Vector3f>(kPosAnim, {0, 0, 0}),
            m3fix::ConstRef(Quaternion{0, 0, 0, 1}), m3fix::ConstRef(Vector3f{1, 1, 1}));
    m3fix::StcBuilder stc("Reach_full");
    stc.Vec3(kPosAnim, m3fix::Block<Vector3f>({0, 1000}, {{0, 0, 0}, {10, 0, 0}}));
    mb.Sequence("Stand", 0, 1000, {});
    const u32 container = mb.AddStc(stc.Build());
    mb.Sequence("Reach", 0, 1000, {container}, m3::SequenceFlag::NotLooping);
    m3::Model model = mb.Build();

    model.boneLookup = {1, 2};
    m3::Region region;
    region.vertexCount = static_cast<u32>(vertices.size());
    region.indexCount = 3;
    region.boneLookupCount = lookupTooShort ? 1 : 2;
    m3::MeshDivision div;
    div.faces = {0, 1, 2};
    div.regions.push_back(region);
    model.divisions.push_back(std::move(div));

    model.vertices.flags = m3::VertexFormatFlag::UV1;
    model.vertices.data.assign(vertices.size() * kStride, 0);
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        u8* v = model.vertices.data.data() + i * kStride;
        std::memcpy(v, &vertices[i].position, 12);
        v[12] = 255; // all of its weight on one bone
        v[16] = vertices[i].slot;
    }
    model.vertices.initialize();
    return M3ModelAdapter(std::move(model));
}

ModelBounds Measure(M3ModelAdapter& a, i32 sequence) {
    const auto skeleton = a.GetSkeleton();
    const auto bones = BoneExtents(a.GetMeshes(), a.GetSkinWeights(), skeleton.nodeCount);
    return SequenceBounds(a, sequence, bones, skeleton.inverseBindMatrices);
}

const std::vector<Vertex> kHalfAndHalf = {
    {{-1, 0, 0}, 0}, {{1, 2, 3}, 0}, {{0, 0, 0}, 1}, {{1, 1, 1}, 1}};

} // namespace

TEST_CASE("Vertices are grouped by the bone that moves them", "[seqbounds]") {
    auto a = Model(kHalfAndHalf);
    const auto bones = BoneExtents(a.GetMeshes(), a.GetSkinWeights(), 3);
    REQUIRE(bones.size() == 2); // the root moves nothing itself
    REQUIRE(bones[0].node == 1);
    REQUIRE(bones[0].min.x == Approx(-1.0f));
    REQUIRE(bones[0].max.z == Approx(3.0f));
    REQUIRE(bones[0].weight == Approx(2.0f));
    REQUIRE(bones[1].node == 2);
    REQUIRE(bones[1].max.x == Approx(1.0f));
}

TEST_CASE("A sequence's box follows its bones to the last frame", "[seqbounds]") {
    auto a = Model(kHalfAndHalf);
    const auto stand = Measure(a, 0);
    REQUIRE(stand.valid);
    REQUIRE(stand.min.x == Approx(-1.0f));
    REQUIRE(stand.max.x == Approx(1.0f));

    const auto reach = Measure(a, 1);
    REQUIRE(reach.valid);
    REQUIRE(reach.min.x == Approx(-1.0f));
    REQUIRE(reach.max.x > 10.0f);
    REQUIRE(reach.max.x <= Approx(11.0f));
    REQUIRE(reach.max.z == Approx(3.0f));
}

TEST_CASE("A scrap of the mesh flying off does not count", "[seqbounds]") {
    std::vector<Vertex> vertices(99, Vertex{{1, 1, 1}, 0});
    vertices.push_back({{0, 0, 0}, 1}); // 1% of the mesh, and it travels
    auto a = Model(vertices);
    REQUIRE(Measure(a, 1).max.x == Approx(1.0f));
}

TEST_CASE("A hidden geoset does not count", "[seqbounds]") {
    m3fix::ModelBuilder mb;
    mb.StaticBone("body", -1);
    mb.StaticBone("cargo", -1);
    mb.Sequence("Stand", 0, 1000, {});
    m3::Model model = mb.Build();
    model.bones[1].visibility = m3fix::ConstRef<u32>(0);
    model.boneLookup = {0, 1};
    model.vertices.flags = m3::VertexFormatFlag::UV1;
    model.vertices.data.assign(6 * kStride, 0);
    m3::MeshDivision div;
    for (u16 r = 0; r < 2; ++r) {
        m3::Region region;
        region.firstVertex = r * 3u;
        region.vertexCount = 3;
        region.firstIndex = r * 3u;
        region.indexCount = 3;
        region.firstBoneLookup = r;
        region.boneLookupCount = 1;
        region.rootBone = r;
        div.regions.push_back(region);
        div.faces.insert(div.faces.end(), {0, 1, 2});
        m3::Batch batch;
        batch.regionIndex = r;
        batch.boneCount = r; // the bone that shows or hides it
        div.batches.push_back(batch);
        for (u32 v = 0; v < 3; ++v) {
            const Vector3f p = r ? Vector3f{50, 50, 50} : Vector3f{1, 1, 1};
            u8* record = model.vertices.data.data() + (r * 3u + v) * kStride;
            std::memcpy(record, &p, 12);
            record[12] = 255;
        }
    }
    model.divisions.push_back(std::move(div));
    model.vertices.initialize();
    M3ModelAdapter a(std::move(model));
    REQUIRE(a.GetMeshes().size() == 2);
    REQUIRE(Measure(a, 0).max.x == Approx(1.0f));
}

TEST_CASE("Nothing to measure gives no box", "[seqbounds]") {
    auto a = Model(kHalfAndHalf);
    REQUIRE_FALSE(Measure(a, -1).valid);
    REQUIRE_FALSE(Measure(a, 99).valid);

    SECTION("and a slot outside the palette is skipped, not followed") {
        auto damaged = Model(kHalfAndHalf, true);
        const auto bones = BoneExtents(damaged.GetMeshes(), damaged.GetSkinWeights(), 3);
        REQUIRE(bones.size() == 1);
        REQUIRE(bones[0].node == 1);
    }
}
