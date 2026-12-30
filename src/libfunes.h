/**
 * libfunes.h - Funes.
 * Summary: Learn and recall knowledge in a portable memory file.
 *
 * Author: KaisarCode
 * Website: https://kaisarcode.com
 * License: https://www.gnu.org/licenses/lgpl-3.0.html
 */

#ifndef KC_FUNES_H
#define KC_FUNES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KC_FUNES_OK 0
#define KC_FUNES_NOT_FOUND 1
#define KC_FUNES_EXISTS 2
#define KC_FUNES_EINVAL -1
#define KC_FUNES_ESTORE -2
#define KC_FUNES_EFORMAT -3
#define KC_FUNES_ESPACE -4
#define KC_FUNES_ENOMEM -5
#define KC_FUNES_EEMBED -6
#define KC_FUNES_TEXT_MAX 8192
#define KC_FUNES_CONCEPT_MAX 1024
#define KC_FUNES_EXPERIENCE_MAX 12
#define KC_FUNES_RECALL_MAX 4096

typedef struct kc_funes kc_funes_t;
typedef struct {
    unsigned int candidates;
    unsigned int results;
    unsigned int recency;
    unsigned int reinforcement;
} kc_funes_config_t;

/**
 * Read the settings of one open memory file.
 * @param memory Open memory handle.
 * @param config Receives effective settings.
 * @return Funes status.
 */
int kc_funes_get_config(kc_funes_t *memory, kc_funes_config_t *config);

/**
 * Save the settings of one memory file without learning text.
 * Boosts are thousandths of a similarity point, from 0 to 1000.
 * Results must be positive and no greater than candidates.
 * @param memory Open memory handle.
 * @param config Settings to save.
 * @return Funes status.
 */
int kc_funes_set_config(kc_funes_t *memory, const kc_funes_config_t *config);
typedef void (*kc_funes_visit_fn)(const char *text, void *userdata);

/**
 * Report the compiled version of Funes.
 * @return Borrowed semantic version string.
 */
const char *kc_funes_version(void);

/**
 * Open a file as one associative memory.
 * Native operations reload and lock the current file automatically.
 * Use distinct handles for concurrent calls. Close before copying.
 * @param out Receives the owned handle.
 * @param path Local memory filename.
 * @return Funes status.
 */
int kc_funes_open(kc_funes_t **out, const char *path);

/**
 * Experience related concepts and evoke a coherent group of earlier memories.
 * @param memory Open memory.
 * @param concepts Ordered compact UTF-8 concepts.
 * @param count Number of concepts, from one to KC_FUNES_EXPERIENCE_MAX.
 * @param visit Optional visitor delivering prior memories after commit.
 * @param userdata Caller state; must not access the same memory from a visitor.
 * @return Funes status. A miss is successful and records the experience.
 */
int kc_funes_experience(kc_funes_t *memory, const char *const *concepts,
    size_t count, kc_funes_visit_fn visit, void *userdata);

/**
 * Consolidate the committed memory into a compact snapshot.
 * @param memory Open memory.
 * @return Funes status.
 */
int kc_funes_sleep(kc_funes_t *memory);

/**
 * Persist the input as a memory without returning historical results.
 * A write failure invalidates the handle.
 * @param memory Open memory handle.
 * @param text Nonempty UTF-8 memory.
 * @return Funes status.
 */
int kc_funes_learn(kc_funes_t *memory, const char *text);

/**
 * Find related memories and persist use without learning the query text.
 * Even a miss persists a search count. A write failure invalidates the handle.
 * Do not close the handle from inside a visitor.
 * @param memory Open memory handle.
 * @param text Nonempty UTF-8 query.
 * @param visit Receives matching text after the save, or NULL.
 * @param userdata Caller state. Do not access the same file from a callback.
 * @return Funes status.
 */
int kc_funes_search(kc_funes_t *memory, const char *text,
    kc_funes_visit_fn visit, void *userdata);

/**
 * Read one exact memory without updating its reinforcement.
 * Do not close the handle from inside a visitor.
 * @param memory Open memory.
 * @param text Complete text of the requested memory.
 * @param visit Receives the matching text, or NULL for an existence check.
 * @param userdata Visitor state. Do not access the same file from a callback.
 * @return Funes status, or KC_FUNES_NOT_FOUND.
 */
int kc_funes_get(kc_funes_t *memory, const char *text,
    kc_funes_visit_fn visit, void *userdata);

/**
 * Visit a page of existing memories without searching or reinforcing them.
 * Order is deterministic for an unchanged file.
 * Do not close the handle from inside a visitor.
 * @param memory Open memory.
 * @param offset Number of memories to skip.
 * @param limit Maximum memories to visit. Pass SIZE_MAX for all remaining.
 * @param visit Receives borrowed text during each callback.
 * @param userdata Visitor state. Do not access the same file from a callback.
 * @return Funes status.
 */
int kc_funes_list(kc_funes_t *memory, size_t offset, size_t limit,
    kc_funes_visit_fn visit, void *userdata);

/**
 * Replace one exact memory, preserving its learning order and reinforcement.
 * Recompute associations for the new text; reject a duplicate replacement.
 * @param memory Open memory.
 * @param text Complete original text.
 * @param replacement Nonempty UTF-8 replacement.
 * @return Funes status, KC_FUNES_NOT_FOUND or KC_FUNES_EXISTS.
 */
int kc_funes_revise(kc_funes_t *memory, const char *text,
    const char *replacement);

/**
 * Remove one exact memory and its associations from the current store.
 * This does not securely erase older copies or historical disk data.
 * @param memory Open memory.
 * @param text Complete text of the memory to remove.
 * @return Funes status, or KC_FUNES_NOT_FOUND.
 */
int kc_funes_forget(kc_funes_t *memory, const char *text);

/**
 * Close a handle without writing.
 * @param memory Handle to close, or NULL.
 * @return void
 */
void kc_funes_close(kc_funes_t *memory);

#ifdef __cplusplus
}
#endif

#endif
