#include "ldk_editor_undo_property.h"
#include "../scene/ldk_editor_scene_ops.h"
#include "../ldk_editor_terrain.h"
#include <ldk_material_asset.h>
#include <ldk_property.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_instanced_mesh_source.h>
#include <component/ldk_collider.h>
#include <module/ldk_ecs.h>
#include <stdx/stdx_array.h>
#include <stdlib.h>
#include <string.h>

/* Undo identities use the versioned entity handle and reflected field offset. */
size_t ldki_editor_undo_field_size(
    const LDKComponentFieldMeta *field)
{
  if (!ldk_property_field_supported(field))
  {
    return 0;
  }
  switch (field->type)
  {
  case LDK_FIELD_BOOL: return sizeof(bool);
  case LDK_FIELD_I32: return sizeof(i32);
  case LDK_FIELD_U32: return sizeof(u32);
  case LDK_FIELD_U64: return sizeof(u64);
  case LDK_FIELD_FLOAT: return sizeof(float);
  case LDK_FIELD_VEC2: return sizeof(Vec2);
  case LDK_FIELD_VEC3: return sizeof(Vec3);
  case LDK_FIELD_VEC4: return sizeof(Vec4);
  case LDK_FIELD_QUAT: return sizeof(Quat);
  case LDK_FIELD_STRING: return sizeof(XSmallstr);
  case LDK_FIELD_ENUM:
    return field->enum_meta ? field->enum_meta->size : 0;
  default: return 0;
  }
}

/* System fields use the full 64-bit system ID as owner, and a zero
 * component type in the upper 32 bits of the property key. The data is
 * resolved on demand rather than retaining the address of a scene system. */
static const LDKComponentFieldMeta *s_editor_undo_system_field_resolve(
    LDKEditorContext *editor, LDKEditorUndoKey key, LDKFieldType type,
    size_t size, void **out_field)
{
  const LDKSystemMeta *meta;
  LDKSceneSystems *systems;
  void *data;
  u32 system_index;
  u32 offset = (u32)key.property;

  if (!editor || editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      key.owner == 0 || (key.property >> 32) != 0 ||
      !(meta = ldki_editor_scene_system_meta(ldk_game_get(), key.owner)) ||
      !meta->fields || size == 0 || size > meta->size ||
      offset > meta->size - size ||
      !(systems = ldki_editor_scene_systems_current(editor)) ||
      !ldki_editor_scene_system_index(systems, key.owner, &system_index) ||
      !systems->data_sizes || systems->data_sizes[system_index] != meta->size ||
      !(data = ldk_scene_systems_data_get(systems, key.owner)))
  {
    return NULL;
  }

  for (u32 i = 0; i < meta->field_count; ++i)
  {
    const LDKComponentFieldMeta *field = &meta->fields[i];
    if (field->offset == offset && field->type == type &&
        ldki_editor_undo_field_size(field) == size)
    {
      if (out_field)
      {
        *out_field = (u8 *)data + offset;
      }
      return field;
    }
  }
  return NULL;
}

static const LDKComponentFieldMeta *s_editor_undo_field_resolve(
    LDKEditorUndoKey key, LDKFieldType type, size_t size,
    LDKEntity *out_entity, u32 *out_component, void **out_field)
{
  LDKECS *ecs = ldk_module_get(LDK_MODULE_ECS);
  LDKEntity entity = {(u32)key.owner, (u32)(key.owner >> 32)};
  u32 component_type = (u32)(key.property >> 32);
  u32 offset = (u32)key.property;
  const LDKComponentMeta *meta;
  void *component;
  if (!ecs || !ldk_entity_is_alive(&ecs->entity, entity) ||
      !(meta = ldk_property_component_meta(component_type)) ||
      !(component = ldk_ecs_component_get(entity, component_type)))
  {
    return NULL;
  }
  for (u32 i = 0; i < meta->field_count; ++i)
  {
    const LDKComponentFieldMeta *field = &meta->fields[i];
    if (field->offset == offset && field->type == type &&
        ldki_editor_undo_field_size(field) == size &&
        size && size <= meta->size && offset <= meta->size - size)
    {
      if (out_entity) *out_entity = entity;
      if (out_component) *out_component = component_type;
      if (out_field) *out_field = (u8 *)component + offset;
      return field;
    }
  }
  return NULL;
}

static u32 s_editor_undo_material_domain(LDKEditorUndoKey key)
{
  return (u32)(key.property >> 32);
}

