#include "ldk_editor_package_catalog.h"
#include "ldk_ui_drag_n_drop.h"
#include "module/ldk_ui.h"
#include <ldk_package.h>
#include <ldk.h>
#include <module/ldk_asset_source.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ldk_editor_build.h"
#include "ldk_editor_console.h"
#include "dock/ldk_editor_dock.h"
#include "project/ldk_editor_project.h"

typedef struct LDKEditorPackageRule
{
  XSmallstr text;
} LDKEditorPackageRule;

typedef struct LDKEditorPackageDefinition
{
  XSmallstr name;
  XArray *rules;
  bool expanded;
} LDKEditorPackageDefinition;

typedef struct LDKEditorPackageImport
{
  XSmallstr path;
  bool distribute;
} LDKEditorPackageImport;

typedef struct LDKEditorEnginePackage
{
  XSmallstr name;
  bool selected;
} LDKEditorEnginePackage;

#define LDK_EDITOR_PACKAGE_IMPORT_POPUP_ID 0x504b4749u

typedef struct LDKEditorPackageCatalogState
{
  XFSPath project_path;
  XArray *packages;
  XArray *imports;
  XArray *engine_packages;
  LDKUIPoint engine_packages_scroll;
  u32 selected;
  LDKUIPoint scroll;
  char package_input[X_SMALLSTR_MAX_LENGTH + 1];
  char rule_input[X_SMALLSTR_MAX_LENGTH + 1];
  char error[256];
  bool loaded;
  bool close_requested;
  bool project_packages_expanded;
  bool rules_help_expanded;
  bool imported_packages_expanded;
} LDKEditorPackageCatalogState;

static LDKEditorPackageCatalogState s_package_catalog = {
    .selected = UINT32_MAX,
};

static void s_package_definition_terminate(LDKEditorPackageDefinition *package)
{
  if (!package)
  {
    return;
  }

  if (package->rules)
  {
    x_array_destroy(package->rules);
  }

  memset(package, 0, sizeof(*package));
}

static void s_package_catalog_clear(void)
{
  if (s_package_catalog.packages)
  {
    for (u32 i = 0; i < x_array_count(s_package_catalog.packages); ++i)
    {
      LDKEditorPackageDefinition *package =
          x_array_get(s_package_catalog.packages, i);
      s_package_definition_terminate(package);
    }
    x_array_destroy(s_package_catalog.packages);
  }
  if (s_package_catalog.imports)
  {
    x_array_destroy(s_package_catalog.imports);
  }
  if (s_package_catalog.engine_packages)
  {
    x_array_destroy(s_package_catalog.engine_packages);
  }

  memset(&s_package_catalog, 0, sizeof(s_package_catalog));
  s_package_catalog.selected = UINT32_MAX;
}

static bool s_package_catalog_same_project(const LDKEditorContext *editor)
{
  if (!editor || !editor->project.loaded || !s_package_catalog.loaded)
  {
    return false;
  }

  XFSPath current = editor->project.project_file_path;
  XFSPath cached = s_package_catalog.project_path;
  x_fs_path_normalize(&current);
  x_fs_path_normalize(&cached);
  return x_fs_path_compare(&current, &cached) == 0;
}

static bool s_package_name_equal(const char *a, const char *b)
{
  if (!a || !b)
  {
    return false;
  }

  while (*a && *b)
  {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
    {
      return false;
    }
    ++a;
    ++b;
  }

  return *a == *b;
}

static bool s_package_name_valid(const char *name)
{
  size_t length;

  if (!name || !name[0])
  {
    return false;
  }

  length = strlen(name);
  size_t extension_length = strlen(LDK_PACKAGE_FILE_EXTENSION);
  if (length <= extension_length ||
      strcmp(name + length - extension_length,
          LDK_PACKAGE_FILE_EXTENSION) != 0)
  {
    return false;
  }

  for (const char *p = name; *p; ++p)
  {
    unsigned char c = (unsigned char)*p;
    if (!(isalnum(c) || c == '_' || c == '-' || c == '.'))
    {
      return false;
    }
  }

  return true;
}

static bool s_package_rule_normalize(
    const char *source, XSmallstr *out_rule)
{
  const char *begin;
  const char *end;
  bool exclude = false;
  char buffer[X_SMALLSTR_MAX_LENGTH + 1];
  size_t length = 0;
  const char *component;

  if (!source || !out_rule)
  {
    return false;
  }

  begin = source;
  while (*begin && isspace((unsigned char)*begin))
  {
    ++begin;
  }

  end = begin + strlen(begin);
  while (end > begin && isspace((unsigned char)end[-1]))
  {
    --end;
  }

  if (begin == end)
  {
    return false;
  }

  if (*begin == '!')
  {
    exclude = true;
    ++begin;
    while (begin < end && isspace((unsigned char)*begin))
    {
      ++begin;
    }
  }

  if (begin == end || *begin == '/' || *begin == '\\')
  {
    return false;
  }

  if (exclude)
  {
    buffer[length++] = '!';
  }

  for (const char *p = begin; p < end; ++p)
  {
    char c = *p == '\\' ? '/' : *p;
    if (c == ':' || c == '\n' || c == '\r' || c == '\t' ||
        c == '?' || c == '"' || c == '<' || c == '>' || c == '|' || c == ';' ||
        (unsigned char)c < 32u)
    {
      return false;
    }

    if (length >= X_SMALLSTR_MAX_LENGTH)
    {
      return false;
    }
    buffer[length++] = c;
  }
  if (length > (exclude ? 1u : 0u) && buffer[length - 1] == '/')
  {
    if (length + 2 > X_SMALLSTR_MAX_LENGTH)
    {
      return false;
    }
    buffer[length++] = '*';
    buffer[length++] = '*';
  }
  buffer[length] = 0;

  component = buffer + (exclude ? 1 : 0);
  while (*component)
  {
    const char *slash = strchr(component, '/');
    size_t component_length = slash ? (size_t)(slash - component)
                                    : strlen(component);
    if (component_length == 0 ||
        (component_length == 1 && component[0] == '.') ||
        (component_length == 2 && component[0] == '.' && component[1] == '.'))
    {
      return false;
    }

    if (!slash)
    {
      break;
    }
    component = slash + 1;
  }

  x_smallstr_from_cstr(out_rule, buffer);
  return out_rule->length == length;
}

static bool s_package_rule_add(
    LDKEditorPackageDefinition *package, const char *rule)
{
  LDKEditorPackageRule entry = {0};

  if (!package || !package->rules ||
      !s_package_rule_normalize(rule, &entry.text))
  {
    return false;
  }

  for (u32 i = 0; i < x_array_count(package->rules); ++i)
  {
    LDKEditorPackageRule *existing = x_array_get(package->rules, i);
    if (strcmp(existing->text.buf, entry.text.buf) == 0)
    {
      return false;
    }
  }

  return x_array_add(package->rules, &entry) == 0;
}

static bool s_package_definition_add(const char *name)
{
  LDKEditorPackageDefinition package = {0};

  if (!s_package_catalog.packages || !s_package_name_valid(name))
  {
    return false;
  }

  for (u32 i = 0; i < x_array_count(s_package_catalog.packages); ++i)
  {
    LDKEditorPackageDefinition *existing =
        x_array_get(s_package_catalog.packages, i);
    if (s_package_name_equal(existing->name.buf, name))
    {
      return false;
    }
  }

  package.rules = x_array_create(sizeof(LDKEditorPackageRule), 8);
  if (!package.rules)
  {
    return false;
  }

  package.expanded = true;
  x_smallstr_from_cstr(&package.name, name);
  if (package.name.length != strlen(name) ||
      x_array_add(s_package_catalog.packages, &package) != 0)
  {
    s_package_definition_terminate(&package);
    return false;
  }

  return true;
}

static bool s_package_rules_parse(
    LDKEditorPackageDefinition *package, const char *rules)
{
  const char *begin = rules ? rules : "";

  while (*begin)
  {
    const char *end = strchr(begin, '|');
    size_t length = end ? (size_t)(end - begin) : strlen(begin);
    char rule[X_SMALLSTR_MAX_LENGTH + 1];

    if (length > X_SMALLSTR_MAX_LENGTH)
    {
      return false;
    }

    memcpy(rule, begin, length);
    rule[length] = 0;

    const char *trim = rule;
    while (*trim && isspace((unsigned char)*trim))
    {
      ++trim;
    }

    if (*trim && !s_package_rule_add(package, trim))
    {
      return false;
    }

    if (!end)
    {
      break;
    }
    begin = end + 1;
  }

  return true;
}

