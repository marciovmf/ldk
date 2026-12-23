/* LDK procedural creature system.
 *
 * - A creature root retains ANY authored body mesh and movement controller.
 * - Child entities with LDKCreatureLimbComponent define limb anchors.
 * - A limb uses rigid prisms or a continuous procedural tube.
 * - World-pinned feet derive step requests from actual root displacement.
 * - Free limbs, feet and action tracks use the SAME two-link FABRIK solver.
 * - Optional socket child entities follow the solved tips, taking all their
 *   authored attachments along with them.
 *
 * There are intentionally no special ARMS/LEGS/CREATURE-TYPE code paths.
 */
#include <system/ldk_creature_system.h>
#include <ldk_creature_ik.h>
#include <ldk_creature_chain.h>
#include <ldk_curve.h>
#include <ldk_mesh_geometry.h>
#include <component/ldk_creature.h>
#include <component/ldk_character_movement.h>
#include <ldk_spatial_query.h>

#include <ldk.h>
#include <ldk_mesh.h>
#include <ldk_mesh_asset.h>
#include <ldk_material.h>
#include <ldk_material_asset.h>
#include <component/ldk_mesh_source.h>
#include <component/ldk_transform.h>
#include <module/ldk_ecs.h>
#include <module/ldk_asset_manager.h>
#include <module/ldk_entity.h>

#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define NC_PI 3.14159265358979323846f
#define NC_SMALL 0.000001f
#define NC_MAX_STEP_TIME 0.65f
#define NC_MIN_STEP_TIME 0.09f
#define NC_TELEPORT_DISTANCE 4.0f



/* Avoid keeping ECS component pointers: adding generated mesh-source entities
 * can move component storage. Instead resolve components by entity each frame. */
typedef struct NCLimbState {
  LDKEntity source;
  LDKEntity part[2];
  LDKAssetMesh mesh[2];
  LDKEntity socket;
  Quat socket_authored_rotation;
  float width_cache[4];
  u32 color_cache;
  u32 geometry_mode, radial_segments, longitudinal_segments;
  LDKMeshTubeCaps caps;
  float base_radius, tip_radius;
  Vec3 tube_control_cache, tube_end_cache;
  float tube_base_cache, tube_tip_cache;
  u32 tube_color_cache;
  bool tube_pose_valid;
  Vec3 foot_world;
  Vec3 step_from,step_to;
  Vec3 tip_local;
  float step_age, step_duration, step_lift;
  bool foot_valid, stepping;
  bool ground_contact_known, was_ground_contact;
  Vec3 rest_target_cache;
  bool was_preview;
  bool was_guided;
  bool motion_active;
  float motion_time;
  LDKCreatureTargetSpace motion_space;
  u32 motion_count;
  LDKCreatureKeyframe motion[LDK_CREATURE_MAX_KEYFRAMES];
  bool visited;
} NCLimbState;

typedef struct NCChainState {
  struct NCChainState *next;
  LDKEntity source, part;
  LDKAssetMesh mesh;
  u32 count, radial;
  LDKMeshTubeCaps caps;
  float phase;
  Vec3 path_cache[LDK_CREATURE_CHAIN_MAX_NODES];
  float radius_cache[LDK_CREATURE_CHAIN_MAX_NODES];
  u32 color_cache;
  bool geometry_valid,visited;
  bool follow_valid;
  u32 follow_count;
  LDKEntity follow_nodes[LDK_CREATURE_CHAIN_MAX_NODES];
  Vec3 follow_world[LDK_CREATURE_CHAIN_MAX_NODES];
} NCChainState;

typedef struct NCCreatureState {
  struct NCCreatureState *next;
  LDKEntity root;
  bool editor_preview;
  Vec3 previous_position;
  float travel;
  bool previous_valid;
  float speed;
  u32 next_group;
  /* Last measured horizontal travel direction in creature-local space.
   * Used for forward/backward/sideways free-limb reactions. */
  Vec3 movement_local;
  /* World Y offset of the visual body; the physics root is never moved. */
  float visual_height_offset;
  float previous_ground_y;
  bool visited;
  u32 count;
  NCLimbState limb[LDK_CREATURE_MAX_LIMBS];
  NCChainState *chains;
} NCCreatureState;

static NCCreatureState *nc_creatures;
static LDKAssetManager *nc_assets;
static bool nc_visual_offsets_active;