/* Builtin component IDs overlap the material domains. Match the stored
 * representation too, so Transform and Camera fields remain distinguishable. */
static bool s_editor_undo_material_key_matches(
    LDKEditorUndoKey key, LDKFieldType type, size_t size)
{
  u32 domain = s_editor_undo_material_domain(key);
  return type == LDK_FIELD_ASSET_MATERIAL &&
      size == sizeof(LDKMaterialDesc) &&
      (domain == LDK_EDITOR_UNDO_MATERIAL_ASSET ||
          domain == LDK_EDITOR_UNDO_MATERIAL_MESH ||
          domain == LDK_EDITOR_UNDO_MATERIAL_INSTANCED_MESH);
}

static LDKMeshSource *s_editor_undo_material_mesh(
    LDKEditorUndoKey key, u32 domain)
{
  LDKECS *ecs = ldk_module_get(LDK_MODULE_ECS);
  LDKEntity entity = {(u32)key.owner, (u32)(key.owner >> 32)};
  u32 type = domain == LDK_EDITOR_UNDO_MATERIAL_INSTANCED_MESH
      ? LDK_COMPONENT_TYPE_INSTANCED_MESH_SOURCE
      : LDK_COMPONENT_TYPE_MESH_SOURCE;
  void *component;

  if (!ecs || !ldk_entity_is_alive(&ecs->entity, entity) ||
      !(component = ldk_ecs_component_get(entity, type)))
  {
    return NULL;
  }

  return domain == LDK_EDITOR_UNDO_MATERIAL_INSTANCED_MESH
      ? &((LDKInstancedMeshSource *)component)->source
      : (LDKMeshSource *)component;
}

static const LDKMaterialDesc *s_editor_undo_material_resolve(
    LDKEditorContext *editor, LDKEditorUndoKey key,
    LDKFieldType type, size_t size)
{
  u32 domain = s_editor_undo_material_domain(key);
  LDKAssetManager *assets;
  const LDKAssetMaterialData *data;
  LDKMeshSource *mesh;
  u32 slot;

  if (!editor || editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      type != LDK_FIELD_ASSET_MATERIAL || size != sizeof(LDKMaterialDesc))
  {
    return NULL;
  }

  if (domain == LDK_EDITOR_UNDO_MATERIAL_ASSET)
  {
    LDKAssetMaterial asset = ldk_asset_material_null();
    asset.h.index = (u32)key.owner;
    asset.h.version = (u32)(key.owner >> 32);
    assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    data = assets ? ldk_asset_manager_material_get_const(assets, asset) : NULL;
    return data && !data->is_missing ? &data->descriptor : NULL;
  }

  if (domain != LDK_EDITOR_UNDO_MATERIAL_MESH &&
      domain != LDK_EDITOR_UNDO_MATERIAL_INSTANCED_MESH)
  {
    return NULL;
  }

  slot = (u32)key.property;
  mesh = s_editor_undo_material_mesh(key, domain);
  if (!mesh || slot >= ldk_mesh_source_material_count(mesh))
  {
    return NULL;
  }

  if (slot == 0u)
  {
    return mesh->material_revision == 0 &&
        x_handle_is_null(mesh->material_asset.h) ? &mesh->material : NULL;
  }
  const LDKMeshSourceMaterialBinding *binding =
      ldk_mesh_source_additional_material_binding_const(mesh, slot);
  return binding && binding->material_revision == 0 &&
      x_handle_is_null(binding->material_asset.h) ? &binding->material : NULL;
}

static bool s_editor_undo_material_apply(LDKEditorContext *editor,
    LDKEditorUndoKey key, LDKFieldType type, const void *value, size_t size)
{
  u32 domain = s_editor_undo_material_domain(key);
  if (!value || !s_editor_undo_material_resolve(editor, key, type, size))
  {
    return false;
  }

  if (domain == LDK_EDITOR_UNDO_MATERIAL_ASSET)
  {
    LDKAssetManager *assets = ldk_module_get(LDK_MODULE_ASSET_MANAGER);
    LDKAssetMaterial asset = ldk_asset_material_null();
    asset.h.index = (u32)key.owner;
    asset.h.version = (u32)(key.owner >> 32);
    return assets && ldk_asset_manager_material_update(
        assets, asset, (const LDKMaterialDesc *)value);
  }

  return ldk_mesh_source_set_material_at(
      s_editor_undo_material_mesh(key, domain),
      (u32)key.property, (const LDKMaterialDesc *)value);
}
typedef struct LDKEditorArrayUndoOp
{
  u32 index;
  u32 action;
} LDKEditorArrayUndoOp;
static bool s_editor_array_undo_key(LDKEditorUndoKey key)
{
  u32 offset = (u32)key.property;
  return (offset & 0x80000000u) != 0u;
}

