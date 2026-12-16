#ifndef LDK_SCRIPT_MATH_H
#define LDK_SCRIPT_MATH_H
#include <stdx/stdx_math.h>

/* STDX public mathematical functions exposed to script reflection. */
//@function pure
X_MATH_API int32_t i32_max(int32_t a, int32_t b);

//@function pure
X_MATH_API int32_t i32_min(int32_t a, int32_t b);

//@function pure
X_MATH_API float float_max(float a, float b);

//@function pure
X_MATH_API float float_min(float a, float b);

//@function pure
X_MATH_API bool float_eq(float a, float b);

//@function pure
X_MATH_API bool float_is_zero(float a);

//@function pure
X_MATH_API float float_clamp(float x, float a, float b);

//@function pure
X_MATH_API float float_lerp(float a, float b, float t);

//@function pure
X_MATH_API float float_smoothstep(float a, float b, float t);

//@function pure
X_MATH_API float deg_to_rad(float d);

//@function pure
X_MATH_API float rad_to_deg(float r);

//@function pure
X_MATH_API bool vec2_cmp(Vec2 a, Vec2 b);

//@function pure
X_MATH_API float vec2_dot(Vec2 a, Vec2 b);

//@function pure
X_MATH_API float vec2_len(Vec2 a);

//@function pure
X_MATH_API float vec2_len2(Vec2 a);

//@function pure
X_MATH_API Vec2 vec2_abs(Vec2 v);

//@function pure
X_MATH_API Vec2 vec2_add(Vec2 a, Vec2 b);

//@function pure
X_MATH_API Vec2 vec2_sub(Vec2 a, Vec2 b);

//@function pure
X_MATH_API Vec2 vec2_mul(Vec2 a, float s);

//@function pure
X_MATH_API Vec2 vec2_mul_vec2(Vec2 a, Vec2 b);

//@function pure
X_MATH_API Vec2 vec2_div(Vec2 a, float s);

//@function pure
X_MATH_API Vec2 vec2_div_vec2(Vec2 a, Vec2 b);

//@function pure
X_MATH_API Vec2 vec2_neg(Vec2 v);

//@function pure
X_MATH_API Vec2 vec2_norm(Vec2 a);

//@function pure
X_MATH_API Vec2 vec2_clamp(Vec2 v, float a, float b);

//@function pure
X_MATH_API Vec2 vec2_max(Vec2 a, Vec2 b);

//@function pure
X_MATH_API Vec2 vec2_min(Vec2 a, Vec2 b);

//@function pure
X_MATH_API Vec2 vec2_floor(Vec2 v);

//@function pure
X_MATH_API Vec2 vec2_fmod(Vec2 v, float s);

//@function pure
X_MATH_API Vec2 vec2_reflect(Vec2 v, Vec2 n);

//@function pure
X_MATH_API Vec2 vec2_lerp(Vec2 a, Vec2 b, float t);

//@function pure
X_MATH_API Vec2 vec2_smoothstep(Vec2 a, Vec2 b, float t);

//@function pure
X_MATH_API Vec2 vec2_make(float x, float y);

//@function pure
X_MATH_API bool vec3_cmp(Vec3 a, Vec3 b);

//@function pure
X_MATH_API float vec3_dot(Vec3 a, Vec3 b);

//@function pure
X_MATH_API float vec3_len(Vec3 a);

//@function pure
X_MATH_API float vec3_len2(Vec3 a);

//@function pure
X_MATH_API Vec3 vec3_abs(Vec3 v);

//@function pure
X_MATH_API Vec3 vec3_add(Vec3 a, Vec3 b);

//@function pure
X_MATH_API Vec3 vec3_sub(Vec3 a, Vec3 b);

//@function pure
X_MATH_API Vec3 vec3_mul(Vec3 a, float s);

//@function pure
X_MATH_API Vec3 vec3_mul_vec3(Vec3 a, Vec3 b);

//@function pure
X_MATH_API Vec3 vec3_div(Vec3 a, float s);

//@function pure
X_MATH_API Vec3 vec3_div_vec3(Vec3 a, Vec3 b);

