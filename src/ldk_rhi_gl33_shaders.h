#ifndef LDK_RHI_GL33_SHADERS_H
#define LDK_RHI_GL33_SHADERS_H

/* Private GL33 shader source macros. Included only by ldk_rhi_gl33.c. */

#define LDK_RHI_GL33_UI_PASS_VERTEX_SHADER \
  "#version 330 core\n" \
  "layout(location = 0) in vec2 a_position;\n" \
  "layout(location = 1) in vec2 a_uv;\n" \
  "layout(location = 2) in vec4 a_color;\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  vec2 u_viewport_size;\n" \
  "};\n" \
  "out vec2 v_uv;\n" \
  "out vec4 v_color;\n" \
  "void main()\n" \
  "{\n" \
  "  vec2 ndc = vec2(\n" \
  "    (a_position.x / u_viewport_size.x) * 2.0 - 1.0,\n" \
  "    1.0 - (a_position.y / u_viewport_size.y) * 2.0\n" \
  "  );\n" \
  "  v_uv = a_uv;\n" \
  "  v_color = a_color;\n" \
  "  gl_Position = vec4(ndc, 0.0, 1.0);\n" \
  "}\n"

#define LDK_RHI_GL33_UI_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" \
  "in vec2 v_uv;\n" \
  "in vec4 v_color;\n" \
  "out vec4 out_color;\n" \
  "uniform sampler2D LDK_TEXTURE_1;\n" \
  "void main()\n" \
  "{\n" \
  "  vec4 tex = texture(LDK_TEXTURE_1, v_uv);\n" \
  "  out_color = tex * v_color;\n" \
  "}\n"

#define LDK_RHI_GL33_TEXT_PASS_VERTEX_SHADER \
  "#version 330 core\n" \
  "layout(location = 0) in vec2 a_position;\n" \
  "layout(location = 1) in vec2 a_uv;\n" \
  "layout(location = 2) in vec4 a_color;\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_view;\n" \
  "  mat4 u_projection;\n" \
  "};\n" \
  "layout(std140) uniform LDK_UBO_1\n" \
  "{\n" \
  "  mat4 u_world;\n" \
  "  vec4 u_options;\n" \
  "};\n" \
  "out vec2 v_uv;\n" \
  "out vec4 v_color;\n" \
  "void main()\n" \
  "{\n" \
  "  mat4 world = u_world;\n" \
  "  if (u_options.x > 0.5)\n" \
  "  {\n" \
  "    vec3 camera_right = normalize(vec3(\n" \
  "        u_view[0][0], u_view[1][0], u_view[2][0]));\n" \
  "    vec3 camera_up = normalize(vec3(\n" \
  "        u_view[0][1], u_view[1][1], u_view[2][1]));\n" \
  "    vec3 camera_back = normalize(vec3(\n" \
  "        u_view[0][2], u_view[1][2], u_view[2][2]));\n" \
  "    vec3 axis_x = camera_right * world[0].x +\n" \
  "        camera_up * world[0].y;\n" \
  "    vec3 axis_y = camera_right * world[1].x +\n" \
  "        camera_up * world[1].y;\n" \
  "    float z_scale = length(world[2].xyz);\n" \
  "    world = mat4(vec4(axis_x, 0.0), vec4(axis_y, 0.0),\n" \
  "        vec4(camera_back * z_scale, 0.0), world[3]);\n" \
  "  }\n" \
  "  v_uv = a_uv;\n" \
  "  vec3 lower = a_color.rgb / 12.92;\n" \
  "  vec3 upper = pow((a_color.rgb + 0.055) / 1.055, vec3(2.4));\n" \
  "  v_color = vec4(mix(lower, upper,\n" \
  "      step(vec3(0.04045), a_color.rgb)), a_color.a);\n" \
  "  gl_Position = u_projection * u_view * world *\n" \
  "      vec4(a_position, 0.0, 1.0);\n" \
  "}\n"

#define LDK_RHI_GL33_TEXT_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" \
  "in vec2 v_uv;\n" \
  "in vec4 v_color;\n" \
  "out vec4 out_color;\n" \
  "uniform sampler2D LDK_TEXTURE_2;\n" \
  "void main()\n" \
  "{\n" \
  "  out_color = texture(LDK_TEXTURE_2, v_uv) * v_color;\n" \
  "}\n"

#define LDK_GL33_VEGETATION_GLSL \
  "uniform sampler2D LDK_VEGETATION_TEXTURE;\n" \
  "vec2 ldk_vegetation_interaction(mat4 world, vec4 interaction)\n" \
  "{\n" \
  "  if (interaction.z <= 0.0 || interaction.w <= 0.0)\n" \
  "    return vec2(0.0);\n" \
  "  vec2 field_uv = (world[3].xz - interaction.xy) * interaction.z;\n" \
  "  if (any(lessThan(field_uv, vec2(0.0))) ||\n" \
  "      any(greaterThan(field_uv, vec2(1.0))))\n" \
  "    return vec2(0.0);\n" \
  "  vec3 encoded = texture(LDK_VEGETATION_TEXTURE, field_uv).rgb;\n" \
  "  vec2 bend = (encoded.rg - vec2(128.0 / 255.0)) *\n" \
  "      (255.0 / 127.0);\n" \
  "  float age = encoded.b * 16.0;\n" \
  "  float t = clamp(age / interaction.w, 0.0, 1.0);\n" \
  "  float recovery = 1.0 - t * t * (3.0 - 2.0 * t);\n" \
  "  return bend * recovery;\n" \
  "}\n" \
  "vec3 ldk_vegetation_position(mat4 world, vec3 local_position,\n" \
  "    vec2 uv, vec4 tangent, vec4 vegetation, vec4 interaction,\n" \
  "    vec4 decoration, float time, out vec3 bend, out float height)\n" \
  "{\n" \
  "  vec4 world_position = world * vec4(local_position, 1.0);\n" \
  "  height = decoration.x > 0.5 ?\n" \
  "      clamp((local_position.y - decoration.y) * decoration.z, 0.0, 1.0) :\n" \
  "      clamp(uv.y, 0.0, 1.0);\n" \
  "  bend = vec3(0.0);\n" \
  "  if (height > 0.0)\n" \
  "  {\n" \
  "    mat3 basis = mat3(world);\n" \
  "    vec3 up = basis[1] / max(length(basis[1]), 1e-6);\n" \
  "    vec3 curve_direction = basis * tangent.xyz;\n" \
  "    if (length(curve_direction) <= 1e-6)\n" \
  "      curve_direction = basis * vec3(0.0, 0.0, 1.0);\n" \
  "    curve_direction /= max(length(curve_direction), 1e-6);\n" \
  "    vec2 wind_direction = vec2(cos(vegetation.w), sin(vegetation.w));\n" \
  "    float phase = time * vegetation.z * 6.28318530718 +\n" \
  "        dot(world[3].xz, wind_direction) * 0.75;\n" \
  "    float sway = 0.65 * sin(phase) +\n" \
  "        0.35 * sin(phase * 1.73 + 1.2);\n" \
  "    vec3 wind = vec3(wind_direction.x, 0.0, wind_direction.y);\n" \
  "    vec2 interaction_bend = ldk_vegetation_interaction(world, interaction);\n" \
  "    vec3 displacement = curve_direction * vegetation.x +\n" \
  "        wind * (vegetation.y * sway) +\n" \
  "        vec3(interaction_bend.x, 0.0, interaction_bend.y);\n" \
  "    vec3 horizontal = displacement - up * dot(displacement, up);\n" \
  "    float strength = length(horizontal);\n" \
  "    if (strength > 1e-5)\n" \
  "    {\n" \
  "      vec3 direction = horizontal / strength;\n" \
  "      float angle = min(strength * 2.0, 2.4);\n" \
  "      float arc_angle = angle * height;\n" \
  "      float local_height = decoration.x > 0.5 ?\n" \
  "          1.0 / max(decoration.z, 1e-6) : 1.0;\n" \
  "      float full_height = length(basis[1]) * local_height;\n" \
  "      float radius = full_height / angle;\n" \
  "      world_position.xyz += direction * (radius * (1.0 - cos(arc_angle))) +\n" \
  "          up * (radius * sin(arc_angle) - full_height * height);\n" \
  "      bend = direction * angle;\n" \
  "    }\n" \
  "  }\n" \
  "  return world_position.xyz;\n" \
  "}\n" \
  "vec3 ldk_vegetation_normal(mat4 world, vec3 local_normal,\n" \
  "    vec3 bend, float height, float bend_normal_weight)\n" \
  "{\n" \
  "  mat3 basis = mat3(world);\n" \
  "  float blade_height = max(length(basis[1]), 1e-6);\n" \
  "  vec3 world_normal = basis[0] * local_normal.x +\n" \
  "      basis[1] * (local_normal.y / (blade_height * blade_height)) +\n" \
  "      basis[2] * local_normal.z;\n" \
  "  float angle = length(bend) * height * bend_normal_weight;\n" \
  "  if (angle > 1e-5)\n" \
  "  {\n" \
  "    vec3 up = basis[1] / blade_height;\n" \
  "    vec3 direction = bend / max(length(bend), 1e-6);\n" \
  "    vec3 axis = cross(up, direction);\n" \
  "    axis /= max(length(axis), 1e-6);\n" \
  "    float cosine = cos(angle);\n" \
  "    float sine = sin(angle);\n" \
  "    world_normal = world_normal * cosine +\n" \
  "        cross(axis, world_normal) * sine +\n" \
  "        axis * dot(axis, world_normal) * (1.0 - cosine);\n" \
  "  }\n" \
  "  return world_normal;\n" \
  "}\n"

#define LDK_GL33_COLOR_GLSL                                                 \
  "vec3 ldk_srgb_to_linear(vec3 color)\n"                                   \
  "{\n"                                                                     \
  "  vec3 lower = color / 12.92;\n"                                         \
  "  vec3 upper = pow((color + 0.055) / 1.055, vec3(2.4));\n"               \
  "  return mix(lower, upper, step(vec3(0.04045), color));\n"               \
  "}\n"

#define LDK_GL33_TREE_WIND_GLSL \
  "/* Height-weighted Simple Wind shared by Tree color and shadow passes. */\n" \
  "vec3 ldk_tree_wind_position(mat4 world, vec3 local,\n" \
  "    vec4 wind, vec4 tree, float time, out vec3 axis, out float normal_angle)\n" \
  "{\n" \
  "  vec3 base = (world * vec4(local, 1.0)).xyz;\n" \
  "  axis = vec3(0.0);\n" \
  "  normal_angle = 0.0;\n" \
  "  if (tree.w < 1.5 || wind.y <= 0.0 || tree.z <= 0.0) return base;\n" \
  "  float height = clamp((local.y - tree.y) * tree.z, 0.0, 1.0);\n" \
  "  if (height <= 0.0) return base;\n" \
  "  vec2 direction = vec2(cos(wind.w), sin(wind.w));\n" \
  "  float phase = time * wind.z * 6.28318530718 +\n" \
  "      dot(world[3].xz, direction) * 0.75;\n" \
  "  float sway = 0.65 * sin(phase) +\n" \
  "      0.35 * sin(phase * 1.73 + 1.2);\n" \
  "  vec3 up = normalize(world[1].xyz);\n" \
  "  vec3 horizontal = vec3(direction.x, 0.0, direction.y);\n" \
  "  horizontal -= up * dot(horizontal, up);\n" \
  "  float magnitude = length(horizontal);\n" \
  "  float angle = min(abs(wind.y * sway) * magnitude * 2.0, 2.4);\n" \
  "  if (angle <= 1e-5) return base;\n" \
  "  vec3 bend = horizontal / magnitude * sign(sway);\n" \
  "  axis = normalize(cross(up, bend));\n" \
  "  normal_angle = angle * height;\n" \
  "  float full_height = length(world[1].xyz) / max(tree.z, 1e-6);\n" \
  "  float radius = full_height / angle;\n" \
  "  float arc = normal_angle;\n" \
  "  return base + bend * (radius * (1.0 - cos(arc))) +\n" \
  "      up * (radius * sin(arc) - full_height * height);\n" \
  "}\n" \
  "vec3 ldk_tree_wind_normal(vec3 n, vec3 axis, float angle)\n" \
  "{\n" \
  "  if (angle <= 1e-5) return n;\n" \
  "  return n * cos(angle) + cross(axis, n) * sin(angle) +\n" \
  "      axis * dot(axis, n) * (1.0 - cos(angle));\n" \
  "}\n"

#define LDK_RHI_GL33_MESH_PASS_VERTEX_SHADER \
  "#version 330 core\n" LDK_GL33_COLOR_GLSL LDK_GL33_TREE_WIND_GLSL \
  "layout(location = 0) in vec3 a_position;\n" \
  "layout(location = 1) in vec3 a_normal;\n" \
  "layout(location = 2) in vec2 a_uv;\n" \
  "layout(location = 3) in vec4 a_color;\n" \
  "layout(location = 8) in vec4 a_tangent;\n" \
  "#ifdef LDK_INSTANCED\n" \
  "layout(location = 4) in vec4 i_world_0;\n" \
  "layout(location = 5) in vec4 i_world_1;\n" \
  "layout(location = 6) in vec4 i_world_2;\n" \
  "layout(location = 7) in vec4 i_world_3;\n" \
  "layout(location = 9) in vec4 i_instance_color;\n" \
  "layout(location = 10) in vec4 i_uv_rect;\n" \
  "#endif\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_material_color;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform[8];\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_terrain_info;\n" \
  "  vec4 u_emission_color;\n" \
  "  vec4 u_surface_detail;\n" \
  "  vec4 u_reveal_material;\n" \
  "};\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_view;\n" \
  "  mat4 u_projection;\n" \
  "  vec4 u_camera_position;\n" \
  "  vec4 u_reveal_center_radius;\n" \
  "  vec4 u_reveal_options;\n" \
  "};\n" \
  "layout(std140) uniform LDK_UBO_1\n" \
  "{\n" \
  "  mat4 u_world;\n" \
  "  vec4 u_instance_color;\n" \
  "  vec4 u_object_options;\n" \
  "  vec4 u_uv_rect;\n" \
  "};\n" \
  "out vec3 v_normal;\n" \
  "out vec4 v_tangent;\n" \
  "out vec3 v_world_position;\n" \
  "out vec2 v_uv;\n" \
  "out vec4 v_color;\n" \
  "out vec4 v_instance_color;\n" \
  "out vec4 v_atlas_rect;\n" \
  "void main()\n" \
  "{\n" \
  "#ifdef LDK_INSTANCED\n" \
  "  mat4 world = mat4(i_world_0, i_world_1, i_world_2, i_world_3);\n" \
  "#else\n" \
  "  mat4 world = u_world;\n" \
  "#endif\n" \
  "  if (u_object_options.x > 0.5)\n" \
  "  {\n" \
  "    vec3 camera_right = normalize(vec3(\n" \
  "        u_view[0][0], u_view[1][0], u_view[2][0]));\n" \
  "    vec3 camera_up = normalize(vec3(\n" \
  "        u_view[0][1], u_view[1][1], u_view[2][1]));\n" \
  "    vec3 camera_back = normalize(vec3(\n" \
  "        u_view[0][2], u_view[1][2], u_view[2][2]));\n" \
  "    vec3 axis_x = camera_right * world[0].x +\n" \
  "        camera_up * world[0].y;\n" \
  "    vec3 axis_y = camera_right * world[1].x +\n" \
  "        camera_up * world[1].y;\n" \
  "    float z_scale = length(world[2].xyz);\n" \
  "    world = mat4(vec4(axis_x, 0.0), vec4(axis_y, 0.0),\n" \
  "        vec4(camera_back * z_scale, 0.0), world[3]);\n" \
  "  }\n" \
  "  vec3 tree_axis;\n" \
  "  float tree_angle;\n" \
  "  vec4 world_position = vec4(ldk_tree_wind_position(world, a_position,\n" \
  "      u_vegetation, u_terrain_info, u_camera_position.w,\n" \
  "      tree_axis, tree_angle), 1.0);\n" \
  "  mat3 basis = mat3(world);\n" \
  "  float basis_determinant = determinant(basis);\n" \
  "  mat3 normal_basis = abs(basis_determinant) > 1e-8\n" \
  "      ? transpose(inverse(basis)) : basis;\n" \
  "  v_normal = ldk_tree_wind_normal(\n" \
  "      normal_basis * a_normal, tree_axis, tree_angle);\n" \
  "  v_tangent = vec4(0.0);\n" \
  "  if (abs(a_tangent.w) > 0.5)\n" \
  "  {\n" \
  "    vec3 n = v_normal / max(length(v_normal), 1e-6);\n" \
  "    vec3 tangent = ldk_tree_wind_normal(\n" \
  "        basis * a_tangent.xyz, tree_axis, tree_angle);\n" \
  "    tangent -= n * dot(n, tangent);\n" \
  "    float tangent_length = length(tangent);\n" \
  "    if (tangent_length > 1e-6)\n" \
  "    {\n" \
  "      float mirror_sign = basis_determinant < 0.0 ? -1.0 : 1.0;\n" \
  "      float handedness = a_tangent.w < 0.0 ? -1.0 : 1.0;\n" \
  "      v_tangent = vec4(tangent / tangent_length,\n" \
  "          handedness * mirror_sign);\n" \
  "    }\n" \
  "  }\n" \
  "  v_world_position = world_position.xyz;\n" \
  "  v_uv = a_uv;\n" \
  "  v_color = vec4(ldk_srgb_to_linear(a_color.rgb), a_color.a);\n" \
  "#ifdef LDK_INSTANCED\n" \
  "  v_instance_color = i_instance_color;\n" \
  "  v_atlas_rect = i_uv_rect;\n" \
  "#else\n" \
  "  v_instance_color = u_instance_color;\n" \
  "  v_atlas_rect = u_uv_rect;\n" \
  "#endif\n" \
  "  gl_Position = u_projection * u_view * world_position;\n" \
  "}\n"

#define LDK_RHI_GL33_TERRAIN_PASS_VERTEX_SHADER \
  "#version 330 core\n" LDK_GL33_COLOR_GLSL \
  "layout(location = 0) in vec3 a_position;\n" \
  "layout(location = 1) in vec3 a_normal;\n" \
  "layout(location = 2) in vec2 a_uv;\n" \
  "layout(location = 3) in vec4 a_color;\n" \
  "layout(location = 8) in vec4 a_tangent;\n" \
  "#ifdef LDK_INSTANCED\n" \
  "layout(location = 4) in vec4 i_world_0;\n" \
  "layout(location = 5) in vec4 i_world_1;\n" \
  "layout(location = 6) in vec4 i_world_2;\n" \
  "layout(location = 7) in vec4 i_world_3;\n" \
  "layout(location = 9) in vec4 i_instance_color;\n" \
  "#endif\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_material_color;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform[8];\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_terrain_info;\n" \
  "  vec4 u_emission_color;\n" \
  "  vec4 u_surface_detail;\n" \
  "  vec4 u_reveal_material;\n" \
  "  vec4 u_terrain_range[8];\n" \
  "  vec4 u_terrain_color[8];\n" \
  "  vec4 u_terrain_atlas_rect[8];\n" \
  "  vec4 u_terrain_uv_scale[8];\n" \
  "};\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_view;\n" \
  "  mat4 u_projection;\n" \
  "  vec4 u_camera_position;\n" \
  "  vec4 u_reveal_center_radius;\n" \
  "  vec4 u_reveal_options;\n" \
  "};\n" \
  "layout(std140) uniform LDK_UBO_1\n" \
  "{\n" \
  "  mat4 u_world;\n" \
  "  vec4 u_instance_color;\n" \
  "  vec4 u_object_options;\n" \
  "};\n" \
  "out vec3 v_normal;\n" \
  "out vec4 v_tangent;\n" \
  "out vec3 v_world_position;\n" \
  "out vec2 v_uv;\n" \
  "out vec4 v_color;\n" \
  "out vec4 v_instance_color;\n" \
  "void main()\n" \
  "{\n" \
  "#ifdef LDK_INSTANCED\n" \
  "  mat4 world = mat4(i_world_0, i_world_1, i_world_2, i_world_3);\n" \
  "#else\n" \
  "  mat4 world = u_world;\n" \
  "#endif\n" \
  "  if (u_object_options.x > 0.5)\n" \
  "  {\n" \
  "    vec3 camera_right = normalize(vec3(\n" \
  "        u_view[0][0], u_view[1][0], u_view[2][0]));\n" \
  "    vec3 camera_up = normalize(vec3(\n" \
  "        u_view[0][1], u_view[1][1], u_view[2][1]));\n" \
  "    vec3 camera_back = normalize(vec3(\n" \
  "        u_view[0][2], u_view[1][2], u_view[2][2]));\n" \
  "    vec3 axis_x = camera_right * world[0].x +\n" \
  "        camera_up * world[0].y;\n" \
  "    vec3 axis_y = camera_right * world[1].x +\n" \
  "        camera_up * world[1].y;\n" \
  "    float z_scale = length(world[2].xyz);\n" \
  "    world = mat4(vec4(axis_x, 0.0), vec4(axis_y, 0.0),\n" \
  "        vec4(camera_back * z_scale, 0.0), world[3]);\n" \
  "  }\n" \
  "  vec4 world_position = world * vec4(a_position, 1.0);\n" \
  "  mat3 basis = mat3(world);\n" \
  "  float basis_determinant = determinant(basis);\n" \
  "  mat3 normal_basis = abs(basis_determinant) > 1e-8\n" \
  "      ? transpose(inverse(basis)) : basis;\n" \
  "  v_normal = normal_basis * a_normal;\n" \
  "  v_tangent = vec4(0.0);\n" \
  "  if (abs(a_tangent.w) > 0.5)\n" \
  "  {\n" \
  "    vec3 n = v_normal / max(length(v_normal), 1e-6);\n" \
  "    vec3 tangent = basis * a_tangent.xyz;\n" \
  "    tangent -= n * dot(n, tangent);\n" \
  "    float tangent_length = length(tangent);\n" \
  "    if (tangent_length > 1e-6)\n" \
  "    {\n" \
  "      float mirror_sign = basis_determinant < 0.0 ? -1.0 : 1.0;\n" \
  "      float handedness = a_tangent.w < 0.0 ? -1.0 : 1.0;\n" \
  "      v_tangent = vec4(tangent / tangent_length,\n" \
  "          handedness * mirror_sign);\n" \
  "    }\n" \
  "  }\n" \
  "  v_world_position = world_position.xyz;\n" \
  "  v_uv = a_uv;\n" \
  "  v_color = vec4(ldk_srgb_to_linear(a_color.rgb), a_color.a);\n" \
  "#ifdef LDK_INSTANCED\n" \
  "  v_instance_color = i_instance_color;\n" \
  "#else\n" \
  "  v_instance_color = u_instance_color;\n" \
  "#endif\n" \
  "  gl_Position = u_projection * u_view * world_position;\n" \
  "}\n"