static void *s_editor_array_undo_resolve(LDKEditorContext *editor,
    LDKEditorUndoKey key, LDKFieldType type, size_t size, void **out_component,
    const LDKArrayFieldMeta **out_array)
{
  LDKECS *ecs = ldk_module_get(LDK_MODULE_ECS);
  LDKEntity entity = {(u32)key.owner, (u32)(key.owner >> 32)};
  u32 component_type = (u32)(key.property >> 32);
  u32 offset = (u32)key.property;
  bool structural = (offset & 0xff000000u) == LDK_EDITOR_ARRAY_STRUCT_BASE;
  u32 array_index = structural ? ((offset >> 16) & 0xffu) :
      ((offset >> 24) & 0x7fu);
  u32 element_index = (offset >> 8) & 0xffffu;
  u32 field_index = offset & 0xffu;
  const LDKComponentMeta *meta = ldk_property_component_meta(component_type);
  LDKComponentMeta system_fields = {0};
  void *component = NULL;
  if (component_type == 0u)
  {
    const LDKSystemMeta *system_meta = editor &&
        editor->editor_state == LDK_EDITOR_STATE_STOPED
        ? ldki_editor_scene_system_meta(ldk_game_get(), key.owner) : NULL;
    LDKSceneSystems *systems = ldki_editor_scene_systems_current(editor);
    if (!system_meta || !systems ||
        !ldki_editor_scene_system_index(systems, key.owner, NULL))
      return NULL;
    component = ldk_scene_systems_data_get(systems, key.owner);
    system_fields.size = system_meta->size;
    system_fields.fields = system_meta->fields;
    system_fields.field_count = system_meta->field_count;
    meta = &system_fields;
  }
  else
  {
    if (!ecs || !ldk_entity_is_alive(&ecs->entity, entity)) return NULL;
    component = ldk_ecs_component_get(entity, component_type);
  }
  if (!meta || !component || array_index >= meta->field_count) return NULL;
  const LDKComponentFieldMeta *array_field = &meta->fields[array_index];
  if (array_field->type != LDK_FIELD_ARRAY || !array_field->array_meta ||
      array_field->offset > meta->size ||
      sizeof(XArray *) > meta->size - array_field->offset) return NULL;
  XArray **array = (XArray **)((u8 *)component + array_field->offset);
  const LDKArrayFieldMeta *array_meta = array_field->array_meta;
  if (out_component) *out_component = component;
  if (out_array) *out_array = array_meta;
  if (structural)
    return type == LDK_FIELD_ARRAY && size > sizeof(LDKEditorArrayUndoOp)
        ? array : NULL;
  const LDKComponentMeta *element_meta = array_meta->element_meta
      ? array_meta->element_meta() : NULL;
  if (!*array || !element_meta || field_index >= element_meta->field_count ||
      element_index >= x_array_count(*array)) return NULL;
  const LDKComponentFieldMeta *field = &element_meta->fields[field_index];
  if (field->type != type || !size ||
      field->offset > element_meta->size ||
      size > element_meta->size - field->offset ||
      ldki_editor_undo_field_size(field) != size) return NULL;
  return (u8 *)x_array_get(*array, element_index) + field->offset;
}

