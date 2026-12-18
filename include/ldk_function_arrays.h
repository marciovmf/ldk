#ifndef LDK_FUNCTION_ARRAYS_H
#define LDK_FUNCTION_ARRAYS_H

#define LDK_FUNCTION_ARRAY_CAPACITY 8u

/* C element, reflection identity, scalar storage, bounded array storage. */
#define LDK_FUNCTION_EXTRA_ARRAY_TYPES(X) \
  X(bool, LDK_FIELD_BOOL, boolean, bool_array) \
  X(i32, LDK_FIELD_I32, int32, i32_array) \
  X(u32, LDK_FIELD_U32, uint32, u32_array) \
  X(u64, LDK_FIELD_U64, uint64, u64_array) \
  X(Vec2, LDK_FIELD_VEC2, vec2, vec2_array) \
  X(Vec3, LDK_FIELD_VEC3, vec3, vec3_array) \
  X(Vec4, LDK_FIELD_VEC4, vec4, vec4_array)

#define LDK_FUNCTION_ARRAY_TYPES(X) \
  X(float, LDK_FIELD_FLOAT, f32, float_array) \
  X(Quat, LDK_FIELD_QUAT, quat, quat_array) \
  LDK_FUNCTION_EXTRA_ARRAY_TYPES(X)

#endif /* LDK_FUNCTION_ARRAYS_H */