#define LDK_RHI_GL33_VEGETATION_PASS_VERTEX_SHADER \
  "#version 330 core\n" LDK_GL33_COLOR_GLSL \
  "#define LDK_VEGETATION_TEXTURE LDK_TEXTURE_8\n" \
  LDK_GL33_VEGETATION_GLSL \
  "layout(location = 0) in vec3 a_position;\n" \
  "layout(location = 1) in vec3 a_normal;\n" \
  "layout(location = 2) in vec2 a_uv;\n" \
  "layout(location = 3) in vec4 a_color;\n" \
  "layout(location = 8) in vec4 a_tangent;\n" \
  "#ifdef LDK_INSTANCED\n" \
  "layout(location = 4) in vec4 i_world_0;\n" \
  "layout(location = 5) in vec4 i_world_1;\n" \
  "layout(location = 6) in vec4 i_world_2;\n" \
  "layout(location = 7) in vec4 i_world_3;\n" \
  "layout(location = 9) in vec4 i_instance_color;\n" \
  "#endif\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_material_color;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform[8];\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_terrain_info;\n" \
  "  vec4 u_emission_color;\n" \
  "  vec4 u_surface_detail;\n" \
  "  vec4 u_reveal_material;\n" \
  "};\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_view;\n" \
  "  mat4 u_projection;\n" \
  "  vec4 u_camera_position;\n" \
  "  vec4 u_reveal_center_radius;\n" \
  "  vec4 u_reveal_options;\n" \
  "};\n" \
  "#ifndef LDK_INSTANCED\n" \
  "layout(std140) uniform LDK_UBO_1\n" \
  "{\n" \
  "  mat4 u_world;\n" \
  "  vec4 u_instance_color;\n" \
  "};\n" \
  "#endif\n" \
  "out vec2 v_uv;\n" \
  "out float v_blade_height;\n" \
  "out vec3 v_normal;\n" \
  "out vec3 v_world_position;\n" \
  "out vec4 v_color;\n" \
  "out vec4 v_instance_color;\n" \
  "void main()\n" \
  "{\n" \
  "#ifdef LDK_INSTANCED\n" \
  "  mat4 world = mat4(i_world_0, i_world_1, i_world_2, i_world_3);\n" \
  "#else\n" \
  "  mat4 world = u_world;\n" \
  "#endif\n" \
  "  vec3 vegetation_bend;\n" \
  "  float vegetation_height;\n" \
  "  vec3 position = ldk_vegetation_position(world, a_position, a_uv,\n" \
  "      a_tangent, u_vegetation, u_vegetation_interaction,\n" \
  "      u_terrain_info, u_camera_position.w, vegetation_bend, vegetation_height);\n" \
  "  v_uv = a_uv;\n" \
  "  v_blade_height = a_position.y;\n" \
  "  v_normal = ldk_vegetation_normal(world, a_normal, vegetation_bend,\n" \
  "      vegetation_height, abs(a_tangent.w));\n" \
  "  v_world_position = position;\n" \
  "  v_color = vec4(ldk_srgb_to_linear(a_color.rgb), a_color.a);\n" \
  "#ifdef LDK_INSTANCED\n" \
  "  v_instance_color = i_instance_color;\n" \
  "#else\n" \
  "  v_instance_color = u_instance_color;\n" \
  "#endif\n" \
  "  if (u_reveal_material.y > 0.5)\n" \
  "  {\n" \
  "    v_color = mix(v_instance_color, u_material_color, a_color.r);\n" \
  "    v_instance_color = vec4(1.0);\n" \
  "  }\n" \
  "  gl_Position = u_projection * u_view * vec4(position, 1.0);\n" \
  "}\n"

#define LDK_RHI_GL33_SHADOW_PASS_VERTEX_SHADER \
  "#version 330 core\n" LDK_GL33_TREE_WIND_GLSL \
  "layout(location = 0) in vec3 a_position;\n" \
  "layout(location = 2) in vec2 a_uv;\n" \
  "layout(location = 8) in vec4 a_tangent;\n" \
  "#ifdef LDK_INSTANCED\n" \
  "layout(location = 4) in vec4 i_world_0;\n" \
  "layout(location = 5) in vec4 i_world_1;\n" \
  "layout(location = 6) in vec4 i_world_2;\n" \
  "layout(location = 7) in vec4 i_world_3;\n" \
  "#endif\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_light_view_projection;\n" \
  "  vec4 u_animation;\n" \
  "};\n" \
  "#ifndef LDK_INSTANCED\n" \
  "layout(std140) uniform LDK_UBO_1 { mat4 u_world; };\n" \
  "#endif\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_cutout;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform;\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_decoration;\n" \
  "};\n" \
  "void main()\n" \
  "{\n" \
  "#ifdef LDK_INSTANCED\n" \
  "  mat4 world = mat4(i_world_0, i_world_1, i_world_2, i_world_3);\n" \
  "#else\n" \
  "  mat4 world = u_world;\n" \
  "#endif\n" \
  "  vec3 tree_axis;\n" \
  "  float tree_angle;\n" \
  "  vec3 position = ldk_tree_wind_position(world, a_position,\n" \
  "      u_vegetation, u_decoration, u_animation.x, tree_axis, tree_angle);\n" \
  "  gl_Position = u_light_view_projection * vec4(position, 1.0);\n" \
  "}\n"

#define LDK_RHI_GL33_SHADOW_PASS_VEGETATION_VERTEX_SHADER \
  "#version 330 core\n" \
  "#define LDK_VEGETATION_TEXTURE LDK_TEXTURE_4\n" \
  LDK_GL33_VEGETATION_GLSL \
  "layout(location = 0) in vec3 a_position;\n" \
  "layout(location = 2) in vec2 a_uv;\n" \
  "layout(location = 8) in vec4 a_tangent;\n" \
  "#ifdef LDK_INSTANCED\n" \
  "layout(location = 4) in vec4 i_world_0;\n" \
  "layout(location = 5) in vec4 i_world_1;\n" \
  "layout(location = 6) in vec4 i_world_2;\n" \
  "layout(location = 7) in vec4 i_world_3;\n" \
  "#endif\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_light_view_projection;\n" \
  "  vec4 u_animation;\n" \
  "};\n" \
  "#ifndef LDK_INSTANCED\n" \
  "layout(std140) uniform LDK_UBO_1 { mat4 u_world; };\n" \
  "#endif\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_cutout;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform;\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_decoration;\n" \
  "};\n" \
  "out float v_blade_height;\n" \
  "void main()\n" \
  "{\n" \
  "#ifdef LDK_INSTANCED\n" \
  "  mat4 world = mat4(i_world_0, i_world_1, i_world_2, i_world_3);\n" \
  "#else\n" \
  "  mat4 world = u_world;\n" \
  "#endif\n" \
  "  vec3 vegetation_bend;\n" \
  "  float vegetation_height;\n" \
  "  vec3 position = ldk_vegetation_position(world, a_position, a_uv,\n" \
  "      a_tangent, u_vegetation, u_vegetation_interaction,\n" \
  "      u_decoration, u_animation.x, vegetation_bend, vegetation_height);\n" \
  "  v_blade_height = a_position.y;\n" \
  "  gl_Position = u_light_view_projection * vec4(position, 1.0);\n" \
  "}\n"

#define LDK_GL33_VEGETATION_OPACITY_GLSL \
  "void ldk_vegetation_opacity(float root_opacity, float fade_range, float height)\n" \
  "{\n" \
  "  // Height is normalized, undeformed local mesh Y, not the wind UV.\n" \
  "  // Only the configured bottom portion participates in the fade.\n" \
  "  if (fade_range <= 0.0 || height >= fade_range || root_opacity >= 1.0) return;\n" \
  "  float coverage = mix(root_opacity, 1.0, smoothstep(0.0, fade_range, height));\n" \
  "  ivec2 cell = ivec2(gl_FragCoord.xy) % 4;\n" \
  "  float threshold = (LDK_RETRO_BAYER_4X4[cell.y * 4 + cell.x] + 0.5) / 16.0;\n" \
  "  if (coverage < threshold) discard;\n" \
  "}\n"

#define LDK_RHI_GL33_SHADOW_PASS_VEGETATION_DITHER_FRAGMENT_SHADER \
  "#version 330 core\n" \
  LDK_GL33_BAYER_4X4_GLSL \
  LDK_GL33_VEGETATION_OPACITY_GLSL \
  "in float v_blade_height;\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_cutout;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform;\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_decoration;\n" \
  "};\n" \
  "void main() { ldk_vegetation_opacity(u_cutout.z, u_cutout.w, v_blade_height); }\n"

#define LDK_RHI_GL33_SHADOW_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" \
  "void main() {}\n"

#define LDK_RHI_GL33_SHADOW_PASS_CUTOUT_VERTEX_SHADER \
  "#version 330 core\n" LDK_GL33_TREE_WIND_GLSL \
  "layout(location = 0) in vec3 a_position;\n" \
  "layout(location = 2) in vec2 a_uv;\n" \
  "layout(location = 8) in vec4 a_tangent;\n" \
  "#ifdef LDK_INSTANCED\n" \
  "layout(location = 4) in vec4 i_world_0;\n" \
  "layout(location = 5) in vec4 i_world_1;\n" \
  "layout(location = 6) in vec4 i_world_2;\n" \
  "layout(location = 7) in vec4 i_world_3;\n" \
  "layout(location = 10) in vec4 i_uv_rect;\n" \
  "#endif\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_light_view_projection;\n" \
  "  vec4 u_animation;\n" \
  "};\n" \
  "#ifndef LDK_INSTANCED\n" \
  "layout(std140) uniform LDK_UBO_1 { mat4 u_world; vec4 u_uv_rect; };\n" \
  "#endif\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_cutout;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform;\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_decoration;\n" \
  "};\n" \
  "out vec2 v_uv;\n" \
  "void main()\n" \
  "{\n" \
  "#ifdef LDK_INSTANCED\n" \
  "  mat4 world = mat4(i_world_0, i_world_1, i_world_2, i_world_3);\n" \
  "#else\n" \
  "  mat4 world = u_world;\n" \
  "#endif\n" \
  "  vec2 frame_uv = a_uv * u_uv_transform.xy + u_uv_transform.zw;\n" \
  "#ifdef LDK_INSTANCED\n" \
  "  v_uv = mix(i_uv_rect.xy, i_uv_rect.zw, frame_uv);\n" \
  "#else\n" \
  "  v_uv = mix(u_uv_rect.xy, u_uv_rect.zw, frame_uv);\n" \
  "#endif\n" \
  "  vec3 tree_axis;\n" \
  "  float tree_angle;\n" \
  "  vec3 position = ldk_tree_wind_position(world, a_position,\n" \
  "      u_vegetation, u_decoration, u_animation.x, tree_axis, tree_angle);\n" \
  "  gl_Position = u_light_view_projection * vec4(position, 1.0);\n" \
  "}\n"

#define LDK_RHI_GL33_SHADOW_PASS_CUTOUT_FRAGMENT_SHADER \
  "#version 330 core\n" \
  "in vec2 v_uv;\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_cutout;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform;\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_decoration;\n" \
  "};\n" \
  "uniform sampler2D LDK_TEXTURE_3;\n" \
  "void main()\n" \
  "{\n" \
  "  float alpha = texture(LDK_TEXTURE_3, v_uv).a * u_cutout.x;\n" \
  "  if (alpha < u_cutout.y)\n" \
  "    discard;\n" \
  "}\n"

#define LDK_GL33_FOG_FACTOR_GLSL "float ldk_fog_factor(vec3 world_position, vec3 camera_position,\n"\
"    vec4 fog_params)\n"\
"{\n"\
"  float distance = max(length(world_position - camera_position) -\n"\
"      fog_params.x, 0.0);\n"\
"  return 1.0 - exp(-fog_params.y * distance);\n"\
"}\n"

#define LDK_GL33_FOG_GLSL "in vec3 v_world_position;\n"\
"layout(std140) uniform LDK_UBO_0\n"\
"{\n"\
"  mat4 u_view;\n"\
"  mat4 u_projection;\n"\
"  vec4 u_camera_position;\n"\
"  vec4 u_reveal_center_radius;\n"\
"  vec4 u_reveal_options;\n"\
"};\n"\
"struct LDKLight\n"\
"{\n"\
"  vec4 position_type;\n"\
"  vec4 direction_range;\n"\
"  vec4 color_intensity;\n"\
"  vec4 cone;\n"\
"};\n"\
"layout(std140) uniform LDK_UBO_4\n"\
"{\n"\
"  ivec4 u_light_count;\n"\
"  vec4 u_ambient_sky;\n"\
"  vec4 u_ambient_ground;\n"\
"  LDKLight u_lights[16];\n"\
"  mat4 u_shadow_view_projection;\n"\
"  vec4 u_shadow_params;\n"\
"  vec4 u_fog_color;\n"\
"  vec4 u_fog_params;\n"\
"  vec4 u_environment_params;\n"\
"};\n"

#define LDK_GL33_FOG_APPLY_GLSL "vec3 ldk_apply_fog(vec3 color)\n"\
"{\n"\
"  float amount = ldk_fog_factor(\n"\
"      v_world_position, u_camera_position.xyz, u_fog_params);\n"\
"  return mix(color, u_fog_color.rgb, amount);\n"\
"}\n"\
"vec3 ldk_apply_fog_emission(vec3 lighting, vec3 emission, float resistance)\n"\
"{\n"\
"  float amount = ldk_fog_factor(\n"\
"      v_world_position, u_camera_position.xyz, u_fog_params);\n"\
"  return mix(lighting + emission, u_fog_color.rgb, amount) +\n"\
"      emission * (amount * resistance);\n"\
"}\n"

#define LDK_GL33_MESH_FOG_GLSL \
  LDK_GL33_FOG_GLSL LDK_GL33_FOG_FACTOR_GLSL LDK_GL33_FOG_APPLY_GLSL

#define LDK_GL33_LIGHTING_GLSL LDK_GL33_MESH_FOG_GLSL \
  "uniform sampler2D LDK_TEXTURE_5;\n"                                         \
  "uniform samplerCube LDK_TEXTURE_14;\n" \
  "float ldk_shadow_visibility(vec3 n, vec3 to_light)\n"                       \
  "{\n"                                                                        \
  "  vec4 clip = u_shadow_view_projection * vec4(v_world_position, 1.0);\n"    \
  "  vec3 p = clip.xyz / clip.w * 0.5 + 0.5;\n"                               \
  "  if (any(lessThan(p, vec3(0.0))) || any(greaterThan(p, vec3(1.0))))\n"     \
  "    return 1.0;\n"                                                          \
  "  float bias = max(u_shadow_params.x,\n"                                    \
  "      u_shadow_params.y * (1.0 - max(dot(n, to_light), 0.0)));\n"           \
  "  float receiver_depth = p.z - bias;\n"                                     \
  "  vec2 texel_size = 1.0 / vec2(textureSize(LDK_TEXTURE_5, 0));\n"           \
  "  float visibility = 0.0;\n"                                                \
  "  for (int y = -1; y <= 1; ++y)\n"                                         \
  "  {\n"                                                                      \
  "    for (int x = -1; x <= 1; ++x)\n"                                       \
  "    {\n"                                                                    \
  "      vec2 offset = vec2(float(x), float(y)) * texel_size;\n"                \
  "      float depth = texture(LDK_TEXTURE_5, p.xy + offset).r;\n"              \
  "      visibility += receiver_depth <= depth ? 1.0 : 0.0;\n"                 \
  "    }\n"                                                                    \
  "  }\n"                                                                      \
  "  return visibility / 9.0;\n"                                               \
  "}\n"                                                                        \
  "void ldk_lighting(vec3 normal, float specular_strength,\n"                    \
  "    float shininess, vec3 albedo, float metallic, float ao,\n" \
  "    out vec3 diffuse, out vec3 specular)\n" \
  "{\n"                                                                        \
  "  vec3 n = normal / max(length(normal), 1e-6);\n"                           \
  "  vec3 view_delta = u_camera_position.xyz - v_world_position;\n"             \
  "  vec3 view_direction = view_delta / max(length(view_delta), 1e-6);\n"        \
  "  // Preserve the serialized shininess and the inspector's roughness mapping.\n"\
  "  float roughness = clamp(sqrt(2.0 / (max(shininess, 1.0) + 2.0)),\n"       \
  "      0.045, 1.0);\n"                                                       \
  "  float alpha = roughness * roughness;\n"                                   \
  "  float alpha_sq = alpha * alpha;\n"                                        \
  "  float ndotv = clamp(dot(n, view_direction), 0.0, 1.0);\n"                 \
  "  float sky_weight = clamp(n.y * 0.5 + 0.5, 0.0, 1.0);\n"                 \
  "  vec3 ambient_color = mix(u_ambient_ground.rgb,\n"                         \
  "      u_ambient_sky.rgb, sky_weight);\n"                                     \
  "  diffuse = ambient_color * u_ambient_sky.a * ao * (1.0 - metallic);\n" \
  "  specular = vec3(0.0);\n"                                                  \
  "  if (u_environment_params.x > 0.0 && ndotv > 0.0 &&\n" \
  "      (specular_strength > 0.0 || metallic > 0.0))\n" \
  "  {\n" \
  "    vec3 reflected = reflect(-view_direction, n);\n" \
  "    vec3 dielectric_f0 = vec3(0.04);\n" \
  "    vec3 metal_f0 = clamp(albedo, 0.0, 1.0);\n" \
  "    float grazing = pow(1.0 - ndotv, 5.0);\n" \
  "    vec3 dielectric_f = mix(dielectric_f0,\n" \
  "        max(vec3(1.0 - roughness), dielectric_f0), grazing);\n" \
  "    vec3 metal_f = mix(metal_f0,\n" \
  "        max(vec3(1.0 - roughness), metal_f0), grazing);\n" \
  "    vec3 reflectance = mix(dielectric_f * specular_strength, metal_f, metallic);\n" \
  "    vec3 radiance = textureLod(LDK_TEXTURE_14, reflected,\n" \
  "        roughness * u_environment_params.y).rgb;\n" \
  "    specular += radiance * reflectance * u_environment_params.x * ao;\n" \
  "  }\n" \
  "  for (int i = 0; i < min(u_light_count.x, 16); ++i)\n"                     \
  "  {\n"                                                                      \
  "    LDKLight light = u_lights[i];\n"                                        \
  "    int type = int(light.position_type.w);\n"                               \
  "    vec3 to_light;\n"                                                       \
  "    float attenuation = 1.0;\n"                                             \
  "    if (type == 2)\n"                                                       \
  "    {\n"                                                                    \
  "      to_light = -light.direction_range.xyz;\n"                             \
  "    }\n"                                                                    \
  "    else\n"                                                                 \
  "    {\n"                                                                    \
  "      vec3 delta = light.position_type.xyz - v_world_position;\n"           \
  "      float distance_to_light = length(delta);\n"                           \
  "      to_light = delta / max(distance_to_light, 1e-6);\n"                   \
  "      float distance_sq = dot(delta, delta);\n"                            \
  "      float ratio = distance_to_light / light.direction_range.w;\n"        \
  "      float cutoff = clamp(1.0 - pow(ratio, 4.0), 0.0, 1.0);\n"              \
  "      attenuation = cutoff * cutoff / max(distance_sq, 0.01);\n"          \
  "      if (type == 1)\n"                                                     \
  "      {\n"                                                                  \
  "        float cosine = dot(-to_light, light.direction_range.xyz);\n"        \
  "        float width = light.cone.x - light.cone.y;\n"                       \
  "        attenuation *= width > 1e-6\n"                                      \
  "            ? smoothstep(light.cone.y, light.cone.x, cosine)\n"             \
  "            : step(light.cone.y, cosine);\n"                                \
  "      }\n"                                                                  \
  "    }\n"                                                                    \
  "    if (i == u_light_count.y)\n"                                            \
  "      attenuation *= ldk_shadow_visibility(n, to_light);\n"                 \
  "    float ndotl = max(dot(n, to_light), 0.0);\n"                           \
  "    vec3 energy = light.color_intensity.rgb * light.color_intensity.a\n"    \
  "        * attenuation;\n"                                                    \
  "    vec3 diffuse_weight = vec3(1.0 - metallic);\n" \
  "    if (ndotl > 0.0 && ndotv > 0.0 && (specular_strength > 0.0 || metallic > 0.0))\n" \
  "    {\n"                                                                    \
  "      vec3 half_vector = to_light + view_direction;\n"                      \
  "      float half_len_sq = dot(half_vector, half_vector);\n"                 \
  "      if (half_len_sq > 1e-8)\n"                                            \
  "      {\n"                                                                  \
  "        vec3 h = half_vector * inversesqrt(half_len_sq);\n"                 \
  "        float ndoth = clamp(dot(n, h), 0.0, 1.0);\n"                        \
  "        float vdot_h = clamp(dot(view_direction, h), 0.0, 1.0);\n"          \
  "        // GGX / Trowbridge-Reitz normal distribution.\n"                   \
  "        float ndoth_sq = ndoth * ndoth;\n"                                  \
  "        float d = (1.0 - ndoth_sq) + ndoth_sq * alpha_sq;\n"                \
  "        float distribution = alpha_sq / (3.14159265 * d * d);\n"            \
  "        // Height-correlated Smith visibility: G / (4 * NoL * NoV).\n"      \
  "        float gv = ndotl * sqrt(ndotv * ndotv * (1.0 - alpha_sq) + alpha_sq);\n"\
  "        float gl = ndotv * sqrt(ndotl * ndotl * (1.0 - alpha_sq) + alpha_sq);\n"\
  "        float visibility = 0.5 / max(gv + gl, 1e-6);\n"                     \
  "        float fresnel = 0.04 + 0.96 * pow(1.0 - vdot_h, 5.0);\n"            \
  "        vec3 metal_fresnel = mix(clamp(albedo, 0.0, 1.0), vec3(1.0),\n" \
  "            pow(1.0 - vdot_h, 5.0));\n" \
  "        vec3 reflectance = mix(vec3(fresnel * specular_strength),\n" \
  "            metal_fresnel, metallic);\n" \
  "        diffuse_weight = (1.0 - clamp(reflectance, 0.0, 1.0)) * (1.0 - metallic);\n" \
  "        // Match the existing Lambert convention (diffuse omits 1 / PI).\n" \
  "        specular += energy * ndotl * (3.14159265 * distribution\n"          \
  "            * visibility * reflectance);\n"                                 \
  "      }\n"                                                                  \
  "    }\n"                                                                    \
  "    diffuse += energy * ndotl * diffuse_weight;\n"                          \
  "  }\n"                                                                      \
  "}\n"

