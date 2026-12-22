#ifndef LDK_CREATURE_CHAIN_H
#define LDK_CREATURE_CHAIN_H
#include <ldk_common.h>
#include <stdx/stdx_math.h>
#ifdef __cplusplus
extern "C" {
#endif
#define LDK_CREATURE_CHAIN_MAX_NODES 65u

/* Desired directions are in chain-local space; index zero is the anchor.
 * lengths[i] is the distance from i-1 to i. bend_degrees[i] limits the
 * turn at node i between its incoming and outgoing segments (0..180).
 * The first segment is unconstrained. All arrays have count entries.
 * Solves in one forward pass without allocating or moving the anchor. */
LDK_API bool ldk_creature_chain_solve(const Vec3 *directions,
    const float *lengths,const float *bend_degrees,u32 count,Vec3 *positions);

/* Pull each node toward its previous position, with node zero pinned to head.
 * All positions and lengths use the same coordinate system. Output may alias
 * previous. Segment lengths and bend constraints are enforced in one pass. */
LDK_API bool ldk_creature_chain_follow(Vec3 head,const Vec3 *previous,
    const float *lengths,const float *bend_degrees,u32 count,Vec3 *positions);

/* Build a traveling lateral heading wave along the rest arc length.
 * The chain extends along local -Z; positive amplitude bends toward +X.
 * phase is radians, wavelength is world/local units, amplitude is degrees.
 * amplitude_start/end scale the wave linearly from head to tail. */
LDK_API bool ldk_creature_chain_wave(const float *lengths,u32 count,
    float amplitude,float amplitude_start,float amplitude_end,
    float wavelength,float phase,Vec3 *directions);
#ifdef __cplusplus
}
#endif
#endif
