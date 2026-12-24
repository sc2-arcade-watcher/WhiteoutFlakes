#include "renderer/animation/sequence_bounds.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace whiteout::flakes::renderer::animation {

namespace {

constexpr i32 kPoses = 12;
constexpr f32 kLeftOut = 0.05f;

const VertexAttribute* Find(const MeshBuffer& buffer, VertexSemantic semantic, gfx::Format format) {
    for (const auto& a : buffer.attributes)
        if (a.semantic == semantic && a.semanticIndex == 0 && a.format == format)
            return &a;
    return nullptr;
}

void Grow(BoneExtent& e, const Vector3f& p, f32 weight) {
    if (e.weight == 0.0f) {
        e.min = e.max = p;
    } else {
        e.min = {(std::min)(e.min.x, p.x), (std::min)(e.min.y, p.y), (std::min)(e.min.z, p.z)};
        e.max = {(std::max)(e.max.x, p.x), (std::max)(e.max.y, p.y), (std::max)(e.max.z, p.z)};
    }
    e.weight += weight;
}

using Edge = std::pair<f32, f32>; // coordinate, weight

/// The first coordinate with more than `kLeftOut` of the weight at or before it.
f32 Trimmed(std::vector<Edge>& edges, bool fromTop) {
    std::sort(edges.begin(), edges.end());
    if (fromTop)
        std::reverse(edges.begin(), edges.end());
    f64 total = 0.0, seen = 0.0;
    for (const auto& e : edges)
        total += e.second;
    for (const auto& e : edges)
        if ((seen += e.second) > kLeftOut * total)
            return e.first;
    return edges.back().first;
}

} // namespace

std::vector<BoneExtent> BoneExtents(const std::vector<MeshData>& meshes,
                                    const std::vector<SkinWeightData>& skins, i32 nodeCount) {
    std::vector<BoneExtent> out;
    for (const auto& mesh : meshes) {
        const auto skin = std::find_if(skins.begin(), skins.end(), [&](const SkinWeightData& s) {
            return s.geosetId == mesh.geosetId;
        });
        if (skin == skins.end() || !skin->paletteLocalVertexIndices || !mesh.baked.Valid())
            continue;
        const auto* weights =
            Find(mesh.baked, VertexSemantic::BoneWeights, gfx::Format::R8G8B8A8_UNORM);
        const auto* indices =
            Find(mesh.baked, VertexSemantic::BoneIndices, gfx::Format::R8G8B8A8_UINT);
        if (!weights || !indices)
            continue;
        std::vector<BoneExtent> byNode(static_cast<std::size_t>((std::max)(nodeCount, 0)));
        const std::size_t count =
            (std::min)(mesh.positions.size(), static_cast<std::size_t>(mesh.baked.VertexCount()));
        for (std::size_t v = 0; v < count; ++v) {
            const Vector3f& p = mesh.positions[v];
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
                continue;
            const u8* record = mesh.baked.data.data() + v * mesh.baked.stride;
            for (i32 k = 0; k < 4; ++k) {
                const u8 weight = record[weights->offset + k];
                const u8 slot = record[indices->offset + k];
                if (weight == 0 || slot >= skin->subsetNodeIndices.size())
                    continue;
                const i32 node = skin->subsetNodeIndices[slot];
                if (node >= 0 && node < nodeCount)
                    Grow(byNode[static_cast<std::size_t>(node)], p, weight / 255.0f);
            }
        }
        for (i32 n = 0; n < nodeCount; ++n) {
            auto& e = byNode[static_cast<std::size_t>(n)];
            e.geosetId = mesh.geosetId;
            e.node = n;
            if (e.weight > 0.0f)
                out.push_back(e);
        }
    }
    return out;
}

ModelBounds SequenceBounds(const IAnimationSource& source, i32 sequence,
                           std::span<const BoneExtent> bones,
                           std::span<const Matrix44f> inverseBind) {
    const auto sequences = source.GetSequences();
    if (bones.empty() || sequence < 0 || sequence >= static_cast<i32>(sequences.size()))
        return {};
    const auto& info = sequences[static_cast<std::size_t>(sequence)];
    const i32 duration = (std::max)(info.endMs - info.startMs, 0);

    std::array<std::vector<Edge>, 3> lows, highs;
    for (i32 pose = 0; pose < kPoses; ++pose) {
        ClipRef clip;
        clip.sequence = sequence;
        // Up to the last frame itself, where a death comes to rest. Not looped,
        // or that frame would wrap around to the first.
        clip.elapsedMs = static_cast<i32>(static_cast<i64>(duration) * pose / (kPoses - 1));
        clip.timeMs = info.startMs + clip.elapsedMs;
        clip.loop = false;
        const auto frame = source.Evaluate(PoseRequest::OneClip(clip));
        for (const auto& bone : bones) {
            const auto geoset = static_cast<std::size_t>(bone.geosetId);
            if (geoset < frame.geosetHidden.size() && frame.geosetHidden[geoset])
                continue;
            const auto node = static_cast<std::size_t>(bone.node);
            if (node >= frame.boneWorldMatrices.size() || node >= inverseBind.size())
                continue;
            const Matrix44f m = inverseBind[node] * frame.boneWorldMatrices[node];
            const f32 lo[3] = {bone.min.x, bone.min.y, bone.min.z};
            const f32 hi[3] = {bone.max.x, bone.max.y, bone.max.z};
            for (std::size_t axis = 0; axis < 3; ++axis) {
                // The box of a transformed box: each input axis adds whichever
                // of its two ends lands lower, or higher.
                f32 low = m.data[3][axis], high = low;
                for (std::size_t i = 0; i < 3; ++i) {
                    const f32 a = lo[i] * m.data[i][axis], b = hi[i] * m.data[i][axis];
                    low += (std::min)(a, b);
                    high += (std::max)(a, b);
                }
                if (std::isfinite(low) && std::isfinite(high)) {
                    lows[axis].push_back({low, bone.weight});
                    highs[axis].push_back({high, bone.weight});
                }
            }
        }
    }
    for (std::size_t axis = 0; axis < 3; ++axis)
        if (lows[axis].empty())
            return {};
    ModelBounds out;
    out.min = {Trimmed(lows[0], false), Trimmed(lows[1], false), Trimmed(lows[2], false)};
    out.max = {Trimmed(highs[0], true), Trimmed(highs[1], true), Trimmed(highs[2], true)};
    out.valid = true;
    return out;
}

} // namespace whiteout::flakes::renderer::animation