#define LDK_GL33_SURFACE_GLSL                                                  \
  "in vec3 v_normal;\n"                                                        \
  "in vec4 v_tangent;\n"                                                       \
  "in vec2 v_uv;\n"                                                            \
  "uniform sampler2D LDK_TEXTURE_6;\n"                                         \
  "uniform sampler2D LDK_TEXTURE_7;\n" \
  "uniform sampler2D LDK_TEXTURE_9;\n" \
  "vec3 ldk_surface_normal(vec2 uv, float strength)\n"                                                \
  "{\n"                                                                        \
  "  vec3 n = v_normal / max(length(v_normal), 1e-6);\n"                       \
  "  if (abs(v_tangent.w) < 0.5)\n"                                            \
  "    return n;\n"                                                            \
  "  vec3 t = v_tangent.xyz - n * dot(n, v_tangent.xyz);\n"                    \
  "  float tangent_length = length(t);\n"                                      \
  "  if (tangent_length <= 1e-6)\n"                                            \
  "    return n;\n"                                                            \
  "  t /= tangent_length;\n"                                                   \
  "  vec3 b = cross(n, t) * v_tangent.w;\n"                                    \
  "  vec3 map_normal = texture(LDK_TEXTURE_6, uv).xyz * 2.0 - 1.0;\n"        \
  "  map_normal.xy *= strength;\n" \
  "  return normalize(mat3(t, b, n) * map_normal);\n"                          \
  "}\n"                                                                        \
  "float ldk_surface_specular(float strength, vec2 uv)\n"                               \
  "{\n"                                                                        \
  "  return strength * texture(LDK_TEXTURE_7, uv).r;\n"                      \
  "}\n"

#define LDK_GL33_BAYER_4X4_GLSL \
  "const float LDK_RETRO_BAYER_4X4[16] = float[16](\n" \
  "    0.0, 8.0, 2.0, 10.0,\n" \
  "    12.0, 4.0, 14.0, 6.0,\n" \
  "    3.0, 11.0, 1.0, 9.0,\n" \
  "    15.0, 7.0, 13.0, 5.0);\n"

#define LDK_GL33_OCCLUSION_REVEAL_GLSL \
  LDK_GL33_BAYER_4X4_GLSL \
  "// Test in the plane through the reveal center, perpendicular to the view axis.\n" \
  "void ldk_occlusion_reveal(float enabled)\n" \
  "{\n" \
  "  float radius = u_reveal_center_radius.w;\n" \
  "  if (enabled < 0.5 || radius <= 0.0) return;\n" \
  "  vec3 center = u_reveal_center_radius.xyz;\n" \
  "  vec3 fragment = (u_view * vec4(v_world_position, 1.0)).xyz;\n" \
  "  // Only reveal fragments in front of the reveal volume (RH view: -Z forward).\n" \
  "  if (center.z >= 0.0 || fragment.z <= center.z + radius) return;\n" \
  "  float center_w = (u_projection * vec4(center, 1.0)).w;\n" \
  "  float fragment_w = (u_projection * vec4(fragment, 1.0)).w;\n" \
  "  if (center_w <= 0.0 || fragment_w <= 0.0) return;\n" \
  "  // Project along the camera ray onto the center plane (ortho: ratio = 1).\n" \
  "  vec2 projected = fragment.xy * (center_w / fragment_w);\n" \
  "  float d = length(projected - center.xy);\n" \
  "  if (d <= radius) discard;\n" \
  "  float feather = u_reveal_options.x;\n" \
  "  if (feather <= 0.0 || d >= radius + feather) return;\n" \
  "  float coverage = 1.0 - smoothstep(radius, radius + feather, d);\n" \
  "  ivec2 cell = ivec2(mod(floor(gl_FragCoord.xy), 4.0));\n" \
  "  float threshold = (LDK_RETRO_BAYER_4X4[cell.y * 4 + cell.x] + 0.5) / 16.0;\n" \
  "  if (coverage > threshold) discard;\n" \
  "}\n"

#define LDK_RHI_GL33_MESH_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" LDK_GL33_SURFACE_GLSL LDK_GL33_LIGHTING_GLSL \
  "in vec4 v_color;\n" \
  "in vec4 v_instance_color;\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_material_color;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform[8];\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_terrain_info;\n" \
  "  vec4 u_emission_color;\n" \
  "  vec4 u_surface_detail;\n" \
  "  vec4 u_reveal_material;\n" \
  "};\n" \
  "out vec4 out_color;\n" \
  LDK_GL33_OCCLUSION_REVEAL_GLSL \
  "void main()\n" \
  "{\n" \
  "  ldk_occlusion_reveal(u_reveal_material.x);\n" \
  "  vec3 diffuse;\n" \
  "  vec3 specular;\n" \
  "  vec3 normal = ldk_surface_normal(v_uv * u_uv_transform[1].xy + u_uv_transform[1].zw, u_surface_detail.x);\n" \
  "  float specular_strength = ldk_surface_specular(u_surface.x, v_uv * u_uv_transform[2].xy + u_uv_transform[2].zw);\n" \
  "  vec4 color = v_color * u_material_color * v_instance_color;\n" \
  "  float ao = 1.0;\n" \
  "  if (u_surface_detail.z > 0.0)\n" \
  "    ao = mix(1.0, texture(LDK_TEXTURE_9, v_uv * u_uv_transform[3].xy + u_uv_transform[3].zw).r, u_surface_detail.z);\n" \
  "  ldk_lighting(normal, specular_strength, u_surface.y, color.rgb,\n" \
  "      u_surface_detail.y, ao, diffuse, specular);\n" \
  "  vec3 emission = mix(color.rgb, u_emission_color.rgb, u_emission_color.a) * u_surface.z;\n" \
  "  out_color = vec4(ldk_apply_fog_emission(color.rgb * diffuse + specular,\n" \
  "      emission, u_surface_detail.w), color.a);\n" \
  "}\n"

#define LDK_RHI_GL33_TERRAIN_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" LDK_GL33_LIGHTING_GLSL \
  "in vec3 v_normal;\n" \
  "in vec2 v_uv;\n" \
  "in vec4 v_color;\n" \
  "in vec4 v_instance_color;\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_material_color;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform[8];\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_terrain_info;\n" \
  "  vec4 u_emission_color;\n" \
  "  vec4 u_surface_detail;\n" \
  "  vec4 u_reveal_material;\n" \
  "  vec4 u_terrain_range[8];\n" \
  "  vec4 u_terrain_color[8];\n" \
  "  vec4 u_terrain_atlas_rect[8];\n" \
  "  vec4 u_terrain_uv_scale[8];\n" \
  "};\n" \
  "uniform sampler2D LDK_TEXTURE_3;\n" \
  "uniform sampler2D LDK_TEXTURE_12;\n" \
  "uniform sampler2D LDK_TEXTURE_13;\n" \
  "out vec4 out_color;\n" \
  "vec4 ldk_terrain_atlas_sample(int index, vec2 uv)\n" \
  "{\n" \
  "  vec4 rect = u_terrain_atlas_rect[index];\n" \
  "  vec2 atlas_uv = mix(rect.xy, rect.zw, fract(uv));\n" \
  "  return texture(LDK_TEXTURE_3, atlas_uv);\n" \
  "}\n" \
  "vec4 ldk_terrain_surface(int index, vec3 normal)\n" \
  "{\n" \
  "  vec2 scale = u_terrain_uv_scale[index].xy;\n" \
  "  vec2 planar_uv = (v_uv * u_uv_transform[0].xy + u_uv_transform[0].zw) * scale;\n" \
  "  vec4 atlas;\n" \
  "  if (u_terrain_range[index].w > 0.5)\n" \
  "  {\n" \
  "    /* Triplanar mapping prevents texture stretching on near-vertical cliffs. */\n" \
  "    vec3 weight = pow(abs(normal), vec3(4.0));\n" \
  "    weight /= max(weight.x + weight.y + weight.z, 1e-5);\n" \
  "    vec3 world = v_world_position * u_uv_transform[0].xxx + u_uv_transform[0].zzz;\n" \
  "    vec4 on_x = ldk_terrain_atlas_sample(index, world.zy * scale);\n" \
  "    vec4 on_y = ldk_terrain_atlas_sample(index, world.xz * scale);\n" \
  "    vec4 on_z = ldk_terrain_atlas_sample(index, world.xy * scale);\n" \
  "    atlas = on_x * weight.x + on_y * weight.y + on_z * weight.z;\n" \
  "  }\n" \
  "  else\n" \
  "  {\n" \
  "    atlas = ldk_terrain_atlas_sample(index, planar_uv);\n" \
  "  }\n" \
  "  float weight = clamp(u_terrain_range[index].z, 0.0, 1.0);\n" \
  "  return u_terrain_color[index] * mix(vec4(1.0), atlas, weight);\n" \
  "}\n" \
  "void main()\n" \
  "{\n" \
  "  int count = clamp(int(u_terrain_info.x + 0.5), 1, 8);\n" \
  "  vec3 normal = normalize(v_normal);\n" \
  "  vec4 color = ldk_terrain_surface(0, normal);\n" \
  "  float height = v_world_position.y;\n" \
  "  for (int i = 1; i < 8; ++i)\n" \
  "  {\n" \
  "    if (i >= count) break;\n" \
  "    if (u_terrain_range[i].w > 0.5) continue;\n" \
  "    float threshold = u_terrain_range[i].x;\n" \
  "    float width = u_terrain_range[i].y;\n" \
  "    float t = width > 0.000001\n" \
  "        ? smoothstep(threshold - width, threshold, height)\n" \
  "        : step(threshold, height);\n" \
  "    color = mix(color, ldk_terrain_surface(i, normal), t);\n" \
  "  }\n" \
  "  float slope_degrees = degrees(acos(clamp(normal.y, 0.0, 1.0)));\n" \
  "  for (int i = 1; i < 8; ++i)\n" \
  "  {\n" \
  "    if (i >= count) break;\n" \
  "    if (u_terrain_range[i].w < 0.5) continue;\n" \
  "    float threshold = u_terrain_uv_scale[i].z;\n" \
  "    float width = u_terrain_uv_scale[i].w;\n" \
  "    float t = width > 0.000001\n" \
  "        ? smoothstep(threshold - width, threshold, slope_degrees)\n" \
  "        : step(threshold, slope_degrees);\n" \
  "    if (t > 0.0)\n" \
  "      color = mix(color, ldk_terrain_surface(i, normal), t);\n" \
  "  }\n" \
  "  if (u_terrain_info.y > 0.5)\n" \
  "  {\n" \
  "    vec2 paint_uv = (v_uv - u_uv_transform[7].xy) * u_uv_transform[7].zw;\n" \
  "    vec4 low = texture(LDK_TEXTURE_12, paint_uv);\n" \
  "    vec4 high = texture(LDK_TEXTURE_13, paint_uv);\n" \
  "    float weights[8] = float[8](low.r, low.g, low.b, low.a,\n" \
  "        high.r, high.g, high.b, high.a);\n" \
  "    float total = 0.0;\n" \
  "    vec4 painted = vec4(0.0);\n" \
  "    for (int i = 0; i < 8; ++i)\n" \
  "    {\n" \
  "      if (i >= count) break;\n" \
  "      total += weights[i];\n" \
  "      if (weights[i] > 0.0)\n" \
  "        painted += weights[i] * ldk_terrain_surface(i, normal);\n" \
  "    }\n" \
  "    /* Preserve the exact procedural result in untouched regions. */\n" \
  "    if (total > 0.0)\n" \
  "      color = mix(color, painted / total, clamp(total, 0.0, 1.0));\n" \
  "  }\n" \
  "  color *= u_material_color * v_instance_color;\n" \
  "  color.rgb *= mix(vec3(1.0), 2.0 * v_color.rgb, v_color.a);\n" \
  "  vec3 diffuse;\n" \
  "  vec3 specular;\n" \
  "  float ao = 1.0;\n" \
  "  ldk_lighting(normal, u_surface.x, u_surface.y, color.rgb,\n" \
  "      u_surface_detail.y, ao, diffuse, specular);\n" \
  "  vec3 emission = mix(color.rgb, u_emission_color.rgb, u_emission_color.a) * u_surface.z;\n" \
  "  out_color = vec4(ldk_apply_fog_emission(color.rgb * diffuse + specular,\n" \
  "      emission, u_surface_detail.w), color.a);\n" \
  "}\n"

#define LDK_RHI_GL33_VEGETATION_PASS_FRAGMENT_SHADER_BODY \
  LDK_GL33_LIGHTING_GLSL \
  "in vec3 v_normal;\n" \
  "in vec2 v_uv;\n" \
  "#ifdef LDK_VEGETATION_DITHER\n" \
  "in float v_blade_height;\n" \
  "#endif\n" \
  "in vec4 v_color;\n" \
  "in vec4 v_instance_color;\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_material_color;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform[8];\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_terrain_info;\n" \
  "  vec4 u_emission_color;\n" \
  "  vec4 u_surface_detail;\n" \
  "  vec4 u_reveal_material;\n" \
  "};\n" \
  "uniform sampler2D LDK_TEXTURE_3;\n" \
  "out vec4 out_color;\n" \
  LDK_GL33_OCCLUSION_REVEAL_GLSL \
  "#ifdef LDK_VEGETATION_DITHER\n" \
  LDK_GL33_VEGETATION_OPACITY_GLSL \
  "#endif\n" \
  "void main()\n" \
  "{\n" \
  "  ldk_occlusion_reveal(u_reveal_material.x);\n" \
  "#ifdef LDK_VEGETATION_DITHER\n" \
  "  ldk_vegetation_opacity(u_reveal_material.z, u_reveal_material.w, v_blade_height);\n" \
  "#endif\n" \
  "  vec3 normal = v_normal / max(length(v_normal), 1e-6);\n" \
  "  if (!gl_FrontFacing)\n" \
  "    normal = -normal;\n" \
  "  vec3 diffuse;\n" \
  "  vec3 specular;\n" \
  "  vec4 tint = u_reveal_material.y > 0.5 ? vec4(1.0) : u_material_color;\n" \
  "  vec4 color = v_color * tint * v_instance_color;\n" \
  "  if (u_terrain_info.w > 0.5)\n" \
  "  {\n" \
  "    color *= texture(LDK_TEXTURE_3, v_uv);\n" \
  "    if (color.a < u_surface.w) discard;\n" \
  "  }\n" \
  "  float ao = 1.0;\n" \
  "  ldk_lighting(normal, u_surface.x, u_surface.y, color.rgb,\n" \
  "      u_surface_detail.y, ao, diffuse, specular);\n" \
  "  vec3 emission = mix(color.rgb, u_emission_color.rgb, u_emission_color.a) * u_surface.z;\n" \
  "  out_color = vec4(ldk_apply_fog_emission(color.rgb * diffuse + specular,\n" \
  "      emission, u_surface_detail.w), color.a);\n" \
  "}\n"

#define LDK_RHI_GL33_VEGETATION_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" LDK_RHI_GL33_VEGETATION_PASS_FRAGMENT_SHADER_BODY

#define LDK_RHI_GL33_VEGETATION_PASS_FRAGMENT_SHADER_DITHER \
  "#version 330 core\n#define LDK_VEGETATION_DITHER\n" LDK_RHI_GL33_VEGETATION_PASS_FRAGMENT_SHADER_BODY

#define LDK_RHI_GL33_VEGETATION_PASS_UNLIT_FRAGMENT_SHADER_BODY \
  LDK_GL33_LIGHTING_GLSL \
  "in vec2 v_uv;\n" \
  "#ifdef LDK_VEGETATION_DITHER\n" \
  "in float v_blade_height;\n" \
  "#endif\n" \
  "in vec4 v_color;\n" \
  "in vec4 v_instance_color;\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_material_color;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform[8];\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_terrain_info;\n" \
  "  vec4 u_emission_color;\n" \
  "  vec4 u_surface_detail;\n" \
  "  vec4 u_reveal_material;\n" \
  "};\n" \
  "uniform sampler2D LDK_TEXTURE_3;\n" \
  "out vec4 out_color;\n" \
  LDK_GL33_OCCLUSION_REVEAL_GLSL \
  "#ifdef LDK_VEGETATION_DITHER\n" \
  LDK_GL33_VEGETATION_OPACITY_GLSL \
  "#endif\n" \
  "void main()\n" \
  "{\n" \
  "  ldk_occlusion_reveal(u_reveal_material.x);\n" \
  "#ifdef LDK_VEGETATION_DITHER\n" \
  "  ldk_vegetation_opacity(u_reveal_material.z, u_reveal_material.w, v_blade_height);\n" \
  "#endif\n" \
  "  vec4 tint = u_reveal_material.y > 0.5 ? vec4(1.0) : u_material_color;\n" \
  "  vec4 color = v_color * tint * v_instance_color;\n" \
  "  if (u_terrain_info.w > 0.5)\n" \
  "  {\n" \
  "    color *= texture(LDK_TEXTURE_3, v_uv);\n" \
  "    if (color.a < u_surface.w) discard;\n" \
  "  }\n" \
  "  float shadow = 1.0;\n" \
  "  int shadow_index = u_light_count.y;\n" \
  "  if (shadow_index >= 0 && shadow_index < min(u_light_count.x, 16))\n" \
  "  {\n" \
  "    LDKLight light = u_lights[shadow_index];\n" \
  "    vec3 to_light;\n" \
  "    if (int(light.position_type.w) == 2)\n" \
  "      to_light = normalize(-light.direction_range.xyz);\n" \
  "    else\n" \
  "      to_light = normalize(light.position_type.xyz - v_world_position);\n" \
  "    shadow = ldk_shadow_visibility(vec3(0.0, 1.0, 0.0), to_light);\n" \
  "  }\n" \
  "  out_color = vec4(ldk_apply_fog(color.rgb * shadow), color.a);\n" \
  "}\n"

#define LDK_RHI_GL33_VEGETATION_PASS_UNLIT_FRAGMENT_SHADER \
  "#version 330 core\n" LDK_RHI_GL33_VEGETATION_PASS_UNLIT_FRAGMENT_SHADER_BODY

#define LDK_RHI_GL33_VEGETATION_PASS_UNLIT_FRAGMENT_SHADER_DITHER \
  "#version 330 core\n#define LDK_VEGETATION_DITHER\n" LDK_RHI_GL33_VEGETATION_PASS_UNLIT_FRAGMENT_SHADER_BODY

