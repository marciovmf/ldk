/**
 * # Editor Asset Registry
 *
 * Maintains the project's asset references.
 *
 * The Asset Registry maps GUIDs to file paths, allowing assets to be
 * moved or renamed without breaking references. The mapping is stored
 * in the project's .ldk file and managed by the Asset Source module.
 *
 * After a project is loaded, this module scans serialized assets in
 * the background using the Jobs system. It finds direct path references
 * that need conversion to GUIDs and unused registry entries whose files
 * no longer exist.
 *
 * The scan only reads files. Changes are applied on the editor thread,
 * after checking that the results are still valid. Empty asset fields
 * and paths used directly by systems are left untouched.
 *
 * API:
 *
 * ldki_editor_asset_registry_scan_start()
 *   Starts a background scan after loading a project.
 *
 * ldki_editor_asset_registry_scan_poll()
 *   Checks for completion and applies results when safe.
 *   Called during the editor update.
 *
 * ldki_editor_asset_registry_scan_dispose()
 *   Waits for any running scan and releases its resources.
 *   Called when closing or switching projects.
 *
 * ldki_editor_asset_registry_invalidate()
 *   Invalidates pending results after changes to scene content.
 *
 * GUID resolution remains the responsibility of Asset Source.
 */
#ifndef LDK_EDITOR_ASSET_REGISTRY_H
#define LDK_EDITOR_ASSET_REGISTRY_H

typedef struct LDKEditorContext LDKEditorContext;

/* The editor owns the lifecycle. Scanning is asynchronous, while migration,
 * registry updates and file writes are performed on the editor thread. */
void ldki_editor_asset_registry_scan_start(LDKEditorContext *editor);
void ldki_editor_asset_registry_scan_poll(LDKEditorContext *editor);
void ldki_editor_asset_registry_scan_dispose(LDKEditorContext *editor);

/* Invalidate pending scan results when scene content is edited. */
void ldki_editor_asset_registry_invalidate(LDKEditorContext *editor);

#endif /* LDK_EDITOR_ASSET_REGISTRY_H */
