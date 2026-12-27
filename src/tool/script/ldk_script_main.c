#include "ldk_script_catalog.h"
#include "ldk_script_emit.h"
#include "ldk_script_native_emit.h"
#include "ldk_script_fingerprint.h"
#include <ldk_package.h>
#include <module/ldk_asset_source.h>
#include <stdx/stdx_string.h>
#include <stdx/stdx_ini.h>
#include <ctype.h>
#ifdef LDK_SCRIPT_DEFAULT_CATALOG
#include "ldk_script_defaults.h"
#endif

static void s_usage(void)
{
  fprintf(stderr,
      "usage: ldk_script_compiler [--engine header...] [--game source...]\n"
      "       [--catalog] [--deps] --check file.script [more.script...]\n"
      "   or: ldk_script_compiler [same options] --emit-c file.script out.c\n"
      "       --emit-native-c: standalone preview\n"
      "       [--name symbol_suffix] [--inputs manifest] [--include-dir directory...]\n"
      "       [--asset runtree/relative/path.script]\n"
      "       [--root runtree --registry project.ldk] [--units manifest] "
      "[--depfile out.d]\n");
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

/* Each manifest line maps a generated unit name to its source file.
 * Names are shared by the compiler and the build system; imports never
 * copy the graph or emit another unit's function bodies. */
typedef struct ScriptUnitName
{
  const char *name;
  char *path;
} ScriptUnitName;

typedef struct ScriptUnits
{
  char *text;
  ScriptUnitName *items;
  size_t count;
} ScriptUnits;

static char *s_fullpath(const char *path)
{
#ifdef _WIN32
  char *full = _fullpath(NULL, path, 0);
#else
  char *full = realpath(path, NULL);
#endif
  if (full)
    for (char *p = full; *p; ++p)
      if (*p == '\\')
        *p = '/';
  return full;
}

static bool s_same_path(const char *a, const char *b)
{
#ifdef _WIN32
  return !_stricmp(a, b);
#else
  return !strcmp(a, b);
#endif
}

static const char *s_unit_name(const ScriptUnits *units, const char *path)
{
  if (units)
    for (size_t i = 0; i < units->count; ++i)
      if (s_same_path(units->items[i].path, path))
        return units->items[i].name;
  return NULL;
}

static bool s_units_load(ScriptUnits *units, const char *path)
{
  size_t size = 0;
  if (!ldk_meta_read_file(path, &units->text, &size) ||
      size > 16u * 1024u * 1024u || memchr(units->text, 0, size))
    return false;
  size_t lines = 1u;
  for (size_t i = 0; i < size; ++i)
    if (units->text[i] == '\n')
      ++lines;
  units->items = calloc(lines, sizeof(*units->items));
  if (!units->items)
    return false;
  for (char *line = strtok(units->text, "\r\n"); line;
      line = strtok(NULL, "\r\n"))
  {
    char *source = strchr(line, '\t');
    if (!source)
      return false;
    *source++ = 0;
    if (!*line || strlen(line) > 63u ||
        line[strspn(line, "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                          "abcdefghijklmnopqrstuvwxyz_0123456789")])
      return false;
    char *full = s_fullpath(source);
    if (!full)
      return false;
    bool duplicate = s_unit_name(units, full) != NULL;
    for (size_t i = 0; i < units->count; ++i)
      if (!strcmp(units->items[i].name, line))
        duplicate = true;
    if (duplicate)
    {
      free(full);
      return false;
    }
    units->items[units->count++] = (ScriptUnitName){line, full};
  }
  return units->count != 0;
}

static void s_units_clear(ScriptUnits *units)
{
  for (size_t i = 0; i < units->count; ++i)
    free(units->items[i].path);
  free(units->items);
  free(units->text);
}

typedef struct ScriptImportSource
{
  struct ScriptImportSource *next;
  char *path;
  LDKScript graph;
  bool validated;
} ScriptImportSource;

typedef struct ScriptImports
{
  const char *root;
  const XIni *registry;
  const ScriptUnits *units;
  LDKScriptResult *result;
  const char *stack[64];
  ScriptImportSource *sources;
  FILE *dependencies;
} ScriptImports;

static bool s_dependency(FILE *file, const char *path)
{
  if (!file) return true;
  for (const char *p = path; *p; ++p)
  {
    if (*p == '$' && fputc('$', file) == EOF) return false;
    if ((*p == ' ' || *p == '#') && fputc('\\', file) == EOF) return false;
    if (fputc(*p == '\\' ? '/' : *p, file) == EOF) return false;
  }
  return !ferror(file);
}

static bool s_import_error(ScriptImports *ctx, const char *message)
{
  return ldki_script_error(ctx->result, message);
}

static bool s_import_signature(const LDKScriptFunction *a,
    const LDKScriptFunction *b)
{
  if (a->input_count != b->input_count || a->output_count != b->output_count)
    return false;
  for (u32 d = 0; d < 2; ++d)
  {
    const LDKScriptFunctionPort *pa = d ? a->outputs : a->inputs;
    const LDKScriptFunctionPort *pb = d ? b->outputs : b->inputs;
    for (u32 i = 0; i < (d ? a->output_count : a->input_count); ++i)
      if (pa[i].type != pb[i].type || strcmp(pa[i].name, pb[i].name))
        return false;
  }
  return true;
}

static const char *s_import_asset(const XIni *registry, const char *guid)
{
  for (int i = 0; i < x_ini_section_count(registry); ++i)
    if (!strcmp(x_ini_section_name(registry, i), "assets"))
      for (int j = 0; j < x_ini_key_count(registry, i); ++j)
      {
        const char *key = x_ini_key_name(registry, i, j);
        if (strlen(key) != LDK_ASSET_GUID_LENGTH)
          continue;
        size_t k = 0;
        while (k < LDK_ASSET_GUID_LENGTH && tolower((unsigned char)key[k]) ==
                                                tolower((unsigned char)guid[k]))
          ++k;
        if (k == LDK_ASSET_GUID_LENGTH)
          return x_ini_value_at(registry, i, j);
      }
  return NULL;
}

static void s_imports_clear(ScriptImports *ctx)
{
  while (ctx->sources)
  {
    ScriptImportSource *source = ctx->sources;
    ctx->sources = source->next;
    ldk_script_clear(&source->graph);
    free(source->path);
    free(source);
  }
}

static ScriptImportSource *s_import_source(
    ScriptImports *ctx, const char *path, const char *full)
{
  for (ScriptImportSource *source = ctx->sources; source; source = source->next)
    if (s_same_path(source->path, full))
      return source;

  ScriptImportSource *source = calloc(1, sizeof(*source));
  if (!source)
  {
    s_import_error(ctx, "Cannot allocate imported script.");
    return NULL;
  }
  source->path = malloc(strlen(full) + 1u);
  if (!source->path)
  {
    free(source);
    s_import_error(ctx, "Cannot allocate imported script path.");
    return NULL;
  }
  strcpy(source->path, full);
  source->next = ctx->sources;
  ctx->sources = source;
  if (ctx->dependencies && (fputc(' ', ctx->dependencies) == EOF ||
                               !s_dependency(ctx->dependencies, path)))
  {
    s_import_error(ctx, "Cannot write import dependency.");
    return NULL;
  }
  char *text = NULL;
  size_t size = 0;
  bool ok = ldk_meta_read_file(path, &text, &size) &&
      size <= 1024u * 1024u && !memchr(text, 0, size);
  if (!ok) s_import_error(ctx, "Cannot read imported script.");
  if (ok)
    ok = ldk_script_from_tml(text, &source->graph, ctx->result);
  free(text);
  return ok ? source : NULL;
}

static bool s_validate_imports(
    ScriptImports *ctx, const LDKScript *graph, const char **names, u32 depth)
{
  for (u32 i = 0; i < graph->function_count; ++i)
  {
    const LDKScriptFunction *reference = &graph->functions[i];
    if (!reference->import_function_id)
      continue;
    if (depth >= sizeof(ctx->stack) / sizeof(ctx->stack[0]))
      return s_import_error(ctx, "Import nesting limit exceeded.");
    if (!ctx->registry || !ctx->root)
      return s_import_error(ctx, "Imports require --root and --registry.");
    const char *asset =
        s_import_asset(ctx->registry, reference->import_reference + 5);
    if (!asset || !ldk_package_path_is_valid(asset) || strlen(asset) < 7 ||
        strcmp(asset + strlen(asset) - 7, ".script"))
      return s_import_error(ctx, "Imported script GUID is missing or invalid.");
    size_t len = strlen(ctx->root) + strlen(asset) + 2u;
    char *path = malloc(len);
    if (!path)
      return s_import_error(ctx, "Cannot allocate import path.");
    snprintf(path, len, "%s/%s", ctx->root, asset);
    char *full = s_fullpath(path);
    bool ok = full != NULL;
    if (!ok)
      s_import_error(ctx, "Cannot resolve imported script path.");
    for (u32 k = 0; ok && k < depth; ++k)
      if (s_same_path(ctx->stack[k], full))
        ok = s_import_error(ctx, "Circular script import.");
    const char *name = ok ? s_unit_name(ctx->units, full) : NULL;
    if (ok && ctx->units && !name)
      ok = s_import_error(
          ctx, "Imported script is not in this build's unit manifest.");
    if (ok && names && !name)
      ok = s_import_error(ctx, "Emitting script imports requires --units.");
    ScriptImportSource *source = ok ? s_import_source(ctx, path, full) : NULL;
    if (ok && !source)
      ok = false;
    const LDKScriptFunction *f = ok ? ldk_script_function_find(&source->graph,
                                          reference->import_function_id)
                                    : NULL;
    if (ok && (!f || !f->is_public || f->import_function_id ||
                  !s_import_signature(reference, f)))
      ok = s_import_error(ctx,
          "Imported function is missing, private or has a changed signature.");
    if (ok && !source->validated)
    {
      ctx->stack[depth] = source->path;
      ok = s_validate_imports(ctx, &source->graph, NULL, depth + 1u);
      ctx->stack[depth] = NULL;
      source->validated = ok;
    }
    if (ok && names)
      names[i] = name;
    free(full);
    free(path);
    if (!ok)
      return false;
  }
  return true;
}

static bool s_process(const char *path, bool deps, const char *output,
    const char *name, const char *asset, const char *root, const XIni *registry,
    const ScriptUnits *units, const char *depfile, bool preview,
    const char **include_dirs, u32 include_dir_count)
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
        text, &graph, &result, NULL);
  LDKScriptEmission unit = {.include_dirs = include_dirs,
      .include_dir_count = include_dir_count};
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
      LDKScriptFingerprint fingerprint = ldki_script_fingerprint(&graph);
      unit.size = fingerprint.size;
      unit.hash = fingerprint.hash;
    }
  }
  free(text);
  FILE *dependencies = NULL;
  if (ok && depfile)
  {
    dependencies = fopen(depfile, "wb");
    if (!dependencies || !s_dependency(dependencies, output) ||
        fputs(": ", dependencies) == EOF || !s_dependency(dependencies, path))
      ok = ldki_script_error(&result, "Cannot write dependency file.");
  }
  char *full = ok ? s_fullpath(path) : NULL;
  const char **import_names = NULL;
  if (ok && !full)
    ok = ldki_script_error(&result, "Cannot resolve script path.");
  if (ok && units)
  {
    const char *listed = s_unit_name(units, full);
    if (!listed || (output && strcmp(listed, name)))
      ok = ldki_script_error(&result, "Script unit does not match --units.");
    if (ok && output)
    {
      const char *base = output;
      for (const char *p = output; *p; ++p)
        if (*p == '/' || *p == '\\')
          base = p + 1;
      if (strncmp(base, name, strlen(name)) ||
          strcmp(base + strlen(name), ".c"))
        ok = ldki_script_error(&result,
            "With --units, the output filename must be <unit name>.c.");
    }
  }
  if (ok && output && graph.function_count)
  {
    import_names = calloc(graph.function_count, sizeof(*import_names));
    if (!import_names)
      ok = ldki_script_error(&result, "Cannot allocate import declarations.");
  }
  if (ok)
  {
    ScriptImports ctx = {.root = root,
        .registry = registry,
        .units = units,
        .result = &result,
        .dependencies = dependencies};
    ctx.stack[0] = full;
    ok = s_validate_imports(&ctx, &graph, import_names, 1u);
    s_imports_clear(&ctx);
  }
  free(full);
  unit.import_names = import_names;
  if (dependencies)
  {
    bool written = fputc('\n', dependencies) != EOF;
    if (fclose(dependencies) != 0 || !written)
      ok = ldki_script_error(&result, "Cannot finish dependency file.");
  }
  if (ok) ok = ldki_script_validate_ordered(&graph, &result, deps ? &order : NULL);
  if (ok && !ldki_script_prepare(&graph, &prepared))
    ok = ldki_script_error(&result, "Cannot prepare script graph.");
  if (ok && output)
  {
    if (preview)
      ok = ldki_script_emit_native_c(&graph, &prepared, name, output,
          include_dirs, include_dir_count, &result);
    else
      ok = ldki_script_emit_native_unit(&graph, &prepared, name, output, &unit, &result);
  }
  // TODO: Add a --verbose argument and enable this if the argument is passed
  //if (ok)
  //{
  //  printf("%s: %u nodes, %u links, %u entries, %u literals\n", path,
  //      graph.node_count, graph.link_count, prepared.entry_count,
  //      prepared.literal_count);
  //  if (deps)
  //    s_dependencies(&graph, &prepared, order);
  //}
  //else
  if (!ok)
    fprintf(stderr, "%s: error: %s\n", path, result.error);
  if (!ok && depfile) remove(depfile);
  free(import_names);
  free(order);
  ldki_script_prepared_clear(&prepared);
  ldk_script_clear(&graph);
  return ok;
}

