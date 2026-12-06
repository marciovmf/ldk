/**
 * # Reflected types
 * Shared type identity for fields, function parameters and values.
 */
#ifndef LDK_TYPE_H
#define LDK_TYPE_H

#include <ldk_common.h>

typedef enum LDKFieldType
{
  LDK_FIELD_BOOL = 0,
  LDK_FIELD_I32,
  LDK_FIELD_U32,
  LDK_FIELD_FLOAT,
  LDK_FIELD_VEC2,
  LDK_FIELD_VEC3,
  LDK_FIELD_VEC4,
  LDK_FIELD_QUAT,
  LDK_FIELD_MAT4,
  LDK_FIELD_ENUM,
  LDK_FIELD_ENTITY,
  LDK_FIELD_ASSET_MESH,
  LDK_FIELD_ASSET_FONT,
  LDK_FIELD_ASSET_IMAGE,
  LDK_FIELD_RESOURCE_MESH,
  LDK_FIELD_ASSET_MATERIAL,
  LDK_FIELD_ASSET_SKYBOX,
  LDK_FIELD_STRING,
  LDK_FIELD_ASSET_AUDIO,
  LDK_FIELD_ASSET_KEYFRAME_ANIMATION,
  LDK_FIELD_ASSET_TEXTURE_ATLAS,
  LDK_FIELD_U64,
  LDK_FIELD_ARRAY,
  LDK_FIELD_ASSET_PREFAB,
  LDK_FIELD_VOID,
  LDK_FIELD_MAT2,
  LDK_FIELD_MAT3,
  LDK_FIELD_QUATDUAL,
  LDK_FIELD_COLLECTION, /* Script-owned dynamic array reference. */
} LDKFieldType;

/* A value type reference preserves the field kind in the low 16 bits.
 * For a homogeneous array or collection, the high 16 bits contain its element kind plus one (zero means absent).
 * This is a type descriptor, not the native storage representation of an array.
 * An unqualified LDK_FIELD_ARRAY is not a homogeneous value type. */
typedef u32 LDKTypeRef;
#define LDK_TYPE_ARRAY_OF(element) ((LDKTypeRef)LDK_FIELD_ARRAY | (((LDKTypeRef)(element) + 1u) << 16u))
#define LDK_TYPE_COLLECTION_OF(element) ((LDKTypeRef)LDK_FIELD_COLLECTION | (((LDKTypeRef)(element) + 1u) << 16u))
#define LDK_TYPE_KIND(type) ((LDKFieldType)((type) & 0xFFFFu))
#define LDK_TYPE_ELEMENT(type) ((type) >> 16u ? (LDKFieldType)(((type) >> 16u) - 1u) : LDK_FIELD_VOID)

#endif // LDK_TYPE_H