static void s_package_catalog_error_set(const char *message)
{
  snprintf(s_package_catalog.error, sizeof(s_package_catalog.error), "%s",
      message ? message : "Package catalog error.");
}

static bool s_package_catalog_load(LDKEditorContext *editor)
{
  XIni ini = {0};
  XIniError ini_error = {0};

  if (!editor || !editor->project.loaded)
  {
    s_package_catalog_clear();
    return false;
  }

  if (s_package_catalog_same_project(editor))
  {
    return true;
  }

  s_package_catalog_clear();
  s_package_catalog.packages =
      x_array_create(sizeof(LDKEditorPackageDefinition), 8);
  s_package_catalog.imports =
      x_array_create(sizeof(LDKEditorPackageImport), 8);
  if (!s_package_catalog.packages || !s_package_catalog.imports)
  {
    s_package_catalog_error_set("Could not allocate package catalog.");
    return false;
  }

  s_package_catalog.project_path = editor->project.project_file_path;

  if (!x_ini_load_file(editor->project.project_file_path.buf, &ini, &ini_error))
  {
    snprintf(s_package_catalog.error, sizeof(s_package_catalog.error),
        "Could not read package catalog: %s",
        ini_error.message ? ini_error.message : "invalid project file");
    return false;
  }

  for (i32 section_i = 0; section_i < x_ini_section_count(&ini); ++section_i)
  {
    const char *section = x_ini_section_name(&ini, section_i);
    if (!section)
    {
      continue;
    }

    if (strcmp(section, ".box_imports") == 0 || strcmp(section, ".import") == 0)
    {
      i32 key_count = x_ini_key_count(&ini, section_i);
      for (i32 key_i = 0; key_i < key_count; ++key_i)
      {
        const char *path = x_ini_key_name(&ini, section_i, key_i);
        const char *value = x_ini_value_at(&ini, section_i, key_i);
        LDKEditorPackageImport import = {0};
        if (!path || !path[0] || !value ||
            (strcmp(value, "0") != 0 && strcmp(value, "1") != 0) ||
            strlen(path) > X_SMALLSTR_MAX_LENGTH)
        {
          snprintf(s_package_catalog.error, sizeof(s_package_catalog.error),
              "Invalid [.box_imports] entry '%s'.", path ? path : "");
          x_ini_free(&ini);
          return false;
        }
        x_smallstr_from_cstr(&import.path, path);
        import.distribute = strcmp(value, "1") == 0;
        if (x_array_add(s_package_catalog.imports, &import) != 0)
        {
          s_package_catalog_error_set("Could not allocate imported package.");
          x_ini_free(&ini);
          return false;
        }
      }
      continue;
    }

    if (strcmp(section, ".box") != 0 && strcmp(section, "packages") != 0)
    {
      continue;
    }

    i32 key_count = x_ini_key_count(&ini, section_i);
    for (i32 key_i = 0; key_i < key_count; ++key_i)
    {
      const char *name = x_ini_key_name(&ini, section_i, key_i);
      const char *rules = x_ini_value_at(&ini, section_i, key_i);

      if (!name || !s_package_definition_add(name))
      {
        snprintf(s_package_catalog.error, sizeof(s_package_catalog.error),
            "Invalid or duplicate package name '%s'.", name ? name : "");
        x_ini_free(&ini);
        return false;
      }

      LDKEditorPackageDefinition *package = x_array_get(
          s_package_catalog.packages,
          x_array_count(s_package_catalog.packages) - 1);
      if (!s_package_rules_parse(package, rules))
      {
        snprintf(s_package_catalog.error, sizeof(s_package_catalog.error),
            "Invalid or duplicate rule in package '%s'.", package->name.buf);
        x_ini_free(&ini);
        return false;
      }
    }
  }

  x_ini_free(&ini);
  if (x_array_count(s_package_catalog.packages) > 0)
  {
    s_package_catalog.selected = 0;
  }
  s_package_catalog.project_packages_expanded = true;
  s_package_catalog.imported_packages_expanded = true;
  s_package_catalog.loaded = true;
  return true;
}

static bool s_package_catalog_file_path_with_suffix(
    const XFSPath *source, const char *suffix, XFSPath *out)
{
  size_t length;
  size_t suffix_length;
  char buffer[sizeof(out->buf)];

  if (!source || !suffix || !out)
  {
    return false;
  }

  length = strlen(source->buf);
  suffix_length = strlen(suffix);
  if (length + suffix_length >= sizeof(buffer))
  {
    return false;
  }

  memcpy(buffer, source->buf, length);
  memcpy(buffer + length, suffix, suffix_length + 1);
  x_fs_path_set(out, buffer);
  return true;
}

static bool s_package_catalog_line_is_section(
    const char *line, const char *end)
{
  while (line < end && (*line == ' ' || *line == '\t'))
  {
    ++line;
  }

  return line < end && *line == '[' &&
         memchr(line, ']', (size_t)(end - line)) != NULL;
}

static bool s_package_catalog_section_is_named(
    const char *line, const char *end, const char *name)
{
  const char *p = line;
  const char *close;

  while (p < end && (*p == ' ' || *p == '\t'))
  {
    ++p;
  }
  if (p >= end || *p != '[')
  {
    return false;
  }

  close = memchr(p, ']', (size_t)(end - p));
  if (!close)
  {
    return false;
  }

  ++p;
  while (p < close && isspace((unsigned char)*p))
  {
    ++p;
  }
  while (close > p && isspace((unsigned char)close[-1]))
  {
    --close;
  }

  size_t name_length = strlen(name);
  return (size_t)(close - p) == name_length &&
         memcmp(p, name, name_length) == 0;
}

static bool s_package_catalog_rules_validate(void)
{
  if (!s_package_catalog.packages)
  {
    return false;
  }

  for (u32 package_i = 0;
       package_i < x_array_count(s_package_catalog.packages); ++package_i)
  {
    LDKEditorPackageDefinition *package =
        x_array_get(s_package_catalog.packages, package_i);
    for (u32 rule_i = 0; rule_i < x_array_count(package->rules); ++rule_i)
    {
      LDKEditorPackageRule *rule = x_array_get(package->rules, rule_i);
      XSmallstr normalized = {0};
      if (!s_package_rule_normalize(rule->text.buf, &normalized))
      {
        snprintf(s_package_catalog.error, sizeof(s_package_catalog.error),
            "Rule %u in package '%s' is invalid.", rule_i + 1u,
            package->name.buf);
        return false;
      }

      for (u32 other_i = 0; other_i < rule_i; ++other_i)
      {
        LDKEditorPackageRule *other = x_array_get(package->rules, other_i);
        if (strcmp(other->text.buf, normalized.buf) == 0)
        {
          snprintf(s_package_catalog.error, sizeof(s_package_catalog.error),
              "Package '%s' contains duplicate rule '%s'.",
              package->name.buf, normalized.buf);
          return false;
        }
      }
      rule->text = normalized;
    }
  }

  return true;
}