int main(int argc, char **argv)
{
  bool catalog = false, deps = false, ok = true;
  bool preview = false;
  const char **engine = NULL, **game = NULL, **scripts = NULL, **includes = NULL;
  u32 include_count = 0;
  const char *output = NULL, *name = NULL, *asset = NULL, *manifest = NULL;
  const char *root = NULL, *registry_path = NULL, *depfile = NULL,
             *units_path = NULL;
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
    else if (!strcmp(option, "--include-dir") && !includes)
    {
      includes = paths + start;
      include_count = (u32)(i - start);
    }
    else if (!strcmp(option, "--check") && !scripts)
    {
      scripts = paths + start;
      script_count = (u32)(i - start);
    }
    else if ((!strcmp(option, "--emit-c") || !strcmp(option, "--emit-native-c")) &&
        !scripts && i - start == 2)
    {
      preview = !strcmp(option, "--emit-native-c");
      scripts = paths + start;
      script_count = 1;
      output = paths[start + 1];
    }
    else if (!strcmp(option, "--name") && !name && i - start == 1)
      name = paths[start];
    else if (!strcmp(option, "--asset") && !asset && i - start == 1)
      asset = paths[start];
    else if (!strcmp(option, "--root") && !root && i - start == 1)
      root = paths[start];
    else if (!strcmp(option, "--registry") && !registry_path && i - start == 1)
      registry_path = paths[start];
    else if (!strcmp(option, "--units") && !units_path && i - start == 1)
      units_path = paths[start];
    else if (!strcmp(option, "--depfile") && !depfile && i - start == 1)
      depfile = paths[start];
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
  if (!ok || (preview && (units_path || depfile)) || ((name || asset || depfile) && !output) || (!!root != !!registry_path) || (manifest && (engine || game)) ||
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
  XIni registry = {0};
  XIniError registry_error = {0};
  if (registry_path && !x_ini_load_file(registry_path, &registry, &registry_error))
  {
    fprintf(stderr, "Cannot read import registry '%s'.\n", registry_path);
    ok = false;
  }
  ScriptUnits units = {0};
  if (units_path && !s_units_load(&units, units_path))
  {
    fprintf(stderr, "Cannot read script unit manifest '%s'.\n", units_path);
    ok = false;
  }
  const char **include_dirs = calloc(include_count ? include_count : 1u,
      sizeof(*include_dirs));
  u32 include_dir_count = 0;
  if (!include_dirs) ok = false;
  for (u32 i = 0; ok && i < include_count; ++i)
  {
    char *full = s_fullpath(includes[i]);
    if (!full)
    {
      fprintf(stderr, "Cannot resolve include directory '%s'.\n", includes[i]);
      ok = false;
    }
    else
      include_dirs[include_dir_count++] = full;
  }
  if (catalog && ok) s_catalog();
  if (ok)
    for (u32 i = 0; i < script_count; ++i)
      if (!s_process(scripts[i], deps, output, name ? name : "script", asset,
              root, registry_path ? &registry : NULL,
              units_path ? &units : NULL, depfile, preview, include_dirs,
              include_dir_count))
        ok = false;
  for (u32 i = 0; i < include_dir_count; ++i) free((void *)include_dirs[i]);
  free(include_dirs);
  s_units_clear(&units);
  x_ini_free(&registry);
  ldki_script_catalog_close();
  free(inputs.files);
  free(inputs.data);
  free(paths);
  return ok ? 0 : 1;
}
