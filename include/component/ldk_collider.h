/**
 * # Collider component
 *
 * CPU collision geometry independent of rendering and physics simulation.
 */
#ifndef LDK_COLLIDER_H
#define LDK_COLLIDER_H

#include <ldk_common.h>
#include <ldk_builtin_component_info.h>
#include <ldk_mesh.h>
#include <module/ldk_component.h>
#include <module/ldk_entity.h>

#define LDK_COMPONENT_TYPE_COLLIDER LDK_BUILTIN_COMPONENT_TYPE_COLLIDER

#ifdef __cplusplus
extern "C" {
#endif

/** @group ldk.component.collider */
//@enum
typedef enum LDKColliderShape
{
  LDK_COLLIDER_SHAPE_SPHERE = 0,
  LDK_COLLIDER_SHAPE_AABB,
  LDK_COLLIDER_SHAPE_OBB,
  LDK_COLLIDER_SHAPE_CAPSULE,
  LDK_COLLIDER_SHAPE_MESH_FILE,
  LDK_COLLIDER_SHAPE_FROM_MESH_SOURCE
} LDKColliderShape;

/** @group ldk.component.collider */
//@component
typedef struct LDKCollider
{
  LDKColliderShape shape;
  /* Local-space offset from the entity pivot, including for mesh shapes. */
  //@inspect label="Center (Local)"
  Vec3 center;
  /* Local box half extents. AABB is the world-aligned enclosure of the
   * transformed box; OBB retains the orientation of the entity. */
  //@inspect min=0
  Vec3 half_extents;
  /* Sphere and capsule radius in local units. */
  //@inspect min=0
  float radius;
  /* Capsule along local Y, total height including the two hemispheres. */
  //@inspect min=0
  float height;
  /* Mesh File uses one mesh entry in this shared CPU asset.
   * FromMeshSource instead uses the owner's MeshSource asset and index. */
  LDKAssetMesh mesh_asset;
  u32 mesh_index;
} LDKCollider;

/** Create a sphere with radius 0.5 and usable defaults for other shapes. */
LDK_API LDKCollider ldk_collider_make_default(void);

/** Validate the active shape's authored parameters.
 * Does not resolve asset handles or check the presence of MeshSource. */
LDK_API bool ldk_collider_is_valid(const LDKCollider *collider);

/** Fit the selected primitive shape around the mesh's local-space vertices.
 * The center and dimensions remain local to the entity. The entity world
 * transform is applied to both the mesh and the resulting Collider, not
 * baked into the fit. AABB encloses the transformed local box in world axes.
 * Sphere uses the local bounds midpoint and the farthest vertex; Capsule
 * fits a local Y-axis segment and radius. No mesh/asset ownership changes.
 * Returns false without modifying the Collider on invalid geometry or when
 * the selected shape is Mesh File or FromMeshSource. */
LDK_API bool ldk_collider_fit_mesh(
    LDKCollider *collider, const LDKMeshData *mesh);

/** Resolve indexed CPU geometry for the two mesh shapes. Returns NULL for
 * primitives, missing assets/components and invalid mesh indices.
 * The borrowed geometry belongs to the asset manager and must not be freed
 * or retained after the asset is released. MeshSource need not be enabled
 * for rendering; the Collider's own enabled state controls participation. */
LDK_API const LDKMeshData *ldk_collider_mesh_data_get(
    LDKAssetManager *assets, LDKEntity entity, const LDKCollider *collider);

#ifdef LDK_ENGINE
LDK_API LDKComponentDesc ldk_collider_component_desc(u32 initial_capacity);
#endif

#ifdef __cplusplus
}
#endif

#endif // LDK_COLLIDER_H
