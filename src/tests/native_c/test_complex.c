#include "ldk_script_bundle.h"
#include "complex_api.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
extern const LDKScriptUnit ldk_unit_complex;
float game_sum(const float *v,u32 n) { float x=0; for(u32 i=0;i<n;++i)x+=v[i]; return x; }
GameFloats game_arr(GameFloats a) { a.values[0]+=1; return a; }
float game_split(float input,float *other) { *other=input+2; return input; }
static u32 node;
u32 ldk_script_native_node_enter(u32 key) { assert(key); u32 old=node; node=key; return old; }
void ldk_script_native_node_leave(u32 previous) { node=previous; }
static float values[2]; static u32 count;
static void capture(float v,void *user) { (void)user; assert(count<2); values[count++]=v; }
int main(void) {
  const LDKCompiledScript *c=ldk_unit_complex.native;
  void *state=malloc(c->state_size); c->initialize(state);
  LDKTypedEvent ev={.signature=c->entries[0].signature}; strcpy(ev.name,c->entries[0].name);
  assert(!c->entries[0].run(state,&ev,capture,NULL,NULL).message);
  assert(count==2 && values[0]==7 && values[1]==9 && !node); free(state); return 0;
}