static bool s_package_catalog_manifest_save(LDKEditorContext *editor)
{
  XFSPath path;
  XFSPath temporary = {0};
  XFSPath backup = {0};
  FILE *in = NULL;
  FILE *out = NULL;
  char *source = NULL;
  bool skip = false;
  bool backed_up = false;
  bool installed = false;
  bool ok = false;
  long file_size;

  if (!editor || !editor->project.loaded || !s_package_catalog.packages ||
      !s_package_catalog.imports)
  {
    return false;
  }

  if (!s_package_catalog_rules_validate())
  {
    return false;
  }

  if (!s_package_catalog_rules_validate())
  {
    return false;
  }

  path = editor->project.project_file_path;
  if (!s_package_catalog_file_path_with_suffix(
          &path, ".packages.tmp", &temporary) ||
      !s_package_catalog_file_path_with_suffix(
          &path, ".packages.bak", &backup))
  {
    s_package_catalog_error_set(
        "Project path is too long to save the package catalog.");
    return false;
  }

  if (x_fs_path_exists_cstr(temporary.buf) || x_fs_path_exists_cstr(backup.buf))
  {
    s_package_catalog_error_set(
        "Package catalog save blocked by stale .packages.tmp/.packages.bak "
        "files.");
    return false;
  }

  in = fopen(path.buf, "rb");
  if (!in || fseek(in, 0, SEEK_END) != 0)
  {
    goto done;
  }

  file_size = ftell(in);
  if (file_size < 0 || fseek(in, 0, SEEK_SET) != 0)
  {
    goto done;
  }

  source = malloc((size_t)file_size + 1u);
  if (!source || fread(source, 1, (size_t)file_size, in) != (size_t)file_size)
  {
    goto done;
  }
  source[file_size] = 0;
  fclose(in);
  in = NULL;

  out = fopen(temporary.buf, "wbx");
  if (!out)
  {
    goto done;
  }

  const char *begin = source;
  if ((size_t)file_size >= 3 && memcmp(begin, "\xef\xbb\xbf", 3) == 0)
  {
    if (fwrite(begin, 1, 3, out) != 3)
    {
      goto done;
    }
    begin += 3;
  }

  for (const char *line = begin; *line;)
  {
    const char *end = strchr(line, '\n');
    end = end ? end + 1 : line + strlen(line);

    if (s_package_catalog_line_is_section(line, end))
    {
      skip = s_package_catalog_section_is_named(line, end, ".box") ||
             s_package_catalog_section_is_named(line, end, ".box_imports") ||
             s_package_catalog_section_is_named(line, end, "packages") ||
             s_package_catalog_section_is_named(line, end, ".import");
    }

    if (!skip && fwrite(line, 1, (size_t)(end - line), out) !=
                     (size_t)(end - line))
    {
      goto done;
    }

    line = end;
  }

  fputs("\n[.box]\n", out);
  for (u32 package_i = 0;
       package_i < x_array_count(s_package_catalog.packages); ++package_i)
  {
    LDKEditorPackageDefinition *package =
        x_array_get(s_package_catalog.packages, package_i);
    size_t line_length = strlen(package->name.buf) + 5u;
    for (u32 rule_i = 0; rule_i < x_array_count(package->rules); ++rule_i)
    {
      LDKEditorPackageRule *rule = x_array_get(package->rules, rule_i);
      line_length += strlen(rule->text.buf) + (rule_i > 0 ? 1u : 0u);
    }
    if (line_length >= X_INI_MAX_LINE)
    {
      snprintf(s_package_catalog.error, sizeof(s_package_catalog.error),
          "Rules for package '%s' exceed the INI line limit.",
          package->name.buf);
      goto done;
    }

    fprintf(out, "%s = ", package->name.buf);
    fputc('"', out);
    for (u32 rule_i = 0; rule_i < x_array_count(package->rules); ++rule_i)
    {
      LDKEditorPackageRule *rule = x_array_get(package->rules, rule_i);
      if (rule_i > 0)
      {
        fputc('|', out);
      }
      for (const char *p = rule->text.buf; *p; ++p)
      {
        if (*p == '\\' || *p == '"')
        {
          fputc('\\', out);
        }
        fputc((unsigned char)*p, out);
      }
    }
    fputs("\"\n", out);
  }

  if (x_array_count(s_package_catalog.imports) > 0)
  {
    fputs("\n[.box_imports]\n", out);
    for (u32 import_i = 0;
         import_i < x_array_count(s_package_catalog.imports); ++import_i)
    {
      LDKEditorPackageImport *import =
          x_array_get(s_package_catalog.imports, import_i);
      fprintf(out, "%s=%u\n", import->path.buf, import->distribute ? 1u : 0u);
    }
  }

  if (ferror(out) || fclose(out) != 0)
  {
    out = NULL;
    goto done;
  }
  out = NULL;

  {
    XIni check = {0};
    XIniError check_error = {0};
    if (!x_ini_load_file(temporary.buf, &check, &check_error))
    {
      snprintf(s_package_catalog.error, sizeof(s_package_catalog.error),
          "Generated project file is invalid: %s",
          check_error.message ? check_error.message : "INI parse error");
      goto done;
    }
    x_ini_free(&check);
  }

  if (!x_fs_file_rename(path.buf, backup.buf))
  {
    goto done;
  }
  backed_up = true;

  if (!x_fs_file_rename(temporary.buf, path.buf))
  {
    goto done;
  }
  installed = true;

  if (!x_fs_file_delete(backup.buf))
  {
    ldki_editor_log_warning(editor,
        "Package catalog saved, but its temporary backup could not be "
        "deleted.");
  }

  ok = true;

done:
  if (in)
  {
    fclose(in);
  }
  if (out)
  {
    fclose(out);
  }
  free(source);

  if (!ok)
  {
    if (installed)
    {
      x_fs_file_delete(path.buf);
    }
    if (backed_up)
    {
      x_fs_file_rename(backup.buf, path.buf);
    }
    x_fs_file_delete(temporary.buf);

    if (!s_package_catalog.error[0])
    {
      s_package_catalog_error_set("Failed to save package catalog.");
    }
  }

  return ok;
}

static bool s_package_catalog_runtree_relative(LDKEditorContext *editor,
    const XFSPath *path, XFSPath *out_relative)
{
  XFSPath runtree;
  XFSPath normalized;

  if (!editor || !editor->project.loaded || !path || !out_relative)
  {
    return false;
  }

  runtree = editor->project.run_root_path;
  normalized = *path;
  x_fs_path_normalize(&runtree);
  x_fs_path_normalize(&normalized);

  if (x_fs_path_compare(&runtree, &normalized) == 0)
  {
    memset(out_relative, 0, sizeof(*out_relative));
    return true;
  }

  if (x_fs_path_relative_to(&runtree, &normalized, out_relative) == 0)
  {
    return false;
  }
  x_fs_path_normalize(out_relative);

  if (x_fs_path_is_absolute(out_relative) ||
      strcmp(out_relative->buf, "..") == 0 ||
      strncmp(out_relative->buf, "../", 3) == 0 ||
      strncmp(out_relative->buf, "..\\", 3) == 0)
  {
    memset(out_relative, 0, sizeof(*out_relative));
    return false;
  }

  return true;
}

static bool s_package_catalog_path_rule(LDKEditorContext *editor,
    const XFSPath *path, bool is_directory, XSmallstr *out_rule)
{
  XFSPath relative = {0};
  char buffer[X_SMALLSTR_MAX_LENGTH + 1];

  if (!s_package_catalog_runtree_relative(editor, path, &relative))
  {
    return false;
  }

  if (relative.length == 0)
  {
    if (!is_directory)
    {
      return false;
    }
    x_smallstr_from_cstr(out_rule, "**");
    return true;
  }

  for (size_t i = 0; relative.buf[i]; ++i)
  {
    if (relative.buf[i] == '\\')
    {
      relative.buf[i] = '/';
    }
  }

  if (is_directory)
  {
    int written = snprintf(buffer, sizeof(buffer), "%s/**", relative.buf);
    if (written <= 0 || (size_t)written >= sizeof(buffer))
    {
      return false;
    }
    return s_package_rule_normalize(buffer, out_rule);
  }

  return s_package_rule_normalize(relative.buf, out_rule);
}

static bool s_package_catalog_import_path_create(LDKEditorContext *editor,
    const XFSPath *path, bool from_engine, XSmallstr *out_path)
{
  XFSPath root;
  XFSPath normalized;
  XFSPath relative = {0};
  char buffer[X_SMALLSTR_MAX_LENGTH + 1];

  if (!editor || !editor->project.loaded || !path || !out_path ||
      !x_fs_path_is_file(path))
  {
    return false;
  }

  if (from_engine)
  {
    x_fs_path(&root, &editor->engine_root, "runtree");
  }
  else
  {
    root = editor->project.run_root_path;
  }
  normalized = *path;
  x_fs_path_normalize(&root);
  x_fs_path_normalize(&normalized);
  if (x_fs_path_relative_to(&root, &normalized, &relative) == 0)
  {
    return false;
  }
  x_fs_path_normalize(&relative);
  if (x_fs_path_is_absolute(&relative) || strcmp(relative.buf, "..") == 0 ||
      strncmp(relative.buf, "../", 3) == 0 ||
      strncmp(relative.buf, "..\\", 3) == 0)
  {
    return false;
  }

  const char *extension = strrchr(relative.buf, '.');
  if (!extension || strcmp(extension, LDK_PACKAGE_FILE_EXTENSION) != 0)
  {
    return false;
  }

  for (char *p = relative.buf; *p; ++p)
  {
    if (*p == '\\')
    {
      *p = '/';
    }
  }

  int written = snprintf(buffer, sizeof(buffer), "%s%s",
      from_engine ? "@" : "", relative.buf);
  if (written <= 0 || (size_t)written >= sizeof(buffer))
  {
    return false;
  }
  x_smallstr_from_cstr(out_path, buffer);
  return true;
}

