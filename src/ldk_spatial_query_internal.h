#ifndef LDK_SPATIAL_QUERY_INTERNAL_H
#define LDK_SPATIAL_QUERY_INTERNAL_H

#include <component/ldk_collider.h>
#include <ldk_spatial_query.h>

/* For a batch of controller probes with an already updated scenegraph.
 * World is the trial transform of the Sphere/Capsule owner. Zero direction
 * requests the deepest contact, with negative distance for penetration. */
bool ldki_spatial_probe_round(const LDKCollider *collider, Mat4 world,
    Vec3 direction, float distance, u16 mask, LDKEntity owner,
    LDKSpatialRaycastHit *hit);

#endif