static bool s_editor_array_apply_structure(XArray **array,
    const LDKArrayFieldMeta *array_meta, void *component,
    const void *bytes, size_t size)
{
  const LDKComponentMeta *element_meta = array_meta->element_meta
      ? array_meta->element_meta() : NULL;
  const LDKEditorArrayUndoOp *op = bytes;
  if (!array || !element_meta || !bytes || !element_meta->size)
    return false;
  bool whole_array = op->action == LDK_EDITOR_ARRAY_RESTORE_ALL ||
      op->action == LDK_EDITOR_ARRAY_CLEAR_ALL;
  if (whole_array)
  {
    if (op->index > (SIZE_MAX - sizeof(*op)) / element_meta->size ||
        size != sizeof(*op) + (size_t)op->index * element_meta->size)
      return false;
  }
  else if (size != sizeof(*op) + element_meta->size) return false;
  if (!*array)
  {
    *array = x_array_create(element_meta->size, 0u);
    if (!*array) return false;
  }
  u32 count = x_array_count(*array);
  if (op->action == LDK_EDITOR_ARRAY_INSERT)
  {
    if (op->index > count ||
        x_array_insert(*array, (void *)(op + 1), op->index) != XARRAY_OK)
      return false;
  }
  else if (op->action == LDK_EDITOR_ARRAY_REMOVE)
  {
    if (op->index >= count) return false;
    x_array_delete_at(*array, op->index);
  }
  else if (op->action == LDK_EDITOR_ARRAY_SWAP ||
      op->action == LDK_EDITOR_ARRAY_SWAP_INVERSE)
  {
    if (op->index >= count || op->index + 1u >= count) return false;
    u8 *a = x_array_get(*array, op->index);
    u8 *b = x_array_get(*array, op->index + 1u);
    for (size_t i = 0; i < element_meta->size; ++i)
    {
      u8 t = a[i]; a[i] = b[i]; b[i] = t;
    }
  }
  else if (op->action == LDK_EDITOR_ARRAY_RESTORE_ALL)
  {
    x_array_clear(*array);
    if (op->index && x_array_add_range(*array, op + 1, op->index) != XARRAY_OK)
      return false;
  }
  else if (op->action == LDK_EDITOR_ARRAY_CLEAR_ALL)
    x_array_clear(*array);
  else return false;
  if (array_meta->on_change) array_meta->on_change(component);
  return true;
}

/* Undo records structural edits as inverse operation pairs with a copy of
 * the element. There are no persistent pointers into XArray storage. */
bool ldki_editor_array_undo_record(LDKEditorContext *editor,
    LDKEntity entity, u32 component_type, u32 array_field_index,
    u32 index, const LDKComponentMeta *element_meta,
    LDKEditorArrayUndoAction before_action,
    LDKEditorArrayUndoAction after_action, const void *element)
{
  if (!editor || !element_meta || !element || array_field_index > 255u ||
      ldk_editor_undo_has_active_change(&editor->undo)) return false;
  size_t size = sizeof(LDKEditorArrayUndoOp) + element_meta->size;
  u8 *before = malloc(size), *after = malloc(size);
  if (!before || !after) { free(before); free(after); return false; }
  LDKEditorArrayUndoOp before_op = {index, before_action};
  LDKEditorArrayUndoOp after_op = {index, after_action};
  memcpy(before, &before_op, sizeof(before_op));
  memcpy(after, &after_op, sizeof(after_op));
  memcpy(before + sizeof(before_op), element, element_meta->size);
  memcpy(after + sizeof(after_op), element, element_meta->size);
  LDKEditorUndoKey key = {
      ((u64)entity.version << 32) | entity.index,
      ((u64)component_type << 32) | LDK_EDITOR_ARRAY_STRUCT_BASE |
          (array_field_index << 16)};
  bool ok = ldk_editor_undo_begin_change(&editor->undo, key,
      LDK_FIELD_ARRAY, before, size);
  if (ok) ok = ldk_editor_undo_end_change(&editor->undo, after);
  free(before); free(after);
  return ok;
}

/* Reserved non-array property offset for one Collider shape snapshot. */
#define LDK_EDITOR_UNDO_COLLIDER_FIT 0x7fffffffu

static bool s_editor_undo_collider_fit_key_matches(
    LDKEditorUndoKey key, LDKFieldType type, size_t size)
{
  return (u32)(key.property >> 32) == LDK_COMPONENT_TYPE_COLLIDER &&
      (u32)key.property == LDK_EDITOR_UNDO_COLLIDER_FIT &&
      type == LDK_FIELD_VOID && size == sizeof(LDKCollider);
}

static LDKCollider *s_editor_undo_collider_fit_resolve(
    LDKEditorContext *editor, LDKEditorUndoKey key)
{
  LDKEntity entity = {(u32)key.owner, (u32)(key.owner >> 32)};
  if (!editor || editor->editor_state != LDK_EDITOR_STATE_STOPED ||
      !ldk_ecs_entity_is_alive(entity))
  {
    return NULL;
  }
  return ldk_ecs_component_get(entity, LDK_COMPONENT_TYPE_COLLIDER);
}