static bool s_package_catalog_import_add(LDKEditorContext *editor,
    const XFSPath *path, bool from_engine)
{
  LDKEditorPackageImport import = {0};

  if (!s_package_catalog.imports ||
      !s_package_catalog_import_path_create(
          editor, path, from_engine, &import.path))
  {
    s_package_catalog_error_set(from_engine
        ? "Choose a .box file inside the engine RunTree."
        : "Choose a .box file inside the project RunTree.");
    return false;
  }

  for (u32 i = 0; i < x_array_count(s_package_catalog.imports); ++i)
  {
    LDKEditorPackageImport *existing =
        x_array_get(s_package_catalog.imports, i);
    if (strcmp(existing->path.buf, import.path.buf) == 0)
    {
      s_package_catalog_error_set("Package is already imported.");
      return false;
    }
  }

  import.distribute = false;
  if (x_array_add(s_package_catalog.imports, &import) != 0)
  {
    s_package_catalog_error_set("Could not add imported package.");
    return false;
  }
  s_package_catalog.error[0] = 0;
  return true;
}

static void s_package_catalog_import_dialog(LDKEditorContext *editor)
{
  XFSPath path = {0};

  if (!ldk_os_dialog_show_open_file(
          editor->window, "Import Package", "*.box", &path))
  {
    return;
  }

  s_package_catalog_import_add(editor, &path, false);
}

static bool s_package_catalog_engine_imported(const char *name)
{
  char path[X_SMALLSTR_MAX_LENGTH + 1];
  int written;

  if (!name || !s_package_catalog.imports)
  {
    return false;
  }

  written = snprintf(path, sizeof(path), "@package/%s", name);
  if (written <= 0 || (size_t)written >= sizeof(path))
  {
    return false;
  }

  for (u32 i = 0; i < x_array_count(s_package_catalog.imports); ++i)
  {
    const LDKEditorPackageImport *import =
        x_array_get(s_package_catalog.imports, i);
    if (strcmp(import->path.buf, path) == 0)
    {
      return true;
    }
  }

  return false;
}

static int s_package_catalog_engine_package_compare(
    const void *left, const void *right)
{
  const LDKEditorEnginePackage *a = left;
  const LDKEditorEnginePackage *b = right;
  return strcmp(a->name.buf, b->name.buf);
}

static bool s_package_catalog_engine_packages_scan(LDKEditorContext *editor)
{
  XFSPath directory = {0};
  XFSDireEntry entry = {0};
  XFSDireHandle *handle;

  if (s_package_catalog.engine_packages)
  {
    x_array_destroy(s_package_catalog.engine_packages);
    s_package_catalog.engine_packages = NULL;
  }

  s_package_catalog.engine_packages =
      x_array_create(sizeof(LDKEditorEnginePackage), 16);
  if (!s_package_catalog.engine_packages)
  {
    s_package_catalog_error_set("Could not allocate engine package list.");
    return false;
  }

  x_fs_path(&directory, &editor->engine_runtree, "package");
  x_fs_path_normalize(&directory);
  if (!x_fs_path_is_directory(&directory))
  {
    s_package_catalog.engine_packages_scroll = (LDKUIPoint){0};
    return true;
  }

  handle = x_fs_find_first_file(directory.buf, &entry);
  if (handle)
  {
    do
    {
      const char *extension;
      LDKEditorEnginePackage package = {0};

      if (entry.is_directory || !entry.name[0])
      {
        continue;
      }

      extension = strrchr(entry.name, '.');
      if (!extension || strcmp(extension, LDK_PACKAGE_FILE_EXTENSION) != 0 ||
          s_package_catalog_engine_imported(entry.name))
      {
        continue;
      }

      x_smallstr_from_cstr(&package.name, entry.name);
      if (x_array_add(s_package_catalog.engine_packages, &package) != 0)
      {
        x_fs_find_close(handle);
        s_package_catalog_error_set("Could not build engine package list.");
        return false;
      }
    } while (x_fs_find_next_file(handle, &entry));
    x_fs_find_close(handle);
  }

  if (x_array_count(s_package_catalog.engine_packages) > 1)
  {
    qsort(x_array_data(s_package_catalog.engine_packages),
        x_array_count(s_package_catalog.engine_packages),
        sizeof(LDKEditorEnginePackage),
        s_package_catalog_engine_package_compare);
  }

  s_package_catalog.engine_packages_scroll = (LDKUIPoint){0};
  s_package_catalog.error[0] = 0;
  return true;
}

static void s_package_catalog_engine_packages_import_selected(
    LDKEditorContext *editor)
{
  XFSPath directory = {0};

  if (!s_package_catalog.engine_packages)
  {
    return;
  }

  x_fs_path(&directory, &editor->engine_runtree, "package");
  for (u32 i = 0; i < x_array_count(s_package_catalog.engine_packages); ++i)
  {
    LDKEditorEnginePackage *package =
        x_array_get(s_package_catalog.engine_packages, i);
    XFSPath path = {0};

    if (!package->selected)
    {
      continue;
    }

    x_fs_path(&path, &directory, package->name.buf);
    if (!s_package_catalog_import_add(editor, &path, true))
    {
      return;
    }
  }

  ldk_ui_close_popup(&editor->ui, LDK_EDITOR_PACKAGE_IMPORT_POPUP_ID);
}

static void s_package_catalog_engine_packages_popup(
    LDKEditorContext *editor, LDKUIContext *ui, float content_width)
{
  u32 count;
  bool has_selection = false;

  if (!ldk_ui_begin_popup(ui, LDK_EDITOR_PACKAGE_IMPORT_POPUP_ID))
  {
    return;
  }

  ldk_ui_set_next_width(ui, ldk_ui_px(content_width));
  ldk_ui_label(ui, "Select engine packages to import:");

  count = s_package_catalog.engine_packages
      ? x_array_count(s_package_catalog.engine_packages)
      : 0;
  if (count == 0)
  {
    ldk_ui_set_next_width(ui, ldk_ui_px(content_width));
    ldk_ui_label(ui, "All engine packages are already imported.");
  }
  else
  {
    float list_height = (float)count * (LDK_UI_DEFAULT_CONTROL_HEIGHT +
        LDK_UI_DEFAULT_SPACING);
    if (list_height > 280.0f)
    {
      list_height = 280.0f;
    }

    ldk_ui_set_next_width(ui, ldk_ui_px(content_width));
    ldk_ui_set_next_height(ui, ldk_ui_px(list_height));
    s_package_catalog.engine_packages_scroll = ldk_ui_begin_scrollview(ui,
        s_package_catalog.engine_packages_scroll,
        LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED);

    for (u32 i = 0; i < count; ++i)
    {
      LDKEditorEnginePackage *package =
          x_array_get(s_package_catalog.engine_packages, i);
      ldk_ui_push_id_u32(ui, i);
      ldk_ui_begin_horizontal(ui);
      ldk_ui_spacer(ui);
      ldk_ui_set_next_weight(ui, 0.0f);
      ldk_ui_label(ui, package->name.buf);
      ldk_ui_set_next_weight(ui, 0.0f);
      package->selected = ldk_ui_toggle(ui, package->selected);
      ldk_ui_end_horizontal(ui);
      ldk_ui_pop_id(ui);
      has_selection = has_selection || package->selected;
    }

    ldk_ui_end_scrollview(ui);
  }

  ldk_ui_begin_horizontal(ui);
  ldk_ui_spacer(ui);
  ldk_ui_set_next_width(ui, ldk_ui_px(72.0f));
  if (ldk_ui_button(ui, "Cancel"))
  {
    ldk_ui_close_current_popup(ui);
  }
  ldk_ui_set_next_disabled(ui, !has_selection);
  ldk_ui_set_next_width(ui, ldk_ui_px(120.0f));
  if (ldk_ui_button(ui, "Import selected") && has_selection)
  {
    s_package_catalog_engine_packages_import_selected(editor);
  }
  ldk_ui_end_horizontal(ui);

  ldk_ui_end_popup(ui);
}

static void s_package_catalog_import_drop(LDKEditorContext *editor)
{
  u32 type = 0;
  XSmallstr payload = {0};
  XFSPath path = {0};

  if (!ldk_ui_drag_n_drop_payload_get_and_remove(&type, &payload) ||
      type != LDK_EDITOR_DRAG_N_DROP_PAYLOAD_FILE_PATH)
  {
    return;
  }

  x_fs_path_set(&path, payload.buf);
  if (!x_fs_path_is_file(&path))
  {
    s_package_catalog_error_set("Only physical .box files can be imported.");
    return;
  }

  if (s_package_catalog_import_add(editor, &path, false))
  {
    return;
  }

  s_package_catalog.error[0] = 0;
  if (!s_package_catalog_import_add(editor, &path, true))
  {
    s_package_catalog_error_set(
        "Dropped .box must be inside the project or engine RunTree.");
  }
}