//@function pure
X_MATH_API Vec3 vec3_neg(Vec3 v);

//@function pure
X_MATH_API Vec3 vec3_norm(Vec3 a);

//@function pure
X_MATH_API Vec3 vec3_cross(Vec3 a, Vec3 b);

//@function pure
X_MATH_API Vec3 vec3_project(Vec3 a, Vec3 b);

//@function pure
X_MATH_API Vec3 vec3_reflect(Vec3 v, Vec3 n);

//@function pure
X_MATH_API Vec3 vec3_refract(Vec3 v, Vec3 n, float eta);

//@function pure
X_MATH_API Vec3 vec3_clamp(Vec3 v, float a, float b);

//@function pure
X_MATH_API Vec3 vec3_max(Vec3 a, Vec3 b);

//@function pure
X_MATH_API Vec3 vec3_min(Vec3 a, Vec3 b);

//@function pure
X_MATH_API Vec3 vec3_floor(Vec3 v);

//@function pure
X_MATH_API Vec3 vec3_fmod(Vec3 v, float s);

//@function pure
X_MATH_API Vec3 vec3_lerp(Vec3 a, Vec3 b, float t);

//@function pure
X_MATH_API Vec3 vec3_smoothstep(Vec3 a, Vec3 b, float t);

//@function pure
X_MATH_API Vec3 vec3_make(float x, float y, float z);

//@function pure
X_MATH_API float vec4_dot(Vec4 a, Vec4 b);

//@function pure
X_MATH_API Vec4 vec4_abs(Vec4 v);

//@function pure
X_MATH_API Vec4 vec4_add(Vec4 a, Vec4 b);

//@function pure
X_MATH_API Vec4 vec4_sub(Vec4 a, Vec4 b);

//@function pure
X_MATH_API Vec4 vec4_mul(Vec4 a, float s);

//@function pure
X_MATH_API Vec4 vec4_mul_vec4(Vec4 a, Vec4 b);

//@function pure
X_MATH_API Vec4 vec4_div(Vec4 a, float s);

//@function pure
X_MATH_API Vec4 vec4_lerp(Vec4 a, Vec4 b, float t);

//@function pure
X_MATH_API Vec4 vec4_smoothstep(Vec4 a, Vec4 b, float t);

//@function pure
X_MATH_API Vec4 vec4_make(float x, float y, float z, float w);

//@function pure
X_MATH_API Mat2 mat2_identity(void);

//@function pure
X_MATH_API Mat2 mat2_make(float a, float b, float c, float d);

//@function pure
X_MATH_API Mat2 mat2_transpose(Mat2 m);

//@function pure
X_MATH_API float mat2_det(Mat2 m);

//@function pure
X_MATH_API Mat2 mat2_inverse(Mat2 m);

//@function pure
X_MATH_API Mat3 mat3_identity(void);

//@function pure
X_MATH_API Mat3 mat3_make(float xx, float xy, float xz, float yx, float yy, float yz, float zx, float zy, float zz);

//@function pure
X_MATH_API Mat3 mat3_transpose(Mat3 a);

//@function pure
X_MATH_API float mat3_det(Mat3 m);

//@function pure
X_MATH_API Mat3 mat3_inverse(Mat3 m);

//@function pure
X_MATH_API Mat3 mat3_rot_x(float a);

//@function pure
X_MATH_API Mat3 mat3_rot_y(float a);

//@function pure
X_MATH_API Mat3 mat3_rot_z(float a);

//@function pure
X_MATH_API Mat3 mat3_scale(Vec3 s);

//@function pure
X_MATH_API Mat4 mat4_identity(void);

//@function pure
X_MATH_API Mat4 mat4_make(float xx, float xy, float xz, float xw, float yx, float yy, float yz, float yw, float zx, float zy, float zz, float zw, float wx, float wy, float wz, float ww);

//@function pure
X_MATH_API Mat4 mat4_transpose(Mat4 a);

//@function pure
X_MATH_API Mat4 mat4_mul(Mat4 a, Mat4 b);

//@function pure
X_MATH_API Vec3 mat4_mul_point(Mat4 m, Vec3 p);

