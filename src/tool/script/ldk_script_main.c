#include "ldk_script_catalog.h"
#include "ldk_script_emit.h"
#include <ldk_package.h>
#include <stdx/stdx_string.h>
#ifdef LDK_SCRIPT_DEFAULT_CATALOG
#include "ldk_script_defaults.h"
#endif

static void s_usage(void)
{
  fprintf(stderr,
      "usage: ldk_script_compiler [--engine header...] [--game source...]\n"
      "       [--catalog] [--deps] --check file.script [more.script...]\n"
      "   or: ldk_script_compiler [same options] --emit-c file.script out.c\n"
      "       [--name symbol_suffix] [--inputs manifest]\n"
      "       [--asset runtree/relative/path.script]\n");
}

static void s_catalog(void)
{
  for (u32 i = 0; i < ldki_script_catalog_count(); ++i)
  {
    const LDKFunctionMeta *meta = ldki_script_catalog_get(i);
    printf("%s\t%u\t%u\t%u\t%u\t%s", meta->name, meta->signature,
        (u32)meta->event, (u32)meta->pure, meta->return_type, meta->category);
    for (u32 p = 0; p < meta->parameter_count; ++p)
      printf("\tin %s %u", meta->parameters[p].name, meta->parameters[p].type);
    for (u32 p = 0; p < meta->output_count; ++p)
      printf("\tout %s %u", meta->outputs[p].name, meta->outputs[p].type);
    putchar('\n');
  }
}

static void s_dependencies(const LDKScript *script,
    const LDKPreparedScript *prepared, const u32 *order)
{
  for (u32 j = 0; j < script->node_count; ++j)
  {
    u32 i = order[j];
    const LDKScriptNode *node = &script->nodes[i];
    const LDKFunctionMeta *meta = prepared->nodes[i].meta;
    printf("  node %u %s", node->id, ldki_script_kind_names[node->kind]);
    if (meta)
    {
      const LDKMetaFunction *fn = ldki_script_catalog_native(meta);
      printf(" %s", meta->name);
      if (fn)
        printf(" (%s:%u)", fn->source_path, fn->source_line);
    }
    else if (node->variable_id)
      printf(" %s", script->variables[prepared->nodes[i].variable_index].name);
    putchar('\n');
    for (u32 k = 0; k < script->link_count; ++k)
    {
      const LDKPreparedScriptLink *link = &prepared->links[k];
      if (link->to == i)
        printf("    %s %u.%u -> %u.%u\n", link->execution ? "exec" : "data",
            script->nodes[link->from].id, link->from_pin, node->id,
            link->to_pin);
    }
  }
}

typedef struct ScriptInputs
{
  char *data;
  const char **files;
  u32 engine_count, game_count;
} ScriptInputs;

/* CMake writes one path per line. Keep paths with spaces intact and avoid
 * the Windows command line length limit for projects with many headers. */
static bool s_inputs(const char *path, ScriptInputs *inputs)
{
  size_t size = 0;
  if (!ldk_meta_read_file(path, &inputs->data, &size) ||
      size > 16u * 1024u * 1024u || memchr(inputs->data, 0, size))
    return false;
  size_t lines = 1;
  for (size_t i = 0; i < size; ++i)
    if (inputs->data[i] == '\n')
      ++lines;
  inputs->files = calloc(lines, sizeof(*inputs->files));
  if (!inputs->files)
    return false;
  bool game = false;
  for (char *line = strtok(inputs->data, "\r\n"); line;
      line = strtok(NULL, "\r\n"))
  {
    if (!strcmp(line, "[game]"))
    {
      game = true;
      continue;
    }
    inputs->files[inputs->engine_count + inputs->game_count] = line;
    if (game)
      ++inputs->game_count;
    else
      ++inputs->engine_count;
  }
  return inputs->engine_count != 0;
}

static const char *s_asset(const char *path)
{
  const char *name = path;
  for (const char *p = path; *p; ++p)
  {
    if (*p != '/' && *p != '\\')
      continue;
    if (p - name == 7 && !strncmp(name, "runtree", 7))
      return p + 1;
    name = p + 1;
  }
  return name;
}

static bool s_process(const char *path, bool deps, const char *output,
    const char *name, const char *asset)
{
  LDKScript graph = {0};
  LDKPreparedScript prepared = {0};
  LDKScriptResult result = {0};
  u32 *order = NULL;
  char *text = NULL;
  size_t size = 0;
  bool ok = ldk_meta_read_file(path, &text, &size);
  if (!ok || size > 1024u * 1024u || memchr(text, 0, size))
    ok = ldki_script_error(
        &result, "Unreadable script, embedded NUL or file over 1 MiB.");
  else
    ok = ldki_script_from_tml_ordered(
        text, &graph, &result, deps ? &order : NULL);
  LDKScriptEmission unit = {0};
  char relative[LDK_ASSET_PATH_MAX_LENGTH + 1u];
  if (ok && output)
  {
    const char *key = asset ? asset : s_asset(path);
    if (strlen(key) >= sizeof(relative))
      ok = ldki_script_error(&result, "Script path is too long.");
    else
    {
      strcpy(relative, key);
      for (char *p = relative; *p; ++p)
        if (*p == '\\')
          *p = '/';
      if (!ldk_package_path_is_valid(relative))
        ok = ldki_script_error(&result, "Invalid script asset path.");
      unit.asset = relative;
      unit.size = (u32)size;
      unit.hash = x_cstr_hash(text);
    }
  }
  free(text);
  if (ok && !ldki_script_prepare(&graph, &prepared))
    ok = ldki_script_error(&result, "Cannot prepare script graph.");
  if (ok && output)
    ok = ldki_script_emit_c(&graph, &prepared, name, output, &unit, &result);
  if (ok)
  {
    printf("%s: %u nodes, %u links, %u entries, %u literals\n", path,
        graph.node_count, graph.link_count, prepared.entry_count,
        prepared.literal_count);
    if (deps)
      s_dependencies(&graph, &prepared, order);
  }
  else
    fprintf(stderr, "%s: error: %s\n", path, result.error);
  free(order);
  ldki_script_prepared_clear(&prepared);
  ldk_script_clear(&graph);
  return ok;
}