void ldki_editor_package_catalog_sync(LDKEditorContext *editor)
{
  if (!editor)
  {
    return;
  }

  if (!editor->project.loaded)
  {
    s_package_catalog_clear();
    return;
  }

  if (s_package_catalog.close_requested)
  {
    ldki_editor_window_hide(LDK_EDITOR_WINDOW_PACKAGE_CATALOG);
    s_package_catalog_clear();
    return;
  }

  if (!ldki_editor_window_is_open(LDK_EDITOR_WINDOW_PACKAGE_CATALOG))
  {
    s_package_catalog_clear();
  }
}

void ldki_editor_package_catalog_open(LDKEditorContext *editor)
{
  if (!editor || !editor->project.loaded)
  {
    return;
  }

  s_package_catalog_load(editor);
  ldki_editor_window_show(LDK_EDITOR_WINDOW_PACKAGE_CATALOG);
}

u32 ldki_editor_package_catalog_count(LDKEditorContext *editor)
{
  if (!s_package_catalog_load(editor) || !s_package_catalog.packages)
  {
    return 0;
  }

  return x_array_count(s_package_catalog.packages);
}

const char *ldki_editor_package_catalog_name_get(
    LDKEditorContext *editor, u32 index)
{
  if (!s_package_catalog_load(editor) || !s_package_catalog.packages ||
      index >= x_array_count(s_package_catalog.packages))
  {
    return NULL;
  }

  LDKEditorPackageDefinition *package =
      x_array_get(s_package_catalog.packages, index);
  return package->name.buf;
}

bool ldki_editor_package_catalog_path_is_packageable(
    LDKEditorContext *editor, const XFSPath *path)
{
  XFSPath relative = {0};

  if (!editor || !editor->project.loaded || !path ||
      (!x_fs_path_is_file(path) && !x_fs_path_is_directory(path)))
  {
    return false;
  }

  return s_package_catalog_runtree_relative(editor, path, &relative);
}

bool ldki_editor_package_catalog_add_path(LDKEditorContext *editor,
    u32 package_index, const XFSPath *path, bool is_directory)
{
  XSmallstr rule = {0};

  if (!editor || editor->project_build.active ||
      editor->editor_state != LDK_EDITOR_STATE_STOPED)
  {
    s_package_catalog_error_set(
        "Package editing is available only in STOP, outside a build.");
    return false;
  }

  if (!s_package_catalog_load(editor) || !s_package_catalog.packages ||
      package_index >= x_array_count(s_package_catalog.packages) ||
      !s_package_catalog_path_rule(editor, path, is_directory, &rule))
  {
    s_package_catalog_error_set(
        "Only files and folders inside the project runtree can be packaged.");
    return false;
  }

  LDKEditorPackageDefinition *package =
      x_array_get(s_package_catalog.packages, package_index);
  if (!s_package_rule_add(package, rule.buf))
  {
    snprintf(s_package_catalog.error, sizeof(s_package_catalog.error),
        "Rule '%s' is invalid or already exists in %s.", rule.buf,
        package->name.buf);
    return false;
  }

  s_package_catalog.selected = package_index;
  ldki_editor_package_catalog_open(editor);
  return true;
}

static bool s_package_catalog_name_from_input(char *out, size_t out_size)
{
  XSlice name = x_slice_trim(x_slice(s_package_catalog.package_input));
  int written;

  if (name.length == 0 || name.length >= out_size)
  {
    return false;
  }

  memcpy(out, name.ptr, name.length);
  out[name.length] = 0;

  size_t extension_length = strlen(LDK_PACKAGE_FILE_EXTENSION);
  if (name.length < extension_length ||
      strcmp(out + name.length - extension_length,
          LDK_PACKAGE_FILE_EXTENSION) != 0)
  {
    written = snprintf(out + name.length, out_size - name.length, "%s",
        LDK_PACKAGE_FILE_EXTENSION);
    if (written != (int)extension_length)
    {
      return false;
    }
  }

  return s_package_name_valid(out);
}

static bool s_package_catalog_package_add(void)
{
  char name[X_SMALLSTR_MAX_LENGTH + 1];

  if (!s_package_catalog_name_from_input(name, sizeof(name)))
  {
    s_package_catalog_error_set(
        "Package names may use letters, numbers, '_', '-' and '.', and must "
        "end in .box.");
    return false;
  }

  if (!s_package_definition_add(name))
  {
    s_package_catalog_error_set(
        "Package already exists or could not be added.");
    return false;
  }

  s_package_catalog.selected = x_array_count(s_package_catalog.packages) - 1;
  s_package_catalog.package_input[0] = 0;
  return true;
}

static bool s_package_catalog_package_remove(u32 package_index)
{
  if (!s_package_catalog.packages ||
      package_index >= x_array_count(s_package_catalog.packages))
  {
    return false;
  }

  LDKEditorPackageDefinition *package =
      x_array_get(s_package_catalog.packages, package_index);
  s_package_definition_terminate(package);
  x_array_delete_at(s_package_catalog.packages, package_index);

  u32 count = x_array_count(s_package_catalog.packages);
  if (count == 0)
  {
    s_package_catalog.selected = UINT32_MAX;
  }
  else if (s_package_catalog.selected >= count)
  {
    s_package_catalog.selected = count - 1;
  }

  return true;
}

static bool s_package_catalog_rule_add_input(void)
{
  if (!s_package_catalog.packages ||
      s_package_catalog.selected >= x_array_count(s_package_catalog.packages))
  {
    return false;
  }

  LDKEditorPackageDefinition *package =
      x_array_get(s_package_catalog.packages, s_package_catalog.selected);
  if (!s_package_rule_add(package, s_package_catalog.rule_input))
  {
    s_package_catalog_error_set("Invalid or duplicate package rule.");
    return false;
  }

  s_package_catalog.rule_input[0] = 0;
  return true;
}

static bool s_package_catalog_rule_remove(
    u32 package_index, u32 rule_index)
{
  if (!s_package_catalog.packages ||
      package_index >= x_array_count(s_package_catalog.packages))
  {
    return false;
  }

  LDKEditorPackageDefinition *package =
      x_array_get(s_package_catalog.packages, package_index);
  if (rule_index >= x_array_count(package->rules))
  {
    return false;
  }

  x_array_delete_at(package->rules, rule_index);
  return true;
}