//@function pure
X_MATH_API Vec3 mat4_mul_dir(Mat4 m, Vec3 v);

//@function pure
X_MATH_API Mat4 mat4_translate(Vec3 t);

//@function pure
X_MATH_API Mat4 mat4_scale(Vec3 s);

//@function pure
X_MATH_API Mat4 mat4_rot_x(float a);

//@function pure
X_MATH_API Mat4 mat4_rot_y(float a);

//@function pure
X_MATH_API Mat4 mat4_rot_z(float a);

//@function pure
X_MATH_API Mat4 mat4_from_axis_angle(Vec3 axis, float angle);

//@function pure
X_MATH_API Mat4 mat4_from_euler(float rx, float ry, float rz);

//@function pure
X_MATH_API Mat4 mat4_from_quat(Quat q);

//@function pure
X_MATH_API Mat4 mat4_compose(Vec3 t, Quat r, Vec3 s);

//@function pure
X_MATH_API float mat4_det(Mat4 m);

//@function pure
X_MATH_API float mat4_minor(Mat4 m, int row, int col);

//@function pure
X_MATH_API float mat4_cofactor(Mat4 m, int row, int col);

//@function pure
X_MATH_API Mat4 mat4_inverse_affine(Mat4 m);

//@function pure
X_MATH_API Mat4 mat4_inverse_affine_uniform_scale(Mat4 m);

//@function pure out
X_MATH_API Mat4 mat4_inverse_full(Mat4 m, bool *ok);

//@function pure
X_MATH_API Mat4 mat4_look_at_rh(Vec3 eye, Vec3 target, Vec3 up);

//@function pure
X_MATH_API Mat4 mat4_look_at_lh(Vec3 eye, Vec3 target, Vec3 up);

//@function pure
X_MATH_API Mat4 mat4_perspective_rh_no(float fovy, float aspect, float n, float f);

//@function pure
X_MATH_API Mat4 mat4_perspective_rh_zo(float fovy, float aspect, float n, float f);

//@function pure
X_MATH_API Mat4 mat4_perspective_lh_no(float fovy, float aspect, float n, float f);

//@function pure
X_MATH_API Mat4 mat4_perspective_lh_zo(float fovy, float aspect, float n, float f);

//@function pure
X_MATH_API Mat4 mat4_orthographic_rh_no(float l, float r, float b, float t, float n, float f);

//@function pure
X_MATH_API Mat4 mat4_orthographic_rh_zo(float l, float r, float b, float t, float n, float f);

//@function pure
X_MATH_API Mat4 mat4_orthographic_lh_no(float l, float r, float b, float t, float n, float f);

//@function pure
X_MATH_API Mat4 mat4_orthographic_lh_zo(float l, float r, float b, float t, float n, float f);

//@function pure out
X_MATH_API void mat4_decompose(Mat4 m, Vec3 *out_t, Quat *out_r, Vec3 *out_s);

//@function pure
X_MATH_API Quat quat_id(void);

//@function pure
X_MATH_API Quat quat_make(float x, float y, float z, float w);

//@function pure
X_MATH_API Quat quat_norm(Quat q);

//@function pure
X_MATH_API Quat quat_conjugate(Quat q);

//@function pure
X_MATH_API Quat quat_inverse(Quat q);

//@function pure
X_MATH_API Quat quat_unit_inverse(Quat q);

//@function pure
X_MATH_API Quat quat_mul(Quat a, Quat b);

//@function pure
X_MATH_API Quat quat_axis_angle(Vec3 axis, float angle);

//@function pure
X_MATH_API Quat quat_from_to(Vec3 from, Vec3 to);

//@function pure
X_MATH_API Quat quat_from_mat3(Mat3 R);

//@function pure
X_MATH_API Quat quat_slerp(Quat a, Quat b, float t);

//@function pure
X_MATH_API Quat quat_look_rotation(Vec3 forward, Vec3 up);

//@function pure
X_MATH_API Quat quat_rotate_toward(Quat a, Quat b, float max_angle);

//@function pure
X_MATH_API Quat quat_exp(Quat w);

//@function pure
X_MATH_API Quat quat_log(Quat q);