#define LDK_RHI_GL33_MESH_PASS_UNLIT_FRAGMENT_SHADER \
  "#version 330 core\n" LDK_GL33_MESH_FOG_GLSL \
  "in vec4 v_color;\n" \
  "in vec4 v_instance_color;\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_material_color;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform[8];\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_terrain_info;\n" \
  "  vec4 u_emission_color;\n" \
  "  vec4 u_surface_detail;\n" \
  "  vec4 u_reveal_material;\n" \
  "};\n" \
  "out vec4 out_color;\n" \
  LDK_GL33_OCCLUSION_REVEAL_GLSL \
  "void main()\n" \
  "{\n" \
  "  ldk_occlusion_reveal(u_reveal_material.x);\n" \
  "  out_color = v_color * u_material_color * v_instance_color;\n" \
  "  out_color.rgb = ldk_apply_fog(out_color.rgb);\n" \
  "}\n"

#define LDK_RHI_GL33_MESH_PASS_SOLID_UNLIT_FRAGMENT_SHADER \
  "#version 330 core\n" LDK_GL33_MESH_FOG_GLSL \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_material_color;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform[8];\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_terrain_info;\n" \
  "  vec4 u_emission_color;\n" \
  "  vec4 u_surface_detail;\n" \
  "  vec4 u_reveal_material;\n" \
  "};\n" \
  "out vec4 out_color;\n" \
  "void main()\n" \
  "{\n" \
  "  out_color = vec4(ldk_apply_fog(u_material_color.rgb),\n" \
  "      u_material_color.a);\n" \
  "}\n"

#define LDK_RHI_GL33_MESH_PASS_TEXTURED_FRAGMENT_SHADER \
  "#version 330 core\n" LDK_GL33_SURFACE_GLSL LDK_GL33_LIGHTING_GLSL \
  "in vec4 v_instance_color;\n" \
  "in vec4 v_atlas_rect;\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_material_color;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform[8];\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_terrain_info;\n" \
  "  vec4 u_emission_color;\n" \
  "  vec4 u_surface_detail;\n" \
  "  vec4 u_reveal_material;\n" \
  "};\n" \
  "uniform sampler2D LDK_TEXTURE_3;\n" \
  "out vec4 out_color;\n" \
  LDK_GL33_OCCLUSION_REVEAL_GLSL \
  "void main()\n" \
  "{\n" \
  "  ldk_occlusion_reveal(u_reveal_material.x);\n" \
  "  vec3 diffuse;\n" \
  "  vec3 specular;\n" \
  "  vec3 normal = ldk_surface_normal(v_uv * u_uv_transform[1].xy + u_uv_transform[1].zw, u_surface_detail.x);\n" \
  "  float specular_strength = ldk_surface_specular(u_surface.x, v_uv * u_uv_transform[2].xy + u_uv_transform[2].zw);\n" \
  "  vec4 color = texture(LDK_TEXTURE_3, mix(v_atlas_rect.xy, v_atlas_rect.zw, v_uv * u_uv_transform[0].xy + u_uv_transform[0].zw)) * u_material_color *\n" \
  "      v_instance_color;\n" \
  "  float ao = 1.0;\n" \
  "  if (u_surface_detail.z > 0.0)\n" \
  "    ao = mix(1.0, texture(LDK_TEXTURE_9, v_uv * u_uv_transform[3].xy + u_uv_transform[3].zw).r, u_surface_detail.z);\n" \
  "  ldk_lighting(normal, specular_strength, u_surface.y, color.rgb,\n" \
  "      u_surface_detail.y, ao, diffuse, specular);\n" \
  "  vec3 emission = mix(color.rgb, u_emission_color.rgb, u_emission_color.a) * u_surface.z;\n" \
  "  out_color = vec4(ldk_apply_fog_emission(color.rgb * diffuse + specular,\n" \
  "      emission, u_surface_detail.w), color.a);\n" \
  "}\n"

#define LDK_RHI_GL33_MESH_PASS_TEXTURED_UNLIT_FRAGMENT_SHADER \
  "#version 330 core\n" LDK_GL33_MESH_FOG_GLSL \
  "in vec2 v_uv;\n" \
  "in vec4 v_instance_color;\n" \
  "in vec4 v_atlas_rect;\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_material_color;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform[8];\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_terrain_info;\n" \
  "  vec4 u_emission_color;\n" \
  "  vec4 u_surface_detail;\n" \
  "  vec4 u_reveal_material;\n" \
  "};\n" \
  "uniform sampler2D LDK_TEXTURE_3;\n" \
  "out vec4 out_color;\n" \
  LDK_GL33_OCCLUSION_REVEAL_GLSL \
  "void main()\n" \
  "{\n" \
  "  ldk_occlusion_reveal(u_reveal_material.x);\n" \
  "  out_color = texture(LDK_TEXTURE_3, mix(v_atlas_rect.xy, v_atlas_rect.zw, v_uv * u_uv_transform[0].xy + u_uv_transform[0].zw)) * u_material_color *\n" \
  "      v_instance_color;\n" \
  "  out_color.rgb = ldk_apply_fog(out_color.rgb);\n" \
  "}\n"

#define LDK_RHI_GL33_MESH_PASS_TEXTURED_CUTOUT_FRAGMENT_SHADER \
  "#version 330 core\n" LDK_GL33_SURFACE_GLSL LDK_GL33_LIGHTING_GLSL \
  "in vec4 v_instance_color;\n" \
  "in vec4 v_atlas_rect;\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_material_color;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform[8];\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_terrain_info;\n" \
  "  vec4 u_emission_color;\n" \
  "  vec4 u_surface_detail;\n" \
  "  vec4 u_reveal_material;\n" \
  "};\n" \
  "uniform sampler2D LDK_TEXTURE_3;\n" \
  "out vec4 out_color;\n" \
  LDK_GL33_OCCLUSION_REVEAL_GLSL \
  "void main()\n" \
  "{\n" \
  "  ldk_occlusion_reveal(u_reveal_material.x);\n" \
  "  vec4 color = texture(LDK_TEXTURE_3, mix(v_atlas_rect.xy, v_atlas_rect.zw, v_uv * u_uv_transform[0].xy + u_uv_transform[0].zw)) * u_material_color *\n" \
  "      v_instance_color;\n" \
  "  if (color.a < u_surface.w)\n" \
  "    discard;\n" \
  "  vec3 diffuse;\n" \
  "  vec3 specular;\n" \
  "  vec3 normal = ldk_surface_normal(v_uv * u_uv_transform[1].xy + u_uv_transform[1].zw, u_surface_detail.x);\n" \
  "  float specular_strength = ldk_surface_specular(u_surface.x, v_uv * u_uv_transform[2].xy + u_uv_transform[2].zw);\n" \
  "  float ao = 1.0;\n" \
  "  if (u_surface_detail.z > 0.0)\n" \
  "    ao = mix(1.0, texture(LDK_TEXTURE_9, v_uv * u_uv_transform[3].xy + u_uv_transform[3].zw).r, u_surface_detail.z);\n" \
  "  ldk_lighting(normal, specular_strength, u_surface.y, color.rgb,\n" \
  "      u_surface_detail.y, ao, diffuse, specular);\n" \
  "  vec3 emission = mix(color.rgb, u_emission_color.rgb, u_emission_color.a) * u_surface.z;\n" \
  "  out_color = vec4(ldk_apply_fog_emission(color.rgb * diffuse + specular,\n" \
  "      emission, u_surface_detail.w), color.a);\n" \
  "}\n"

#define LDK_RHI_GL33_MESH_PASS_TEXTURED_UNLIT_CUTOUT_FRAGMENT_SHADER \
  "#version 330 core\n" LDK_GL33_MESH_FOG_GLSL \
  "in vec2 v_uv;\n" \
  "in vec4 v_instance_color;\n" \
  "in vec4 v_atlas_rect;\n" \
  "layout(std140) uniform LDK_UBO_2\n" \
  "{\n" \
  "  vec4 u_material_color;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_vegetation;\n" \
  "  vec4 u_uv_transform[8];\n" \
  "  vec4 u_vegetation_interaction;\n" \
  "  vec4 u_terrain_info;\n" \
  "  vec4 u_emission_color;\n" \
  "  vec4 u_surface_detail;\n" \
  "  vec4 u_reveal_material;\n" \
  "};\n" \
  "uniform sampler2D LDK_TEXTURE_3;\n" \
  "out vec4 out_color;\n" \
  LDK_GL33_OCCLUSION_REVEAL_GLSL \
  "void main()\n" \
  "{\n" \
  "  ldk_occlusion_reveal(u_reveal_material.x);\n" \
  "  vec4 color = texture(LDK_TEXTURE_3, mix(v_atlas_rect.xy, v_atlas_rect.zw, v_uv * u_uv_transform[0].xy + u_uv_transform[0].zw)) * u_material_color *\n" \
  "      v_instance_color;\n" \
  "  if (color.a < u_surface.w)\n" \
  "    discard;\n" \
  "  out_color = vec4(ldk_apply_fog(color.rgb), color.a);\n" \
  "}\n"

#define LDK_RHI_GL33_GRID_PASS_VERTEX_SHADER \
  "#version 330 core\n" \
  "layout(location = 0) in vec3 a_position;\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_view;\n" \
  "  mat4 u_projection;\n" \
  "  vec4 u_grid_center_extent;\n" \
  "  vec4 u_grid_settings;\n" \
  "};\n" \
  "out vec2 v_world_xz;\n" \
  "void main()\n" \
  "{\n" \
  "  v_world_xz = u_grid_center_extent.xz +\n" \
  "      a_position.xz * u_grid_center_extent.w;\n" \
  "  vec3 world_position = vec3(v_world_xz.x,\n" \
  "      u_grid_center_extent.y, v_world_xz.y);\n" \
  "  gl_Position = u_projection * u_view * vec4(world_position, 1.0);\n" \
  "}\n"

#define LDK_RHI_GL33_GRID_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_view;\n" \
  "  mat4 u_projection;\n" \
  "  vec4 u_grid_center_extent;\n" \
  "  vec4 u_grid_settings;\n" \
  "};\n" \
  "in vec2 v_world_xz;\n" \
  "out vec4 out_color;\n" \
  "float grid_coverage(vec2 coordinate)\n" \
  "{\n" \
  "  vec2 derivative = max(fwidth(coordinate), vec2(0.00001));\n" \
  "  vec2 distance_to_line =\n" \
  "      abs(fract(coordinate - 0.5) - 0.5) / derivative;\n" \
  "  float nearest_line = min(distance_to_line.x, distance_to_line.y);\n" \
  "  return 1.0 - smoothstep(0.0, 1.0, nearest_line);\n" \
  "}\n" \
  "float axis_coverage(float coordinate)\n" \
  "{\n" \
  "  float derivative = max(fwidth(coordinate), 0.00001);\n" \
  "  return 1.0 - smoothstep(0.0, 1.5, abs(coordinate) / derivative);\n" \
  "}\n" \
  "void main()\n" \
  "{\n" \
  "  float spacing = max(u_grid_settings.x, 0.0001);\n" \
  "  vec2 grid_coordinate = v_world_xz / spacing;\n" \
  "  vec2 grid_derivative = max(fwidth(grid_coordinate), vec2(0.00001));\n" \
  "  float pixels_per_cell = 1.0 /\n" \
  "      max(grid_derivative.x, grid_derivative.y);\n" \
  "  float detail_fade = smoothstep(1.0, 3.0, pixels_per_cell);\n" \
  "  float grid_alpha =\n" \
  "      grid_coverage(grid_coordinate) * detail_fade * 0.38;\n" \
  "  float x_axis_alpha = axis_coverage(v_world_xz.y) * 0.9;\n" \
  "  float z_axis_alpha = axis_coverage(v_world_xz.x) * 0.9;\n" \
  "  float distance_to_center =\n" \
  "      length(v_world_xz - u_grid_center_extent.xz);\n" \
  "  float extent = max(u_grid_center_extent.w, 0.0001);\n" \
  "  float distance_fade = 1.0 - smoothstep(\n" \
  "      extent * 0.65, extent, distance_to_center);\n" \
  "  float alpha = max(grid_alpha, max(x_axis_alpha, z_axis_alpha)) *\n" \
  "      distance_fade;\n" \
  "  if (alpha <= 0.001)\n" \
  "  {\n" \
  "    discard;\n" \
  "  }\n" \
  "  vec3 color = vec3(0.5);\n" \
  "  color = mix(color, vec3(1.0, 0.25, 0.25), x_axis_alpha);\n" \
  "  color = mix(color, vec3(0.25, 0.38, 1.0), z_axis_alpha);\n" \
  "  out_color = vec4(color, alpha);\n" \
  "}\n"

#define LDK_RHI_GL33_PRESENT_PASS_VERTEX_SHADER \
  "#version 330 core\n" \
  "layout(location = 0) in vec2 a_position;\n" \
  "layout(location = 1) in vec2 a_uv;\n" \
  "out vec2 v_uv;\n" \
  "void main()\n" \
  "{\n" \
  "  v_uv = a_uv;\n" \
  "  gl_Position = vec4(a_position, 0.0, 1.0);\n" \
  "}\n"

#define LDK_RHI_GL33_PRESENT_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" \
  "in vec2 v_uv;\n" \
  "out vec4 out_color;\n" \
  "uniform sampler2D LDK_TEXTURE_0;\n" \
  "void main()\n" \
  "{\n" \
  "  out_color = texture(LDK_TEXTURE_0, v_uv);\n" \
  "}\n"

#define LDK_RHI_GL33_POST_PROCESS_PASS_VERTEX_SHADER \
  "#version 330 core\n" \
  "layout(location = 0) in vec2 a_position;\n" \
  "layout(location = 1) in vec2 a_uv;\n" \
  "out vec2 v_uv;\n" \
  "void main()\n" \
  "{\n" \
  "  v_uv = a_uv;\n" \
  "  gl_Position = vec4(a_position, 0.0, 1.0);\n" \
  "}\n"

/* Shared by the main post-process and the final blur compositor. */
#define LDK_RHI_GL33_BLUR_MASK_GLSL \
  "float ldk_blur_mask(vec2 uv, vec4 focus, vec4 options)\n" \
  "{\n" \
  "  vec2 delta = uv - focus.xy;\n" \
  "  float aspect = max(options.z, 1e-6);\n" \
  "  delta.x *= aspect;\n" \
  "  float half_diagonal = 0.5 * length(vec2(aspect, 1.0));\n" \
  "  float distance_to_focus = length(delta) / max(half_diagonal, 1e-6);\n" \
  "  float size = clamp(focus.z, 0.0, 1.0);\n" \
  "  float feather = max(clamp(focus.w, 0.0, 1.0), 1e-5);\n" \
  "  float mask = smoothstep(size, size + feather, distance_to_focus);\n" \
  "  if (options.y > 0.5)\n" \
  "    mask = 1.0 - mask;\n" \
  "  return mask;\n" \
  "}\n"

#define LDK_RHI_GL33_DOF_COC_GLSL \
  "float ldk_dof_coc(sampler2D depth_texture, vec2 uv, vec4 focus, vec4 projection)\n" \
  "{\n" \
  "  ivec2 size = textureSize(depth_texture, 0);\n" \
  "  ivec2 pixel = clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1);\n" \
  "  float ndc = texelFetch(depth_texture, pixel, 0).r * 2.0 - 1.0;\n" \
  "  float denominator = ndc * projection.z - projection.x;\n" \
  "  if (abs(denominator) < 1e-8)\n" \
  "    return focus.w > 0.0 ? 1.0 : 0.0;\n" \
  "  float depth = abs((projection.y - ndc * projection.w) / denominator);\n" \
  "  float delta = depth - focus.x;\n" \
  "  float transition = delta < 0.0 ? focus.z : focus.w;\n" \
  "  float distance_to_band = max(abs(delta) - focus.y, 0.0);\n" \
  "  float coc = transition > 0.0 ? smoothstep(0.0, transition, distance_to_band) : 0.0;\n" \
  "  return delta < 0.0 ? -coc : coc;\n" \
  "}\n"

#define LDK_RHI_GL33_DOF_DISK_GLSL \
  "const vec2 ldk_dof_disk[32] = vec2[32](\n" \
  "    vec2(0.12500000, 0.00000000),\n" \
  "    vec2(-0.15964505, 0.14624794),\n" \
  "    vec2(0.02443623, -0.27843827),\n" \
  "    vec2(0.20122224, 0.26245878),\n" \
  "    vec2(-0.36926756, -0.06531823),\n" \
  "    vec2(0.34980247, -0.22251570),\n" \
  "    vec2(-0.11700208, 0.43524190),\n" \
  "    vec2(-0.22313565, -0.42963412),\n" \
  "    vec2(0.48411511, 0.17679806),\n" \
  "    vec2(-0.50364111, 0.20789573),\n" \
  "    vec2(0.24278830, -0.51882448),\n" \
  "    vec2(0.17941437, 0.57200130),\n" \
  "    vec2(-0.54075701, -0.31337974),\n" \
  "    vec2(0.63436952, -0.13946436),\n" \
  "    vec2(-0.38714585, 0.55067512),\n" \
  "    vec2(-0.08943965, -0.69019964),\n" \
  "    vec2(0.54907176, 0.46275826),\n" \
  "    vec2(-0.73887847, 0.03055494),\n" \
  "    vec2(0.53895513, -0.53633233),\n" \
  "    vec2(-0.03605819, 0.77979152),\n" \
  "    vec2(-0.51281753, -0.61452680),\n" \
  "    vec2(0.81235959, 0.10930184),\n" \
  "    vec2(-0.68831064, 0.47890861),\n" \
  "    vec2(0.18808606, -0.83606138),\n" \
  "    vec2(0.43503326, 0.75919106),\n" \
  "    vec2(-0.85044841, -0.27131624),\n" \
  "    vec2(0.82610240, -0.38168026),\n" \
  "    vec2(-0.35788821, 0.85515556),\n" \
  "    vec2(-0.31940733, -0.88803376),\n" \
  "    vec2(0.84990863, 0.44668817),\n" \
  "    vec2(-0.94403465, 0.24884450),\n" \
  "    vec2(0.53659582, -0.83452977));\n"

#define LDK_RHI_GL33_DOF_RESOLVE_GLSL \
  "vec4 ldk_dof_resolve(sampler2D source, sampler2D depth_texture, vec2 uv,\n" \
  "    vec4 focus, vec4 projection, float max_radius, bool reduced)\n" \
  "{\n" \
  "  vec2 texel = 1.0 / vec2(textureSize(source, 0));\n" \
  "  vec2 lo = texel * 0.5;\n" \
  "  vec2 hi = vec2(1.0) - lo;\n" \
  "  float center = ldk_dof_coc(depth_texture, ldk_dof_depth_uv(uv), focus, projection);\n" \
  "  float radius = abs(center) * max_radius;\n" \
  "  vec4 original = texture(source, uv);\n" \
  "  vec4 local_sum = vec4(0.0);\n" \
  "  float local_weight = 0.0;\n" \
  "  vec4 near_sum = vec4(0.0);\n" \
  "  float near_weight = 0.0;\n" \
  "  float near_coverage = 0.0;\n" \
  "  for (int i = 0; i < 32; ++i)\n" \
  "  {\n" \
  "    vec2 disk = ldk_dof_disk[i];\n" \
  "    if (radius > 0.01)\n" \
  "    {\n" \
  "      vec2 pos = clamp(uv + disk * radius * texel, lo, hi);\n" \
  "      float sample_coc = ldk_dof_coc(depth_texture, ldk_dof_depth_uv(pos), focus, projection);\n" \
  "      // A focused foreground must not bleed into a defocused background.\n" \
  "      // Near blur may gather background to soften its own silhouette.\n" \
  "      float weight = center > 0.0 ? smoothstep(0.0, max(center * 0.5, 0.001), sample_coc) : 1.0;\n" \
  "      local_sum += texture(source, pos) * weight;\n" \
  "      local_weight += weight;\n" \
  "    }\n" \
  "    if (focus.z > 0.0 && max_radius > 0.01)\n" \
  "    {\n" \
  "      vec2 pos = clamp(uv + disk * max_radius * texel, lo, hi);\n" \
  "      float sample_coc = ldk_dof_coc(depth_texture, ldk_dof_depth_uv(pos), focus, projection);\n" \
  "      float sample_radius = max(-sample_coc, 0.0) * max_radius;\n" \
  "      float distance_px = length((pos - uv) / texel);\n" \
  "      // Gather foreground disks that actually cover this destination.\n" \
  "      float coverage = smoothstep(0.0, 1.0, sample_radius - distance_px);\n" \
  "      float weight = coverage / max(sample_radius * sample_radius, 1.0);\n" \
  "      if (weight > 0.0)\n" \
  "      {\n" \
  "        near_sum += texture(source, pos) * weight;\n" \
  "        near_weight += weight;\n" \
  "        near_coverage += coverage;\n" \
  "      }\n" \
  "    }\n" \
  "  }\n" \
  "  vec4 local_color = local_weight > 1e-5 ? local_sum / local_weight : original;\n" \
  "  // Reduced DOF stores a premultiplied blur contribution, not a\n" \
  "  // downsampled copy of the focused image.\n" \
  "  if (reduced)\n" \
  "  {\n" \
  "    float local_opacity = radius > 0.01 && local_weight > 1e-5 ? 1.0 : 0.0;\n" \
  "    float near_opacity = near_weight > 1e-5 ? clamp(near_coverage / 32.0, 0.0, 1.0) : 0.0;\n" \
  "    vec3 near_color = near_sum.rgb / max(near_weight, 1e-5);\n" \
  "    float opacity = local_opacity * (1.0 - near_opacity) + near_opacity;\n" \
  "    return vec4(local_color.rgb * local_opacity * (1.0 - near_opacity) +\n" \
  "        near_color * near_opacity, opacity);\n" \
  "  }\n" \
  "  // Foreground coverage is a separate occlusion layer, not a focus-mask mix.\n" \
  "  if (near_weight > 1e-5)\n" \
  "    local_color = mix(local_color, near_sum / near_weight, clamp(near_coverage / 32.0, 0.0, 1.0));\n" \
  "  return local_color;\n" \
  "}\n"

