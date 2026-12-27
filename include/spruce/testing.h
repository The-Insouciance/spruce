/* Spruce - headless testing helpers
 *
 * Small conveniences for driving and asserting a UI without a GPU or a
 * window (the core runs fully headless): find nodes by name, synthesize
 * clicks / keys / text at a node, dump the laid-out tree and check that
 * children stay inside their parents. The event helpers only queue events;
 * call sp_ui_frame() afterwards to process them.
 */
#ifndef SPRUCE_TESTING_H
#define SPRUCE_TESTING_H

#include "spruce/ui.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Depth-first search for a node whose name (sp_node_set_name) equals `name`.
 * Returns NULL when not found, the name is empty, or `root`/`ui` is NULL.
 * `sp_ui_find_node` searches from the UI root. */
SP_API SpNode *sp_node_find_by_name(SpNode *root, const char *name);
SP_API SpNode *sp_ui_find_node(SpUi *ui, const char *name);

/* Center of the node's last laid-out rect (a natural click target). */
SP_API SpVec2 sp_node_center(const SpNode *node);

/* Synthesize a pointer click (move + left down + left up) at the center of
 * `node`. Returns false when the node is missing, invisible or not laid out
 * yet; the events are queued and processed by the next sp_ui_frame(). */
SP_API bool sp_ui_click(SpUi *ui, SpNode *node);

/* Synthesize SP_EVENT_KEY_DOWN + SP_EVENT_KEY_UP. */
SP_API void sp_ui_send_key(SpUi *ui, SpKey key, uint32_t mods);

/* Synthesize SP_EVENT_TEXT, splitting long strings between UTF-8 code
 * points so each event fits the 31-byte payload. */
SP_API void sp_ui_send_text(SpUi *ui, const char *utf8);

/* Print the laid-out tree (type, name, rect) to stdout. Debugging aid for
 * tests and examples. */
SP_API void sp_ui_dump_layout(SpUi *ui);

/* Layout assertion: true when every visible, laid-out child's rect lies
 * inside its parent's rect (0.5px tolerance). Scroll containers and nodes
 * with clipping enabled are exempt - their children intentionally overflow.
 * Violations are printed to stderr with the offending rects. */
SP_API bool sp_ui_check_layout(SpUi *ui);

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_TESTING_H */
