#pragma once
/// @file sequence_bounds.h
/// @brief How far a model reaches while one of its sequences plays, for camera
///        framing.

#include "whiteout/flakes/model_source.h"

#include <span>
#include <vector>

namespace whiteout::flakes::renderer::animation {

/// @brief The bind-pose vertices of one geoset that one bone moves: their box,
///        and their share of the mesh as summed skin weight.
struct BoneExtent {
    i32 geosetId = 0;
    i32 node = 0;
    Vector3f min = {0.0f, 0.0f, 0.0f};
    Vector3f max = {0.0f, 0.0f, 0.0f};
    f32 weight = 0.0f;
};

/// @brief Group each geoset's vertices by the bones that move them.
///
/// Reads the interleaved, palette-local skinning `.m3` ships. Empty for a
/// source that hands its influences over any other way.
std::vector<BoneExtent> BoneExtents(const std::vector<MeshData>& meshes,
                                    const std::vector<SkinWeightData>& skins, i32 nodeCount);

/// @brief The model-space box around @p bones over one pass of @p sequence.
///
/// Geosets count only while they are drawn: a worker's model holds every load it
/// can carry, all but one hidden. Per axis, the outermost 5% of the mesh is left
/// out: deaths throw debris up to 80 times the model's size, and framing that
/// leaves nothing to look at.
/// Not valid when there is nothing to measure.
ModelBounds SequenceBounds(const IAnimationSource& source, i32 sequence,
                           std::span<const BoneExtent> bones,
                           std::span<const Matrix44f> inverseBind);

} // namespace whiteout::flakes::renderer::animation