#define LDK_RHI_GL33_DOF_UPSAMPLE_GLSL \
  "int ldk_dof_class(float coc, float radius)\n" \
  "{\n" \
  "  if (abs(coc) * radius <= 0.01) return 0;\n" \
  "  return coc < 0.0 ? -1 : 1;\n" \
  "}\n" \
  "vec4 ldk_dof_upsample(sampler2D blurred, sampler2D depth_texture,\n" \
  "    vec2 uv, vec4 original, vec4 focus, vec4 projection, float radius)\n" \
  "{\n" \
  "  if (radius <= 0.01) return original;\n" \
  "  int center = ldk_dof_class(ldk_dof_coc(depth_texture, uv, focus, projection), radius);\n" \
  "  if (center == 0 && focus.z <= 0.0) return original;\n" \
  "  ivec2 size = textureSize(blurred, 0);\n" \
  "  vec2 texel = clamp(uv * vec2(size) - 0.5, vec2(0.0), vec2(size - 1));\n" \
  "  ivec2 base = ivec2(floor(texel));\n" \
  "  vec2 f = fract(texel);\n" \
  "  vec4 sum = vec4(0.0);\n" \
  "  float total = 0.0;\n" \
  "  // Bilinear reconstruction restricted to the same signed focus region.\n" \
  "  // If a thin surface was missed by the coarse image, keep the full-res pixel.\n" \
  "  for (int y = 0; y < 2; ++y)\n" \
  "  {\n" \
  "    for (int x = 0; x < 2; ++x)\n" \
  "    {\n" \
  "      float w = (x == 0 ? 1.0 - f.x : f.x) * (y == 0 ? 1.0 - f.y : f.y);\n" \
  "      if (w <= 0.0) continue;\n" \
  "      ivec2 p = min(base + ivec2(x, y), size - 1);\n" \
  "      vec2 tap_uv = (vec2(p) + 0.5) / vec2(size);\n" \
  "      int tap = ldk_dof_class(ldk_dof_coc(depth_texture, tap_uv, focus, projection), radius);\n" \
  "      if (tap != center) continue;\n" \
  "      sum += texelFetch(blurred, p, 0) * w;\n" \
  "      total += w;\n" \
  "    }\n" \
  "  }\n" \
  "  if (total <= 1e-5) return original;\n" \
  "  vec4 layer = sum / total;\n" \
  "  return vec4(original.rgb * (1.0 - clamp(layer.a, 0.0, 1.0)) + layer.rgb, original.a);\n" \
  "}\n"

#define LDK_RHI_GL33_POST_PROCESS_UBO_GLSL \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  vec4 u_tonemapping;\n" \
  "  vec4 u_color_adjustments;\n" \
  "  vec4 u_blur_focus;\n" \
  "  vec4 u_blur_options;\n" \
  "  vec4 u_vignette;\n" \
  "  vec4 u_lens;\n" \
  "  vec4 u_heat;\n" \
  "  vec4 u_stylization_options;\n" \
  "  vec4 u_retro;\n" \
  "  vec4 u_retro_options;\n" \
  "  vec4 u_drunk_primary;\n" \
  "  vec4 u_drunk_secondary;\n" \
  "  vec4 u_animation;\n" \
  "  vec4 u_bloom_options;\n" \
  "  vec4 u_retro_focus;\n" \
  "  vec4 u_dof_focus;\n" \
  "  vec4 u_dof_projection;\n" \
  "};\n"

#define LDK_RHI_GL33_POST_DISTORT_UV_GLSL \
  "vec2 ldk_distort_uv(vec2 uv)\n" \
  "{\n" \
  "  if (u_lens.y <= 0.5)\n" \
  "    return uv;\n" \
  "  float aspect = max(u_blur_options.z, 1e-6);\n" \
  "  vec2 delta = uv - vec2(0.5);\n" \
  "  vec2 radial = vec2(delta.x * aspect, delta.y);\n" \
  "  float radius_squared = dot(radial, radial);\n" \
  "  radial *= 1.0 + u_lens.x * radius_squared;\n" \
  "  return vec2(radial.x / aspect, radial.y) + vec2(0.5);\n" \
  "}\n"

#define LDK_RHI_GL33_POST_RETRO_UV_GLSL \
  "vec2 ldk_retro_uv(vec2 uv, vec2 texture_size)\n" \
  "{\n" \
  "  if (u_stylization_options.w <= 0.5)\n" \
  "    return uv;\n" \
  "  float pixel_size = max(floor(u_retro.x + 0.5), 1.0);\n" \
  "  vec2 size = max(texture_size, vec2(1.0));\n" \
  "  vec2 pixel = floor(uv * size / pixel_size) * pixel_size +\n" \
  "      vec2(pixel_size * 0.5);\n" \
  "  vec2 min_uv = vec2(0.5) / size;\n" \
  "  vec2 max_uv = (size - vec2(0.5)) / size;\n" \
  "  return clamp(pixel / size, min_uv, max_uv);\n" \
  "}\n"

#define LDK_RHI_GL33_POST_DRUNK_UV_GLSL \
  "float ldk_drunk_hash(float value)\n" \
  "{\n" \
  "  return fract(sin(value * 91.3458 + 17.123) * 47453.5453);\n" \
  "}\n" \
  "vec2 ldk_drunk_target(float index)\n" \
  "{\n" \
  "  vec2 value = vec2(\n" \
  "      ldk_drunk_hash(index * 1.371 + 11.0),\n" \
  "      ldk_drunk_hash(index * 2.173 + 37.0));\n" \
  "  return value * 2.0 - vec2(1.0);\n" \
  "}\n" \
  "vec2 ldk_drunk_path(float time, out vec2 direction, out float motion)\n" \
  "{\n" \
  "  float segment = floor(time);\n" \
  "  float phase = fract(time);\n" \
  "  vec2 from = ldk_drunk_target(segment);\n" \
  "  vec2 to = ldk_drunk_target(segment + 1.0);\n" \
  "  vec2 delta = to - from;\n" \
  "  if (dot(delta, delta) < 0.16)\n" \
  "  {\n" \
  "    to = -to;\n" \
  "    delta = to - from;\n" \
  "  }\n" \
  "  float eased = phase * phase * (3.0 - 2.0 * phase);\n" \
  "  direction = delta;\n" \
  "  motion = 4.0 * phase * (1.0 - phase);\n" \
  "  return mix(from, to, eased);\n" \
  "}\n" \
  "vec2 ldk_drunk_uv(vec2 uv)\n" \
  "{\n" \
  "  if (u_drunk_primary.w <= 0.5 || u_drunk_primary.x <= 0.0 ||\n" \
  "      u_drunk_primary.y <= 0.0 || u_drunk_primary.z <= 0.0)\n" \
  "    return uv;\n" \
  "  float strength = clamp(u_drunk_primary.x, 0.0, 1.0);\n" \
  "  float movement = clamp(u_drunk_primary.z, 0.0, 3.0) * strength;\n" \
  "  float time = u_animation.x * max(u_drunk_primary.y, 0.0) * 0.75;\n" \
  "  vec2 path_direction;\n" \
  "  float path_motion;\n" \
  "  vec2 path = ldk_drunk_path(time, path_direction, path_motion);\n" \
  "  float aspect = max(u_blur_options.z, 1e-6);\n" \
  "  vec2 drift = path * vec2(0.028 / aspect, 0.028) * movement;\n" \
  "  float roll = clamp(path_direction.x, -1.0, 1.0) *\n" \
  "      0.008 * path_motion * movement;\n" \
  "  vec2 delta = uv - vec2(0.5);\n" \
  "  float zoom = 1.0 + 0.12 * movement;\n" \
  "  delta /= zoom;\n" \
  "  float s = sin(roll);\n" \
  "  float c = cos(roll);\n" \
  "  delta = mat2(c, -s, s, c) * delta;\n" \
  "  return vec2(0.5) + delta + drift;\n" \
  "}\n"

#define LDK_GL33_POST_ACES \
  "vec3 ldk_aces_tonemap(vec3 color)\n" \
  "{\n" \
  "  const float a = 2.51;\n" \
  "  const float b = 0.03;\n" \
  "  const float c = 2.43;\n" \
  "  const float d = 0.59;\n" \
  "  const float e = 0.14;\n" \
  "  return clamp((color * (a * color + b)) /\n" \
  "      (color * (c * color + d) + e), 0.0, 1.0);\n" \
  "}\n"

#define LDK_GL33_POST_SRGB \
  "  vec3 linear_color = max(color.rgb, vec3(0.0));\n" \
  "  vec3 lower = linear_color * 12.92;\n" \
  "  vec3 upper = 1.055 * pow(linear_color, vec3(1.0 / 2.4)) - 0.055;\n" \
  "  color.rgb = mix(lower, upper,\n" \
  "      step(vec3(0.0031308), linear_color));\n"

/* Compile only the operations used by this pipeline. SSAO is upstream.
 * A hardware output uses the sRGB view, so its fragment stays linear. */
#define LDK_GL33_SIMPLE_POST(flags, encode) \
  "#version 330 core\n" flags \
  "in vec2 v_uv; out vec4 out_color;\n" \
  "uniform sampler2D LDK_TEXTURE_1;\n" \
  LDK_RHI_GL33_POST_PROCESS_UBO_GLSL \
  "#ifdef USE_BLUR\n" \
  "uniform sampler2D LDK_TEXTURE_2;\n" \
  "uniform sampler2D LDK_TEXTURE_4;\n" \
  LDK_RHI_GL33_BLUR_MASK_GLSL \
  LDK_RHI_GL33_DOF_COC_GLSL \
  LDK_RHI_GL33_DOF_UPSAMPLE_GLSL \
  "#endif\n" \
  "#ifdef USE_TONE\n" \
  LDK_GL33_POST_ACES \
  "#endif\n" \
  "void main() {\n" \
  "  vec4 color = texture(LDK_TEXTURE_1, v_uv);\n" \
  "#ifdef USE_BLUR\n" \
  "  if (u_blur_options.w > 1.5)\n" \
  "    color = ldk_dof_upsample(LDK_TEXTURE_2, LDK_TEXTURE_4, v_uv, color,\n" \
  "        u_dof_focus, u_dof_projection, u_blur_options.y);\n" \
  "  else\n" \
  "  {\n" \
  "    vec4 blurred = texture(LDK_TEXTURE_2, v_uv);\n" \
  "    color = u_blur_options.w > 0.5 ? blurred :\n" \
  "        mix(color, blurred, ldk_blur_mask(v_uv, u_blur_focus, u_blur_options));\n" \
  "  }\n" \
  "#endif\n" \
  "#ifdef USE_TONE\n" \
  "  color.rgb = ldk_aces_tonemap(color.rgb * exp2(u_tonemapping.x));\n" \
  "#endif\n" \
  encode \
  "  out_color = color;\n" \
  "}\n"

#define LDK_RHI_GL33_POST_PROCESS_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" \
  "in vec2 v_uv;\n" \
  "out vec4 out_color;\n" \
  LDK_RHI_GL33_POST_PROCESS_UBO_GLSL \
  "uniform sampler2D LDK_TEXTURE_1;\n" \
  "uniform sampler2D LDK_TEXTURE_2;\n" \
  "uniform sampler2D LDK_TEXTURE_3;\n" \
  "uniform sampler2D LDK_TEXTURE_4;\n" \
  LDK_GL33_POST_ACES \
  LDK_RHI_GL33_POST_DISTORT_UV_GLSL \
  "vec2 ldk_heat_uv(vec2 uv, vec2 texture_size)\n" \
  "{\n" \
  "  if (u_stylization_options.x <= 0.5 || u_heat.y <= 0.0)\n" \
  "    return uv;\n" \
  "  float scale = max(u_heat.z, 0.01);\n" \
  "  float time = u_animation.x * max(u_heat.w, 0.0);\n" \
  "  float wave_x = sin(uv.y * (90.0 / scale) + time * 4.0) +\n" \
  "      sin(uv.y * (157.0 / scale) - time * 2.3) * 0.5;\n" \
  "  float wave_y = sin((uv.x * 71.0 + uv.y * 31.0) / scale +\n" \
  "      time * 1.9) * 0.25;\n" \
  "  vec2 texel_size = 1.0 / max(texture_size, vec2(1.0));\n" \
  "  return uv + vec2(wave_x, wave_y) * texel_size * u_heat.y;\n" \
  "}\n" \
  LDK_RHI_GL33_POST_RETRO_UV_GLSL \
  "vec4 ldk_sample_color(sampler2D source, vec2 uv)\n" \
  "{\n" \
  "  vec4 center = texture(source, uv);\n" \
  "  if (u_lens.w <= 0.5 || u_lens.z <= 0.0)\n" \
  "    return center;\n" \
  "  float aspect = max(u_blur_options.z, 1e-6);\n" \
  "  vec2 delta = uv - vec2(0.5);\n" \
  "  vec2 radial = vec2(delta.x * aspect, delta.y);\n" \
  "  float radius = length(radial);\n" \
  "  if (radius <= 1e-6)\n" \
  "    return center;\n" \
  "  vec2 direction = radial / radius;\n" \
  "  direction.x /= aspect;\n" \
  "  vec2 offset = direction * (u_lens.z * 0.02 * radius);\n" \
  "  float red = texture(source, uv + offset).r;\n" \
  "  float blue = texture(source, uv - offset).b;\n" \
  "  return vec4(red, center.g, blue, center.a);\n" \
  "}\n" \
  "vec4 ldk_sample_post_source(sampler2D source, vec2 uv)\n" \
  "{\n" \
  "  // Retro and heat are measured in original scene pixels, not blur texels.\n" \
  "  vec2 texture_size = vec2(textureSize(LDK_TEXTURE_1, 0));\n" \
  "  vec2 base_uv = ldk_retro_uv(uv, texture_size);\n" \
  "  vec4 base = ldk_sample_color(source, base_uv);\n" \
  "  if (u_stylization_options.x <= 0.5 || u_heat.x <= 0.0 ||\n" \
  "      u_heat.y <= 0.0)\n" \
  "    return base;\n" \
  "  vec2 heat_uv = ldk_heat_uv(uv, texture_size);\n" \
  "  heat_uv = ldk_retro_uv(heat_uv, texture_size);\n" \
  "  vec4 distorted = ldk_sample_color(source, heat_uv);\n" \
  "  return mix(base, distorted, clamp(u_heat.x, 0.0, 1.0));\n" \
  "}\n" \
  LDK_RHI_GL33_POST_DRUNK_UV_GLSL \
  "vec2 ldk_drunk_offset(vec2 uv)\n" \
  "{\n" \
  "  float strength = clamp(u_drunk_primary.x, 0.0, 1.0);\n" \
  "  float ghosting = clamp(u_drunk_secondary.x, 0.0, 1.0) * strength;\n" \
  "  float time = u_animation.x * max(u_drunk_primary.y, 0.0) * 0.85;\n" \
  "  vec2 direction = vec2(\n" \
  "      sin(time * 0.91 + uv.y * 3.0),\n" \
  "      cos(time * 0.73 + uv.x * 2.0 + 0.4));\n" \
  "  float len = max(length(direction), 1e-5);\n" \
  "  direction /= len;\n" \
  "  return direction * (0.004 + 0.018 * ghosting);\n" \
  "}\n" \
  "vec4 ldk_sample_drunk_source(sampler2D source, vec2 uv)\n" \
  "{\n" \
  "  if (u_drunk_primary.w <= 0.5 || u_drunk_primary.x <= 0.0)\n" \
  "    return ldk_sample_post_source(source, uv);\n" \
  "  vec2 drunk_uv = ldk_drunk_uv(uv);\n" \
  "  vec4 color = ldk_sample_post_source(source, drunk_uv);\n" \
  "  float strength = clamp(u_drunk_primary.x, 0.0, 1.0);\n" \
  "  float ghosting = clamp(u_drunk_secondary.x, 0.0, 1.0) * strength;\n" \
  "  vec2 offset = ldk_drunk_offset(drunk_uv);\n" \
  "  if (ghosting > 0.0)\n" \
  "  {\n" \
  "    vec4 ghost_a = ldk_sample_post_source(source, drunk_uv + offset);\n" \
  "    vec4 ghost_b = ldk_sample_post_source(source, drunk_uv - offset);\n" \
  "    float ghost_weight = ghosting * 0.45;\n" \
  "    color = (color + (ghost_a + ghost_b) * ghost_weight) /\n" \
  "        (1.0 + ghost_weight * 2.0);\n" \
  "  }\n" \
  "  float chromatic = clamp(u_drunk_secondary.y, 0.0, 1.0) * strength;\n" \
  "  if (chromatic > 0.0)\n" \
  "  {\n" \
  "    float aspect = max(u_blur_options.z, 1e-6);\n" \
  "    vec2 radial = drunk_uv - vec2(0.5);\n" \
  "    radial.x *= aspect;\n" \
  "    float radius = length(radial);\n" \
  "    vec2 ca_offset = offset * (0.35 + radius * 0.9) * chromatic;\n" \
  "    float red = ldk_sample_post_source(source, drunk_uv + ca_offset).r;\n" \
  "    float blue = ldk_sample_post_source(source, drunk_uv - ca_offset).b;\n" \
  "    color.rgb = mix(color.rgb, vec3(red, color.g, blue), chromatic);\n" \
  "  }\n" \
  "  return color;\n" \
  "}\n" \
  LDK_RHI_GL33_BLUR_MASK_GLSL \
  LDK_RHI_GL33_DOF_COC_GLSL \
  LDK_RHI_GL33_DOF_UPSAMPLE_GLSL \
  "// Compute the Bayer rank from interleaved bits instead of dynamically\n" \
  "// indexing arrays. The existing 4x4 pattern is transposed relative to 8x8.\n" \
  "int ldk_retro_bayer_rank4(ivec2 cell)\n" \
  "{\n" \
  "  int xy = cell.x ^ cell.y;\n" \
  "  return ((xy & 1) << 3) | ((cell.x & 1) << 2) |\n" \
  "      (xy & 2) | ((cell.x & 2) >> 1);\n" \
  "}\n" \
  "float ldk_retro_threshold()\n" \
  "{\n" \
  "  float pattern_scale = max(floor(u_retro.w + 0.5), 1.0);\n" \
  "  ivec2 cell = ivec2(floor(gl_FragCoord.xy / pattern_scale));\n" \
  "  int pattern = int(u_retro_options.x + 0.5);\n" \
  "  if (pattern == 2)\n" \
  "  {\n" \
  "    int rank = (ldk_retro_bayer_rank4(cell) << 2) |\n" \
  "        (((cell.x ^ cell.y) & 4) >> 1) | ((cell.x & 4) >> 2);\n" \
  "    return (float(rank) + 0.5) / 64.0;\n" \
  "  }\n" \
  "  if (pattern == 1)\n" \
  "    return (float(ldk_retro_bayer_rank4(cell.yx)) + 0.5) / 16.0;\n" \
  "  // Clustered 4x4: one nibble per cell, two unsigned 32-bit words.\n" \
  "  int index = ((cell.y & 3) << 2) | (cell.x & 3);\n" \
  "  uint ranks = index < 8 ? 0x7104D65Cu : 0xE9AF823Bu;\n" \
  "  uint rank = (ranks >> uint((index & 7) << 2)) & 15u;\n" \
  "  return (float(rank) + 0.5) / 16.0;\n" \
  "}\n" \
  "vec3 ldk_retro_dither(vec3 color, vec2 screen_uv)\n" \
  "{\n" \
  "  float strength = clamp(u_retro.z, 0.0, 1.0);\n" \
  "  // Dither-only screen-space region. No influence on blur or pixelation.\n" \
  "  // Mode 2: horizontal band, fully dithered across the viewport width.\n" \
  "  if (u_retro_options.z > 1.5)\n" \
  "  {\n" \
  "    float distance_y = abs(screen_uv.y - u_retro_focus.y);\n" \
  "    float half_height = clamp(u_retro_options.w, 0.0, 0.5);\n" \
  "    float feather = max(clamp(u_retro_focus.w, 0.0, 1.0), 1e-5);\n" \
  "    float band_mask = 1.0 - smoothstep(\n" \
  "        half_height, half_height + feather, distance_y);\n" \
  "    strength *= band_mask;\n" \
  "  }\n" \
  "  // Mode 1: radial. Share the blur focus distance math, not its settings.\n" \
  "  else if (u_retro_options.z > 0.5)\n" \
  "  {\n" \
  "    vec4 screen_options = vec4(0.0, 0.0, u_blur_options.z, 0.0);\n" \
  "    float radial_mask = 1.0 - ldk_blur_mask(\n" \
  "        screen_uv, u_retro_focus, screen_options);\n" \
  "    strength *= radial_mask;\n" \
  "  }\n" \
  "  if (strength <= 0.0)\n" \
  "    return color;\n" \
  "  vec3 source = clamp(color, 0.0, 1.0);\n" \
  "  float levels = max(floor(u_retro.y + 0.5), 2.0);\n" \
  "  float max_level = levels - 1.0;\n" \
  "  float luminance = dot(source, vec3(0.2126, 0.7152, 0.0722));\n" \
  "  float scaled = luminance * max_level;\n" \
  "  float lower = floor(scaled);\n" \
  "  float fraction = scaled - lower;\n" \
  "  float threshold = ldk_retro_threshold();\n" \
  "  float quantized_luminance = (lower +\n" \
  "      step(threshold, fraction)) / max_level;\n" \
  "  // A second coverage signal follows absolute luminance, not the\n" \
  "  // fractional position inside a quantization interval.\n" \
  "  // Both signals are unbiased across a Bayer cell. Add their\n" \
  "  // contrast without eliminating the Color Levels contribution.\n" \
  "  float coverage = step(threshold, luminance);\n" \
  "  float contrast = clamp(u_retro_options.y, 0.0, 1.0);\n" \
  "  float dithered_luminance = quantized_luminance +\n" \
  "      contrast * (coverage - luminance);\n" \
  "  // Shift RGB channels together to retain the source chromaticity.\n" \
  "  // RGB gamut clipping is unavoidable for saturated endpoints.\n" \
  "  vec3 chroma = source - vec3(luminance);\n" \
  "  vec3 quantized = clamp(vec3(dithered_luminance) + chroma,\n" \
  "      0.0, 1.0);\n" \
  "  return mix(color, quantized, strength);\n" \
  "}\n" \
  "void main()\n" \
  "{\n" \
  "  vec2 sample_uv = ldk_distort_uv(v_uv);\n" \
  "  vec4 original = ldk_sample_drunk_source(LDK_TEXTURE_1, sample_uv);\n" \
  "  vec4 color = original;\n" \
  "  if (u_blur_options.x > 0.5)\n" \
  "  {\n" \
  "    if (u_blur_options.w > 1.5)\n" \
  "      color = ldk_dof_upsample(LDK_TEXTURE_2, LDK_TEXTURE_4,\n" \
  "          ldk_retro_uv(sample_uv, vec2(textureSize(LDK_TEXTURE_1, 0))), original,\n" \
  "          u_dof_focus, u_dof_projection, u_blur_options.y);\n" \
  "    else\n" \
  "    {\n" \
  "      vec4 blurred = ldk_sample_drunk_source(LDK_TEXTURE_2, sample_uv);\n" \
  "      color = u_blur_options.w > 0.5 ? blurred :\n" \
  "          mix(original, blurred, ldk_blur_mask(v_uv, u_blur_focus, u_blur_options));\n" \
  "    }\n" \
  "  }\n" \
  "  if (u_bloom_options.x > 0.0)\n" \
  "    color.rgb += max(texture(LDK_TEXTURE_3, sample_uv).rgb,\n" \
  "        vec3(0.0)) * u_bloom_options.x;\n" \
  "  if (u_tonemapping.y > 0.5)\n" \
  "  {\n" \
  "    color.rgb *= exp2(u_tonemapping.x);\n" \
  "    color.rgb = ldk_aces_tonemap(color.rgb);\n" \
  "  }\n" \
  "  if (u_color_adjustments.w > 0.5)\n" \
  "  {\n" \
  "    color.rgb += vec3(u_color_adjustments.x);\n" \
  "    color.rgb = (color.rgb - vec3(0.5)) * u_color_adjustments.y +\n" \
  "        vec3(0.5);\n" \
  "    float luminance = dot(color.rgb, vec3(0.2126, 0.7152, 0.0722));\n" \
  "    color.rgb = mix(vec3(luminance), color.rgb, u_color_adjustments.z);\n" \
  "  }\n" \
  "  if (u_stylization_options.z > 0.5)\n" \
  "  {\n" \
  "    float luminance = dot(color.rgb, vec3(0.2126, 0.7152, 0.0722));\n" \
  "    color.rgb = vec3(luminance);\n" \
  "  }\n" \
  "  if (u_stylization_options.y > 0.5)\n" \
  "    color.rgb = vec3(1.0) - clamp(color.rgb, 0.0, 1.0);\n" \
  "  if (u_vignette.w > 0.5)\n" \
  "  {\n" \
  "    float aspect = max(u_blur_options.z, 1e-6);\n" \
  "    vec2 delta = v_uv - vec2(0.5);\n" \
  "    delta.x *= aspect;\n" \
  "    float half_diagonal = 0.5 * length(vec2(aspect, 1.0));\n" \
  "    float distance_to_center =\n" \
  "        length(delta) / max(half_diagonal, 1e-6);\n" \
  "    float radius = clamp(u_vignette.y, 0.0, 1.0);\n" \
  "    float softness = max(clamp(u_vignette.z, 0.0, 1.0), 1e-5);\n" \
  "    float amount = smoothstep(\n" \
  "        radius, radius + softness, distance_to_center);\n" \
  "    color.rgb *= 1.0 - amount * clamp(u_vignette.x, 0.0, 1.0);\n" \
  "  }\n" \
  LDK_GL33_POST_SRGB \
  "  // Quantize perceptual brightness, not linear light or RGB channels.\n" \
  "  if (u_stylization_options.w > 0.5)\n" \
  "    color.rgb = ldk_retro_dither(color.rgb, v_uv);\n" \
  "  out_color = color;\n" \
  "}\n"