static void s_editor_collider_fit_restore(
    LDKCollider *collider, const LDKCollider *snapshot)
{
  collider->center = snapshot->center;
  collider->half_extents = snapshot->half_extents;
  collider->radius = snapshot->radius;
  collider->height = snapshot->height;
}

bool ldki_editor_collider_fit_apply(LDKEditorContext *editor,
    LDKEntity entity, const LDKCollider *fitted)
{
  LDKEditorUndoKey key = {
      ((u64)entity.version << 32) | entity.index,
      ((u64)LDK_COMPONENT_TYPE_COLLIDER << 32) | LDK_EDITOR_UNDO_COLLIDER_FIT};
  LDKCollider *collider = s_editor_undo_collider_fit_resolve(editor, key);
  if (!collider || !fitted || collider->shape != fitted->shape ||
      !ldk_collider_is_valid(fitted))
  {
    return false;
  }

  if (memcmp(&collider->center, &fitted->center, sizeof(Vec3)) == 0 &&
      memcmp(&collider->half_extents, &fitted->half_extents, sizeof(Vec3)) == 0 &&
      collider->radius == fitted->radius && collider->height == fitted->height)
  {
    return true;
  }

  if (ldk_editor_undo_has_active_change(&editor->undo) &&
      !ldk_editor_undo_end_change_resolved(&editor->undo))
  {
    ldk_editor_undo_clear(&editor->undo);
  }
  editor->undo_widget_id = 0;
  editor->undo_end_requested = false;
  if (!ldk_editor_undo_begin_change(
          &editor->undo, key, LDK_FIELD_VOID, collider, sizeof(*collider)))
  {
    return false;
  }
  if (!ldk_editor_undo_end_change(&editor->undo, fitted))
  {
    ldk_editor_undo_clear(&editor->undo);
    return false;
  }

  s_editor_collider_fit_restore(collider, fitted);
  ldki_editor_scene_dirty_set(editor, true);
  return true;
}

void *ldki_editor_undo_property_resolve(
    void *user, LDKEditorUndoKey key, LDKFieldType type, size_t size)
{
  void *value = NULL;
  if (s_editor_undo_collider_fit_key_matches(key, type, size))
    return s_editor_undo_collider_fit_resolve((LDKEditorContext *)user, key);
  if (ldki_editor_terrain_undo_is_key(key))
    return ldki_editor_terrain_undo_resolve(
        (LDKEditorContext *)user, key, type, size);
  if (s_editor_undo_material_key_matches(key, type, size))
  {
    return (void *)s_editor_undo_material_resolve(
        (LDKEditorContext *)user, key, type, size);
  }
  if (s_editor_array_undo_key(key))
  {
    void *array_value = s_editor_array_undo_resolve(
        (LDKEditorContext *)user, key, type, size, NULL, NULL);
    if (array_value) return array_value;
  }
  if ((key.property >> 32) == 0)
  {
    if (!s_editor_undo_system_field_resolve(
            (LDKEditorContext *)user, key, type, size, &value))
    {
      return NULL;
    }
  }
  else if (!s_editor_undo_field_resolve(
               key, type, size, NULL, NULL, &value))
  {
    return NULL;
  }
  return value;
}