static LDKEntityRegistry *nc_registry_get(void) {
  LDKECS *ecs=ldk_module_get(LDK_MODULE_ECS);
  return ecs?&ecs->entity:NULL;
}
static bool nc_same(LDKEntity a,LDKEntity b) {
  return a.index==b.index && a.version==b.version;
}
static Vec3 nc_v(float x,float y,float z) { return vec3_make(x,y,z); }
static Vec3 nc_add(Vec3 a,Vec3 b) {return nc_v(a.x+b.x,a.y+b.y,a.z+b.z);}
static Vec3 nc_sub(Vec3 a,Vec3 b) {return nc_v(a.x-b.x,a.y-b.y,a.z-b.z);}
static Vec3 nc_mul(Vec3 a,float k) {return nc_v(a.x*k,a.y*k,a.z*k);}
static float nc_dot(Vec3 a,Vec3 b) {return a.x*b.x+a.y*b.y+a.z*b.z;}
static Vec3 nc_cross(Vec3 a,Vec3 b) {
  return nc_v(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x);
}
static float nc_len(Vec3 a) {return sqrtf(nc_dot(a,a));}
static Vec3 nc_unit(Vec3 v,Vec3 fallback) {
  const float l=nc_len(v);return l>NC_SMALL?nc_mul(v,1.f/l):fallback;
}
static Vec3 nc_lerp(Vec3 a,Vec3 b,float t) {
  return nc_add(nc_mul(a,1.f-t),nc_mul(b,t));
}
static float nc_clamp(float value,float lo,float hi) {
  return value<lo?lo:value>hi?hi:value;
}
static bool nc_finite(Vec3 v) {
  return isfinite(v.x)&&isfinite(v.y)&&isfinite(v.z);
}
static Quat nc_quat_normalized(Quat q) {
  const float d=sqrtf(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
  if(d<NC_SMALL||!isfinite(d))return quat_axis_angle(nc_v(0,1,0),0);
  q.x/=d;q.y/=d;q.z/=d;q.w/=d;return q;
}
static Vec3 nc_rotate(Quat original,Vec3 a) {
  const Quat q=nc_quat_normalized(original);
  const Vec3 p=nc_v(q.x,q.y,q.z);
  const Vec3 t=nc_mul(nc_cross(p,a),2.f);
  return nc_add(a,nc_add(nc_mul(t,q.w),nc_cross(p,t)));
}
static Quat nc_quat_mix(Quat a,Quat b,float t) {
  a=nc_quat_normalized(a);
  b=nc_quat_normalized(b);
  /* Shortest-arc normalized lerp is sufficient for these small keyframed
   * accessory turns and avoids an extra dependency on engine quaternion API. */
  if(a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w<0.f) {
    b.x=-b.x;b.y=-b.y;b.z=-b.z;b.w=-b.w;
  }
  return nc_quat_normalized((Quat){
      a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,
      a.z+(b.z-a.z)*t,a.w+(b.w-a.w)*t});
}
static Vec3 nc_unrotate(Quat original,Vec3 a) {
  Quat q=nc_quat_normalized(original);
  q.x=-q.x;q.y=-q.y;q.z=-q.z;
  return nc_rotate(q,a);
}
static Vec3 nc_scaled(Vec3 a,Vec3 b) {
  return nc_v(a.x*b.x,a.y*b.y,a.z*b.z);
}
static Vec3 nc_unscaled(Vec3 a,Vec3 b) {
  return nc_v(fabsf(b.x)>NC_SMALL?a.x/b.x:a.x,
      fabsf(b.y)>NC_SMALL?a.y/b.y:a.y,
      fabsf(b.z)>NC_SMALL?a.z/b.z:a.z);
}

typedef struct NCRootPose {Vec3 position,scale;Quat rotation;} NCRootPose;
static bool nc_pose_get(LDKEntity root,NCRootPose *pose) {
  if(!pose||!x_handle_is_null(ldk_transform_get_parent(root)))return false;
  if(!ldk_transform_get_local_position(root,&pose->position)||
      !ldk_transform_get_local_rotation(root,&pose->rotation)||
      !ldk_transform_get_local_scale(root,&pose->scale))return false;
  return nc_finite(pose->position)&&nc_finite(pose->scale)&&
      fabsf(pose->scale.x)>NC_SMALL&&fabsf(pose->scale.y)>NC_SMALL&&
      fabsf(pose->scale.z)>NC_SMALL;
}
static Vec3 nc_to_world(const NCRootPose *pose,Vec3 local) {
  return nc_add(pose->position,nc_rotate(pose->rotation,
      nc_scaled(local,pose->scale)));
}
static Vec3 nc_to_local(const NCRootPose *pose,Vec3 world) {
  return nc_unscaled(nc_unrotate(pose->rotation,
      nc_sub(world,pose->position)),pose->scale);
}

static Quat nc_rotation_to(Vec3 v) {
  const Vec3 up=nc_v(0,1,0);
  const Vec3 dir=nc_unit(v,up);
  const float dot=nc_clamp(dir.y,-1,1);
  if(dot>0.99999f)return quat_axis_angle(up,0);
  if(dot< -0.99999f)return quat_axis_angle(nc_v(1,0,0),NC_PI);
  return quat_axis_angle(nc_unit(nc_cross(up,dir),nc_v(1,0,0)),acosf(dot));
}

static void nc_mesh_vertex(LDKMeshVertex *v,Vec3 p,Vec3 n,Vec3 t,
    float handedness,float u,float w,u32 color) {
  *v=(LDKMeshVertex){0};
  v->position=p;
  v->normal=n;
  v->uv=(Vec2){.x=u,.y=w};
  v->tangent=(Vec4){.x=t.x,.y=t.y,.z=t.z,.w=handedness};
  v->color=LDK_RGBA32(color);
}
/* A rigid triangular cross-section prism, root at Y=0, tip at Y=1.
 * Side normals are FLAT; its independent end-cap triangles stay closed.
 * Geometry is created once and transformed, never re-triangulated per frame.
 */
static LDKAssetMesh nc_prism_mesh(float base_width,float tip_width,u32 color) {
  LDKAssetMesh empty=ldk_asset_mesh_null();
  if(!nc_assets||!isfinite(base_width)||!isfinite(tip_width)||
      base_width<=0||tip_width<=0)return empty;
  const float c[3]={1.f,-.5f,-.5f};
  const float s[3]={0.f,.86602540378444f,-.86602540378444f};
  LDKMeshVertex vertices[18]={0};
  u32 indices[24]={0};
  u32 vi=0,ii=0;
  for(u32 side=0;side<3;side++) {
    const u32 next=(side+1)%3;
    Vec3 a=nc_v(c[side]*base_width*.5f,0,s[side]*base_width*.5f);
    Vec3 b=nc_v(c[next]*base_width*.5f,0,s[next]*base_width*.5f);
    Vec3 d=nc_v(c[side]*tip_width*.5f,1,s[side]*tip_width*.5f);
    Vec3 e=nc_v(c[next]*tip_width*.5f,1,s[next]*tip_width*.5f);
    const Vec3 n=nc_unit(nc_cross(nc_sub(d,a),nc_sub(b,a)),nc_v(1,0,0));
    /* Unwrap the three sides across U; V runs from root to tip. */
    const Vec3 tangent=nc_unit(nc_sub(b,a),nc_v(1,0,0));
    const float u0=(float)side/3.f,u1=(float)(side+1)/3.f;
    nc_mesh_vertex(&vertices[vi],a,n,tangent,-1.f,u0,0.f,color);
    nc_mesh_vertex(&vertices[vi+1],b,n,tangent,-1.f,u1,0.f,color);
    nc_mesh_vertex(&vertices[vi+2],d,n,tangent,-1.f,u0,1.f,color);
    nc_mesh_vertex(&vertices[vi+3],e,n,tangent,-1.f,u1,1.f,color);
    /* CCW front face in engine's Y-up convention. */
    indices[ii++]=vi;indices[ii++]=vi+2;indices[ii++]=vi+1;
    indices[ii++]=vi+1;indices[ii++]=vi+2;indices[ii++]=vi+3;
    vi+=4;
  }
  for(u32 k=0;k<3;k++) {
    const float u=.5f+.5f*c[k],w=.5f+.5f*s[k];
    nc_mesh_vertex(&vertices[12+k],nc_v(c[k]*base_width*.5f,0,
        s[k]*base_width*.5f),nc_v(0,-1,0),nc_v(1,0,0),1.f,u,w,color);
    nc_mesh_vertex(&vertices[15+k],nc_v(c[k]*tip_width*.5f,1,
        s[k]*tip_width*.5f),nc_v(0,1,0),nc_v(1,0,0),-1.f,u,w,color);
  }
  indices[ii++]=12;indices[ii++]=13;indices[ii++]=14;
  indices[ii++]=15;indices[ii++]=17;indices[ii++]=16;
  LDKAssetMesh mesh=ldk_asset_manager_mesh_create(nc_assets,vertices,18u,indices,ii);
  LDKAssetMeshData *asset=ldk_asset_manager_mesh_get(nc_assets,mesh);
  if(asset)asset->mesh.has_tangents=true;
  return mesh;
}
static void nc_limb_destroy(NCLimbState *limb) {
  for(u32 i=0;i<2;i++) {
    /* Mesh sources borrow asset handles, so destroy ECS entities first. */
    if(!x_handle_is_null(limb->part[i]))ldk_ecs_entity_destroy(limb->part[i]);
    limb->part[i]=x_handle_null();
    if(nc_assets && !x_handle_is_null(limb->mesh[i].h))
      ldk_asset_manager_mesh_unload(nc_assets,limb->mesh[i]);
    limb->mesh[i].h=x_handle_null();
  }
  limb->source=x_handle_null();
  limb->socket=x_handle_null();
  limb->foot_valid=false;
  limb->stepping=false;
  limb->motion_active=false;
}
static void nc_chain_destroy(NCChainState *chain) {
  if(!x_handle_is_null(chain->part))ldk_ecs_entity_destroy(chain->part);
  if(nc_assets&&!x_handle_is_null(chain->mesh.h))
    ldk_asset_manager_mesh_unload(nc_assets,chain->mesh);
  free(chain);
}
static void nc_creature_destroy(NCCreatureState *creature) {
  for(u32 i=0;i<creature->count;i++)nc_limb_destroy(&creature->limb[i]);
  while(creature->chains) {
    NCChainState *next=creature->chains->next;
    nc_chain_destroy(creature->chains);creature->chains=next;
  }
  free(creature);
}
static void nc_clear(void) {
  nc_visual_offsets_active=false;
  while(nc_creatures) {
    NCCreatureState *next=nc_creatures->next;
    nc_creature_destroy(nc_creatures);
    nc_creatures=next;
  }
}
static NCCreatureState *nc_find_creature(LDKEntity root) {
  for(NCCreatureState *r=nc_creatures;r;r=r->next)
    if(nc_same(r->root,root))return r;
  return NULL;
}
static void nc_refresh_visual_offsets_active(void) {
  nc_visual_offsets_active=false;
  for(NCCreatureState *r=nc_creatures;r;r=r->next)
    if(fabsf(r->visual_height_offset)>NC_SMALL) {
      nc_visual_offsets_active=true;break;
    }
}

/* Body visuals follow the procedural height without changing authored or
 * physics transforms. Generated limb meshes and live socket attachments
 * already contain the solved offset and must not be translated twice. */
float ldk_creature_mesh_height_offset_get(LDKEntity entity) {
  if(!nc_visual_offsets_active||x_handle_is_null(entity))return 0.f;
  LDKEntity top=x_handle_null(),second=x_handle_null(),root=entity;
  LDKEntity parent=ldk_transform_get_parent(root);
  while(!x_handle_is_null(parent)) {
    second=top;top=root;root=parent;
    parent=ldk_transform_get_parent(root);
  }
  NCCreatureState *r=nc_find_creature(root);
  if(!r||fabsf(r->visual_height_offset)<=NC_SMALL)return 0.f;
  for(u32 i=0;i<r->count;i++) {
    const NCLimbState *l=&r->limb[i];
    if(!x_handle_is_null(top)&&
        (nc_same(top,l->part[0])||nc_same(top,l->part[1])))return 0.f;
    if(!r->editor_preview&&!x_handle_is_null(l->socket)&&
        nc_same(top,l->source)&&nc_same(second,l->socket))return 0.f;
  }
  return r->visual_height_offset;
}

static NCLimbState *nc_find_limb(LDKEntity limb) {
  for(NCCreatureState *r=nc_creatures;r;r=r->next)
    for(u32 i=0;i<r->count;i++)
      if(nc_same(r->limb[i].source,limb))return &r->limb[i];
  return NULL;
}
static NCLimbState *nc_creature_find_limb(NCCreatureState *r,LDKEntity limb) {
  for(u32 i=0;i<r->count;i++)
    if(nc_same(r->limb[i].source,limb))return &r->limb[i];
  return NULL;
}

static void nc_root_defaults(LDKCreatureComponent *c) {
  /* Zero can occur when old .scene files are deserialized with new fields.
   * Only geometry profiles and rates need positive defaults. */
  if(c->action_speed_multiplier<=0||!isfinite(c->action_speed_multiplier))
    c->action_speed_multiplier=1.f;
  if(c->dash_distance_multiplier<=0||!isfinite(c->dash_distance_multiplier))
    c->dash_distance_multiplier=1.f;
  if(c->base_action>LDK_CREATURE_STRAFE_RIGHT)
    c->base_action=LDK_CREATURE_STOP;
  if(c->movement_speed<=0||!isfinite(c->movement_speed))c->movement_speed=1.4f;
  if(c->body_height<=0||!isfinite(c->body_height))c->body_height=1.55f;
  if(c->authored_body_height<=0||!isfinite(c->authored_body_height))
    c->authored_body_height=c->body_height;
  if(!isfinite(c->ground_y))c->ground_y=0.f;
  if(c->step_distance<=0||!isfinite(c->step_distance))c->step_distance=.55f;
  if(!isfinite(c->step_height))c->step_height=.30f;
  else if(c->step_height<0)c->step_height=0.f;
  if(c->stride_length<=0||!isfinite(c->stride_length))c->stride_length=.65f;
  if(c->step_speed_multiplier<=0||!isfinite(c->step_speed_multiplier))
    c->step_speed_multiplier=1.4f;
  if(c->prism_width_scale<=0||!isfinite(c->prism_width_scale))
    c->prism_width_scale=1.f;
  if(c->prism_tip_ratio<=0||!isfinite(c->prism_tip_ratio))
    c->prism_tip_ratio=.22f;
}
static void nc_limb_defaults(LDKCreatureLimbComponent *c,Vec3 anchor) {
  const bool pristine=c->first_length<=0&&c->second_length<=0;
  if(pristine) {
    c->ground_contact=true;
    c->gait_group=0;
    c->rest_target=nc_add(anchor,nc_v(0,-1.25f,0.35f));
    c->bend_hint=nc_v(0,0,1);
    c->step_threshold=0.f; /* inherit root */
    c->step_height=0.f; /* inherit root */
    c->first_base_width=.22f;
    c->first_tip_width=0.f; /* inherit root ratio */
    c->second_base_width=.17f;
    c->second_tip_width=0.f; /* inherit root ratio */
    c->color=0xB7B0A8FFu;
  }
  if(c->first_length<=0)c->first_length=.75f;
  if(c->second_length<=0)c->second_length=.75f;
  if(c->first_base_width<=0)c->first_base_width=.22f;
  if(c->second_base_width<=0)c->second_base_width=.17f;
  if(!nc_finite(c->bend_hint)||nc_len(c->bend_hint)<NC_SMALL)
    c->bend_hint=nc_v(0,0,1);
  if(!nc_finite(c->rest_target))c->rest_target=anchor;
  if(!nc_finite(c->preview_target))c->preview_target=c->rest_target;
}
/* Generated MeshSources borrow authored material assets, just like ordinary
 * MeshSources. Refresh settings without rebuilding the procedural geometry. */
static bool nc_part_render_settings(LDKMeshSource *source,
    LDKAssetMaterial material,bool casts_shadows) {
  if(!source)return false;
  source->casts_shadows=casts_shadows;
  const LDKAssetMaterialData *asset=material.h.version && !x_handle_is_null(material.h)
      ? ldk_asset_manager_material_get_const(nc_assets,material) : NULL;
  if(asset) {
    if(nc_same(source->material_asset.h,material.h)&&
        source->material_revision==asset->revision)return true;
    if(ldk_mesh_source_set_material_asset(source,nc_assets,material))return true;
  }
  /* Also recover if an assigned handle is no longer valid. */
  if(!source->material_revision&&x_handle_is_null(source->material_asset.h)&&
      source->material.type==LDK_MATERIAL_TYPE_VERTEX_COLOR)return true;
  LDKMaterialDesc fallback;
  return ldk_material_desc_defaults(LDK_MATERIAL_TYPE_VERTEX_COLOR,&fallback)&&
      ldk_mesh_source_set_material(source,&fallback);
}
static bool nc_part_spawn(LDKEntity root,LDKAssetMesh mesh,
    LDKEntity *out,const char *name,bool editor_preview,
    LDKAssetMaterial material,bool casts_shadows) {
  *out=x_handle_null();
  LDKEntity entity=ldk_ecs_entity_create();
  if(x_handle_is_null(entity))return false;
  *out=entity;
  if(editor_preview) {
    LDKEntityRegistry *registry=nc_registry_get();
    if(!registry)return false;
    /* Internal editor entities are intentionally excluded from TML saves and
     * the Hierarchy, while still being submitted to the normal renderer. */
    ldk_entity_internal_flags_add(registry,entity,LDK_ENTITY_INTERNAL_EDITOR);
  }
  if(!ldk_ecs_entity_name_set(entity,name)||
      !ldk_transform_set_parent(entity,root))return false;
  LDKMeshSource *source=(LDKMeshSource*)ldk_ecs_component_add(
      entity,LDK_COMPONENT_TYPE_MESH_SOURCE,NULL);
  return source&&ldk_mesh_source_set_data(source,mesh)&&
      nc_part_render_settings(source,material,casts_shadows);
}
static void nc_mesh_params(const LDKCreatureLimbComponent *cfg,
    const LDKCreatureComponent *owner,float params[4]) {
  const float width=fmaxf(.01f,owner->prism_width_scale);
  const float tip_ratio=nc_clamp(owner->prism_tip_ratio,.01f,1.f);
  params[0]=fmaxf(.002f,cfg->first_base_width*width);
  params[1]=cfg->first_tip_width>0?
      fmaxf(.002f,cfg->first_tip_width*width):params[0]*tip_ratio;
  params[2]=fmaxf(.002f,cfg->second_base_width*width);
  params[3]=cfg->second_tip_width>0?
      fmaxf(.002f,cfg->second_tip_width*width):params[2]*tip_ratio;
}
static u32 nc_geometry_mode(const LDKCreatureLimbComponent *cfg) {
  return cfg->geometry_mode==LDK_CREATURE_LIMB_SMOOTH||cfg->geometry_mode==LDK_CREATURE_LIMB_STRAIGHT?cfg->geometry_mode:LDK_CREATURE_LIMB_RIGID;
}
static u32 nc_radial(const LDKCreatureLimbComponent *cfg) {
  u32 n=cfg->radial_segments?cfg->radial_segments:8;return n<3?3:n>32?32:n;
}
static u32 nc_longitudinal(const LDKCreatureLimbComponent *cfg) {
  u32 n=cfg->longitudinal_segments?cfg->longitudinal_segments:8;return n>64?64:n;
}
static void nc_tube_radii(NCLimbState *l,const LDKCreatureLimbComponent *cfg,
    const LDKCreatureComponent *owner,const float widths[4]) {
  const float scale=fmaxf(.01f,owner->prism_width_scale);
  l->base_radius=isfinite(cfg->base_radius)&&cfg->base_radius>0?
      cfg->base_radius*scale:widths[0]*.5f;
  l->tip_radius=isfinite(cfg->tip_radius)&&cfg->tip_radius>0?
      cfg->tip_radius*scale:widths[3]*.5f;
}
static LDKMeshTubeCap nc_cap(LDKMeshTubeCap cap) {
  return cap>=LDK_MESH_TUBE_CAP_FLAT&&cap<=LDK_MESH_TUBE_CAP_OPEN?cap:LDK_MESH_TUBE_CAP_FLAT;
}
static LDKMeshTubeCaps nc_caps(LDKMeshTubeCap start,LDKMeshTubeCap end,float sd,float ed) {
  return (LDKMeshTubeCaps){.start=nc_cap(start),.end=nc_cap(end),
      .start_depth=isfinite(sd)&&sd>0?sd:1.f,.end_depth=isfinite(ed)&&ed>0?ed:1.f};
}
static bool nc_caps_topology_same(LDKMeshTubeCaps a,LDKMeshTubeCaps b) {
  return a.start==b.start&&a.end==b.end;
}
static bool nc_caps_depth_same(LDKMeshTubeCaps a,LDKMeshTubeCaps b) {
  return a.start_depth==b.start_depth&&a.end_depth==b.end_depth;
}
static LDKAssetMesh nc_tube_mesh(u32 radial,u32 longitudinal,u32 color,LDKMeshTubeCaps caps) {
  LDKAssetMesh result=ldk_asset_mesh_null();u32 nv,ni;
  if(!ldk_mesh_tube_counts_ex(longitudinal+1,radial,caps,&nv,&ni))return result;
  LDKMeshVertex *vertices=malloc(sizeof(*vertices)*nv);u32 *indices=malloc(sizeof(*indices)*ni);
  Vec3 path[65];float radii[65];
  for(u32 i=0;i<=longitudinal;i++){path[i]=nc_v(0,(float)i/longitudinal,0);radii[i]=.05f;}
  if(vertices&&indices&&ldk_mesh_tube_indices_ex(longitudinal+1,radial,caps,indices,ni)&&
      ldk_mesh_tube_vertices_ex(path,radii,longitudinal+1,radial,caps,LDK_RGBA32(color),vertices,nv))
    result=ldk_asset_manager_mesh_create(nc_assets,vertices,nv,indices,ni);
  LDKAssetMeshData *asset=ldk_asset_manager_mesh_get(nc_assets,result);
  if(asset)asset->mesh.has_tangents=true;
  free(vertices);free(indices);return result;
}
/* A chain owns one dynamic tube. The logical nodes are ordinary authored
 * entities ordered by index, not by ECS iteration or sibling order. */
static NCChainState *nc_chain_find(NCCreatureState *r,LDKEntity source) {
  for(NCChainState *c=r->chains;c;c=c->next)
    if(nc_same(c->source,source))return c;
  return NULL;
}
static bool nc_chain_geometry(NCCreatureState *r,NCChainState *c,
    u32 count,u32 radial,u32 color,LDKMeshTubeCaps caps,
    LDKAssetMaterial material,bool casts_shadows) {
  if(c->count==count&&c->radial==radial&&nc_caps_topology_same(c->caps,caps)&&!x_handle_is_null(c->part)) {
    if(!nc_caps_depth_same(c->caps,caps))c->geometry_valid=false;
    c->caps=caps;return true;
  }
  LDKAssetMesh mesh=nc_tube_mesh(radial,count-1,color,caps);
  if(x_handle_is_null(mesh.h))return false;
  if(x_handle_is_null(c->part)) {
    if(!nc_part_spawn(r->root,mesh,&c->part,"LDK Creature Chain",r->editor_preview,
        material,casts_shadows)) {
      if(!x_handle_is_null(c->part))ldk_ecs_entity_destroy(c->part);
      c->part=x_handle_null();
      ldk_asset_manager_mesh_unload(nc_assets,mesh);return false;
    }
  } else {
    LDKMeshSource *source=ldk_ecs_component_get(c->part,LDK_COMPONENT_TYPE_MESH_SOURCE);
    if(!source||!ldk_mesh_source_set_data(source,mesh)) {
      ldk_asset_manager_mesh_unload(nc_assets,mesh);return false;
    }
    ldk_asset_manager_mesh_unload(nc_assets,c->mesh);
  }
  c->mesh=mesh;c->count=count;c->radial=radial;c->caps=caps;c->geometry_valid=false;return true;
}
static Quat nc_chain_rotation(Vec3 direction) {
  const Vec3 rest=nc_v(0,0,-1);
  Vec3 next=nc_unit(direction,rest);
  float d=nc_clamp(nc_dot(rest,next),-1.f,1.f);
  if(d>.999999f)return quat_axis_angle(nc_v(0,1,0),0);
  if(d<-.999999f)return quat_axis_angle(nc_v(0,1,0),NC_PI);
  return quat_axis_angle(nc_unit(nc_cross(rest,next),nc_v(0,1,0)),acosf(d));
}
static void nc_chain_update(NCCreatureState *r,LDKEntity entity,float dt) {
  const LDKCreatureChainComponent *authored=ldk_ecs_component_get_const(entity,LDK_COMPONENT_TYPE_CREATURE_CHAIN);
  const LDKTransform *tr=ldk_ecs_component_get_const(entity,LDK_COMPONENT_TYPE_TRANSFORM);
  if(!authored||!tr||!ldk_ecs_component_is_enabled(entity,LDK_COMPONENT_TYPE_CREATURE_CHAIN))return;
  LDKCreatureChainComponent cfg=*authored;
  Vec3 anchor=tr->local_position,scale=tr->local_scale;
  Quat rotation=tr->local_rotation;
  LDKEntity nodes[LDK_CREATURE_CHAIN_MAX_NODES];
  bool seen[LDK_CREATURE_CHAIN_MAX_NODES]={0};
  float lengths[LDK_CREATURE_CHAIN_MAX_NODES]={0},radii[LDK_CREATURE_CHAIN_MAX_NODES]={0},bend[LDK_CREATURE_CHAIN_MAX_NODES]={0};
  Vec3 dirs[LDK_CREATURE_CHAIN_MAX_NODES],path[LDK_CREATURE_CHAIN_MAX_NODES];
  u32 count=0,max_index=0;
  for(LDKEntity child=tr->first_child;!x_handle_is_null(child);) {
    const LDKTransform *ct=ldk_ecs_component_get_const(child,LDK_COMPONENT_TYPE_TRANSFORM);
    LDKEntity next=ct?ct->next_sibling:x_handle_null();
    const LDKCreatureChainNodeComponent *n=ldk_ecs_component_get_const(child,LDK_COMPONENT_TYPE_CREATURE_CHAIN_NODE);
    if(n&&ldk_ecs_component_is_enabled(child,LDK_COMPONENT_TYPE_CREATURE_CHAIN_NODE)) {
      u32 i=n->index;
      if(i>=LDK_CREATURE_CHAIN_MAX_NODES||seen[i]||!isfinite(n->radius)||n->radius<=0)return;
      seen[i]=true;nodes[i]=child;lengths[i]=n->length;radii[i]=n->radius;bend[i]=n->max_bend_angle;
      if(i>max_index)max_index=i;
      count++;
    }
    child=next;
  }
  if(count<2||count!=max_index+1)return;
  Vec3 head;
  if(!ldk_transform_get_local_position(nodes[0],&head)||!nc_finite(head))return;
  NCChainState *c=nc_chain_find(r,entity);
  NCRootPose root_pose,chain_pose={.position=anchor,.scale=scale,.rotation=rotation};
  bool follow=cfg.follow_head&&!r->editor_preview;
  float phase=c?c->phase:0.f;
  if(follow) {
    if(!nc_pose_get(r->root,&root_pose)||!nc_finite(scale)||
        fabsf(scale.x)<NC_SMALL||fabsf(scale.y)<NC_SMALL||fabsf(scale.z)<NC_SMALL)return;
    bool valid=c&&c->follow_valid&&c->follow_count==count;
    bool teleported=false;
    if(valid)for(u32 i=0;i<count;i++)if(!nc_same(c->follow_nodes[i],nodes[i])){valid=false;break;}
    if(valid) {
      // The old body stays in world space even if the root or chain turns.
      for(u32 i=0;i<count;i++)
        dirs[i]=nc_to_local(&chain_pose,nc_to_local(&root_pose,c->follow_world[i]));
      float total=0;
      for(u32 i=1;i<count;i++)total+=lengths[i];
      // A teleport of more than twice the body length resets its pose.
      if(total>0&&nc_len(nc_sub(head,dirs[0]))>2.f*total) {
        valid=false;teleported=true;
      }
    }
    if(teleported) {
      // Reset behind the head along the current local rest axis.
      dirs[0]=head;
      for(u32 i=1;i<count;i++)dirs[i]=nc_add(dirs[i-1],nc_v(0,0,-lengths[i]));
    } else if(!valid) {
      // Seed from the authored pose (including a pose from wave mode).
      for(u32 i=0;i<count;i++)
        if(!ldk_transform_get_local_position(nodes[i],&dirs[i]))return;
    }
    if(!ldk_creature_chain_follow(head,dirs,lengths,bend,count,path))return;
  } else {
    if(!r->editor_preview&&cfg.animation_enabled&&isfinite(dt)&&dt>0&&isfinite(cfg.wave_frequency))
      phase=fmodf(phase+fminf(dt,.1f)*6.28318530718f*nc_clamp(cfg.wave_frequency,0,10),6.28318530718f);
    if(cfg.follow_head) {
      // Edit preview: constrain authored positions without modifying nodes.
      for(u32 i=0;i<count;i++)
        if(!ldk_transform_get_local_position(nodes[i],&dirs[i]))return;
      if(!ldk_creature_chain_follow(head,dirs,lengths,bend,count,path))return;
    } else {
      if(!ldk_creature_chain_wave(lengths,count,cfg.wave_amplitude,cfg.amplitude_start,cfg.amplitude_end,cfg.wave_length,phase+cfg.phase,dirs)||
          !ldk_creature_chain_solve(dirs,lengths,bend,count,path))return;
      for(u32 i=0;i<count;i++)path[i]=nc_add(head,path[i]);
    }
  }
  if(!c) {
    c=calloc(1,sizeof(*c));if(!c)return;
    c->source=entity;c->part=x_handle_null();c->mesh.h=x_handle_null();
    c->next=r->chains;r->chains=c;
  }
  u32 radial=cfg.radial_segments?cfg.radial_segments:12;
  radial=radial<3?3:radial>64?64:radial;
  LDKMeshTubeCaps caps=nc_caps(cfg.start_cap,cfg.end_cap,cfg.start_cap_depth,cfg.end_cap_depth);
  if(!nc_chain_geometry(r,c,count,radial,cfg.color,caps,
      cfg.material,cfg.casts_shadows))return;
  LDKAssetMeshData *asset=ldk_asset_manager_mesh_get(nc_assets,c->mesh);
  LDKMeshSource *source=ldk_ecs_component_get(c->part,LDK_COMPONENT_TYPE_MESH_SOURCE);
  if(!asset||!source)return;
  (void)nc_part_render_settings(source,cfg.material,cfg.casts_shadows);
  if(!c->geometry_valid||c->color_cache!=cfg.color||
      memcmp(c->path_cache,path,count*sizeof(*path))||
      memcmp(c->radius_cache,radii,count*sizeof(*radii))) {
    if(!ldk_mesh_tube_vertices_ex(path,radii,count,radial,c->caps,
        LDK_RGBA32(cfg.color),asset->mesh.vertices,asset->mesh.vertex_count))return;
    memcpy(c->path_cache,path,count*sizeof(*path));
    memcpy(c->radius_cache,radii,count*sizeof(*radii));
    c->color_cache=cfg.color;c->geometry_valid=true;
    source->dirty=true;
  }
  (void)ldk_transform_set_local_position(c->part,anchor);
  (void)ldk_transform_set_local_rotation(c->part,rotation);
  (void)ldk_transform_set_local_scale(c->part,scale);
  if(!r->editor_preview)for(u32 i=0;i<count;i++) {
    Vec3 direction=i+1<count?nc_sub(path[i+1],path[i]):nc_sub(path[i],path[i-1]);
    if(i>0)(void)ldk_transform_set_local_position(nodes[i],path[i]);
    (void)ldk_transform_set_local_rotation(nodes[i],nc_chain_rotation(direction));
  }
  c->follow_valid=follow;
  if(follow) {
    c->follow_count=count;
    for(u32 i=0;i<count;i++) {
      c->follow_nodes[i]=nodes[i];
      c->follow_world[i]=nc_to_world(&root_pose,nc_to_world(&chain_pose,path[i]));
    }
  }
  c->phase=phase;c->visited=true;
}
static void nc_chains_update(NCCreatureState *r,float dt) {
  for(NCChainState *c=r->chains;c;c=c->next)c->visited=false;
  const LDKTransform *root=ldk_ecs_component_get_const(r->root,LDK_COMPONENT_TYPE_TRANSFORM);
  for(LDKEntity child=root?root->first_child:x_handle_null();!x_handle_is_null(child);) {
    const LDKTransform *ct=ldk_ecs_component_get_const(child,LDK_COMPONENT_TYPE_TRANSFORM);
    LDKEntity next=ct?ct->next_sibling:x_handle_null();
    nc_chain_update(r,child,dt);child=next;
  }
  NCChainState **slot=&r->chains;
  while(*slot) {
    NCChainState *c=*slot;
    if(!c->visited){*slot=c->next;nc_chain_destroy(c);}
    else slot=&c->next;
  }
}
static bool nc_build_limb(NCCreatureState *r,NCLimbState *l,
    const LDKCreatureLimbComponent *cfg,
    const LDKCreatureComponent *owner) {
  nc_mesh_params(cfg,owner,l->width_cache);
  l->color_cache=cfg->color;
  l->geometry_mode=nc_geometry_mode(cfg);l->radial_segments=nc_radial(cfg);l->longitudinal_segments=nc_longitudinal(cfg);
  nc_tube_radii(l,cfg,owner,l->width_cache);
  l->caps=nc_caps(cfg->start_cap,cfg->end_cap,cfg->start_cap_depth,cfg->end_cap_depth);
  l->mesh[0]=l->geometry_mode?nc_tube_mesh(l->radial_segments,l->longitudinal_segments,cfg->color,l->caps):nc_prism_mesh(l->width_cache[0],l->width_cache[1],cfg->color);
  l->mesh[1]=nc_prism_mesh(l->width_cache[2],l->width_cache[3],cfg->color);
  if(x_handle_is_null(l->mesh[0].h)||x_handle_is_null(l->mesh[1].h))return false;
  if(!nc_part_spawn(r->root,l->mesh[0],&l->part[0],
          "LDK Limb Segment A",r->editor_preview,cfg->material,cfg->casts_shadows)||
      !nc_part_spawn(r->root,l->mesh[1],&l->part[1],
          "LDK Limb Segment B",r->editor_preview,cfg->material,cfg->casts_shadows))
    return false;
  return l->geometry_mode==0 || ldk_ecs_component_enabled_set(l->part[1],LDK_COMPONENT_TYPE_MESH_SOURCE,false);
}
/* Updating a limb's authored widths/color in Comet replaces only its mesh
 * assets, leaving the actual ECS segment entities and animations intact. */
static bool nc_refresh_geometry(NCLimbState *l,
    const LDKCreatureLimbComponent *cfg,
    const LDKCreatureComponent *owner) {
  for(u32 i=0;i<2;i++) {
    LDKMeshSource *source=ldk_ecs_component_get(l->part[i],LDK_COMPONENT_TYPE_MESH_SOURCE);
    (void)nc_part_render_settings(source,cfg->material,cfg->casts_shadows);
  }
  float widths[4];nc_mesh_params(cfg,owner,widths);
  u32 mode=nc_geometry_mode(cfg),radial=nc_radial(cfg),longitudinal=nc_longitudinal(cfg);
  nc_tube_radii(l,cfg,owner,widths);
  LDKMeshTubeCaps caps=nc_caps(cfg->start_cap,cfg->end_cap,cfg->start_cap_depth,cfg->end_cap_depth);
  if(mode==l->geometry_mode && (mode ? (radial==l->radial_segments && longitudinal==l->longitudinal_segments && nc_caps_topology_same(l->caps,caps)) :
      (!memcmp(widths,l->width_cache,sizeof(widths)) && cfg->color==l->color_cache))) {
    if(mode) {
      l->color_cache=cfg->color;
      if(!nc_caps_depth_same(l->caps,caps))l->tube_pose_valid=false;
      l->caps=caps;
    }
    return true;
  }
  LDKAssetMesh new_mesh[2];
  new_mesh[0]=mode?nc_tube_mesh(radial,longitudinal,cfg->color,caps):nc_prism_mesh(widths[0],widths[1],cfg->color);
  new_mesh[1]=nc_prism_mesh(widths[2],widths[3],cfg->color);
  if(x_handle_is_null(new_mesh[0].h)||x_handle_is_null(new_mesh[1].h)) {
    for(u32 i=0;i<2;i++)if(!x_handle_is_null(new_mesh[i].h))
      ldk_asset_manager_mesh_unload(nc_assets,new_mesh[i]);
    return false;
  }
  for(u32 i=0;i<2;i++) {
    LDKMeshSource *source=ldk_ecs_component_get(l->part[i],
        LDK_COMPONENT_TYPE_MESH_SOURCE);
    if(!source||!ldk_mesh_source_set_data(source,new_mesh[i])) {
      /* Avoid half-updated meshes on resource or ECS failures. */
      for(u32 j=0;j<i;j++) {
        LDKMeshSource *previous=ldk_ecs_component_get(l->part[j],
            LDK_COMPONENT_TYPE_MESH_SOURCE);
        if(previous)(void)ldk_mesh_source_set_data(previous,l->mesh[j]);
      }
      for(u32 j=0;j<2;j++)ldk_asset_manager_mesh_unload(nc_assets,new_mesh[j]);
      return false;
    }
  }
  for(u32 i=0;i<2;i++) {
    ldk_asset_manager_mesh_unload(nc_assets,l->mesh[i]);
    l->mesh[i]=new_mesh[i];
  }
  memcpy(l->width_cache,widths,sizeof(widths));
  l->geometry_mode=mode;l->radial_segments=radial;l->longitudinal_segments=longitudinal;l->caps=caps;
  l->tube_pose_valid=false;
  (void)ldk_ecs_component_enabled_set(l->part[1],LDK_COMPONENT_TYPE_MESH_SOURCE,mode==0);
  l->color_cache=cfg->color;
  return true;
}
static LDKEntity nc_socket_find(LDKEntity anchor) {
  const LDKTransform *transform=ldk_ecs_component_get_const(anchor,
      LDK_COMPONENT_TYPE_TRANSFORM);
  LDKEntity child=transform?transform->first_child:x_handle_null();
  while(!x_handle_is_null(child)) {
    const LDKTransform *ct=ldk_ecs_component_get_const(child,
        LDK_COMPONENT_TYPE_TRANSFORM);
    LDKEntity next=ct?ct->next_sibling:x_handle_null();
    if(ldk_ecs_component_get_const(child,
          LDK_COMPONENT_TYPE_CREATURE_SOCKET))return child;
    child=next;
  }
  return x_handle_null();
}
/* An ordinary, author-owned empty entity named "IK Target" under an anchor
 * is a pose guide. The guide is not moved or modified by the solver, and may
 * be manipulated with the regular Comet transform gizmo.
 * The returned target is in CREATURE ROOT coordinates, as are rest_target and
 * preview_target. Do not read world_matrix: it can still be dirty this frame
 * when the editor just moved the guide. Compose from the local transforms. */
static bool nc_guide_target_get(LDKEntity anchor,Vec3 *out) {
  if(!out)return false;
  const LDKTransform *t=ldk_ecs_component_get_const(anchor,
      LDK_COMPONENT_TYPE_TRANSFORM);
  if(!t)return false;
  LDKEntityRegistry *registry=nc_registry_get();
  if(!registry)return false;
  const u64 guide_name_hash=ldk_entity_name_hash("IK Target");
  LDKEntity child=t->first_child;
  while(!x_handle_is_null(child)) {
    const LDKTransform *ct=ldk_ecs_component_get_const(child,
        LDK_COMPONENT_TYPE_TRANSFORM);
    const LDKEntity next=ct?ct->next_sibling:x_handle_null();
    if(ct&&ldk_entity_name_hash_get(registry,child)==
        guide_name_hash) {
      const Vec3 local=nc_scaled(ct->local_position,t->local_scale);
      *out=nc_add(t->local_position,nc_rotate(t->local_rotation,local));
      return nc_finite(*out);
    }
    child=next;
  }
  return false;
}

static void nc_socket_update(const NCLimbState *limb,Vec3 joint_root,
    Vec3 tip_root,const Quat *relative_rotation) {
  if(x_handle_is_null(limb->socket))return;
  Vec3 anchor;
  if(!ldk_transform_get_local_position(limb->source,&anchor))return;
  Vec3 scale=nc_v(1,1,1);
  Quat rotation=quat_axis_angle(nc_v(0,1,0),0);
  (void)ldk_transform_get_local_scale(limb->source,&scale);
  (void)ldk_transform_get_local_rotation(limb->source,&rotation);
  /* The socket is a child of the limb anchor. Invert the anchor's authored
   * local transform, preserving arbitrary attachments underneath the socket. */
  Vec3 point=nc_unscaled(nc_unrotate(rotation,nc_sub(tip_root,anchor)),scale);
  (void)ldk_transform_set_local_position(limb->socket,point);
  Quat base=limb->socket_authored_rotation;
  const LDKCreatureSocketComponent *socket_config=ldk_ecs_component_get_const(
      limb->socket,LDK_COMPONENT_TYPE_CREATURE_SOCKET);
  if(socket_config && socket_config->align_with_final_segment) {
    const Vec3 tangent=nc_unscaled(nc_unrotate(rotation,
        nc_sub(tip_root,joint_root)),scale);
    base=quat_mul(nc_rotation_to(tangent),base);
  }
  const Quat rotation_target=relative_rotation?
      quat_mul(base,*relative_rotation):base;
  (void)ldk_transform_set_local_rotation(limb->socket,rotation_target);
}
static bool nc_segment_pose(LDKEntity segment,Vec3 start,Vec3 end) {
  const Vec3 delta=nc_sub(end,start);
  float length=nc_len(delta);
  if(length<NC_SMALL)return false;
  return ldk_transform_set_local_position(segment,start) &&
      ldk_transform_set_local_rotation(segment,nc_rotation_to(delta)) &&
      ldk_transform_set_local_scale(segment,nc_v(1,length,1));
}
static LDKIKVec3 nc_ik(Vec3 v) {return (LDKIKVec3){v.x,v.y,v.z};}
static Vec3 nc_vec(LDKIKVec3 v) {return nc_v(v.x,v.y,v.z);}
static void nc_solve_limb(NCLimbState *limb,
    const LDKCreatureLimbComponent *cfg,Vec3 anchor,Vec3 target,
    const Quat *socket_rotation,bool update_socket) {
  LDKIKPose p;
  if(!ldk_creature_ik_solve(nc_ik(anchor),nc_ik(target),
          cfg->first_length,cfg->second_length,nc_ik(cfg->bend_hint),&p))
    return;
  const Vec3 joint=nc_vec(p.joint);
  const Vec3 tip=nc_vec(p.tip);
  if(limb->geometry_mode==LDK_CREATURE_LIMB_RIGID) {
    (void)nc_segment_pose(limb->part[0],anchor,joint);
    (void)nc_segment_pose(limb->part[1],joint,tip);
  } else {
    Vec3 path[65];float radii[65];u32 count=limb->longitudinal_segments+1;
    Vec3 end=nc_sub(tip,anchor),control=nc_sub(joint,anchor);
    if(limb->geometry_mode==LDK_CREATURE_LIMB_STRAIGHT)control=nc_mul(end,.5f);
    bool unchanged=limb->tube_pose_valid &&
      nc_len(nc_sub(control,limb->tube_control_cache))<NC_SMALL &&
      nc_len(nc_sub(end,limb->tube_end_cache))<NC_SMALL &&
      limb->base_radius==limb->tube_base_cache && limb->tip_radius==limb->tube_tip_cache &&
      limb->color_cache==limb->tube_color_cache;
    (void)ldk_transform_set_local_position(limb->part[0],anchor);
    if(!unchanged) {
      for(u32 i=0;i<count;i++) {
        float t=(float)i/(count-1);
        path[i]=limb->geometry_mode==LDK_CREATURE_LIMB_SMOOTH?ldk_curve_quadratic_bezier(nc_v(0,0,0),control,end,t):nc_mul(end,t);
        radii[i]=limb->base_radius+(limb->tip_radius-limb->base_radius)*t;
      }
      const LDKMeshData *data=ldk_asset_manager_mesh_data_at(nc_assets,limb->mesh[0],0);
      LDKMeshSource *source=ldk_ecs_component_get(limb->part[0],LDK_COMPONENT_TYPE_MESH_SOURCE);
      if(data&&source&&ldk_mesh_tube_vertices_ex(path,radii,count,limb->radial_segments,limb->caps,LDK_RGBA32(limb->color_cache),data->vertices,data->vertex_count)) {
        (void)ldk_transform_set_local_rotation(limb->part[0],quat_axis_angle(nc_v(0,1,0),0));
        (void)ldk_transform_set_local_scale(limb->part[0],nc_v(1,1,1));
        source->dirty=true;
        limb->tube_control_cache=control;limb->tube_end_cache=end;
        limb->tube_base_cache=limb->base_radius;limb->tube_tip_cache=limb->tip_radius;
        limb->tube_color_cache=limb->color_cache;limb->tube_pose_valid=true;
      }
    }
  }
  limb->tip_local=tip;
  /* Socket transforms are authored/serialized. Never write them in Edit:
   * doing so would save an accidental solved-pose transform into the scene.
   * PLAY is allowed to drive sockets and their attached meshes. */
  if(update_socket)nc_socket_update(limb,joint,tip,socket_rotation);
}

/* Authoring motion: keys hold target positions, not joint angles. */
bool ldk_creature_limb_play(LDKEntity limb,
    const LDKCreatureKeyframe *frames,u32 count,
    LDKCreatureTargetSpace space) {
  NCLimbState *state=nc_find_limb(limb);
  if(!state||!frames||!count||count>LDK_CREATURE_MAX_KEYFRAMES||
      (space!=LDK_CREATURE_TARGET_ROOT_LOCAL&&
       space!=LDK_CREATURE_TARGET_WORLD))return false;
  float previous=-1.f;
  for(u32 i=0;i<count;i++) {
    if(!nc_finite(frames[i].target)||!isfinite(frames[i].time)||
        (i==0&&frames[i].time!=0.f)||frames[i].time<=previous)
      return false;
    if(frames[i].rotate_socket) {
      const Quat q=frames[i].socket_rotation;
      if(!isfinite(q.x)||!isfinite(q.y)||!isfinite(q.z)||!isfinite(q.w)||
          q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w<NC_SMALL)return false;
    }
    previous=frames[i].time;
  }
  memcpy(state->motion,frames,count*sizeof(*frames));
  state->motion_count=count;
  state->motion_space=space;
  state->motion_time=0.f;
  state->motion_active=true;
  state->stepping=false;
  return true;
}
void ldk_creature_limb_stop(LDKEntity limb) {
  NCLimbState *state=nc_find_limb(limb);
  if(!state)return;
  state->motion_active=false;
  state->stepping=false;
  NCRootPose pose;
  if(nc_pose_get(ldk_transform_get_parent(limb),&pose)) {
    state->foot_world=nc_to_world(&pose,state->tip_local);
    state->foot_valid=true;
  } else state->foot_valid=false;
}
float ldk_creature_dash_distance_multiplier_get(LDKEntity creature) {
  const LDKCreatureComponent *cfg=ldk_ecs_component_get_const(creature,
      LDK_COMPONENT_TYPE_CREATURE);
  return cfg&&isfinite(cfg->dash_distance_multiplier)&&
      cfg->dash_distance_multiplier>0?cfg->dash_distance_multiplier:1.f;
}
bool ldk_creature_limb_tip_local_get(LDKEntity limb,Vec3 *out) {
  NCLimbState *state=nc_find_limb(limb);
  if(!out||!state)return false;
  *out=state->tip_local;
  return true;
}
bool ldk_creature_limb_socket_get(LDKEntity limb,LDKEntity *out) {
  NCLimbState *state=nc_find_limb(limb);
  if(!out||!state||x_handle_is_null(state->socket))return false;
  *out=state->socket;
  return true;
}
static Vec3 nc_motion_target(NCLimbState *l,
    const NCRootPose *root,float dt,float action_speed,
    bool *finished,Quat *socket_rotation,
    bool *rotate_socket) {
  if(dt>0.f&&isfinite(dt))l->motion_time+=dt*fmaxf(.01f,action_speed);
  const LDKCreatureKeyframe *frame=l->motion;
  u32 hi=1;
  while(hi<l->motion_count && frame[hi].time<l->motion_time)hi++;
  Vec3 point;
  if(hi>=l->motion_count || l->motion_count==1) {
    const LDKCreatureKeyframe last=frame[l->motion_count-1];
    point=last.target;
    *rotate_socket=last.rotate_socket;
    if(*rotate_socket)*socket_rotation=last.socket_rotation;
    *finished=true;
  } else {
    const LDKCreatureKeyframe a=frame[hi-1],b=frame[hi];
    float t=nc_clamp((l->motion_time-a.time)/(b.time-a.time),0,1);
    point=nc_lerp(a.target,b.target,t);
    *rotate_socket=a.rotate_socket||b.rotate_socket;
    if(*rotate_socket) {
      const Quat identity=quat_axis_angle(nc_v(0,1,0),0);
      const Quat qa=a.rotate_socket?a.socket_rotation:identity;
      const Quat qb=b.rotate_socket?b.socket_rotation:identity;
      *socket_rotation=nc_quat_mix(qa,qb,t);
    }
    if(l->motion_time>=frame[l->motion_count-1].time)*finished=true;
  }
  return l->motion_space==LDK_CREATURE_TARGET_WORLD?
      nc_to_local(root,point):point;
}
static float nc_horiz_dist(Vec3 a,Vec3 b) {
  return hypotf(a.x-b.x,a.z-b.z);
}
static Vec3 nc_ground_target(const NCRootPose *p,
    const LDKCreatureComponent *creature,Vec3 rest,LDKEntity root) {
  Vec3 target=nc_to_world(p,rest);
  /* Flat-ground prototype: root position is at the floor reference.
   * Ground contact stays in world coordinates until the next step. */
  target.y=p->position.y+creature->ground_y;
  if(ldk_ecs_component_is_enabled(root,LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT)) {
    const LDKCharacterMovement *movement=ldk_ecs_component_get_const(root,
        LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT);
    if(movement && movement->is_grounded) {
      const float reach=fmaxf(.15f,fabsf(p->scale.y)*.65f);
      const LDKRay ray={.origin=nc_add(target,nc_v(0,reach,0)),
          .direction={0,-1,0}};
      LDKSpatialRaycastHit hit;
      if(ldk_spatial_raycast(ray,2.f*reach,(u16)movement->collision_layer_mask,
          root,&hit) && hit.hit.normal.y>.05f)
        target.y=hit.hit.position.y;
    }
  }
  return target;
}
static bool nc_need_step(const NCLimbState *l,const LDKCreatureLimbComponent *cfg,
    const NCRootPose *pose,const LDKCreatureComponent *owner,LDKEntity root) {
  if(!cfg->ground_contact||l->motion_active||l->stepping||!l->foot_valid)
    return false;
  const float threshold=cfg->step_threshold>0?cfg->step_threshold:owner->step_distance;
  Vec3 desired=nc_ground_target(pose,owner,cfg->rest_target,root);
  return nc_horiz_dist(l->foot_world,desired)>threshold ||
      fabsf(l->foot_world.y-desired.y)>threshold;
}
static void nc_begin_step(NCLimbState *l,const LDKCreatureLimbComponent *cfg,
    const NCRootPose *p,const LDKCreatureComponent *owner,Vec3 velocity,
    Vec3 visual_offset,LDKEntity root) {
  l->step_from=l->foot_world;
  const float speed=nc_len(velocity);
  const Vec3 rest=nc_ground_target(p,owner,cfg->rest_target,root);
  const float distance=nc_horiz_dist(l->step_from,rest);
  const float scale=fmaxf(fabsf(p->scale.x),fabsf(p->scale.z));
  const float stride=fmaxf(.05f,owner->stride_length*scale);
  /* Shorten swing time as the body moves faster. The foot must land ahead
   * of the predicted body, not at its position at lift-off. */
  l->step_duration=nc_clamp(fmaxf(distance,stride*.5f)/
      fmaxf(.65f,speed*owner->step_speed_multiplier),
      NC_MIN_STEP_TIME,NC_MAX_STEP_TIME);
  const Vec3 direction=nc_unit(velocity,nc_v(0,0,0));
  const float lead=fminf(stride*.5f,speed*l->step_duration*.5f);
  NCRootPose landing=*p;
  landing.position=nc_add(p->position,nc_mul(velocity,l->step_duration));
  Vec3 anchor;
  const bool have_anchor=ldk_transform_get_local_position(l->source,&anchor);
  if(have_anchor)anchor=nc_add(anchor,visual_offset);
  const float reach=(cfg->first_length+cfg->second_length)*.995f;
  /* Limit forward placement relative to the predicted hip, preserving the
   * sampled ground height rather than clamping the foot into the air. */
  float lo=0.f,hi=lead;
  l->step_to=nc_ground_target(&landing,owner,cfg->rest_target,root);
  for(int i=0;i<8&&hi>NC_SMALL;i++) {
    const float offset=i==0?hi:(lo+hi)*.5f;
    NCRootPose sample=landing;
    sample.position=nc_add(sample.position,nc_mul(direction,offset));
    const Vec3 candidate=nc_ground_target(&sample,owner,cfg->rest_target,root);
    if(!have_anchor||nc_len(nc_sub(nc_to_local(&landing,candidate),anchor))<=reach) {
      l->step_to=candidate;
      lo=offset;
      if(i==0)break;
    } else hi=offset;
  }
  /* Keep authored lift at nominal speed; reduce it for slow steps and
   * increase it gently for faster ones. Elevation changes are independent
   * of the authored lift and are already included in the endpoints. */
  float nominal_speed=owner->movement_speed;
  if(ldk_ecs_component_is_enabled(root,LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT)) {
    const LDKCharacterMovement *movement=ldk_ecs_component_get_const(root,
        LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT);
    if(movement&&isfinite(movement->speed))nominal_speed=movement->speed;
  }
  const float ratio=nc_clamp(speed/fmaxf(.05f,nominal_speed),0.f,2.f);
  const float lift=fmaxf(0.f,cfg->step_height>0?cfg->step_height:owner->step_height);
  l->step_lift=lift*(.5f+.5f*sqrtf(ratio));
  l->step_age=0.f;
  l->stepping=true;
}
static Vec3 nc_advance_step(NCLimbState *l,float dt) {
  l->step_age+=fmaxf(0.f,dt);
  const float t=nc_clamp(l->step_age/l->step_duration,0,1);
  const float eased=t*t*(3.f-2.f*t);
  Vec3 target=nc_lerp(l->step_from,l->step_to,eased);
  target.y+=sinf(NC_PI*t)*l->step_lift;
  if(t>=1.f) {
    l->foot_world=l->step_to;
    l->stepping=false;
    target=l->foot_world;
  }
  return target;
}

/* Generated editor preview parts can outlive the preview state.
 * Recover only our own invisible/unsaved parts, never user-authored meshes. */
static void nc_editor_orphans_prune(LDKEntity root) {
  LDKEntityRegistry *registry=nc_registry_get();
  const LDKTransform *rt=ldk_ecs_component_get_const(root,
      LDK_COMPONENT_TYPE_TRANSFORM);
  if(!registry||!rt)return;
  LDKEntity e=rt->first_child;
  const u64 hash_a=ldk_entity_name_hash("LDK Limb Segment A");
  const u64 hash_b=ldk_entity_name_hash("LDK Limb Segment B");
  const u64 hash_chain=ldk_entity_name_hash("LDK Creature Chain");
  while(!x_handle_is_null(e)) {
    const LDKTransform *t=ldk_ecs_component_get_const(e,
        LDK_COMPONENT_TYPE_TRANSFORM);
    const LDKEntity next=t?t->next_sibling:x_handle_null();
    const u64 hash=ldk_entity_name_hash_get(registry,e);
    if(ldk_entity_internal_flags_has(registry,e,LDK_ENTITY_INTERNAL_EDITOR)&&
        (hash==hash_a||hash==hash_b||hash==hash_chain))ldk_ecs_entity_destroy(e);
    e=next;
  }
}

static bool nc_limb_present(NCCreatureState *r,LDKEntity source,
    LDKCreatureLimbComponent *cfg,
    const LDKCreatureComponent *owner) {
  if(!cfg)return false;
  if(!ldk_ecs_component_is_enabled(source,
      LDK_COMPONENT_TYPE_CREATURE_LIMB))return false;
  NCLimbState *l=nc_creature_find_limb(r,source);
  if(l) {l->visited=true;return true;}
  if(r->count>=LDK_CREATURE_MAX_LIMBS) {
    ldk_log_error("LDKCreature: too many limbs (limit 16)\n");
    return false;
  }
  Vec3 anchor;
  if(!ldk_transform_get_local_position(source,&anchor))return false;
  LDKCreatureLimbComponent editor_copy;
  if(r->editor_preview) {
    /* Edit preview must not auto-fill (and dirty) the authored component. */
    editor_copy=*cfg;
    nc_limb_defaults(&editor_copy,anchor);
    cfg=&editor_copy;
  } else nc_limb_defaults(cfg,anchor);
  l=&r->limb[r->count];
  memset(l,0,sizeof(*l));
  l->source=source;
  l->part[0]=l->part[1]=x_handle_null();
  l->mesh[0].h=l->mesh[1].h=x_handle_null();
  l->socket=nc_socket_find(source);
  l->socket_authored_rotation=quat_axis_angle(nc_v(0,1,0),0);
  if(!x_handle_is_null(l->socket))
    (void)ldk_transform_get_local_rotation(l->socket,&l->socket_authored_rotation);
  l->visited=true;
  if(!nc_build_limb(r,l,cfg,owner)) {
    nc_limb_destroy(l);
    return false;
  }
  r->count++;
  return true;
}
static void nc_sync_children(NCCreatureState *r,
    const LDKCreatureComponent *owner) {
  for(u32 i=0;i<r->count;i++)r->limb[i].visited=false;
  const LDKTransform *root=ldk_ecs_component_get_const(r->root,
      LDK_COMPONENT_TYPE_TRANSFORM);
  LDKEntity child=root?root->first_child:x_handle_null();
  while(!x_handle_is_null(child)) {
    const LDKTransform *ct=ldk_ecs_component_get_const(child,
        LDK_COMPONENT_TYPE_TRANSFORM);
    LDKEntity next=ct?ct->next_sibling:x_handle_null();
    LDKCreatureLimbComponent *cfg=ldk_ecs_component_get(child,
        LDK_COMPONENT_TYPE_CREATURE_LIMB);
    (void)nc_limb_present(r,child,cfg,owner);
    child=next;
  }
  for(u32 i=0;i<r->count;) {
    if(r->limb[i].visited) {i++;continue;}
    nc_limb_destroy(&r->limb[i]);
    r->limb[i]=r->limb[--r->count];
  }
}

/* A base action requests linear locomotion relative to the creature's facing.
 * This is a minimal movement COMMAND for the example arena, not root-motion
 * animation. For a real game, route these commands through the collision/
 * navigation controller; only that controller should write the root transform.
 * When STOP is selected, no horizontal translation is applied, but FABRIK
 * remains live for any action tracks selected by the game.
 * This implementation intentionally never changes the creature's yaw:
 * strafing is lateral movement while facing stays unchanged.
 */
static void nc_base_action_move(NCCreatureState *r,
    const LDKCreatureComponent *cfg,NCRootPose *p,float dt) {
  (void)r;
  Vec3 direction=nc_v(0,0,0);
  switch((LDKCreatureBaseAction)cfg->base_action) {
    case LDK_CREATURE_WALK_FORWARD: direction.z=1.f;break;
    case LDK_CREATURE_WALK_BACKWARD: direction.z=-1.f;break;
    case LDK_CREATURE_STRAFE_LEFT: direction.x=-1.f;break;
    case LDK_CREATURE_STRAFE_RIGHT: direction.x=1.f;break;
    case LDK_CREATURE_STOP:
    default:return;
  }
  if(!isfinite(dt)||dt<=0.f||!isfinite(cfg->movement_speed))return;
  /* Safeguard for long frame stalls without adding a frame-dependent gait. */
  const float step_time=fminf(dt,.1f);
  Vec3 world=nc_rotate(p->rotation,direction);
  world.y=0.f;
  world=nc_unit(world,nc_v(0,0,0));
  const Vec3 next_position=nc_add(p->position,
      nc_mul(world,step_time*cfg->movement_speed));
  if(ldk_transform_set_local_position(r->root,next_position))
    p->position=next_position;
}

/* Compute from the physical pose every frame (no accumulated transforms).
 * Body height is a world-space Y offset, converted to root-local space for IK.
 * The renderer applies that same offset to non-procedural body meshes. */
static Vec3 nc_body_height_update(NCCreatureState *r,
    const LDKCreatureComponent *cfg,const NCRootPose *p) {
  r->visual_height_offset=cfg->body_height-cfg->authored_body_height;
  return nc_unscaled(nc_unrotate(p->rotation,
      nc_v(0,r->visual_height_offset,0)),p->scale);
}

/* For collision-controlled roots the enum reports the gait selected from
 * actual local displacement rather than requesting another translation. */
static LDKCreatureBaseAction nc_external_base_action(Vec3 local,float speed) {
  if(speed<.025f) return LDK_CREATURE_STOP;
  if(fabsf(local.z)>=fabsf(local.x))
    return local.z>=0?LDK_CREATURE_WALK_FORWARD:LDK_CREATURE_WALK_BACKWARD;
  return local.x>=0?LDK_CREATURE_STRAFE_RIGHT:LDK_CREATURE_STRAFE_LEFT;
}

static void nc_limb_contact_update(NCLimbState *l,
    const LDKCreatureLimbComponent *limb,bool ground_changed,
    bool locomotion_enabled,bool airborne) {
  if(!l->ground_contact_known||l->was_ground_contact!=limb->ground_contact||
      memcmp(&l->rest_target_cache,&limb->rest_target,sizeof(Vec3))||
      ground_changed||!locomotion_enabled||airborne||
      !limb->ground_contact) {
    l->foot_valid=false;
    l->stepping=false;
  }
  l->ground_contact_known=true;
  l->was_ground_contact=limb->ground_contact;
  l->rest_target_cache=limb->rest_target;
}

static bool nc_gait_member(const NCLimbState *l,
    const LDKCreatureLimbComponent *c,u32 group) {
  return c&&c->ground_contact&&c->gait_group%4u==group&&
      !c->preview_target_enabled&&!l->motion_active&&l->foot_valid&&!l->stepping;
}

static void nc_creature_update(NCCreatureState *r,
    LDKCreatureComponent *cfg,float dt) {
  NCRootPose p;
  if(!nc_pose_get(r->root,&p)) {r->visual_height_offset=0.f;return;}
  nc_root_defaults(cfg);
  const bool external=ldk_ecs_component_is_enabled(r->root,
      LDK_COMPONENT_TYPE_CHARACTER_MOVEMENT);
  if(!external&&cfg->locomotion_enabled)
    nc_base_action_move(r,cfg,&p,dt);
  const Vec3 visual_offset=nc_body_height_update(r,cfg,&p);
  const bool ground_changed=r->previous_valid&&
      cfg->ground_y!=r->previous_ground_y;
  r->previous_ground_y=cfg->ground_y;
  nc_sync_children(r,cfg);
  nc_chains_update(r,dt);
  cfg=ldk_ecs_component_get(r->root,
      LDK_COMPONENT_TYPE_CREATURE);
  if(!cfg)return;
  if(!r->previous_valid) {
    r->previous_position=p.position;
    r->previous_valid=true;
  }
  Vec3 translation=nc_sub(p.position,r->previous_position);
  translation.y=0.f;
  const float distance=nc_len(translation);
  r->speed=dt>NC_SMALL?distance/dt:0.f;
  /* Direction comes from MEASURED translation, not a guessed animation state.
   * Thus the same swing logic also works when an external controller moves
   * the root instead of the simple directional command above. */
  if(distance>NC_SMALL) {
    r->movement_local=nc_unit(nc_unrotate(p.rotation,translation),nc_v(0,0,0));
    r->movement_local.y=0.f;
  } else r->movement_local=nc_v(0,0,0);
  if(external) {
    /* This is an animation result, not a second movement command. */
    cfg->base_action=nc_external_base_action(r->movement_local,r->speed);
  }
  const bool airborne=external && !ldk_character_movement_is_grounded(r->root);
  r->previous_position=p.position;
  r->travel+=distance;
  cfg->actual_speed=r->speed;
  cfg->visible_limbs=r->count;
  if(distance>NC_TELEPORT_DISTANCE) {
    /* Teleporting a character invalidates its previous world-pinned feet. */
    for(u32 i=0;i<r->count;i++) {
      r->limb[i].foot_valid=false;
      r->limb[i].stepping=false;
    }
  }
  /* Gather authored limb configs again; no pointers are held during creation. */
  for(u32 i=0;i<r->count;i++) {
    NCLimbState *l=&r->limb[i];
    LDKCreatureLimbComponent *limb=ldk_ecs_component_get(l->source,
        LDK_COMPONENT_TYPE_CREATURE_LIMB);
    Vec3 anchor;
    if(!limb||!ldk_transform_get_local_position(l->source,&anchor))continue;
    nc_limb_defaults(limb,anchor);
    (void)nc_refresh_geometry(l,limb,cfg);
    /* Changing contact mode, the authored rest pose or the floor invalidates
     * cached footsteps. Free limbs must never keep the gait scheduler busy. */
    nc_limb_contact_update(l,limb,ground_changed,cfg->locomotion_enabled,airborne);
    Vec3 guide;
    if(!airborne&&limb->ground_contact&&!l->foot_valid&&!l->motion_active&&
        !nc_guide_target_get(l->source,&guide)) {
      l->foot_world=nc_ground_target(&p,cfg,limb->rest_target,r->root);
      l->foot_valid=true;
    }
  }
  /* If no foot is moving, start exactly one gait group. The next group is
   * chosen fairly, independent of the number of legs in each group. */
  bool busy=false;
  for(u32 i=0;i<r->count;i++)if(r->limb[i].stepping)busy=true;
  if(cfg->locomotion_enabled&&!busy&&!airborne) {
    for(u32 offset=0;offset<4;offset++) {
      u32 group=(r->next_group+offset)%4u;
      bool needed=false;
      for(u32 i=0;i<r->count;i++) {
        NCLimbState *l=&r->limb[i];
        LDKCreatureLimbComponent *c=ldk_ecs_component_get(l->source,
            LDK_COMPONENT_TYPE_CREATURE_LIMB);
        Vec3 guide;
        if(nc_gait_member(l,c,group)&&!nc_guide_target_get(l->source,&guide)&&
            nc_need_step(l,c,&p,cfg,r->root))needed=true;
      }
      if(!needed)continue;
      for(u32 i=0;i<r->count;i++) {
        NCLimbState *l=&r->limb[i];
        LDKCreatureLimbComponent *c=ldk_ecs_component_get(l->source,
            LDK_COMPONENT_TYPE_CREATURE_LIMB);
        Vec3 guide;
        /* One member crossing the threshold starts the whole eligible group. */
        if(nc_gait_member(l,c,group)&&!nc_guide_target_get(l->source,&guide))
          nc_begin_step(l,c,&p,cfg,dt>NC_SMALL?nc_mul(translation,1.f/dt):nc_v(0,0,0),
              visual_offset,r->root);
      }
      r->next_group=(group+1u)%4u;
      break;
    }
  }
  /* Solve ALL limbs from a target, regardless of their gait or action state. */
  for(u32 i=0;i<r->count;i++) {
    NCLimbState *l=&r->limb[i];
    LDKCreatureLimbComponent *c=ldk_ecs_component_get(l->source,
        LDK_COMPONENT_TYPE_CREATURE_LIMB);
    Vec3 anchor;
    if(!c||!ldk_transform_get_local_position(l->source,&anchor))continue;
    anchor=nc_add(anchor,visual_offset);
    Vec3 target=nc_add(c->rest_target,visual_offset);
    Vec3 guided_target=nc_v(0,0,0);
    const bool guided=nc_guide_target_get(l->source,&guided_target);
    bool motion_ended=false;
    bool socket_rotation_active=false;
    Quat socket_rotation=quat_axis_angle(nc_v(0,1,0),0);
    /* Releasing a manual pose resumes from the current tip, not from an old
     * world-foot position that may be many meters away after locomotion. */
    if(((l->was_preview&&!c->preview_target_enabled)||
        (l->was_guided&&!guided))&&c->ground_contact&&
        cfg->locomotion_enabled&&!airborne) {
      l->foot_world=nc_to_world(&p,l->tip_local);
      l->foot_valid=true;
    }
    l->was_preview=c->preview_target_enabled;
    l->was_guided=guided;
    if(c->preview_target_enabled) {
      target=nc_add(c->preview_target,visual_offset);
      l->stepping=false;
    } else if(l->motion_active) {
      bool finished=false;
      target=nc_motion_target(l,&p,dt,cfg->action_speed_multiplier,&finished,
          &socket_rotation,&socket_rotation_active);
      if(finished) {
        l->motion_active=false;
        l->stepping=false;
        motion_ended=true;
      }
    } else if(guided) {
      /* An authored pose guide temporarily takes over any limb, including
       * ground-contact limbs. A special motion track takes priority. */
      target=nc_add(guided_target,visual_offset);
      l->stepping=false;
    } else if(c->ground_contact) {
      if(!airborne&&l->foot_valid) {
        Vec3 world=l->stepping?nc_advance_step(l,dt):l->foot_world;
        target=nc_to_local(&p,world);
      }
    } else if(cfg->locomotion_enabled&&c->swing_amplitude>0&&r->speed>NC_SMALL) {
      const float scale=fmaxf(fabsf(p.scale.x),fabsf(p.scale.z));
      const float phase=(r->travel/fmaxf(.05f,cfg->stride_length*scale))*
          (2.f*NC_PI)+(c->gait_group%2u?NC_PI:0.f);
      /* Forward, backward and strafe share the same locomotion phase.
       * Reversing the actual direction reverses the free-limb excursion. */
      const float swing=sinf(phase)*c->swing_amplitude;
      target.x+=swing*r->movement_local.x;
      target.z+=swing*r->movement_local.z;
    }
    if(nc_finite(target)) {
      nc_solve_limb(l,c,anchor,target,
          socket_rotation_active?&socket_rotation:NULL,true);
      if(motion_ended && c->ground_contact &&
          cfg->locomotion_enabled && !airborne) {
        /* The same limb can return to standing after an attack: replant with
         * an ordinary step, starting at the actual final attacking pose. */
        l->foot_world=nc_to_world(&p,l->tip_local);
        l->foot_valid=true;
      }
    }
  }
}

/* The Edit-mode callback never runs the movement command, foot stepping or
 * action timeline. It simply reads authored transforms, solves FABRIK and
 * places runtime-only editor geometry. No authored transforms are written.
 * It intentionally does NOT initialize or mutate authored component defaults. */
static void nc_creature_editor_pose(NCCreatureState *r,
    const LDKCreatureComponent *authored) {
  NCRootPose pose;
  if(!nc_pose_get(r->root,&pose)) {r->visual_height_offset=0.f;return;}
  LDKCreatureComponent owner=*authored;
  nc_root_defaults(&owner);
  const Vec3 visual_offset=nc_body_height_update(r,&owner,&pose);
  nc_sync_children(r,&owner);
  nc_chains_update(r,0);
  for(u32 i=0;i<r->count;i++) {
    NCLimbState *state=&r->limb[i];
    const LDKCreatureLimbComponent *source=ldk_ecs_component_get_const(
        state->source,LDK_COMPONENT_TYPE_CREATURE_LIMB);
    Vec3 anchor;
    if(!source||!ldk_transform_get_local_position(state->source,&anchor))
      continue;
    LDKCreatureLimbComponent limb=*source;
    nc_limb_defaults(&limb,anchor);
    (void)nc_refresh_geometry(state,&limb,&owner);
    anchor=nc_add(anchor,visual_offset);
    Vec3 target=nc_add(limb.rest_target,visual_offset);
    Vec3 guide;
    if(limb.preview_target_enabled)target=nc_add(limb.preview_target,visual_offset);
    else if(nc_guide_target_get(state->source,&guide))target=nc_add(guide,visual_offset);
    else if(limb.ground_contact)
      target=nc_to_local(&pose,nc_ground_target(&pose,&owner,limb.rest_target,r->root));
    if(nc_finite(target))nc_solve_limb(state,&limb,anchor,target,NULL,false);
  }
}

typedef struct NCEditorRoots {
  LDKEntity *items;
  u32 count,capacity;
  bool ok;
} NCEditorRoots;
static bool nc_editor_collect(LDKEntity e,void *user) {
  NCEditorRoots *list=user;
  const u32 type=LDK_COMPONENT_TYPE_CREATURE;
  if(!ldk_ecs_component_get_const(e,type)||
      !ldk_ecs_component_is_enabled(e,type))return true;
  if(list->count==list->capacity) {
    const u32 capacity=list->capacity?list->capacity*2u:16u;
    LDKEntity *new_items=realloc(list->items,capacity*sizeof(*new_items));
    if(!new_items) {list->ok=false;return false;}
    list->items=new_items;
    list->capacity=capacity;
  }
  list->items[list->count++]=e;
  return true;
}

LDK_API void ldk_creature_editor_update(
    u64 system_id,void *data,float dt) {
  (void)system_id;(void)data;(void)dt;
  if(!nc_assets)nc_assets=ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  if(!nc_assets)return;
  NCEditorRoots roots={0};
  roots.ok=true;
  (void)ldk_ecs_entity_foreach(nc_editor_collect,&roots);
  if(!roots.ok) {free(roots.items);return;}
  for(NCCreatureState *r=nc_creatures;r;r=r->next)r->visited=false;
  for(u32 i=0;i<roots.count;i++) {
    const LDKEntity entity=roots.items[i];
    const LDKCreatureComponent *owner=ldk_ecs_component_get_const(
        entity,LDK_COMPONENT_TYPE_CREATURE);
    if(!owner)continue;
    NCCreatureState *r=nc_find_creature(entity);
    if(r&&!r->editor_preview) {
      /* Do not accidentally reuse live PLAY geometry in an Edit preview. */
      r->visited=false;
      continue;
    }
    if(!r) {
      nc_editor_orphans_prune(entity);
      r=calloc(1,sizeof(*r));
      if(!r)continue;
      r->root=entity;
      r->editor_preview=true;
      r->next=nc_creatures;
      nc_creatures=r;
    }
    r->visited=true;
    nc_creature_editor_pose(r,owner);
  }
  free(roots.items);
  NCCreatureState **slot=&nc_creatures;
  while(*slot) {
    NCCreatureState *r=*slot;
    if(!r->visited) {
      *slot=r->next;
      nc_creature_destroy(r);
    } else slot=&r->next;
  }
  nc_refresh_visual_offsets_active();
}

int ldk_creature_system_initialize(void *data) {
  (void)data;
  nc_clear();
  nc_assets=ldk_module_get(LDK_MODULE_ASSET_MANAGER);
  return nc_assets?0:-1;
}
void ldk_creature_system_update(void *data,const LDKEntityGroup *group,float dt) {
  LDKCreatureSystem *system=(LDKCreatureSystem*)data;
  if(!system)return;
  for(NCCreatureState *r=nc_creatures;r;r=r->next)r->visited=false;
  if(group)for(u32 i=0;i<group->count;i++) {
    LDKEntity entity=group->entities[i];
    LDKCreatureComponent *cfg=ldk_ecs_component_get(entity,
        LDK_COMPONENT_TYPE_CREATURE);
    if(!cfg)continue;
    NCCreatureState *r=nc_find_creature(entity);
    if(!r) {
      r=(NCCreatureState*)calloc(1,sizeof(*r));
      if(!r)break;
      r->root=entity;
      r->next=nc_creatures;
      nc_creatures=r;
    }
    r->visited=true;
    nc_creature_update(r,cfg,dt);
  }
  /* Scene edits, deserialization or prefab deletion can remove a root while
   * PLAY is running. Release generated children/assets and leave authored
   * bodies/limbs/sockets completely untouched. */
  NCCreatureState **slot=&nc_creatures;
  while(*slot) {
    NCCreatureState *r=*slot;
    if(!r->visited) {
      *slot=r->next;
      nc_creature_destroy(r);
    } else slot=&r->next;
  }
  system->active_creatures=0;
  system->active_limbs=0;
  for(NCCreatureState *r=nc_creatures;r;r=r->next) {
    system->active_creatures++;
    system->active_limbs+=r->count;
  }
  nc_refresh_visual_offsets_active();
}
void ldk_creature_system_terminate(void *data) {
  (void)data;
  nc_clear();
  nc_assets=NULL;
}

/* Release Edit preview before scene/engine teardown.
 * Also safe if the caller has already destroyed the scene. */
void ldk_creature_editor_preview_release(void) {
  nc_clear();
  nc_assets=NULL;
}