static void s_package_catalog_drop(LDKEditorContext *editor)
{
  LDKUIContext *ui = &editor->ui;

  if (!ui->mouse || !ui->current_window || ui->active_id == 0 ||
      ui->active_window_id == ui->current_window->id ||
      ui->hovered_window_id != ui->current_window->id ||
      !ldk_os_mouse_button_up(
          (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    return;
  }

  u32 type = 0;
  XSmallstr payload = {0};
  if (!ldk_ui_drag_n_drop_payload_get_and_remove(&type, &payload) ||
      type != LDK_EDITOR_DRAG_N_DROP_PAYLOAD_FILE_PATH)
  {
    return;
  }

  XFSPath path = {0};
  x_fs_path_set(&path, payload.buf);
  bool is_directory = x_fs_path_is_directory(&path);
  if (!is_directory && !x_fs_path_is_file(&path))
  {
    s_package_catalog_error_set("Dropped path no longer exists.");
    return;
  }

  ldki_editor_package_catalog_add_path(
      editor, s_package_catalog.selected, &path, is_directory);
}


static bool s_package_catalog_build_arguments_create(
    LDKEditorContext *editor, i32 package_index, XStrBuilder **out_arguments)
{
  XStrBuilder *arguments;

  if (!editor || !editor->project.loaded || !out_arguments ||
      !s_package_catalog.packages ||
      (package_index >= 0 &&
          (u32)package_index >= x_array_count(s_package_catalog.packages)))
  {
    return false;
  }

  arguments = x_strbuilder_create();
  if (!arguments)
  {
    return false;
  }

  x_strbuilder_append_format(arguments, "pack --root \"%s\" --output \"%s\" --registry \"%s\"",
      x_fs_path_cstr(&editor->project.run_root_path),
      x_fs_path_cstr(&editor->project.run_root_path),
      x_fs_path_cstr(&editor->project.project_file_path));

  for (u32 package_i = 0;
       package_i < x_array_count(s_package_catalog.packages); ++package_i)
  {
    if (package_index >= 0 && package_i != (u32)package_index)
    {
      continue;
    }

    LDKEditorPackageDefinition *package =
        x_array_get(s_package_catalog.packages, package_i);
    x_strbuilder_append_format(arguments, " --package \"%s\" \"",
        package->name.buf);
    for (u32 rule_i = 0; rule_i < x_array_count(package->rules); ++rule_i)
    {
      LDKEditorPackageRule *rule = x_array_get(package->rules, rule_i);
      if (rule_i > 0)
      {
        x_strbuilder_append(arguments, "|");
      }
      x_strbuilder_append(arguments, rule->text.buf);
    }
    x_strbuilder_append(arguments, "\"");
  }

  *out_arguments = arguments;
  return true;
}

static bool s_package_catalog_build_request(
    LDKEditorContext *editor, i32 package_index)
{
  XStrBuilder *arguments = NULL;
  bool result;

  if (!editor || editor->project_build.active ||
      editor->editor_state != LDK_EDITOR_STATE_STOPED)
  {
    return false;
  }

  LDKAssetSource *source = ldk_module_get(LDK_MODULE_ASSET_SOURCE);
  if (!source || !ldk_asset_source_registry_flush(source))
  {
    s_package_catalog_error_set("Could not flush asset registry before package build.");
    return false;
  }

  if (!s_package_catalog_manifest_save(editor) ||
      !ldki_editor_project_import_packages_reload(editor) ||
      !s_package_catalog_build_arguments_create(
          editor, package_index, &arguments))
  {
    return false;
  }

  result = ldki_editor_package_build_request(
      editor, x_strbuilder_to_string(arguments));
  x_strbuilder_destroy(arguments);
  if (!result)
  {
    s_package_catalog_error_set("Could not start package build.");
  }
  return result;
}

static void s_package_catalog_size_format(
    size_t size, char *out, size_t out_size)
{
  const double kib = 1024.0;
  const double mib = 1024.0 * 1024.0;
  const double gib = 1024.0 * 1024.0 * 1024.0;

  if (size >= (size_t)gib)
  {
    snprintf(out, out_size, "%.2f GB", (double)size / gib);
  }
  else if (size >= (size_t)mib)
  {
    snprintf(out, out_size, "%.2f MB", (double)size / mib);
  }
  else if (size >= (size_t)kib)
  {
    snprintf(out, out_size, "%.1f KB", (double)size / kib);
  }
  else
  {
    snprintf(out, out_size, "%zu B", size);
  }
}

/* Use the editor's atlas and theme, just like the hierarchy and Inspector. */
static LDKUIIcon s_package_catalog_icon(
    LDKEditorContext *editor, LDKEditorIcon index)
{
  LDKUIIcon icon = {0};
  icon.size = ldk_sizef(16.0f, 16.0f);
  icon.texture =
      ldk_renderer_texture_ui_handle(editor->renderer, editor->ui_atlas);
  icon.color = editor->ui.theme.colors[LDK_UI_COLOR_ICON_TINT];
  icon.uv = ldk_editor_icon_rects[index];
  return icon;
}

static bool s_package_catalog_remove_button(LDKEditorContext *editor)
{
  LDKUIContext *ui = &editor->ui;
  float size = LDK_UI_DEFAULT_CONTROL_HEIGHT;
  ldk_ui_set_next_size(ui, ldk_ui_px(size), ldk_ui_px(size));
  ldk_ui_set_next_weight(ui, 0.0f);
  return ldk_ui_icon_button(ui,
      s_package_catalog_icon(editor, LDK_EDITOR_ICON_DELETE), NULL);
}

/* Match Editor Settings: header actions are explicit-rectangle widgets,
 * emitted after the area so they take precedence over its fold hit target. */
static LDKUIRect s_package_catalog_header_action_rect(LDKUIRect *remaining,
    float width, float height)
{
  LDKUIRect rect = *remaining;
  rect.w = width < remaining->w ? width : remaining->w;
  rect.h = height < remaining->h ? height : remaining->h;
  rect.x += remaining->w - rect.w;
  rect.y += (remaining->h - rect.h) * 0.5f;
  remaining->w -= rect.w;
  if (remaining->w > LDK_UI_DEFAULT_SPACING)
    remaining->w -= LDK_UI_DEFAULT_SPACING;
  else
    remaining->w = 0.0f;
  return rect;
}

static LDKUIRect s_package_catalog_header_actions_begin(LDKUIContext *ui)
{
  LDKUIRect rect = ldk_ui_area_header_rect(ui);
  rect.w = rect.w > LDK_UI_DEFAULT_PADDING
      ? rect.w - LDK_UI_DEFAULT_PADDING : 0.0f;
  return rect;
}

static bool s_package_catalog_header_button(LDKUIContext *ui,
    LDKUIRect *remaining, LDKUIId id, const char *label, bool disabled)
{
  LDKUIRect rect = s_package_catalog_header_action_rect(remaining,
      ldk_ttf_measure_text_cstr(ui->font, label).w + 16.0f,
      LDK_UI_DEFAULT_CONTROL_HEIGHT);
  if (rect.w <= 0.0f || rect.h <= 0.0f)
    return false;
  ldk_ui_set_next_disabled(ui, disabled);
  return ldk_ui_widget_button_flat(ui, id, label, rect);
}

static bool s_package_catalog_header_remove_button(LDKEditorContext *editor,
    LDKUIRect *remaining, LDKUIId id)
{
  LDKUIRect rect = s_package_catalog_header_action_rect(remaining,
      LDK_UI_DEFAULT_CONTROL_HEIGHT, LDK_UI_DEFAULT_CONTROL_HEIGHT);
  if (rect.w <= 0.0f || rect.h <= 0.0f)
    return false;
  return ldk_ui_widget_icon_button_flat(&editor->ui, id,
      s_package_catalog_icon(editor, LDK_EDITOR_ICON_DELETE), NULL, rect);
}

/* Give input rows a fixed height rather than sharing the area's spare
 * vertical space. Account for the user's chosen editor font size as well. */
static float s_package_catalog_input_row_height(LDKUIContext *ui)
{
  float height = ldk_ttf_measure_text_cstr(ui->font, "Ag").h + 8.0f;
  return height > LDK_UI_DEFAULT_CONTROL_HEIGHT
      ? height : LDK_UI_DEFAULT_CONTROL_HEIGHT;
}

static void s_package_catalog_secondary_label(LDKUIContext *ui,
    const char *label)
{
  /* The icon-label widget supports the theme's subdued text color. */
  ldk_ui_set_next_disabled(ui, true);
  ldk_ui_icon_label(ui, (LDKUIIcon){0}, label);
}

static void s_package_catalog_section_spacing(LDKUIContext *ui)
{
  /* Match the spacing between areas in Editor Settings. */
  ldk_ui_set_next_height(ui, ldk_ui_px(0.0f));
  ldk_ui_spacer(ui);
}

static bool s_package_catalog_drop_released(LDKUIContext *ui,
    bool editable, LDKUIRect rect)
{
  if (!editable || !ui->mouse || !ui->active_id || !ui->current_window ||
      ui->hovered_window_id != ui->current_window->id ||
      ui->active_window_id == ui->current_window->id ||
      !ldk_os_mouse_button_up(
          (LDKMouseState *)ui->mouse, LDK_MOUSE_BUTTON_LEFT))
  {
    return false;
  }
  LDKPoint cursor = ldk_os_mouse_cursor((LDKMouseState *)ui->mouse);
  return ldk_rectf_contains(&rect, (float)cursor.x, (float)cursor.y) &&
      ldk_rectf_contains(&ui->clip_rect, (float)cursor.x, (float)cursor.y);
}

/* Dropping on a rule replaces that rule, rather than appending to the
 * package as a drop on its header does. */
static void s_package_catalog_rule_drop(LDKEditorContext *editor,
    u32 package_index, LDKEditorPackageRule *rule)
{
  u32 type = 0;
  XSmallstr payload = {0};
  if (!ldk_ui_drag_n_drop_payload_get_and_remove(&type, &payload) ||
      type != LDK_EDITOR_DRAG_N_DROP_PAYLOAD_FILE_PATH)
  {
    return;
  }

  XFSPath path = {0};
  XSmallstr replacement = {0};
  x_fs_path_set(&path, payload.buf);
  bool is_directory = x_fs_path_is_directory(&path);
  if (!is_directory && !x_fs_path_is_file(&path))
  {
    s_package_catalog_error_set("Dropped path no longer exists.");
    return;
  }
  if (!s_package_catalog_path_rule(editor, &path, is_directory, &replacement))
  {
    s_package_catalog_error_set(
        "Only files and folders inside the project runtree can be packaged.");
    return;
  }

  rule->text = replacement;
  s_package_catalog.selected = package_index;
  s_package_catalog.error[0] = 0;
}

static void s_package_catalog_build_info_show(
    LDKEditorContext *editor, const LDKEditorPackageDefinition *definition)
{
  XFSPath path = {0};
  FSFileStat stat = {0};
  LDKPackage *package = NULL;
  char size_text[32];
  char date_text[64];
  char label[192];
  struct tm *time_info;

  if (!editor || !definition ||
      !x_fs_path(&path, x_fs_path_cstr(&editor->project.run_root_path),
          definition->name.buf) ||
      !x_fs_path_is_file(&path) ||
      !x_fs_file_stat(path.buf, &stat))
  {
    s_package_catalog_secondary_label(&editor->ui, "Never built");
    return;
  }

  package = ldk_package_open(path.buf);
  if (!package)
  {
    ldk_ui_label(&editor->ui, "Build artifact is invalid");
    return;
  }

  s_package_catalog_size_format(stat.size, size_text, sizeof(size_text));
  time_info = localtime(&stat.modification_time);
  if (!time_info ||
      strftime(date_text, sizeof(date_text), "%Y-%m-%d %H:%M", time_info) == 0)
  {
    snprintf(date_text, sizeof(date_text), "unknown");
  }

  u32 count = ldk_package_entry_count(package);
  u32 guid_count = 0;
  for (u32 i = 0; i < count; ++i)
    if (ldk_package_entry_get_guid(ldk_package_entry_at(package, i))) ++guid_count;
  snprintf(label, sizeof(label), "Last build: %s  |  %u files  |  %s",
      date_text, count, size_text);
  ldk_package_close(package);
  s_package_catalog_secondary_label(&editor->ui, label);
  if (guid_count != count)
    ldk_ui_label(&editor->ui, "Missing GUIDs: rebuild with the updated box tool.");
}

void ldki_editor_package_catalog_show(LDKEditor *instance, void *data)
{
  enum
  {
    ACTION_NONE,
    ACTION_REMOVE_PACKAGE,
    ACTION_REMOVE_RULE,
    ACTION_REMOVE_IMPORT,
  };

  (void)data;
  LDKEditorContext *editor = (LDKEditorContext *)instance;
  LDKUIContext *ui = &editor->ui;

  if (!editor->project.loaded)
  {
    ldk_ui_label(ui, "Open a project to edit its packages.");
    return;
  }

  if (!s_package_catalog_load(editor) || !s_package_catalog.packages)
  {
    ldk_ui_label(ui, "Package catalog is unavailable.");
    if (s_package_catalog.error[0])
    {
      ldk_ui_label(ui, s_package_catalog.error);
    }
    return;
  }

  bool editable = !editor->project_build.active &&
                  editor->editor_state == LDK_EDITOR_STATE_STOPED;
  u32 action = ACTION_NONE;
  u32 action_package = UINT32_MAX;
  u32 action_rule = UINT32_MAX;
  u32 action_import = UINT32_MAX;

  ldk_ui_begin_disabled(ui, !editable);

  /* Capture the window content bounds before entering the scrollview or
   * any fold: neither the button nor the nested layout anchors the popup. */
  const LDKUIRect catalog_content_rect = ui->current_layout->content_rect;

  s_package_catalog.scroll = ldk_ui_begin_scrollview(
      ui, s_package_catalog.scroll,
      LDK_UI_SCROLL_VERTICAL | LDK_UI_SCROLL_IF_NEEDED);

  s_package_catalog.project_packages_expanded = ldk_ui_begin_area(
      ui, "Project Packages", s_package_catalog.project_packages_expanded);
  LDKUIRect project_actions = s_package_catalog_header_actions_begin(ui);
  bool build_all = s_package_catalog_header_button(ui, &project_actions,
      0x504b4241u, "Build All",
      x_array_count(s_package_catalog.packages) == 0);
  if (s_package_catalog_header_button(ui, &project_actions,
          0x504b484cu, "?", false))
  {
    s_package_catalog.rules_help_expanded =
        !s_package_catalog.rules_help_expanded;
  }
  if (build_all && x_array_count(s_package_catalog.packages) > 0)
  {
    s_package_catalog_build_request(editor, -1);
  }
  if (s_package_catalog.project_packages_expanded)
  {
    if (s_package_catalog.rules_help_expanded)
    {
      ldk_ui_label(ui, "* matches within a directory");
      ldk_ui_label(ui, "** matches recursively");
      ldk_ui_label(ui, "! excludes a path");
    }

    ldk_ui_set_next_height(ui, ldk_ui_px(s_package_catalog_input_row_height(ui)));
    ldk_ui_begin_horizontal(ui);
    ldk_ui_set_next_weight(ui, 1.0f);
    u32 package_input_result = ldk_ui_input_box(ui,
        s_package_catalog.package_input,
        (u32)sizeof(s_package_catalog.package_input));
    ldk_ui_set_next_weight(ui, 0.0f);
    bool add_package = ldk_ui_button(ui, "Add Package") ||
        (package_input_result & LDK_UI_INPUT_BOX_COMMITTED) != 0;
    ldk_ui_end_horizontal(ui);

    if (add_package)
    {
      s_package_catalog_package_add();
    }
    if (x_array_count(s_package_catalog.packages) == 0)
    {
      s_package_catalog_secondary_label(ui, "No project packages.");
    }

    for (u32 package_i = 0;
         package_i < x_array_count(s_package_catalog.packages); ++package_i)
    {
      LDKEditorPackageDefinition *package =
          x_array_get(s_package_catalog.packages, package_i);

      ldk_ui_push_id_cstr(ui, package->name.buf);
      bool was_expanded = package->expanded;
      package->expanded = ldk_ui_begin_area(ui, package->name.buf,
          package->expanded);
      LDKUIRect package_rect = ldk_ui_area_header_rect(ui);
      if (package->expanded != was_expanded)
      {
        s_package_catalog.selected = package_i;
      }

      /* Preserve the File Explorer drop target even for collapsed packages. */
      if (s_package_catalog_drop_released(ui, editable, package_rect))
      {
        s_package_catalog.selected = package_i;
        s_package_catalog_drop(editor);
      }

      LDKUIRect package_actions = s_package_catalog_header_actions_begin(ui);
      if (s_package_catalog_header_remove_button(editor, &package_actions,
              0x504b0001u + 2u * package_i))
      {
        action = ACTION_REMOVE_PACKAGE;
        action_package = package_i;
      }
      if (s_package_catalog_header_button(ui, &package_actions,
              0x504b0002u + 2u * package_i, "Build", false))
      {
        s_package_catalog_build_request(editor, (i32)package_i);
      }

      if (package->expanded)
      {
        s_package_catalog_build_info_show(editor, package);
        ldk_ui_horizontal_line(ui);

        ldk_ui_begin_horizontal(ui);
        ldk_ui_set_next_weight(ui, 1.0f);
        ldk_ui_label(ui, "Rules");
        ldk_ui_set_next_weight(ui, 0.0f);
        if (ldk_ui_button(ui, "+ Add rule"))
        {
          LDKEditorPackageRule rule = {0};
          x_smallstr_from_cstr(&rule.text, "assets/**");
          if (x_array_add(package->rules, &rule) == 0)
          {
            s_package_catalog.selected = package_i;
          }
          else
          {
            s_package_catalog_error_set("Could not add package rule.");
          }
        }
        ldk_ui_end_horizontal(ui);

        if (x_array_count(package->rules) == 0)
        {
          s_package_catalog_secondary_label(ui, "No rules. Drop files or folders on the header.");
        }

        for (u32 rule_i = 0; rule_i < x_array_count(package->rules); ++rule_i)
        {
          LDKEditorPackageRule *rule = x_array_get(package->rules, rule_i);
          ldk_ui_push_id_u32(ui, rule_i + 1u);
          ldk_ui_set_next_height(ui,
              ldk_ui_px(s_package_catalog_input_row_height(ui)));
          ldk_ui_begin_horizontal(ui);
          ldk_ui_set_next_weight(ui, 1.0f);
          ldk_ui_input_box(ui, rule->text.buf, (u32)sizeof(rule->text.buf));
          rule->text.length = (u32)strlen(rule->text.buf);
          LDKUIRect rule_rect = ldk_ui_last_bounding_rect(ui);
          if (s_package_catalog_drop_released(ui, editable, rule_rect))
          {
            s_package_catalog_rule_drop(editor, package_i, rule);
          }
          if (s_package_catalog_remove_button(editor))
          {
            action = ACTION_REMOVE_RULE;
            action_package = package_i;
            action_rule = rule_i;
          }
          ldk_ui_end_horizontal(ui);
          ldk_ui_pop_id(ui);
        }
      }

      ldk_ui_end_area(ui);
      ldk_ui_pop_id(ui);
      if (package_i + 1u < x_array_count(s_package_catalog.packages))
      {
        s_package_catalog_section_spacing(ui);
      }
    }
  }
  ldk_ui_end_area(ui);

  s_package_catalog_section_spacing(ui);
  s_package_catalog.imported_packages_expanded = ldk_ui_begin_area(
      ui, "Imported Packages", s_package_catalog.imported_packages_expanded);
  const LDKUIRect import_header_rect = ldk_ui_area_header_rect(ui);
  LDKUIRect import_actions = s_package_catalog_header_actions_begin(ui);
  bool import_engine_package = s_package_catalog_header_button(ui,
      &import_actions, 0x504b4945u, "From Engine", false);
  bool import_package = s_package_catalog_header_button(ui,
      &import_actions, 0x504b494du, "Import", false);
  if (import_package)
  {
    s_package_catalog_import_dialog(editor);
  }
  if ((import_engine_package && s_package_catalog_engine_packages_scan(editor)) ||
      ldk_ui_popup_is_open(ui, LDK_EDITOR_PACKAGE_IMPORT_POPUP_ID))
  {
    /* Keep the popup aligned with the catalog, including after resizing.
     * Only the vertical placement follows the section header. */
    const LDKUIPoint popup_position = {catalog_content_rect.x,
        import_header_rect.y + import_header_rect.h};
    ldk_ui_open_popup_at(ui, LDK_EDITOR_PACKAGE_IMPORT_POPUP_ID,
        popup_position);
  }

  if (s_package_catalog.imported_packages_expanded)
  {
    float distribute_width = ldk_ttf_measure_text_cstr(ui->font,
        "Distribute").w + 8.0f;
    if (distribute_width < LDK_UI_DEFAULT_CONTROL_HEIGHT)
    {
      distribute_width = LDK_UI_DEFAULT_CONTROL_HEIGHT;
    }

    if (x_array_count(s_package_catalog.imports) > 0)
    {
      ldk_ui_begin_horizontal(ui);
      ldk_ui_set_next_weight(ui, 1.0f);
      s_package_catalog_secondary_label(ui, "Package");
      ldk_ui_set_next_width(ui, ldk_ui_px(distribute_width));
      ldk_ui_set_next_weight(ui, 0.0f);
      s_package_catalog_secondary_label(ui, "Distribute");
      ldk_ui_set_next_width(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
      ldk_ui_set_next_weight(ui, 0.0f);
      ldk_ui_spacer(ui);
      ldk_ui_end_horizontal(ui);
      ldk_ui_horizontal_line(ui);
    }
    else
    {
      s_package_catalog_secondary_label(ui, "No imported packages.");
    }

    for (u32 import_i = 0;
         import_i < x_array_count(s_package_catalog.imports); ++import_i)
    {
      LDKEditorPackageImport *import =
          x_array_get(s_package_catalog.imports, import_i);
      ldk_ui_push_id_u32(ui, 0x80000000u | import_i);
      ldk_ui_begin_horizontal(ui);
      ldk_ui_set_next_weight(ui, 1.0f);
      ldk_ui_icon_label(ui,
          s_package_catalog_icon(editor, LDK_EDITOR_ICON_BOX),
          import->path.buf);
      ldk_ui_set_next_width(ui, ldk_ui_px(distribute_width));
      ldk_ui_set_next_weight(ui, 0.0f);
      ldk_ui_begin_horizontal(ui);
      ldk_ui_set_padding(ui, 0.0f);
      ldk_ui_spacer(ui);
      ldk_ui_set_next_size(ui, ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT),
          ldk_ui_px(LDK_UI_DEFAULT_CONTROL_HEIGHT));
      ldk_ui_set_next_weight(ui, 0.0f);
      import->distribute = ldk_ui_toggle(ui, import->distribute);
      ldk_ui_spacer(ui);
      ldk_ui_end_horizontal(ui);
      if (s_package_catalog_remove_button(editor))
      {
        action = ACTION_REMOVE_IMPORT;
        action_import = import_i;
      }
      ldk_ui_end_horizontal(ui);
      ldk_ui_pop_id(ui);
    }

    /* The drop target is also a shortcut to the existing import dialog. */
    ldk_ui_set_next_weight(ui, 0.0f);
    bool import_drop_clicked = ldk_ui_button(ui, "Drop .box files here or browse...");
    LDKUIRect import_drop_rect = ldk_ui_last_bounding_rect(ui);
    if (s_package_catalog_drop_released(ui, editable, import_drop_rect))
    {
      s_package_catalog_import_drop(editor);
    }
    else if (import_drop_clicked)
    {
      s_package_catalog_import_dialog(editor);
    }
  }
  ldk_ui_end_area(ui);

  ldk_ui_end_scrollview(ui);

  /* Popup layouts add their own padding on both sides. */
  float import_popup_width = catalog_content_rect.w >
          LDK_UI_DEFAULT_PADDING * 2.0f
      ? catalog_content_rect.w - LDK_UI_DEFAULT_PADDING * 2.0f
      : 0.0f;
  s_package_catalog_engine_packages_popup(editor, ui, import_popup_width);

  if (action == ACTION_REMOVE_PACKAGE && editable &&
      action_package < x_array_count(s_package_catalog.packages))
  {
    const LDKEditorPackageDefinition *package =
        x_array_get(s_package_catalog.packages, action_package);
    char message[X_SMALLSTR_MAX_LENGTH + 128];
    snprintf(message, sizeof(message),
        "Remove '%s' and its rules from the package catalog?", package->name.buf);
    if (ldk_os_dialog_show_yes_no(editor->window, "Remove package?", message))
    {
      s_package_catalog_package_remove(action_package);
    }
  }
  else if (action == ACTION_REMOVE_RULE)
  {
    s_package_catalog_rule_remove(action_package, action_rule);
  }
  else if (action == ACTION_REMOVE_IMPORT && s_package_catalog.imports &&
           action_import < x_array_count(s_package_catalog.imports))
  {
    const LDKEditorPackageImport *import =
        x_array_get(s_package_catalog.imports, action_import);
    char message[X_SMALLSTR_MAX_LENGTH + 128];
    snprintf(message, sizeof(message),
        "Remove '%s' from the project imports?", import->path.buf);
    if (ldk_os_dialog_show_yes_no(editor->window, "Remove imported package?",
            message))
    {
      x_array_delete_at(s_package_catalog.imports, action_import);
    }
  }

  if (s_package_catalog.error[0])
  {
    ldk_ui_set_next_weight(ui, 0.0f);
    ldk_ui_label(ui, s_package_catalog.error);
  }

  if (!editable)
  {
    ldk_ui_set_next_weight(ui, 0.0f);
    ldk_ui_label(ui,
        "Package editing is available only in STOP, outside a build.");
  }

  ldk_ui_set_next_weight(ui, 0.0f);
  ldk_ui_horizontal_line(ui);
  ldk_ui_set_next_weight(ui, 0.0f);
  ldk_ui_begin_horizontal(ui);
  ldk_ui_spacer(ui);

  ldk_ui_set_next_weight(ui, 0.0f);
  bool saved = ldk_ui_button(ui, "Save") &&
               s_package_catalog_manifest_save(editor);

  ldk_ui_set_next_weight(ui, 0.0f);
  bool canceled = ldk_ui_button(ui, "Cancel");
  ldk_ui_end_horizontal(ui);
  ldk_ui_end_disabled(ui);

  if (saved)
  {
    if (!ldki_editor_project_import_packages_reload(editor))
    {
      s_package_catalog_error_set(
          "Package catalog saved, but imported packages could not be reloaded.");
    }
    else
    {
      s_package_catalog.error[0] = 0;
      ldki_editor_log_info(editor, "Package catalog saved.");
    }
  }
  else if (canceled)
  {
    XFSPath project_path = editor->project.project_file_path;
    s_package_catalog_clear();
    s_package_catalog.project_path = project_path;
    s_package_catalog_load(editor);
  }
}