bool ldki_editor_undo_property_apply(void *user, LDKEditorUndoKey key,
    LDKFieldType type, const void *value, size_t size)
{
  LDKEntity entity;
  u32 component_type;
  const LDKComponentFieldMeta *field;
  LDKPropertyValue property = {0};
  if (!value)
  {
    return false;
  }
  if (s_editor_undo_collider_fit_key_matches(key, type, size))
  {
    LDKEditorContext *editor = user;
    LDKCollider *collider = s_editor_undo_collider_fit_resolve(editor, key);
    if (!collider)
      return false;
    s_editor_collider_fit_restore(collider, (const LDKCollider *)value);
    ldki_editor_scene_dirty_set(editor, true);
    return true;
  }
  if (ldki_editor_terrain_undo_is_key(key))
    return ldki_editor_terrain_undo_apply(
        (LDKEditorContext *)user, key, type, value, size);
  if (s_editor_undo_material_key_matches(key, type, size))
  {
    return s_editor_undo_material_apply(
        (LDKEditorContext *)user, key, type, value, size);
  }
  if (s_editor_array_undo_key(key))
  {
    void *component = NULL;
    const LDKArrayFieldMeta *array_meta = NULL;
    void *destination = s_editor_array_undo_resolve(
        (LDKEditorContext *)user, key, type, size, &component, &array_meta);
    if (destination && component && array_meta)
    {
      if (type == LDK_FIELD_ARRAY)
        return s_editor_array_apply_structure((XArray **)destination,
            array_meta, component, value, size);
      memcpy(destination, value, size);
      if (array_meta->on_change) array_meta->on_change(component);
      return true;
    }
  }
  if ((key.property >> 32) == 0)
  {
    /* Fall through to the ordinary system field resolver. */
    void *destination = NULL;
    field = s_editor_undo_system_field_resolve(
        (LDKEditorContext *)user, key, type, size, &destination);
    if (!field || !destination)
    {
      return false;
    }
    /* System fields are edited directly by the Inspector. Restore the same
     * representation; enums use their Comet-defined writer. */
    if (type == LDK_FIELD_ENUM)
    {
      field->enum_meta->write(
          destination, field->enum_meta->read(value));
    }
    else
    {
      memcpy(destination, value, size);
    }
    return true;
  }
  if (!(field = s_editor_undo_field_resolve(key, type, size,
          &entity, &component_type, NULL)))
  {
    return false;
  }
  property.type = type;
  switch (type)
  {
  case LDK_FIELD_BOOL: property.integer = *(const bool *)value; break;
  case LDK_FIELD_I32: property.integer = *(const i32 *)value; break;
  case LDK_FIELD_U32: property.integer = *(const u32 *)value; break;
  case LDK_FIELD_U64: property.integer = (i64)*(const u64 *)value; break;
  case LDK_FIELD_ENUM: property.integer = field->enum_meta->read(value); break;
  case LDK_FIELD_FLOAT: property.vector.x = *(const float *)value; break;
  case LDK_FIELD_VEC2:
    property.vector.x = ((const Vec2 *)value)->x;
    property.vector.y = ((const Vec2 *)value)->y;
    break;
  case LDK_FIELD_VEC3:
    property.vector.x = ((const Vec3 *)value)->x;
    property.vector.y = ((const Vec3 *)value)->y;
    property.vector.z = ((const Vec3 *)value)->z;
    break;
  case LDK_FIELD_VEC4: property.vector = *(const Vec4 *)value; break;
  case LDK_FIELD_QUAT:
    property.vector = vec4_make(((const Quat *)value)->x,
        ((const Quat *)value)->y, ((const Quat *)value)->z,
        ((const Quat *)value)->w);
    break;
  case LDK_FIELD_STRING: property.string = *(const XSmallstr *)value; break;
  default: return false;
  }
  return ldk_property_set(entity, component_type, field->name, &property);
}

bool ldki_editor_array_undo_clear_record(LDKEditorContext *editor,
    LDKEntity entity, u32 component_type, u32 array_field_index,
    const LDKComponentMeta *element_meta, XArray *array)
{
  if (!array || !element_meta || !element_meta->size ||
      !x_array_count(array) || array_field_index > 255u ||
      ldk_editor_undo_has_active_change(&editor->undo)) return false;
  u32 count = x_array_count(array);
  if (count > (SIZE_MAX - sizeof(LDKEditorArrayUndoOp)) / element_meta->size)
    return false;
  size_t size = sizeof(LDKEditorArrayUndoOp) +
      (size_t)count * element_meta->size;
  u8 *before = malloc(size), *after = malloc(size);
  if (!before || !after) { free(before); free(after); return false; }
  LDKEditorArrayUndoOp before_op = {count, LDK_EDITOR_ARRAY_RESTORE_ALL};
  LDKEditorArrayUndoOp after_op = {count, LDK_EDITOR_ARRAY_CLEAR_ALL};
  memcpy(before, &before_op, sizeof(before_op));
  memcpy(after, &after_op, sizeof(after_op));
  memcpy(before + sizeof(before_op), x_array_data(array),
      size - sizeof(before_op));
  memcpy(after + sizeof(after_op), x_array_data(array),
      size - sizeof(after_op));
  LDKEditorUndoKey key = {((u64)entity.version << 32) | entity.index,
      ((u64)component_type << 32) | LDK_EDITOR_ARRAY_STRUCT_BASE |
          (array_field_index << 16)};
  bool ok = ldk_editor_undo_begin_change(&editor->undo, key,
      LDK_FIELD_ARRAY, before, size);
  if (ok) ok = ldk_editor_undo_end_change(&editor->undo, after);
  free(before); free(after);
  return ok;
}