#define LDK_RHI_GL33_SKYBOX_PASS_VERTEX_SHADER \
  "#version 330 core\n" \
  "layout(location = 0) in vec3 a_position;\n" \
  "out vec3 v_direction;\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_view;\n" \
  "  mat4 u_projection;\n" \
  "  vec4 u_fog_color;\n" \
  "  vec4 u_fog_params;\n" \
  "};\n" \
  "void main()\n" \
  "{\n" \
  "  v_direction = a_position;\n" \
  "  vec4 position = u_projection * mat4(mat3(u_view)) *\n" \
  "      vec4(a_position, 1.0);\n" \
  "  gl_Position = position.xyww;\n" \
  "}\n"

#define LDK_RHI_GL33_SKYBOX_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" \
  "in vec3 v_direction;\n" \
  "out vec4 out_color;\n" \
  "uniform samplerCube LDK_TEXTURE_1;\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_view;\n" \
  "  mat4 u_projection;\n" \
  "  vec4 u_fog_color;\n" \
  "  vec4 u_fog_params;\n" \
  "};\n" \
  "void main()\n" \
  "{\n" \
  "  vec3 direction = normalize(v_direction);\n" \
  "  out_color = textureLod(LDK_TEXTURE_1, direction, 0.0);\n" \
  "  float horizon = 1.0 - smoothstep(0.0, 0.16, abs(direction.y));\n" \
  "  float fog_enabled = step(0.000001, u_fog_params.y);\n" \
  "  out_color.rgb = mix(out_color.rgb, u_fog_color.rgb,\n" \
  "      horizon * fog_enabled);\n" \
  "}\n"

/* Applied only after the main post-process has encoded its output into LDR.
 * This shader does not perform tonemapping, dithering or sRGB conversion again. */
#define LDK_RHI_GL33_POST_PROCESS_COMPOSITE_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" \
  "in vec2 v_uv;\n" \
  "out vec4 out_color;\n" \
  LDK_RHI_GL33_POST_PROCESS_UBO_GLSL \
  "uniform sampler2D LDK_TEXTURE_1;\n" \
  "uniform sampler2D LDK_TEXTURE_2;\n" \
  "uniform sampler2D LDK_TEXTURE_3;\n" \
  LDK_RHI_GL33_BLUR_MASK_GLSL \
  LDK_RHI_GL33_POST_DISTORT_UV_GLSL \
  LDK_RHI_GL33_POST_RETRO_UV_GLSL \
  LDK_RHI_GL33_POST_DRUNK_UV_GLSL \
  LDK_RHI_GL33_DOF_COC_GLSL \
  "vec2 ldk_dof_depth_uv(vec2 uv)\n" \
  "{\n" \
  "  return ldk_retro_uv(ldk_drunk_uv(ldk_distort_uv(uv)), vec2(textureSize(LDK_TEXTURE_1, 0)));\n" \
  "}\n" \
  LDK_RHI_GL33_DOF_DISK_GLSL \
  LDK_RHI_GL33_DOF_RESOLVE_GLSL \
  LDK_RHI_GL33_DOF_UPSAMPLE_GLSL \
  "void main()\n" \
  "{\n" \
  "  vec4 original = texture(LDK_TEXTURE_1, v_uv);\n" \
  "  if (u_blur_options.w > 1.5)\n" \
  "    out_color = ldk_dof_upsample(LDK_TEXTURE_2, LDK_TEXTURE_3, v_uv, original,\n" \
  "        u_dof_focus, u_dof_projection, u_blur_options.y);\n" \
  "  else if (u_blur_options.w > 0.5)\n" \
  "    out_color = ldk_dof_resolve(LDK_TEXTURE_1, LDK_TEXTURE_3, v_uv,\n" \
  "        u_dof_focus, u_dof_projection, u_blur_options.y, false);\n" \
  "  else\n" \
  "    out_color = mix(original, texture(LDK_TEXTURE_2, v_uv),\n" \
  "        ldk_blur_mask(v_uv, u_blur_focus, u_blur_options));\n" \
  "}\n"

/* Share the original SSAO reconstruction with the debug view. */
#define LDK_RHI_GL33_DEPTH_RECONSTRUCTION_GLSL \
  "bool depth_position(vec2 uv, out vec3 p)\n" \
  "{\n" \
  "  ivec2 size = textureSize(LDK_TEXTURE_3, 0);\n" \
  "  ivec2 pixel = clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1);\n" \
  "  float depth = texelFetch(LDK_TEXTURE_3, pixel, 0).r;\n" \
  "  p = vec3(0.0);\n" \
  "  if (depth >= 1.0) return false;\n" \
  "  vec2 center = (vec2(pixel) + 0.5) / vec2(size);\n" \
  "  vec4 h = u_inverse_projection * vec4(center * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);\n" \
  "  if (abs(h.w) < 1e-8) return false;\n" \
  "  p = h.xyz / h.w;\n" \
  "  return true;\n" \
  "}\n" \
  "vec3 depth_normal(vec2 uv, vec3 p)\n" \
  "{\n" \
  "  vec2 t = 1.0 / vec2(textureSize(LDK_TEXTURE_3, 0));\n" \
  "  vec3 l, r, b, a;\n" \
  "  bool vl = uv.x > t.x && depth_position(uv - vec2(t.x, 0.0), l);\n" \
  "  bool vr = uv.x < 1.0 - t.x && depth_position(uv + vec2(t.x, 0.0), r);\n" \
  "  bool vb = uv.y > t.y && depth_position(uv - vec2(0.0, t.y), b);\n" \
  "  bool va = uv.y < 1.0 - t.y && depth_position(uv + vec2(0.0, t.y), a);\n" \
  "  if ((!vl && !vr) || (!vb && !va)) return vec3(0.0, 0.0, 1.0);\n" \
  "  vec3 dx = vr && (!vl || abs(r.z-p.z) < abs(p.z-l.z)) ? r-p : p-l;\n" \
  "  vec3 dy = va && (!vb || abs(a.z-p.z) < abs(p.z-b.z)) ? a-p : p-b;\n" \
  "  vec3 n = cross(dx, dy);\n" \
  "  float len = length(n);\n" \
  "  return len > 1e-10 ? n / len : vec3(0.0, 0.0, 1.0);\n" \
  "}\n"

#define LDK_RHI_GL33_DEBUG_VIEW_FRAGMENT_SHADER \
  "#version 330 core\n" \
  "in vec2 v_uv;\n" \
  "out vec4 out_color;\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_inverse_projection;\n" \
  "  vec4 u_debug;\n" \
  "};\n" \
  "uniform sampler2D LDK_TEXTURE_1;\n" \
  "#define LDK_TEXTURE_3 LDK_TEXTURE_1\n" \
  LDK_RHI_GL33_DEPTH_RECONSTRUCTION_GLSL \
  "#undef LDK_TEXTURE_3\n" \
  "float remap(float value)\n" \
  "{\n" \
  "  return clamp((value-u_debug.y)/max(u_debug.z-u_debug.y, 1e-6), 0.0, 1.0);\n" \
  "}\n" \
  "vec3 encode_color(vec3 c)\n" \
  "{\n" \
  "  c = clamp(c, 0.0, 1.0);\n" \
  "  return mix(12.92*c, 1.055*pow(c, vec3(1.0/2.4))-0.055,\n" \
  "      step(vec3(0.0031308), c));\n" \
  "}\n" \
  "void main()\n" \
  "{\n" \
  "  vec2 size = vec2(textureSize(LDK_TEXTURE_1, 0));\n" \
  "  float ratio = size.x / max(size.y, 1.0);\n" \
  "  vec2 scale = vec2(max(u_debug.w/ratio, 1.0), max(ratio/u_debug.w, 1.0));\n" \
  "  vec2 uv = (v_uv-0.5)*scale+0.5;\n" \
  "  if (any(lessThan(uv,vec2(0.0))) || any(greaterThan(uv,vec2(1.0))))\n" \
  "  {\n" \
  "    out_color = vec4(0.0, 0.0, 0.0, 1.0);\n" \
  "    return;\n" \
  "  }\n" \
  "  vec4 tex = texture(LDK_TEXTURE_1, uv);\n" \
  "  vec3 c = tex.rgb;\n" \
  "  if (u_debug.x == 1.0)\n" \
  "  {\n" \
  "    vec4 h = u_inverse_projection * vec4(uv*2.0-1.0, tex.r*2.0-1.0, 1.0);\n" \
  "    float d = tex.r >= 1.0 || abs(h.w) < 1e-8 ? 1.0 : remap(-h.z/h.w);\n" \
  "    c = vec3(d);\n" \
  "  }\n" \
  "  else if (u_debug.x == 5.0)\n" \
  "  {\n" \
  "    vec3 p;\n" \
  "    c = depth_position(uv, p) ? depth_normal(uv, p) * 0.5 + 0.5 : vec3(0.0);\n" \
  "  }\n" \
  "  else if (u_debug.x == 2.0)\n" \
  "    c = vec3(remap(tex.r));\n" \
  "  else if (u_debug.x == 4.0)\n" \
  "  {\n" \
  "    c = max(c, vec3(0.0));\n" \
  "    c = encode_color(c/(1.0+c));\n" \
  "  }\n" \
  "  else if (u_debug.x == 0.0)\n" \
  "    c = encode_color(c);\n" \
  "  out_color = vec4(c, 1.0);\n" \
  "}\n"

#define LDK_RHI_GL33_SSAO_COMMON \
  "#version 330 core\n" \
  "in vec2 v_uv;\n" \
  "out vec4 out_color;\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_projection;\n" \
  "  mat4 u_inverse_projection;\n" \
  "  vec4 u_ssao; // radius, intensity, bias, stage\n" \
  "};\n" \
  "uniform sampler2D LDK_TEXTURE_1; // scene color\n" \
  "uniform sampler2D LDK_TEXTURE_2; // raw occlusion\n" \
  "uniform sampler2D LDK_TEXTURE_3; // scene depth\n" \
  LDK_RHI_GL33_DEPTH_RECONSTRUCTION_GLSL

/* Keep sample positions and depth comparisons identical on both paths. */
#define LDK_GL33_SSAO_OCCLUSION \
  "float occlusion(vec3 p, vec3 n)\n" \
  "{\n" \
  "  float radius = u_ssao.x;\n" \
  "  vec3 axis = abs(n.z) < 0.99 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);\n" \
  "  vec3 tangent = normalize(cross(axis, n));\n" \
  "  vec3 bitangent = cross(n, tangent);\n" \
  "  // Deterministic rotation per AO pixel, no frame-to-frame noise.\n" \
  "  float phase = 6.2831853 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));\n" \
  "  float blocked = 0.0;\n" \
  "  for (int i = 0; i < 16; ++i)\n" \
  "  {\n" \
  "    float f = (float(i) + 0.5) / 16.0;\n" \
  "    float z = sqrt(1.0-f);\n" \
  "    float a = phase + float(i) * 2.39996323;\n" \
  "    vec3 dir = tangent * (sqrt(f)*cos(a)) + bitangent * (sqrt(f)*sin(a)) + n*z;\n" \
  "    float scale = mix(0.25, 1.0, fract(float(i)*0.61803399 + 0.5));\n" \
  "    vec3 sample_pos = p + dir * (radius * scale);\n" \
  "    vec4 clip = u_projection * vec4(sample_pos, 1.0);\n" \
  "    if (clip.w <= 1e-8) continue;\n" \
  "    vec2 uv = clip.xy / clip.w * 0.5 + 0.5;\n" \
  "    if (any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) continue;\n" \
  "    vec3 q;\n" \
  "    if (!depth_position(uv, q)) continue;\n" \
  "    float distance_to_sample = length(q-p);\n" \
  "    float weight = 1.0 - smoothstep(radius*0.5, radius, distance_to_sample);\n" \
  "    blocked += (q.z > sample_pos.z + u_ssao.z ? 1.0 : 0.0) * weight;\n" \
  "  }\n" \
  "  return clamp(1.0 - blocked / 16.0, 0.0, 1.0);\n" \
  "}\n"

/* Precomputed spiral: f=(i+.5)/N, a=i*2.39996323,
 * scale=.25+.75*fract(i*.61803399+.5).
 * Rotate the basis once per pixel, retaining the original phase. */
#ifndef LDK_GL33_HALF_SSAO_SAMPLES
#define LDK_GL33_HALF_SSAO_SAMPLES 16
#endif
#if LDK_GL33_HALF_SSAO_SAMPLES == 16
#define LDK_GL33_HALF_KERNEL \
  "const int taps = 16;\n" \
  "const vec3 kernel[taps] = vec3[taps](\n" \
  "  vec3(0.1104854346, 0.0000000000, 0.6151568652),\n" \
  "  vec3(-0.0764296411, 0.0700158120, 0.3222666677),\n" \
  "  vec3(0.0277173198, -0.3158245616, 0.7367308729),\n" \
  "  vec3(0.1467182270, 0.1913679464, 0.4557095293),\n" \
  "  vec3(-0.5113097513, -0.0904434961, 0.8300740810),\n" \
  "  vec3(0.3426396140, -0.2179592749, 0.5610923731),\n" \
  "  vec3(-0.0672044756, 0.2499972980, 0.3129618704),\n" \
  "  vec3(-0.2744370065, -0.5284117586, 0.6338816489),\n" \
  "  vec3(0.3992860058, 0.1458186099, 0.3992924420),\n" \
  "  vec3(-0.2113473445, 0.0872411109, 0.1891286458),\n" \
  "  vec3(0.2610369502, -0.5578207965, 0.4457389602),\n" \
  "  vec3(0.1202124183, 0.3832561364, 0.2512600095),\n" \
  "  vec3(-0.7168008428, -0.4154007432, 0.4383846977),\n" \
  "  vec3(0.5838829692, -0.1283650307, 0.2572637006),\n" \
  "  vec3(-0.1994879169, 0.2837510316, 0.1115610596),\n" \
  "  vec3(-0.1047161683, -0.8080874691, 0.1463503126));\n"

#elif LDK_GL33_HALF_SSAO_SAMPLES == 12
#define LDK_GL33_HALF_KERNEL \
  "const int taps = 12;\n" \
  "const vec3 kernel[taps] = vec3[taps](\n" \
  "  vec3(0.1275775908, 0.0000000000, 0.6118406315),\n" \
  "  vec3(-0.0882533478, 0.0808472958, 0.3166616024),\n" \
  "  vec3(0.0320052041, -0.3646827913, 0.7136300941),\n" \
  "  vec3(0.1694156157, 0.2209726707, 0.4339222651),\n" \
  "  vec3(-0.5904096451, -0.1044351537, 0.7740480717),\n" \
  "  vec3(0.3956461468, -0.2516776921, 0.5097600099),\n" \
  "  vec3(-0.0776010442, 0.2886720146, 0.2749668504),\n" \
  "  vec3(-0.3168925592, -0.6101573422, 0.5325671092),\n" \
  "  vec3(0.4610557659, 0.1683768274, 0.3149661258),\n" \
  "  vec3(-0.2440428924, 0.1007373577, 0.1354378364),\n" \
  "  vec3(0.3014195069, -0.6441159740, 0.2687907064),\n" \
  "  vec3(0.1388093442, 0.4425460671, 0.0967100227));\n"

