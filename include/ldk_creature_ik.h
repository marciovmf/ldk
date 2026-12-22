#ifndef LDK_CREATURE_IK_H
#define LDK_CREATURE_IK_H

/* Engine-independent two-link FABRIK solver. Inputs and outputs are expressed
 * in the same coordinate system; each link has an independent fixed length.
 * The bend hint picks a reproducible side of the root-to-target axis.
 */
typedef struct LDKIKVec3 { float x, y, z; } LDKIKVec3;

typedef struct LDKIKPose {
  LDKIKVec3 root, joint, tip;
} LDKIKPose;

/* Returns false on invalid lengths, nonfinite inputs, or null output.
 * Targets outside the reachable annulus are clamped, never stretched.
 * The FABRIK iterations run before a final pole-plane adjustment that
 * preserves both bone lengths and chooses a stable elbow/knee side.
 */
int ldk_creature_ik_solve(LDKIKVec3 root, LDKIKVec3 target,
    float first_length, float second_length, LDKIKVec3 bend_hint,
    LDKIKPose *out);

#endif