//@function pure
X_MATH_API Quat quat_constrain(Quat q, Vec3 axis);

//@function pure
X_MATH_API Quat quat_constrain_y(Quat q);

//@function pure
X_MATH_API Quat quat_neg(Quat q);

//@function pure
X_MATH_API Quat quat_scale(Quat q, float s);

//@function pure array_count=count
X_MATH_API Quat quat_interpolate(const Quat *qs, const float *ws, int count);

//@function pure
X_MATH_API Vec3 quat_mul_vec3(Quat q, Vec3 v);

//@function pure
X_MATH_API Vec3 quat_get_right(Quat q);

//@function pure
X_MATH_API Vec3 quat_get_up(Quat q);

//@function pure
X_MATH_API Vec3 quat_get_forward(Quat q);

//@function pure
X_MATH_API Vec3 quat_to_euler_xyz(Quat q);

//@function pure
X_MATH_API Quat quat_add(Quat a, Quat b);

//@function pure
X_MATH_API QuatDual quatdual_id(void);

//@function pure
X_MATH_API QuatDual quatdual_make(Quat real, Quat dual);

//@function pure
X_MATH_API QuatDual quatdual_from_rt(Quat r, Vec3 t);

//@function pure
X_MATH_API QuatDual quatdual_mul(QuatDual a, QuatDual b);

//@function pure
X_MATH_API QuatDual quatdual_norm(QuatDual qd);

//@function pure
X_MATH_API Vec3 quatdual_mul_vec3_rot(QuatDual qd, Vec3 v);

//@function pure
X_MATH_API Vec3 quatdual_mul_vec3(QuatDual qd, Vec3 v);

//@function pure
X_MATH_API float float_move_toward(float a, float b, float max_delta);

//@function pure
X_MATH_API float vec2_distance(Vec2 a, Vec2 b);

//@function pure
X_MATH_API Vec2 vec2_direction_to(Vec2 a, Vec2 b);

//@function pure
X_MATH_API Vec2 vec2_clamp_magnitude(Vec2 v, float max_length);

//@function pure
X_MATH_API Vec2 vec2_move_toward(Vec2 a, Vec2 b, float max_delta);

//@function pure
X_MATH_API float vec3_distance(Vec3 a, Vec3 b);

//@function pure
X_MATH_API Vec3 vec3_direction_to(Vec3 a, Vec3 b);

//@function pure
X_MATH_API Vec3 vec3_clamp_magnitude(Vec3 v, float max_length);

//@function pure
X_MATH_API Vec3 vec3_move_toward(Vec3 a, Vec3 b, float max_delta);

//@function pure
X_MATH_API Vec3 vec3_project_on_plane(Vec3 v, Vec3 normal);

//@function pure
X_MATH_API float float_inverse_lerp(float a, float b, float value);

//@function pure
X_MATH_API float float_remap(float value, float in_min, float in_max, float out_min, float out_max);

//@function pure
X_MATH_API float float_wrap(float value, float min, float max);

//@function pure
X_MATH_API bool float_in_range(float value, float min, float max);

//@function pure
X_MATH_API float vec2_signed_angle(Vec2 a, Vec2 b);

//@function pure
X_MATH_API float vec2_angle(Vec2 a, Vec2 b);

//@function pure
X_MATH_API float vec3_angle(Vec3 a, Vec3 b);

//@function pure
X_MATH_API float vec3_signed_angle(Vec3 a, Vec3 b, Vec3 axis);

//@function pure
X_MATH_API float quat_angle(Quat a, Quat b);

//@function pure
X_MATH_API float float_damp(float a, float b, float rate, float delta_time);

//@function pure
X_MATH_API Vec2 vec2_damp(Vec2 a, Vec2 b, float rate, float delta_time);

//@function pure
X_MATH_API Vec3 vec3_damp(Vec3 a, Vec3 b, float rate, float delta_time);

//@function pure
X_MATH_API Vec4 vec4_damp(Vec4 a, Vec4 b, float rate, float delta_time);

//@function pure
X_MATH_API Quat quat_damp(Quat a, Quat b, float rate, float delta_time);

#endif