#elif LDK_GL33_HALF_SSAO_SAMPLES == 8
#define LDK_GL33_HALF_KERNEL \
  "const int taps = 8;\n" \
  "const vec3 kernel[taps] = vec3[taps](\n" \
  "  vec3(0.1562500000, 0.0000000000, 0.6051536478),\n" \
  "  vec3(-0.1080878351, 0.0990173109, 0.3051427553),\n" \
  "  vec3(0.0391982096, -0.4466433783, 0.6650255450),\n" \
  "  vec3(0.2074909064, 0.2706351452, 0.3866823581),\n" \
  "  vec3(-0.7231011849, -0.1279064189, 0.6476150802),\n" \
  "  vec3(0.4845655892, -0.3082409626, 0.3871905223),\n" \
  "  vec3(-0.0950414809, 0.3535495693, 0.1758693884),\n" \
  "  vec3(-0.3881125366, -0.7472870756, 0.2174196119));\n"

#else
#error LDK_GL33_HALF_SSAO_SAMPLES must be 8, 12 or 16
#endif

#define LDK_GL33_HALF_RAW \
  LDK_RHI_GL33_SSAO_COMMON \
  LDK_GL33_HALF_KERNEL \
  "float occlusion(vec3 p, vec3 n)\n" \
  "{\n" \
  "  float radius = u_ssao.x;\n" \
  "  vec3 axis = abs(n.z) < 0.99 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);\n" \
  "  vec3 tangent = normalize(cross(axis, n));\n" \
  "  vec3 bitangent = cross(n, tangent);\n" \
  "  // Deterministic rotation per AO pixel, no frame-to-frame noise.\n" \
  "  float phase = 6.2831853 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));\n" \
  "  float c = cos(phase), s = sin(phase);\n" \
  "  vec3 tx = (tangent*c + bitangent*s) * radius;\n" \
  "  vec3 ty = (bitangent*c - tangent*s) * radius;\n" \
  "  vec3 nz = n * radius;\n" \
  "  float blocked = 0.0;\n" \
  "  for (int i = 0; i < taps; ++i)\n" \
  "  {\n" \
  "    vec3 d = kernel[i];\n" \
  "    vec3 sample_pos = p + tx*d.x + ty*d.y + nz*d.z;\n" \
  "    vec4 clip = u_projection * vec4(sample_pos, 1.0);\n" \
  "    if (clip.w <= 1e-8) continue;\n" \
  "    vec2 uv = clip.xy / clip.w * 0.5 + 0.5;\n" \
  "    if (any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) continue;\n" \
  "    vec3 q;\n" \
  "    if (!depth_position(uv, q)) continue;\n" \
  "    float distance_to_sample = length(q-p);\n" \
  "    float weight = 1.0 - smoothstep(radius*0.5, radius, distance_to_sample);\n" \
  "    blocked += (q.z > sample_pos.z + u_ssao.z ? 1.0 : 0.0) * weight;\n" \
  "  }\n" \
  "  return clamp(1.0 - blocked / float(taps), 0.0, 1.0);\n" \
  "}\n" \
  "void main()\n" \
  "{\n" \
  "  vec3 p;\n" \
  "  if (!depth_position(v_uv, p)) {\n" \
  "    out_color = vec4(1.0, 65504.0, 0.0, 1.0);\n" \
  "    return;\n" \
  "  }\n" \
  "  out_color = vec4(occlusion(p, depth_normal(v_uv, p)), p.z, 0.0, 1.0);\n" \
  "}\n"

#define LDK_GL33_HALF_RESOLVE \
  LDK_RHI_GL33_SSAO_COMMON \
  "void main()\n" \
  "{\n" \
  "  vec4 color = texture(LDK_TEXTURE_1, v_uv);\n" \
  "  vec3 p;\n" \
  "  if (!depth_position(v_uv, p)) { out_color = color; return; }\n" \
  "  ivec2 size = textureSize(LDK_TEXTURE_2, 0);\n" \
  "  vec2 coord = v_uv * vec2(size) - 0.5;\n" \
  "  ivec2 base = ivec2(floor(coord));\n" \
  "  vec2 f = fract(coord);\n" \
  "  float sum = 0.0, weights = 0.0;\n" \
  "  float sigma = max(0.15 * u_ssao.x, 0.001);\n" \
  "  for (int y = 0; y < 2; ++y)\n" \
  "  for (int x = 0; x < 2; ++x)\n" \
  "  {\n" \
  "    ivec2 pixel = clamp(base + ivec2(x,y), ivec2(0), size-1);\n" \
  "    vec2 tap = texelFetch(LDK_TEXTURE_2, pixel, 0).rg;\n" \
  "    float dz = abs(tap.g - p.z);\n" \
  "    if (tap.g == 65504.0 || dz > u_ssao.x) continue;\n" \
  "    vec2 delta = vec2(x,y) - f;\n" \
  "    float d = dz / sigma;\n" \
  "    vec2 w = 1.0 - delta*delta;\n" \
  "    float weight = w.x * w.y * exp(-0.5*d*d);\n" \
  "    sum += tap.r * weight;\n" \
  "    weights += weight;\n" \
  "  }\n" \
  "  float ao = weights > 1e-5 ? sum/weights : 1.0;\n" \
  "  float factor = clamp(1.0 - u_ssao.y * (1.0-ao), 0.0, 1.0);\n" \
  "  out_color = vec4(color.rgb * factor, color.a);\n" \
  "}\n"

/* RGBA32F: visibility in R, view position in GBA. Sky uses a sentinel Z. */
#define LDK_RHI_GL33_SSAO_RAW \
  LDK_RHI_GL33_SSAO_COMMON \
  LDK_GL33_SSAO_OCCLUSION \
  "void main()\n" \
  "{\n" \
  "  vec3 p;\n" \
  "  if (!depth_position(v_uv, p)) {\n" \
  "    out_color = vec4(1.0, 0.0, 0.0, 1e30);\n" \
  "    return;\n" \
  "  }\n" \
  "  out_color = vec4(occlusion(p, depth_normal(v_uv, p)), p);\n" \
  "}\n"

#define LDK_RHI_GL33_SSAO_RESOLVE \
  LDK_RHI_GL33_SSAO_COMMON \
  "void main()\n" \
  "{\n" \
  "  vec3 p;\n" \
  "  bool valid = depth_position(v_uv, p);\n" \
  "  vec4 color = texture(LDK_TEXTURE_1, v_uv);\n" \
  "  if (!valid) { out_color = color; return; }\n" \
  "  // Joint bilateral filter and upsample against the full-resolution depth.\n" \
  "  ivec2 size = textureSize(LDK_TEXTURE_2, 0);\n" \
  "  vec2 coord = v_uv * vec2(size) - 0.5;\n" \
  "  ivec2 center = ivec2(floor(coord + 0.5));\n" \
  "  float sum = 0.0, weights = 0.0;\n" \
  "  float sigma = max(u_ssao.x * 0.15, 0.001);\n" \
  "  vec3 n = depth_normal(v_uv, p);\n" \
  "  for (int y = -1; y <= 1; ++y)\n" \
  "  for (int x = -1; x <= 1; ++x)\n" \
  "  {\n" \
  "    ivec2 pixel = center + ivec2(x, y);\n" \
  "    if (any(lessThan(pixel, ivec2(0))) || any(greaterThanEqual(pixel, size))) continue;\n" \
  "    vec4 tap = texelFetch(LDK_TEXTURE_2, pixel, 0);\n" \
  "    if (tap.a > 1e29) continue;\n" \
  "    vec3 q = tap.gba;\n" \
  "    float dz = dot(q-p, n) / sigma;\n" \
  "    if (abs(q.z-p.z) > u_ssao.x) continue;\n" \
  "    vec2 delta = vec2(pixel) - coord;\n" \
  "    float w = exp(-0.5 * (dot(delta,delta) + dz*dz));\n" \
  "    sum += tap.r * w;\n" \
  "    weights += w;\n" \
  "  }\n" \
  "  float ao = weights > 1e-5 ? sum / weights : 1.0;\n" \
  "  float factor = clamp(1.0 - u_ssao.y * (1.0-ao), 0.0, 1.0);\n" \
  "  out_color = vec4(color.rgb * factor, color.a);\n" \
  "}\n"

#define LDK_RHI_GL33_SSAO_PASS_FRAGMENT_SHADER \
  LDK_RHI_GL33_SSAO_COMMON \
  LDK_GL33_SSAO_OCCLUSION \
  "void main()\n" \
  "{\n" \
  "  vec3 p;\n" \
  "  bool valid = depth_position(v_uv, p);\n" \
  "  if (u_ssao.w < 0.5)\n" \
  "  {\n" \
  "    float ao = valid ? occlusion(p, depth_normal(v_uv, p)) : 1.0;\n" \
  "    out_color = vec4(ao, ao, ao, 1.0);\n" \
  "    return;\n" \
  "  }\n" \
  "  vec4 color = texture(LDK_TEXTURE_1, v_uv);\n" \
  "  if (!valid) { out_color = color; return; }\n" \
  "  // Joint bilateral filter and upsample against the full-resolution depth.\n" \
  "  ivec2 size = textureSize(LDK_TEXTURE_2, 0);\n" \
  "  vec2 coord = v_uv * vec2(size) - 0.5;\n" \
  "  ivec2 center = ivec2(floor(coord + 0.5));\n" \
  "  float sum = 0.0, weights = 0.0;\n" \
  "  float sigma = max(u_ssao.x * 0.15, 0.001);\n" \
  "  vec3 n = depth_normal(v_uv, p);\n" \
  "  for (int y = -1; y <= 1; ++y)\n" \
  "  for (int x = -1; x <= 1; ++x)\n" \
  "  {\n" \
  "    ivec2 pixel = center + ivec2(x, y);\n" \
  "    if (any(lessThan(pixel, ivec2(0))) || any(greaterThanEqual(pixel, size))) continue;\n" \
  "    vec2 uv = (vec2(pixel) + 0.5) / vec2(size);\n" \
  "    vec3 q;\n" \
  "    if (!depth_position(uv, q)) continue;\n" \
  "    float dz = dot(q-p, n) / sigma;\n" \
  "    if (abs(q.z-p.z) > u_ssao.x) continue;\n" \
  "    vec2 delta = vec2(pixel) - coord;\n" \
  "    float w = exp(-0.5 * (dot(delta,delta) + dz*dz));\n" \
  "    sum += texelFetch(LDK_TEXTURE_2, pixel, 0).r * w;\n" \
  "    weights += w;\n" \
  "  }\n" \
  "  float ao = weights > 1e-5 ? sum / weights : 1.0;\n" \
  "  float factor = clamp(1.0 - u_ssao.y * (1.0-ao), 0.0, 1.0);\n" \
  "  out_color = vec4(color.rgb * factor, color.a);\n" \
  "}\n"

#define LDK_RHI_GL33_BLOOM_EXTRACT_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" \
  "in vec2 v_uv;\n" \
  "out vec4 out_color;\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  vec4 u_direction;\n" \
  "};\n" \
  "uniform sampler2D LDK_TEXTURE_1;\n" \
  "vec3 ldk_bloom_extract(vec3 color)\n" \
  "{\n" \
  "  float brightness = max(max(color.r, color.g), color.b);\n" \
  "  float threshold = u_direction.x;\n" \
  "  float knee = max(threshold * u_direction.y, 0.00001);\n" \
  "  float soft = clamp(brightness - threshold + knee, 0.0, 2.0 * knee);\n" \
  "  soft = soft * soft / (4.0 * knee);\n" \
  "  float contribution = max(brightness - threshold, soft) /\n" \
  "      max(brightness, 0.00001);\n" \
  "  return max(color, vec3(0.0)) * contribution;\n" \
  "}\n" \
  "void main()\n" \
  "{\n" \
  "  vec2 texel = 1.0 / vec2(textureSize(LDK_TEXTURE_1, 0));\n" \
  "  vec3 color = vec3(0.0);\n" \
  "  for (int y = 0; y < 4; y++)\n" \
  "  {\n" \
  "    for (int x = 0; x < 4; x++)\n" \
  "    {\n" \
  "      vec2 offset = (vec2(float(x), float(y)) - 1.5) * texel;\n" \
  "      color += ldk_bloom_extract(texture(LDK_TEXTURE_1,\n" \
  "          v_uv + offset).rgb);\n" \
  "    }\n" \
  "  }\n" \
  "  out_color = vec4(color * 0.0625, 1.0);\n" \
  "}\n"

#define LDK_RHI_GL33_BLUR_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" \
  "in vec2 v_uv;\n" \
  "out vec4 out_color;\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  vec4 u_direction;\n" \
  "  vec4 u_dof_focus;\n" \
  "  vec4 u_dof_projection;\n" \
  "};\n" \
  "uniform sampler2D LDK_TEXTURE_1;\n" \
  "uniform sampler2D LDK_TEXTURE_2;\n" \
  LDK_RHI_GL33_DOF_COC_GLSL \
  "vec2 ldk_dof_depth_uv(vec2 uv) { return uv; }\n" \
  LDK_RHI_GL33_DOF_DISK_GLSL \
  LDK_RHI_GL33_DOF_RESOLVE_GLSL \
  "void main()\n" \
  "{\n" \
  "  if (u_direction.z > 0.5)\n" \
  "  {\n" \
  "    out_color = ldk_dof_resolve(LDK_TEXTURE_1, LDK_TEXTURE_2, v_uv,\n" \
  "        u_dof_focus, u_dof_projection, u_direction.w, u_direction.z > 1.5);\n" \
  "    return;\n" \
  "  }\n" \
  "  vec2 direction = u_direction.xy;\n" \
  "  vec4 color = texture(LDK_TEXTURE_1, v_uv) * 0.2270270270;\n" \
  "  color += texture(LDK_TEXTURE_1, v_uv + direction * 1.3846153846) *\n" \
  "      0.3162162162;\n" \
  "  color += texture(LDK_TEXTURE_1, v_uv - direction * 1.3846153846) *\n" \
  "      0.3162162162;\n" \
  "  color += texture(LDK_TEXTURE_1, v_uv + direction * 3.2307692308) *\n" \
  "      0.0702702703;\n" \
  "  color += texture(LDK_TEXTURE_1, v_uv - direction * 3.2307692308) *\n" \
  "      0.0702702703;\n" \
  "  out_color = color;\n" \
  "}\n"

/* Builtin water shaders. */

#define LDK_RHI_GL33_WATER_PASS_VERTEX_SHADER \
  "#version 330 core\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_view_projection;\n" \
  "  mat4 u_inverse_view_projection;\n" \
  "  vec4 u_camera_time;\n" \
  "  vec4 u_viewport;\n" \
  "  vec4 u_shallow_color;\n" \
  "  vec4 u_deep_color;\n" \
  "  vec4 u_foam_color;\n" \
  "  vec4 u_waves[3];\n" \
  "  vec4 u_speeds;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_foam;\n" \
  "  vec4 u_shore;\n" \
  "  vec4 u_sun_direction;\n" \
  "  vec4 u_sun_color;\n" \
  "  vec4 u_ambient;\n" \
  "  vec4 u_texture_flags;\n" \
  "  vec4 u_noise;\n" \
  "  vec4 u_foam_detail;\n" \
  "  vec4 u_caustics;\n" \
  "  vec4 u_fog_color;\n" \
  "  vec4 u_fog_params;\n" \
  "  vec4 u_wave_fade;\n" \
  "  vec4 u_lakes;\n" \
  "  vec4 u_lake_uv;\n" \
  "  vec4 u_environment;\n" \
  "};\n" \
  "const float LDK_WATER_TAU = 6.283185307179586;\n" \
  "float ldk_water_height(vec2 p)\n" \
  "{\n" \
  "  float h = u_viewport.z;\n" \
  "  for (int i = 0; i < 3; ++i)\n" \
  "  {\n" \
  "    float k = LDK_WATER_TAU / u_waves[i].w;\n" \
  "    float phase = k * (dot(p, u_waves[i].xy) -\n" \
  "        u_speeds[i] * u_camera_time.w);\n" \
  "    h += u_waves[i].z * sin(phase);\n" \
  "  }\n" \
  "  return h;\n" \
  "}\n" \
  "vec2 ldk_water_gradient(vec2 p)\n" \
  "{\n" \
  "  vec2 gradient = vec2(0.0);\n" \
  "  for (int i = 0; i < 3; ++i)\n" \
  "  {\n" \
  "    float k = LDK_WATER_TAU / u_waves[i].w;\n" \
  "    float phase = k * (dot(p, u_waves[i].xy) -\n" \
  "        u_speeds[i] * u_camera_time.w);\n" \
  "    gradient += u_waves[i].xy * (u_waves[i].z * k * cos(phase));\n" \
  "  }\n" \
  "  return gradient;\n" \
  "}\n" \
  "layout(location = 0) in vec3 a_position;\n" \
  "out vec3 v_world_position;\n" \
  "uniform sampler2D LDK_TEXTURE_12; // Filled island silhouette.\n" \
  "float ldk_water_silhouette(vec2 p)\n" \
  "{\n" \
  "  if (u_lakes.x < 0.5) return 0.0;\n" \
  "  vec2 uv = (p - u_lake_uv.xy) * u_lake_uv.zw;\n" \
  "  if (any(lessThan(uv, vec2(0.0))) ||\n" \
  "      any(greaterThanEqual(uv, vec2(1.0)))) return 0.0;\n" \
  "  ivec2 size_px = textureSize(LDK_TEXTURE_12, 0);\n" \
  "  ivec2 texel = clamp(ivec2(uv * vec2(size_px)),\n" \
  "      ivec2(0), size_px - ivec2(1));\n" \
  "  return texelFetch(LDK_TEXTURE_12, texel, 0).r;\n" \
  "}\n" \
  "float ldk_water_wave_fade(vec2 p)\n" \
  "{\n" \
  "  return 1.0 - ldk_water_silhouette(p);\n" \
  "}\n" \
  "void main()\n" \
  "{\n" \
  "  float fade = ldk_water_wave_fade(a_position.xz);\n" \
  "  float height = u_viewport.z + fade *\n" \
  "      (ldk_water_height(a_position.xz) - u_viewport.z);\n" \
  "  v_world_position = vec3(a_position.x, height, a_position.z);\n" \
  "  gl_Position = u_view_projection * vec4(v_world_position, 1.0);\n" \
  "}\n"