int main(int argc, char **argv)
{
  bool catalog = false, deps = false, ok = true;
  const char **engine = NULL, **game = NULL, **scripts = NULL;
  const char *output = NULL, *name = NULL, *asset = NULL, *manifest = NULL;
  u32 engine_count = 0, game_count = 0, script_count = 0;
  const char **paths = calloc((size_t)argc, sizeof(*paths));
  if (!paths)
    return 1;
  for (int i = 1; i < argc; ++i)
    paths[i] = argv[i];
  for (int i = 1; i < argc && ok;)
  {
    const char *option = paths[i++];
    if (!strcmp(option, "--catalog"))
    {
      catalog = true;
      continue;
    }
    if (!strcmp(option, "--deps"))
    {
      deps = true;
      continue;
    }
    int start = i;
    while (i < argc && strncmp(paths[i], "--", 2))
      ++i;
    if (start == i)
      ok = false;
    else if (!strcmp(option, "--engine") && !engine)
    {
      engine = paths + start;
      engine_count = (u32)(i - start);
    }
    else if (!strcmp(option, "--game") && !game)
    {
      game = paths + start;
      game_count = (u32)(i - start);
    }
    else if (!strcmp(option, "--check") && !scripts)
    {
      scripts = paths + start;
      script_count = (u32)(i - start);
    }
    else if (!strcmp(option, "--emit-c") && !scripts && i - start == 2)
    {
      scripts = paths + start;
      script_count = 1;
      output = paths[start + 1];
    }
    else if (!strcmp(option, "--name") && !name && i - start == 1)
      name = paths[start];
    else if (!strcmp(option, "--asset") && !asset && i - start == 1)
      asset = paths[start];
    else if (!strcmp(option, "--inputs") && !manifest && i - start == 1)
      manifest = paths[start];
    else
      ok = false;
  }
  if (output)
  {
    const char *extension = strrchr(scripts[0], '.');
    if (!extension || strcmp(extension, ".script"))
      ok = false;
  }
  if (!ok || ((name || asset) && !output) || (manifest && (engine || game)) ||
      (!scripts && (!catalog || deps)))
  {
    s_usage();
    free(paths);
    return 2;
  }
  ScriptInputs inputs = {0};
#ifdef LDK_SCRIPT_DEFAULT_CATALOG
  if (!manifest && !engine && !game && scripts)
  {
    manifest = LDK_DEFAULT_ENGINE_INPUTS;
    /* Select a game catalog only for scripts in its own runtree. */
    for (u32 i = 0; i < script_count; ++i)
    {
#ifdef _WIN32
      char *full = _fullpath(NULL, scripts[i], 0);
#else
      char *full = realpath(scripts[i], NULL);
#endif
      if (!full)
        continue;
      for (char *p = full; *p; ++p)
        if (*p == '\\')
          *p = '/';
      for (size_t j = 0; s_defaults[j].root; ++j)
      {
#ifdef _WIN32
        if (_strnicmp(full, s_defaults[j].root, strlen(s_defaults[j].root)))
#else
        if (strncmp(full, s_defaults[j].root, strlen(s_defaults[j].root)))
#endif
          continue;
        manifest = s_defaults[j].inputs;
        break;
      }
      free(full);
    }
  }
#endif
  if (manifest)
  {
    ok = s_inputs(manifest, &inputs);
    if (ok)
    {
      engine = inputs.files;
      engine_count = inputs.engine_count;
      game = inputs.files + engine_count;
      game_count = inputs.game_count;
    }
    else
      fprintf(stderr, "Cannot read script inputs '%s'.\n", manifest);
  }
  if (!ok || !ldki_script_catalog_open(engine, engine_count, game, game_count))
  {
    fprintf(stderr, "Cannot build script catalog.\n");
    free(inputs.files);
    free(inputs.data);
    free(paths);
    return 1;
  }
  if (catalog)
    s_catalog();
  for (u32 i = 0; i < script_count; ++i)
    if (!s_process(scripts[i], deps, output, name ? name : "script", asset))
      ok = false;
  ldki_script_catalog_close();
  free(inputs.files);
  free(inputs.data);
  free(paths);
  return ok ? 0 : 1;
}