#define LDK_RHI_GL33_WATER_PASS_FRAGMENT_SHADER \
  "#version 330 core\n" \
  "layout(std140) uniform LDK_UBO_0\n" \
  "{\n" \
  "  mat4 u_view_projection;\n" \
  "  mat4 u_inverse_view_projection;\n" \
  "  vec4 u_camera_time;\n" \
  "  vec4 u_viewport;\n" \
  "  vec4 u_shallow_color;\n" \
  "  vec4 u_deep_color;\n" \
  "  vec4 u_foam_color;\n" \
  "  vec4 u_waves[3];\n" \
  "  vec4 u_speeds;\n" \
  "  vec4 u_surface;\n" \
  "  vec4 u_foam;\n" \
  "  vec4 u_shore;\n" \
  "  vec4 u_sun_direction;\n" \
  "  vec4 u_sun_color;\n" \
  "  vec4 u_ambient;\n" \
  "  vec4 u_texture_flags;\n" \
  "  vec4 u_noise;\n" \
  "  vec4 u_foam_detail;\n" \
  "  vec4 u_caustics;\n" \
  "  vec4 u_fog_color;\n" \
  "  vec4 u_fog_params;\n" \
  "  vec4 u_wave_fade;\n" \
  "  vec4 u_lakes;\n" \
  "  vec4 u_lake_uv;\n" \
  "  vec4 u_environment;\n" \
  "};\n" LDK_GL33_FOG_FACTOR_GLSL \
  "const float LDK_WATER_TAU = 6.283185307179586;\n" \
  "uniform sampler2D LDK_TEXTURE_1;  // Opaque depth, nearest/clamp.\n" \
  "uniform sampler2D LDK_TEXTURE_6;  // Tangent-space normal, RGB.\n" \
  "uniform sampler2D LDK_TEXTURE_9;  // Foam mask, R.\n" \
  "uniform sampler2D LDK_TEXTURE_10; // Noise, R.\n" \
  "uniform sampler2D LDK_TEXTURE_11; // Caustics mask, R.\n" \
  "uniform samplerCube LDK_TEXTURE_14; // Scene environment.\n" \
  "in vec3 v_world_position;\n" \
  "out vec4 out_color;\n" \
  "uniform sampler2D LDK_TEXTURE_12; // Filled island silhouette.\n" \
  "float ldk_water_silhouette(vec2 p)\n" \
  "{\n" \
  "  if (u_lakes.x < 0.5) return 0.0;\n" \
  "  vec2 uv = (p - u_lake_uv.xy) * u_lake_uv.zw;\n" \
  "  if (any(lessThan(uv, vec2(0.0))) ||\n" \
  "      any(greaterThanEqual(uv, vec2(1.0)))) return 0.0;\n" \
  "  ivec2 size_px = textureSize(LDK_TEXTURE_12, 0);\n" \
  "  ivec2 texel = clamp(ivec2(uv * vec2(size_px)),\n" \
  "      ivec2(0), size_px - ivec2(1));\n" \
  "  return texelFetch(LDK_TEXTURE_12, texel, 0).r;\n" \
  "}\n" \
  "float ldk_water_wave_fade(vec2 p)\n" \
  "{\n" \
  "  return 1.0 - ldk_water_silhouette(p);\n" \
  "}\n" \
  "\n" \
  "vec2 ldk_water_gradient(vec2 p)\n" \
  "{\n" \
  "  vec2 gradient = vec2(0.0);\n" \
  "  for (int i = 0; i < 3; ++i)\n" \
  "  {\n" \
  "    float k = LDK_WATER_TAU / u_waves[i].w;\n" \
  "    float phase = k * (dot(p, u_waves[i].xy) -\n" \
  "        u_speeds[i] * u_camera_time.w);\n" \
  "    gradient += u_waves[i].xy * (u_waves[i].z * k * cos(phase));\n" \
  "  }\n" \
  "  return gradient;\n" \
  "}\n" \
  "\n" \
  "vec2 ldk_water_noise(vec2 world_xz)\n" \
  "{\n" \
  "  if (u_texture_flags.z < 0.5)\n" \
  "    return vec2(0.0);\n" \
  "  vec2 uv = (world_xz + u_camera_time.w * u_noise.y * vec2(0.8, -0.6)) /\n" \
  "      u_noise.x;\n" \
  "  return vec2(texture(LDK_TEXTURE_10, uv).r,\n" \
  "      texture(LDK_TEXTURE_10, uv + vec2(0.37, 0.71)).r) - 0.5;\n" \
  "}\n" \
  "\n" \
  "vec2 ldk_water_detail(vec2 world_xz, vec2 distortion)\n" \
  "{\n" \
  "  float time = u_camera_time.w * u_speeds.w / u_surface.x;\n" \
  "  if (u_texture_flags.x > 0.5)\n" \
  "  {\n" \
  "    vec2 uv = world_xz / u_surface.x;\n" \
  "    vec3 a = texture(LDK_TEXTURE_6,\n" \
  "        uv + time * vec2(0.8, 0.6) + distortion).xyz * 2.0 - 1.0;\n" \
  "    vec3 b = texture(LDK_TEXTURE_6,\n" \
  "        uv * 1.37 - time * vec2(0.6, 0.8) - distortion).xyz * 2.0 - 1.0;\n" \
  "    // Map XY is the XZ tangent plane; map Z points out of the water.\n" \
  "    return -0.5 * u_surface.y *\n" \
  "        (a.xy / max(a.z, 0.2) + b.xy / max(b.z, 0.2));\n" \
  "  }\n" \
  "  vec2 p = world_xz * (LDK_WATER_TAU / u_surface.x);\n" \
  "  time *= LDK_WATER_TAU;\n" \
  "  vec2 a = vec2(cos(p.x + time) * cos(p.y * 0.77 - time),\n" \
  "      -0.77 * sin(p.x + time) * sin(p.y * 0.77 - time));\n" \
  "  vec2 b = vec2(0.63 * cos(p.x * 0.63 - time * 0.8),\n" \
  "      0.91 * cos(p.y * 0.91 + time * 0.6));\n" \
  "  return u_surface.y * (a + b * 0.5);\n" \
  "}\n" \
  "\n" \
  "vec3 ldk_water_scene_position(vec2 screen_uv, float depth)\n" \
  "{\n" \
  "  if (depth >= 1.0)\n" \
  "    return v_world_position - vec3(0.0, u_viewport.w, 0.0);\n" \
  "  screen_uv = clamp(screen_uv, u_viewport.xy * 0.5,\n" \
  "      vec2(1.0) - u_viewport.xy * 0.5);\n" \
  "  vec4 h = u_inverse_view_projection *\n" \
  "      vec4(screen_uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);\n" \
  "  return h.xyz / h.w;\n" \
  "}\n" \
  "\n" \
  "// Probe the opaque depth along the water plane, including beyond the\n" \
  "// submerged wall's screen footprint. All distances remain in world XZ.\n" \
  "vec4 ldk_water_contact_sample(vec3 surface)\n" \
  "{\n" \
  "  vec4 clip = u_view_projection * vec4(surface, 1.0);\n" \
  "  if (clip.w <= 0.0)\n" \
  "    return vec4(0.0, 0.0, 0.0, -1.0);\n" \
  "  vec3 ndc = clip.xyz / clip.w;\n" \
  "  vec2 uv = ndc.xy * 0.5 + 0.5;\n" \
  "  if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))) ||\n" \
  "      ndc.z < -1.0 || ndc.z > 1.0)\n" \
  "    return vec4(0.0, 0.0, 0.0, -1.0);\n" \
  "  uv = (floor(uv / u_viewport.xy) + 0.5) * u_viewport.xy;\n" \
  "  float depth = textureLod(LDK_TEXTURE_1, uv, 0.0).r;\n" \
  "  vec3 position = ldk_water_scene_position(uv, depth);\n" \
  "  float side = u_camera_time.y >= surface.y ? 1.0 : -1.0;\n" \
  "  // Reconstruct at the sampled texel centre before testing the water " \
  "plane.\n" \
  "  // Comparing snapped scene depth with an unsnapped probe causes false " \
  "foam.\n" \
  "  bool blocked = depth < 1.0 && (position.y - surface.y) * side > 0.0;\n" \
  "  return vec4(position, blocked ? 1.0 : 0.0);\n" \
  "}\n" \
  "\n" \
  "float ldk_water_contact_distance(float range, float height_tolerance)\n" \
  "{\n" \
  "  float distance = range;\n" \
  "  if (range <= 0.0)\n" \
  "    return distance;\n" \
  "  const vec2 directions[8] = vec2[8](\n" \
  "      vec2(1.0, 0.0), vec2(0.707107, 0.707107),\n" \
  "      vec2(0.0, 1.0), vec2(-0.707107, 0.707107),\n" \
  "      vec2(-1.0, 0.0), vec2(-0.707107, -0.707107),\n" \
  "      vec2(0.0, -1.0), vec2(0.707107, -0.707107));\n" \
  "  for (int i = 0; i < 8; ++i)\n" \
  "  {\n" \
  "    vec3 direction = vec3(directions[i].x, 0.0, directions[i].y);\n" \
  "    float high = range;\n" \
  "    vec4 hit = ldk_water_contact_sample(v_world_position + direction * " \
  "high);\n" \
  "    if (hit.w < 0.5)\n" \
  "    {\n" \
  "      high = range * 0.5;\n" \
  "      hit = ldk_water_contact_sample(v_world_position + direction * " \
  "high);\n" \
  "      if (hit.w < 0.5)\n" \
  "        continue;\n" \
  "    }\n" \
  "    float low = 0.0;\n" \
  "    for (int j = 0; j < 6; ++j)\n" \
  "    {\n" \
  "      float middle = (low + high) * 0.5;\n" \
  "      vec4 probe = ldk_water_contact_sample(v_world_position + direction " \
  "* middle);\n" \
  "      if (probe.w > 0.5)\n" \
  "      {\n" \
  "        high = middle;\n" \
  "        hit = probe;\n" \
  "      }\n" \
  "      else\n" \
  "        low = middle;\n" \
  "    }\n" \
  "    // An occluder silhouette above the surface is not a water contact.\n" \
  "    if (abs(hit.y - v_world_position.y) <= height_tolerance)\n" \
  "      distance = min(distance, length(hit.xz - v_world_position.xz));\n" \
  "  }\n" \
  "  return distance;\n" \
  "}\n" \
  "\n" \
  "void main()\n" \
  "{\n" \
  "  vec2 screen_uv = gl_FragCoord.xy * u_viewport.xy;\n" \
  "  float scene_depth = texture(LDK_TEXTURE_1, screen_uv).r;\n" \
  "  float left_depth = textureOffset(LDK_TEXTURE_1, screen_uv, ivec2(-1, " \
  "0)).r;\n" \
  "  float right_depth = textureOffset(LDK_TEXTURE_1, screen_uv, ivec2(1, " \
  "0)).r;\n" \
  "  float down_depth = textureOffset(LDK_TEXTURE_1, screen_uv, ivec2(0, " \
  "-1)).r;\n" \
  "  float up_depth = textureOffset(LDK_TEXTURE_1, screen_uv, ivec2(0, " \
  "1)).r;\n" \
  "  float neighbour_depth = max(max(left_depth, right_depth),\n" \
  "      max(down_depth, up_depth));\n" \
  "  bool has_bottom = scene_depth < 1.0;\n" \
  "  vec3 bottom = ldk_water_scene_position(screen_uv, scene_depth);\n" \
  "  // Central differences use the same neighbours for every pixel, " \
  "avoiding\n" \
  "  // the 2x2 normal blocks produced by quad derivatives of scene depth.\n" \
  "  vec3 dx = ldk_water_scene_position(screen_uv + vec2(u_viewport.x, " \
  "0.0),\n" \
  "      right_depth) - ldk_water_scene_position(\n" \
  "      screen_uv - vec2(u_viewport.x, 0.0), left_depth);\n" \
  "  vec3 dy = ldk_water_scene_position(screen_uv + vec2(0.0, " \
  "u_viewport.y),\n" \
  "      up_depth) - ldk_water_scene_position(\n" \
  "      screen_uv - vec2(0.0, u_viewport.y), down_depth);\n" \
  "  vec3 bottom_cross = cross(dx, dy);\n" \
  "  vec3 bottom_normal = bottom_cross /\n" \
  "      max(length(bottom_cross), 1e-6);\n" \
  "  if (bottom_normal.y < 0.0)\n" \
  "    bottom_normal = -bottom_normal;\n" \
  "  bool valid_contact = has_bottom && neighbour_depth < 1.0;\n" \
  "  float water_depth = has_bottom\n" \
  "      ? max(v_world_position.y - bottom.y, 0.0) : u_viewport.w;\n" \
  "  float depth_mix = smoothstep(0.0, u_viewport.w, water_depth);\n" \
  "  vec4 color = mix(u_shallow_color, u_deep_color, depth_mix);\n" \
  "\n" \
  "  vec2 noise = ldk_water_noise(v_world_position.xz);\n" \
  "  vec2 distortion = noise * u_noise.z;\n" \
  "  float wave_fade = ldk_water_wave_fade(v_world_position.xz);\n" \
  "  vec2 gradient = wave_fade *\n" \
  "      (ldk_water_gradient(v_world_position.xz) +\n" \
  "      ldk_water_detail(v_world_position.xz, distortion));\n" \
  "  vec3 normal = normalize(vec3(-gradient.x, 1.0, -gradient.y));\n" \
  "  vec3 view_direction = normalize(u_camera_time.xyz - v_world_position);\n" \
  "  vec3 sun_direction = u_sun_color.a > 0.0\n" \
  "      ? normalize(-u_sun_direction.xyz) : vec3(0.0, 1.0, 0.0);\n" \
  "  vec3 sun = u_sun_color.rgb * u_sun_color.a;\n" \
  "  vec3 light = u_ambient.rgb * u_ambient.a +\n" \
  "      sun * (0.35 + 0.65 * max(dot(normal, sun_direction), 0.0));\n" \
  "  // Use the material roughness convention and the same GGX/Smith model.\n" \
  "  float roughness = clamp(sqrt(2.0 / (max(u_surface.w, 1.0) + 2.0)),\n" \
  "      0.045, 1.0);\n" \
  "  float ndotv = clamp(dot(normal, view_direction), 0.0, 1.0);\n" \
  "  float ndotl = clamp(dot(normal, sun_direction), 0.0, 1.0);\n" \
  "  float specular_strength = max(u_surface.z, 0.0);\n" \
  "  vec3 direct_reflection = vec3(0.0);\n" \
  "  vec3 half_vector = sun_direction + view_direction;\n" \
  "  float half_len_sq = dot(half_vector, half_vector);\n" \
  "  if (u_sun_color.a > 0.0 && ndotl > 0.0 && ndotv > 0.0 &&\n" \
  "      specular_strength > 0.0 && half_len_sq > 1e-8)\n" \
  "  {\n" \
  "    vec3 h = half_vector * inversesqrt(half_len_sq);\n" \
  "    float ndoth = clamp(dot(normal, h), 0.0, 1.0);\n" \
  "    float vdoth = clamp(dot(view_direction, h), 0.0, 1.0);\n" \
  "    float alpha = roughness * roughness;\n" \
  "    float alpha_sq = alpha * alpha;\n" \
  "    float ndoth_sq = ndoth * ndoth;\n" \
  "    float d = (1.0 - ndoth_sq) + ndoth_sq * alpha_sq;\n" \
  "    float distribution = alpha_sq / (3.14159265 * d * d);\n" \
  "    float gv = ndotl * sqrt(ndotv * ndotv * (1.0 - alpha_sq) + alpha_sq);\n" \
  "    float gl = ndotv * sqrt(ndotl * ndotl * (1.0 - alpha_sq) + alpha_sq);\n" \
  "    float visibility = 0.5 / max(gv + gl, 1e-6);\n" \
  "    float fresnel = 0.02 + 0.98 * pow(1.0 - vdoth, 5.0);\n" \
  "    direct_reflection = sun * ndotl * (3.14159265 * distribution *\n" \
  "        visibility * fresnel * specular_strength);\n" \
  "  }\n" \
  "  float edge_fade = 1.0;\n" \
  "  if (has_bottom && u_foam.w > 0.0)\n" \
  "    edge_fade = smoothstep(0.0, u_foam.w, water_depth);\n" \
  "  color.a *= edge_fade;\n" \
  "  color.rgb *= light;\n" \
  "  vec3 environment_reflection = vec3(0.0);\n" \
  "  float reflection_alpha = 0.0;\n" \
  "  if (u_environment.x > 0.0 && ndotv > 0.0 &&\n" \
  "      (specular_strength > 0.0 || u_environment.z > 0.0))\n" \
  "  {\n" \
  "    float fresnel = 0.02 + 0.98 * pow(1.0 - ndotv, 5.0);\n" \
  "    float reflectivity = clamp(fresnel * specular_strength, 0.0, 1.0);\n" \
  "    // Artistic floor preserves the angular response above the minimum.\n" \
  "    reflectivity = mix(clamp(u_environment.z, 0.0, 1.0), 1.0, reflectivity);\n" \
  "    vec3 reflected = reflect(-view_direction, normal);\n" \
  "    float weight = reflectivity * edge_fade;\n" \
  "    environment_reflection = textureLod(LDK_TEXTURE_14, reflected,\n" \
  "        roughness * u_environment.y).rgb * weight * u_environment.x;\n" \
  "    // Use the same reflectivity for the reflected and transmitted portions.\n" \
  "    // HDR intensity above one increases radiance without increasing coverage.\n" \
  "    reflection_alpha = weight * min(u_environment.x, 1.0);\n" \
  "  }\n" \
  "  direct_reflection *= edge_fade;\n" \
  "\n" \
  "  // Project on the reconstructed seabed, not on the moving water plane.\n" \
  "  // This is an additive transmitted-light approximation, not ray " \
  "tracing.\n" \
  "  vec2 bottom_distortion = ldk_water_noise(bottom.xz) * u_noise.z;\n" \
  "  vec2 caustics_uv = bottom.xz / u_caustics.x;\n" \
  "  float caustics_time = u_camera_time.w * u_caustics.z / u_caustics.x;\n" \
  "  float caustics_a = texture(LDK_TEXTURE_11,\n" \
  "      caustics_uv + caustics_time * vec2(0.8, 0.6) + " \
  "bottom_distortion).r;\n" \
  "  float caustics_b = texture(LDK_TEXTURE_11,\n" \
  "      caustics_uv * 1.17 - caustics_time * vec2(0.6, 0.8) -\n" \
  "      bottom_distortion).r;\n" \
  "  float caustics_fade = 1.0 - smoothstep(0.0, u_caustics.w, " \
  "water_depth);\n" \
  "  float caustics = valid_contact && u_texture_flags.w > 0.5\n" \
  "      ? min(caustics_a, caustics_b) * u_caustics.y * caustics_fade *\n" \
  "          smoothstep(0.0, 0.08, water_depth) * max(bottom_normal.y, 0.0)\n" \
  "      : 0.0;\n" \
  "  vec3 transmitted_light = sun * caustics * (1.0 - color.a);\n" \
  "\n" \
  "  // Shore waves use vertical depth; contact foam follows the " \
  "intersection\n" \
  "  // contour on the water surface, with world-space width and texture " \
  "UVs.\n" \
  "  float shore_slope = smoothstep(0.02, 0.10, length(bottom_normal.xz));\n" \
  "  vec2 foam_uv = (v_world_position.xz +\n" \
  "      u_camera_time.w * u_noise.w * vec2(0.8, -0.6)) / u_foam.z + " \
  "distortion;\n" \
  "  float foam_sample = u_texture_flags.y > 0.5\n" \
  "      ? texture(LDK_TEXTURE_9, foam_uv).r : 1.0;\n" \
  "  float foam_aa = clamp(fwidth(foam_sample), 0.006, 0.10);\n" \
  "  float contact_range = max(u_foam.x, 1e-4) * (1.0 + noise.x * 0.5);\n" \
  "  float surface_pattern = smoothstep(u_foam_detail.x - foam_aa,\n" \
  "      u_foam_detail.x + foam_aa, foam_sample);\n" \
  "  float phase = LDK_WATER_TAU *\n" \
  "      (water_depth + u_camera_time.w * u_shore.z) / u_shore.y + noise.x;\n" \
  "  float crest = 0.5 + 0.5 * cos(phase);\n" \
  "  float crest_aa = clamp(fwidth(crest), 0.01, 0.15);\n" \
  "  float band = smoothstep(0.78 - crest_aa, 0.96 + crest_aa, crest);\n" \
  "  float pixel_size = max(length(dFdx(v_world_position)),\n" \
  "      length(dFdy(v_world_position)));\n" \
  "  float view_slope = abs(view_direction.y) /\n" \
  "      max(length(view_direction.xz), 0.125);\n" \
  "  float search_range = max(u_foam.x, 0.0) * 1.25;\n" \
  "  float height_tolerance = max(0.01,\n" \
  "      search_range * 0.05 + pixel_size * view_slope * 0.5);\n" \
  "  // All derivatives/implicit texture reads precede this varying " \
  "discard.\n" \
  "  // The contour probes use explicit LOD and cannot affect opaque depth.\n" \
  "  if (gl_FragCoord.z > scene_depth)\n" \
  "    discard;\n" \
  "  float contact_distance = search_range;\n" \
  "  if (u_foam.y > 0.0)\n" \
  "    contact_distance = ldk_water_contact_distance(search_range, " \
  "height_tolerance);\n" \
  "  float cutoff = max(0.05, u_foam_detail.x *\n" \
  "      mix(0.25, 1.0, clamp(contact_distance / contact_range, 0.0, " \
  "1.0)));\n" \
  "  float contact_pattern = smoothstep(cutoff - foam_aa, cutoff + foam_aa,\n" \
  "      foam_sample);\n" \
  "  float contact = u_foam.x > 0.0\n" \
  "      ? (1.0 - smoothstep(contact_range * 0.55, contact_range, " \
  "contact_distance)) *\n" \
  "          contact_pattern * u_foam.y : 0.0;\n" \
  "  if (u_lakes.x > 0.5 && u_lakes.y > 0.0)\n" \
  "  {\n" \
  "    float shallow = smoothstep(0.0, u_lakes.y, water_depth);\n" \
  "    contact *= mix(1.0, shallow,\n" \
  "        ldk_water_silhouette(v_world_position.xz));\n" \
  "  }\n" \
  "  float surf = u_shore.x > 0.0\n" \
  "      ? band *\n" \
  "          (1.0 - smoothstep(0.0, u_shore.x, water_depth)) *\n" \
  "          surface_pattern * u_shore.w * shore_slope *\n" \
  "          smoothstep(0.2, 0.6, bottom_normal.y) : 0.0;\n" \
  "  float surface_foam = u_texture_flags.y > 0.5\n" \
  "      ? surface_pattern * u_foam_detail.y : 0.0;\n" \
  "  float foam = clamp(max(surface_foam, max(contact,\n" \
  "      valid_contact ? surf : 0.0)), 0.0, 1.0);\n" \
  "  vec3 foam_light = u_ambient.rgb * u_ambient.a + sun;\n" \
  "\n" \
  "  // Reflection covers the transmitted scene independently of water opacity.\n" \
  "  // Direct highlights remain additive, including on clear water.\n" \
  "  float water_alpha = reflection_alpha + color.a * (1.0 - reflection_alpha);\n" \
  "  vec3 water_rgb = (color.rgb * color.a + transmitted_light) *\n" \
  "      (1.0 - reflection_alpha) + environment_reflection + direct_reflection;\n" \
  "  float foam_alpha = foam * u_foam_color.a;\n" \
  "  color.rgb = water_rgb * (1.0 - foam_alpha) +\n" \
  "      u_foam_color.rgb * foam_light * foam_alpha;\n" \
  "  color.a = foam_alpha + water_alpha * (1.0 - foam_alpha);\n" \
  "  float fog = ldk_fog_factor(v_world_position,\n" \
  "      u_camera_time.xyz, u_fog_params);\n" \
  "  color.rgb = mix(color.rgb, u_fog_color.rgb * color.a, fog);\n" \
  "  out_color = color;\n" \
  "  if (u_wave_fade.w > 0.5)\n" \
  "    out_color = vec4(1.0 - wave_fade, 0.0, wave_fade, 1.0);\n" \
  "}\n"

#endif // LDK_RHI_GL33_SHADERS_H
