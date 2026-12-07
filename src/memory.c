/**
 * memory.c - Funes.
 * Summary: Retrieve and reinforce memories in one portable file.
 *
 * Author:  KaisarCode
 * Website: https://kaisarcode.com
 * License: Pending project license selection.
 */

#include "libfunes.h"
#include "libemb.h"
#include "libembdex.h"
#include "libhnsw.h"

#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KC_MEMORIES "funes/memory"
#define KC_LEGACY_MEMORIES "tr3/memory"
#define KC_ID_SIZE 17
#define KC_DEFAULT_RESULTS 6
#define KC_DEFAULT_CANDIDATES 12
#define KC_TEXT_FLOOR 0.675
#define KC_SEARCH_FLOOR 0.665
#define KC_ASSOCIATION_FLOOR 0.78
#define KC_DEFAULT_RECENCY 50
#define KC_DEFAULT_REINFORCEMENT 15
#define KC_BOOST_SCALE 1000

struct kc_funes {
    kc_embdex_db_t *db;
    char *path;
    const char *collection;
    kc_funes_config_t config;
    int invalid;
};

typedef struct {
    char id[KC_ID_SIZE];
    unsigned int weight;
} kc_edge_t;

typedef struct {
    unsigned int times;
    unsigned int use;
    unsigned int learned;
    size_t count;
    size_t capacity;
    kc_edge_t *edges;
} kc_node_t;

typedef struct {
    char id[KC_ID_SIZE];
    char via[KC_ID_SIZE];
    char *text;
    double rank;
    double score;
    unsigned int learned;
} kc_hit_t;

typedef struct {
    kc_funes_t *memory;
    const char *input;
    const char *id;
    kc_hit_t *items;
    size_t count;
    size_t capacity;
    int status;
} kc_search_t;

/**
 * Accept bounded nonblank UTF-8 with no overlong or surrogate sequences.
 * @param text Interaction text.
 * @return Nonzero for valid text.
 */
static int kc_text_valid(const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    size_t size;
    int visible = 0;

    if (text == NULL) return 0;
    size = strlen(text);
    if (size == 0 || size > KC_FUNES_TEXT_MAX) return 0;
    for (size_t i = 0; i < size;) {
        unsigned int code = p[i++];
        size_t extra = 0;

        if (code >= 0xc2 && code <= 0xdf) extra = 1;
        else if (code >= 0xe0 && code <= 0xef) extra = 2;
        else if (code >= 0xf0 && code <= 0xf4) extra = 3;
        else if (code >= 0x80) return 0;
        if (extra == 0) {
            if (code > ' ' && code != 0x7f) visible = 1;
            continue;
        }
        if (extra > size - i) return 0;
        code &= (1U << (6 - extra)) - 1;
        for (size_t j = 0; j < extra; j++) {
            if ((p[i] & 0xc0) != 0x80) return 0;
            code = (code << 6) | (p[i++] & 0x3f);
        }
        if ((extra == 2 && code < 0x800) ||
            (extra == 3 && code < 0x10000) || code > 0x10ffff ||
            (code >= 0xd800 && code <= 0xdfff)) return 0;
        visible = 1;
    }
    return visible;
}

/**
 * Derive an exact lookup key; a hit is additionally checked by text.
 * @param text Interaction text.
 * @param id Writable identifier.
 * @return void
 */
static void kc_id(const char *text, char *id)
{
    uint64_t hash = UINT64_C(14695981039346656037);

    for (const unsigned char *p = (const unsigned char *)text; *p; p++)
        hash = (hash ^ *p) * UINT64_C(1099511628211);
    snprintf(id, KC_ID_SIZE, "%016" PRIx64, hash);
}

/**
 * Decode one metadata counter without overflow.
 * @param cursor Source pointer advanced on success.
 * @param out Receives the parsed value.
 * @return Nonzero on success.
 */
static int kc_count(const char **cursor, unsigned int *out)
{
    const char *p = *cursor;
    unsigned int n = 0;

    if (*p < '0' || *p > '9') return 0;
    do {
        unsigned int digit = (unsigned int)(*p++ - '0');

        if (n > (UINT_MAX - digit) / 10) return 0;
        n = 10 * n + digit;
    } while (*p >= '0' && *p <= '9');
    *cursor = p;
    *out = n;
    return 1;
}

/**
 * Grow an array on demand without overflowing its allocation.
 * @param data Current array.
 * @param capacity Current allocation in elements.
 * @param width Element size.
 * @return New array, or NULL without replacing the previous array.
 */
static void *kc_grow(void *data, size_t *capacity, size_t width)
{
    size_t max = SIZE_MAX / width;
    size_t next = *capacity == 0 ? 4 :
        *capacity > max / 2 ? max : *capacity * 2;
    void *grown;

    if (next > max || next <= *capacity) return NULL;
    grown = realloc(data, next * width);
    if (grown != NULL) *capacity = next;
    return grown;
}

/**
 * Check the ANN library's signed search depth and the result budget.
 * @param config File settings.
 * @return Nonzero if valid.
 */
static int kc_config_valid(const kc_funes_config_t *config)
{
    return config != NULL && config->results != 0 &&
        config->results <= config->candidates && config->candidates <= INT_MAX &&
        config->recency <= KC_BOOST_SCALE && config->reinforcement <= KC_BOOST_SCALE;
}

/**
 * Read effective settings; existing files without them use defaults.
 * @param memory Open memory.
 * @return Funes status.
 */
static int kc_limits_read(kc_funes_t *memory)
{
    const char *p = NULL;

    memory->config.candidates = KC_DEFAULT_CANDIDATES;
    memory->config.results = KC_DEFAULT_RESULTS;
    memory->config.recency = KC_DEFAULT_RECENCY;
    memory->config.reinforcement = KC_DEFAULT_REINFORCEMENT;
    if (kc_embdex_db_dimension(memory->db, memory->collection) == 0) return 0;
    if (kc_embdex_db_meta_get(memory->db, memory->collection, "limits", &p) != 0)
        return KC_FUNES_ESTORE;
    if (p == NULL) return 0;
    if (strncmp(p, "{\"candidates\":", 14) != 0) return KC_FUNES_EFORMAT;
    p += 14;
    if (!kc_count(&p, &memory->config.candidates) ||
        strncmp(p, ",\"results\":", 11) != 0) return KC_FUNES_EFORMAT;
    p += 11;
    if (!kc_count(&p, &memory->config.results) ||
        strncmp(p, ",\"recency\":", 11) != 0) return KC_FUNES_EFORMAT;
    p += 11;
    if (!kc_count(&p, &memory->config.recency) ||
        strncmp(p, ",\"reinforcement\":", 17) != 0) return KC_FUNES_EFORMAT;
    p += 17;
    if (!kc_count(&p, &memory->config.reinforcement) || strcmp(p, "}") != 0 ||
        !kc_config_valid(&memory->config))
        return KC_FUNES_EFORMAT;
    return 0;
}

/**
 * Read counters and directed edges for a stored record.
 * @param memory Open memory.
 * @param id Record key.
 * @param node Receives metadata and owns any allocated edges on success.
 * @param links Whether to allocate the edge list.
 * @return Zero, one if absent, or a negative error.
 */
static int kc_node_read(kc_funes_t *memory, const char *id, kc_node_t *node,
    int links)
{
    const char *p = NULL;

    memset(node, 0, sizeof(*node));
    if (kc_embdex_db_meta_get(memory->db, memory->collection, id, &p) != 0)
        return KC_FUNES_ESTORE;
    if (p == NULL) return 1;
    if (strncmp(p, "{\"n\":", 5) != 0) return KC_FUNES_EFORMAT;
    p += 5;
    if (!kc_count(&p, &node->times) || node->times == 0 ||
        strncmp(p, ",\"use\":", 7) != 0) return KC_FUNES_EFORMAT;
    p += 7;
    if (!kc_count(&p, &node->use) || strncmp(p, ",\"links\":\"", 10) != 0)
        return KC_FUNES_EFORMAT;
    p += 10;
    while (*p != '"') {
        const char *id_start = p;
        unsigned int weight;

        if (strspn(p, "0123456789abcdef") != KC_ID_SIZE - 1) goto malformed;
        p += KC_ID_SIZE - 1;
        if (*p++ != ':' || !kc_count(&p, &weight) || !weight) goto malformed;
        if (links) {
            if (node->count == node->capacity) {
                kc_edge_t *edges = kc_grow(node->edges, &node->capacity,
                    sizeof(*edges));

                if (edges == NULL) {
                    free(node->edges);
                    node->edges = NULL;
                    return KC_FUNES_ENOMEM;
                }
                node->edges = edges;
            }
            kc_edge_t *edge = &node->edges[node->count++];

            memcpy(edge->id, id_start, KC_ID_SIZE - 1);
            edge->id[KC_ID_SIZE - 1] = 0;
            edge->weight = weight;
        }
        if (*p != '"' && (*p++ != ',' || *p == '"')) goto malformed;
    }
    p++;
    if (strcmp(p, "}") == 0) return 0;
    if (strncmp(p, ",\"learned\":", 11) != 0) goto malformed;
    p += 11;
    if (kc_count(&p, &node->learned) && node->learned &&
        strcmp(p, "}") == 0) return 0;
malformed:
    free(node->edges);
    node->edges = NULL;
    return KC_FUNES_EFORMAT;
}

/**
 * Write counters and directed edges for a stored record.
 * @param memory Open memory.
 * @param id Record key.
 * @param node Metadata to serialize.
 * @return Funes status.
 */
static int kc_node_write(kc_funes_t *memory, const char *id,
    const kc_node_t *node)
{
    const size_t width = KC_ID_SIZE + 2 + sizeof(unsigned int) * CHAR_BIT;
    char *json;
    size_t capacity, size;
    int status;

    if (node->count > (SIZE_MAX - 96) / width) return KC_FUNES_ENOMEM;
    capacity = 96 + node->count * width;
    json = malloc(capacity);
    if (json == NULL) return KC_FUNES_ENOMEM;
    size = (size_t)snprintf(json, capacity, "{\"n\":%u,\"use\":%u,\"links\":\"",
        node->times, node->use);
    for (size_t i = 0; i < node->count; i++)
        size += (size_t)snprintf(json + size, capacity - size,
            "%s%s:%u", i == 0 ? "" : ",", node->edges[i].id,
            node->edges[i].weight);
    if (node->learned != 0)
        snprintf(json + size, capacity - size, "\",\"learned\":%u}",
            node->learned);
    else memcpy(json + size, "\"}", 3);
    status = kc_embdex_db_meta_set(memory->db, memory->collection, id, json) == 0 ?
        KC_FUNES_OK : KC_FUNES_ESTORE;
    free(json);
    return status;
}

/**
 * Reinforce or add a directed edge without discarding existing links.
 * @param node Origin node.
 * @param id Destination identifier.
 * @return Funes status.
 */
static int kc_link(kc_node_t *node, const char *id)
{
    for (size_t i = 0; i < node->count; i++) {
        if (strcmp(node->edges[i].id, id) == 0) {
            if (node->edges[i].weight < UINT_MAX) node->edges[i].weight++;
            return 0;
        }
    }
    if (node->count == node->capacity) {
        kc_edge_t *edges = kc_grow(node->edges, &node->capacity, sizeof(*edges));

        if (edges == NULL) return KC_FUNES_ENOMEM;
        node->edges = edges;
    }
    memcpy(node->edges[node->count].id, id, KC_ID_SIZE);
    node->edges[node->count++].weight = 1;
    return 0;
}

/**
 * Collect a validated historical result before any mutation.
 * @param entry Embdex reference.
 * @param score Cosine similarity.
 * @param userdata Search state.
 * @return Nonzero to stop iterating.
 */
static int kc_hit(const kc_embdex_entry_t *entry, double score, void *userdata)
{
    kc_search_t *search = userdata;
    kc_hit_t *hit;
    kc_node_t node;
    char id[KC_ID_SIZE];

    if (!kc_text_valid(entry->reference)) {
        search->status = KC_FUNES_EFORMAT;
        return 1;
    }
    kc_id(entry->reference, id);
    if (strcmp(id, entry->id) != 0 ||
        (strcmp(id, search->id) == 0 &&
            strcmp(entry->reference, search->input) != 0) ||
        kc_node_read(search->memory, id, &node, 0) != 0) {
        search->status = KC_FUNES_EFORMAT;
        return 1;
    }
    for (size_t i = 0; i < search->count; i++)
        if (strcmp(search->items[i].id, id) == 0) return 0;
    if (search->count == search->capacity) {
        kc_hit_t *items = kc_grow(search->items, &search->capacity, sizeof(*items));

        if (items == NULL) {
            search->status = KC_FUNES_ENOMEM;
            return 1;
        }
        search->items = items;
    }
    hit = &search->items[search->count];
    *hit = (kc_hit_t){0};
    hit->text = malloc(strlen(entry->reference) + 1);
    if (hit->text == NULL) {
        search->status = KC_FUNES_ENOMEM;
        return 1;
    }
    strcpy(hit->text, entry->reference);
    memcpy(hit->id, id, sizeof(hit->id));
    hit->score = score;
    hit->learned = node.learned;
    hit->rank = score + (double)search->memory->config.reinforcement /
        KC_BOOST_SCALE * node.use / (1.0 + node.use);
    if (strcmp(id, search->id) == 0) hit->rank = INFINITY;
    search->count++;
    return 0;
}

/**
 * Collect one ID lookup without walking the remaining backend rows.
 * @param entry Stored reference.
 * @param score Unused index score.
 * @param userdata Search state.
 * @return One to stop lookup.
 */
static int kc_hit_one(const kc_embdex_entry_t *entry, double score, void *userdata)
{
    kc_hit(entry, score, userdata);
    return 1;
}

/**
 * Visit more recent learned records first without using sequence gaps.
 * @param lhs First record.
 * @param rhs Second record.
 * @return Comparator sign for descending learning order.
 */
static int kc_chronology(const void *lhs, const void *rhs)
{
    const kc_hit_t *a = lhs, *b = rhs;

    if (a->learned != b->learned) return a->learned > b->learned ? -1 : 1;
    return strcmp(a->id, b->id);
}

/**
 * Discount recency by weighted later activations, not by unrelated inserts.
 * @param search Candidate memories with semantic scores and learning order.
 * @param floor Minimum direct similarity for this search.
 * @return void
 */
static void kc_recency(kc_search_t *search, double floor)
{
    const kc_funes_config_t *config = &search->memory->config;
    double peak = floor, distance = 0, group_weight = 0;
    unsigned int order = 0;

    for (size_t i = 0; i < search->count; i++) {
        kc_hit_t *hit = &search->items[i];

        if (hit->score > peak) peak = hit->score;
    }
    if (search->count > 1)
        qsort(search->items, search->count, sizeof(*search->items), kc_chronology);
    for (size_t i = 0; i < search->count; i++) {
        kc_hit_t *hit = &search->items[i];

        if (hit->score < floor) continue;
        if (!hit->learned) continue;
        if (hit->learned != order) {
            distance += group_weight;
            group_weight = 0;
            order = hit->learned;
        }
        if (strcmp(hit->id, search->id) != 0)
            hit->rank += (double)config->recency / KC_BOOST_SCALE / (1.0 + distance);
        if (peak > floor) group_weight += (hit->score - floor) / (peak - floor);
    }
}

/**
 * Rank prior records by their interaction-specific score.
 * @param lhs First result.
 * @param rhs Second result.
 * @return Comparator sign for descending rank.
 */
static int kc_rank(const void *lhs, const void *rhs)
{
    const kc_hit_t *a = lhs, *b = rhs;

    if (a->rank != b->rank) return a->rank > b->rank ? -1 : 1;
    return strcmp(a->id, b->id);
}

/**
 * Order edges by reinforcement when the lookup budget is limited.
 * @param lhs First edge.
 * @param rhs Second edge.
 * @return Comparator sign for descending reinforcement.
 */
static int kc_edge_rank(const void *lhs, const void *rhs)
{
    const kc_edge_t *a = lhs, *b = rhs;

    if (a->weight != b->weight) return a->weight > b->weight ? -1 : 1;
    return strcmp(a->id, b->id);
}

/**
 * Add one hop from the best direct memory, using prior edge weights.
 * @param search Receives unique historical hits.
 * @param floor Minimum direct similarity for this interaction.
 * @return Funes status.
 */
static int kc_expand(kc_search_t *search, double floor)
{
    kc_node_t node;
    char origin[KC_ID_SIZE];

    kc_funes_t *memory = search->memory;
    int status;

    if (search->count == 0 || search->count >= memory->config.results) return 0;
    memcpy(origin, search->items[0].id, sizeof(origin));
    status = kc_node_read(memory, origin, &node, 1);
    if (status != 0) return status < 0 ? status : KC_FUNES_EFORMAT;
    if (node.count > 1) qsort(node.edges, node.count, sizeof(*node.edges), kc_edge_rank);
    for (size_t i = 0; i < node.count && i < memory->config.candidates &&
            search->count < memory->config.results; i++) {
        kc_edge_t *edge = &node.edges[i];
        size_t old = search->count;

        if (kc_embdex_db_get(search->memory->db, memory->collection,
                edge->id, kc_hit_one, search) != 0) {
            status = KC_FUNES_ESTORE;
            break;
        }
        if (search->status != 0) {
            status = search->status;
            break;
        }
        if (search->count != old) {
            kc_hit_t *hit = &search->items[old];

            memcpy(hit->via, origin, sizeof(hit->via));
            hit->rank = floor - 1.0 / (1.0 + (double)edge->weight);
        }
    }
    free(node.edges);
    return status;
}

/**
 * Release one memory handle.
 * @param memory Handle to close, or NULL.
 * @return void
 */
void kc_funes_close(kc_funes_t *memory)
{
    if (memory == NULL) return;
    kc_embdex_db_close(memory->db);
    free(memory->path);
    free(memory);
}

/**
 * Open one file as a memory using the local embedding space.
 * @param out Receives an owned handle.
 * @param path Local file.
 * @return Funes status.
 */
int kc_funes_open(kc_funes_t **out, const char *path)
{
    kc_funes_t *memory;
    size_t collections;
    int status = KC_FUNES_ESTORE;

    if (out == NULL) return KC_FUNES_EINVAL;
    *out = NULL;
    if (path == NULL || !*path) return KC_FUNES_EINVAL;
    memory = calloc(1, sizeof(*memory));
    if (memory == NULL) return KC_FUNES_ENOMEM;
    memory->path = malloc(strlen(path) + 1);
    if (memory->path == NULL) {
        status = KC_FUNES_ENOMEM;
        goto fail;
    }
    strcpy(memory->path, path);
    if (kc_embdex_db_open_file(&memory->db, path) != 0) goto fail;
    collections = kc_embdex_db_collection_count(memory->db);
    memory->collection = KC_MEMORIES;
    if (collections == 0) {
        FILE *existing = fopen(path, "rb");

        if (existing != NULL) {
            fclose(existing);
            status = KC_FUNES_EFORMAT;
            goto fail;
        }
        if (errno != ENOENT) goto fail;
    }
    if (collections != 0) {
        const char *name = kc_embdex_db_collection_name(memory->db, 0);

        if (collections != 1 || name == NULL ||
            (strcmp(name, KC_MEMORIES) != 0 &&
                strcmp(name, KC_LEGACY_MEMORIES) != 0)) {
            status = KC_FUNES_EFORMAT;
            goto fail;
        }
        if (strcmp(name, KC_LEGACY_MEMORIES) == 0)
            memory->collection = KC_LEGACY_MEMORIES;
    }
    status = kc_limits_read(memory);
    if (status != 0) goto fail;
    *out = memory;
    return KC_FUNES_OK;

fail:
    kc_funes_close(memory);
    return status;
}

/**
 * Verify the stored space before searching or writing.
 * @param memory Open memory.
 * @param dimension Actual embedding dimension.
 * @param create Whether an absent space is needed for a write.
 * @return Zero, one for absent space, or a negative error.
 */
static int kc_space(kc_funes_t *memory, size_t dimension, int create)
{
    const char *stored = NULL;
    size_t current = kc_embdex_db_dimension(memory->db, memory->collection);
    const char *space = "{\"model\":\"libemb-" KC_FUNES_EMB_REF "\"}";

    if (current == 0) {
        if (!create) return 1;
        if (kc_embdex_db_collection(memory->db, memory->collection,
                kc_emb_version(), dimension, KC_HNSW_METRIC_COSINE) != 0 ||
            kc_embdex_db_meta_set(memory->db, memory->collection, "space", space) != 0)
            return KC_FUNES_ESTORE;
        return KC_FUNES_OK;
    }
    if (current != dimension ||
        kc_embdex_db_metric(memory->db, memory->collection) != KC_HNSW_METRIC_COSINE ||
        kc_embdex_db_meta_get(memory->db, memory->collection, "space", &stored) != 0 ||
        stored == NULL || strcmp(stored, space) != 0)
        return KC_FUNES_ESPACE;
    return KC_FUNES_OK;
}

/**
 * Read settings for this file.
 * @param memory Open memory.
 * @param config Receives effective settings.
 * @return Funes status.
 */
int kc_funes_get_config(kc_funes_t *memory, kc_funes_config_t *config)
{
    if (memory == NULL || memory->invalid || config == NULL)
        return KC_FUNES_EINVAL;
    *config = memory->config;
    return 0;
}

/**
 * Save settings in the same file without learning any text.
 * @param memory Open memory.
 * @param config Settings to save.
 * @return Funes status.
 */
int kc_funes_set_config(kc_funes_t *memory, const kc_funes_config_t *config)
{
    char json[128];
    size_t dimension;
    int status;

    if (memory == NULL || memory->invalid || !kc_config_valid(config))
        return KC_FUNES_EINVAL;
    if (strcmp(kc_emb_version(), KC_FUNES_EMB_VERSION) != 0)
        return KC_FUNES_ESPACE;
    dimension = kc_emb_dimension();
    if (dimension == 0) return KC_FUNES_EEMBED;
    status = kc_space(memory, dimension, 1);
    if (status == 0) {
        snprintf(json, sizeof(json),
            "{\"candidates\":%u,\"results\":%u,\"recency\":%u,\"reinforcement\":%u}",
            config->candidates, config->results, config->recency,
            config->reinforcement);
        if (kc_embdex_db_meta_set(memory->db, memory->collection, "limits", json) != 0 ||
            kc_embdex_db_save(memory->db, memory->path) != 0)
            status = KC_FUNES_ESTORE;
    }
    if (status != 0) {
        memory->invalid = 1;
        return status;
    }
    memory->config = *config;
    return 0;
}

/**
 * Confirm the existing node's exact text before updating it.
 * @param entry Stored record reference.
 * @param score Unused search score.
 * @param userdata Pointer to the expected text; cleared on exact match.
 * @return Nonzero to stop after this reference.
 */
static int kc_exact(const kc_embdex_entry_t *entry, double score,
    void *userdata)
{
    const char **expected = userdata;

    (void)score;
    if (strcmp(*expected, entry->reference) == 0) *expected = NULL;
    return 1;
}

/**
 * Record an aggregate search trace without indexing its query text.
 * @param memory Open memory.
 * @param hit Whether the search returned any memory.
 * @return Funes status.
 */
static int kc_note_search(kc_funes_t *memory, int hit)
{
    const char *p = NULL;
    unsigned int searches = 0, misses = 0;
    char json[64];

    if (kc_embdex_db_meta_get(memory->db, memory->collection, "searches", &p) != 0)
        return KC_FUNES_ESTORE;
    if (p != NULL) {
        if (strncmp(p, "{\"n\":", 5) != 0) return KC_FUNES_EFORMAT;
        p += 5;
        if (!kc_count(&p, &searches) || strncmp(p, ",\"misses\":", 10) != 0)
            return KC_FUNES_EFORMAT;
        p += 10;
        if (!kc_count(&p, &misses) || misses > searches || strcmp(p, "}") != 0)
            return KC_FUNES_EFORMAT;
    }
    if (searches < UINT_MAX) searches++;
    if (!hit && misses < UINT_MAX) misses++;
    snprintf(json, sizeof(json), "{\"n\":%u,\"misses\":%u}", searches, misses);
    return kc_embdex_db_meta_set(memory->db, memory->collection, "searches", json) == 0 ?
        KC_FUNES_OK : KC_FUNES_ESTORE;
}

/**
 * Reserve a durable logical order only for a new memory.
 * @param memory Open memory.
 * @param learned Receives the next learning order.
 * @return Funes status.
 */
static int kc_learn_order(kc_funes_t *memory, unsigned int *learned)
{
    const char *p = NULL;
    unsigned int order = 0;
    char json[32];

    if (kc_embdex_db_meta_get(memory->db, memory->collection, "learn-order", &p) != 0)
        return KC_FUNES_ESTORE;
    if (p != NULL) {
        if (strncmp(p, "{\"n\":", 5) != 0) return KC_FUNES_EFORMAT;
        p += 5;
        if (!kc_count(&p, &order) || !order || strcmp(p, "}") != 0)
            return KC_FUNES_EFORMAT;
    }
    if (order == UINT_MAX) return KC_FUNES_ESTORE;
    *learned = order + 1;
    snprintf(json, sizeof(json), "{\"n\":%u}", *learned);
    return kc_embdex_db_meta_set(memory->db, memory->collection, "learn-order",
        json) == 0 ? KC_FUNES_OK : KC_FUNES_ESTORE;
}

/**
 * Reinforce a recalled memory and the link used to reach it.
 * @param search Current interaction.
 * @param hit Historical record to update.
 * @param current Node being learned.
 * @param learn Whether the interaction learns a memory.
 * @return Funes status.
 */
static int kc_update_hit(kc_search_t *search, const kc_hit_t *hit,
    kc_node_t *current, int learn)
{
    kc_funes_t *memory = search->memory;
    kc_node_t prior;
    int status;

    if (learn && strcmp(search->id, hit->id) == 0) return 0;
    status = kc_node_read(memory, hit->id, &prior, 1);
    if (status != 0) return status < 0 ? status : KC_FUNES_EFORMAT;
    if (prior.use < UINT_MAX) prior.use++;
    if (learn && hit->score >= KC_ASSOCIATION_FLOOR) {
        status = kc_link(current, hit->id);
        if (status == 0) status = kc_link(&prior, search->id);
    }
    if (status == 0 && *hit->via != 0) {
        if (learn && strcmp(hit->via, search->id) == 0) {
            status = kc_link(current, hit->id);
        } else {
            kc_node_t origin;

            status = kc_node_read(memory, hit->via, &origin, 1);
            if (status == 0) {
                status = kc_link(&origin, hit->id);
                if (status == 0) status = kc_node_write(memory, hit->via, &origin);
                free(origin.edges);
            } else if (status > 0) status = KC_FUNES_EFORMAT;
        }
    }
    if (status == 0) status = kc_node_write(memory, hit->id, &prior);
    free(prior.edges);
    return status;
}

/**
 * Produce a valid nonzero embedding in the pinned model space.
 * @param text Valid interaction text.
 * @param vector Receives owned vector, including on rejection.
 * @param dimension Receives the model dimension.
 * @return Funes status.
 */
static int kc_vector(const char *text, float **vector, size_t *dimension)
{
    int nonzero = 0;

    if (strcmp(kc_emb_version(), KC_FUNES_EMB_VERSION) != 0)
        return KC_FUNES_ESPACE;
    if (kc_emb_embed(text, vector, dimension) != 0 || *vector == NULL ||
        *dimension == 0 || *dimension != kc_emb_dimension())
        return KC_FUNES_EEMBED;
    for (size_t i = 0; i < *dimension; i++) {
        if (!isfinite((*vector)[i])) return KC_FUNES_EEMBED;
        if ((*vector)[i] != 0) nonzero = 1;
    }
    return nonzero ? 0 : KC_FUNES_EEMBED;
}

/**
 * Retrieve historical text and commit the interaction in one save.
 * @param memory Open memory.
 * @param text Query or observation.
 * @param learn Nonzero to learn text rather than only note a search.
 * @param visit Optional post-commit result visitor.
 * @param userdata Visitor state.
 * @return Funes status.
 */
static int kc_interact(kc_funes_t *memory, const char *text, int learn,
    kc_funes_visit_fn visit, void *userdata)
{
    char id[KC_ID_SIZE];
    kc_search_t search = {.memory = memory, .input = text, .id = id};
    kc_node_t current = {0};
    float *vector = NULL;
    double floor = learn ? KC_TEXT_FLOOR : KC_SEARCH_FLOOR;
    size_t dimension = 0, results = 0;
    int status, fresh;

    if (memory == NULL || memory->invalid || !kc_text_valid(text))
        return KC_FUNES_EINVAL;
    status = kc_vector(text, &vector, &dimension);
    if (status != 0) goto done;
    kc_id(text, id);
    status = kc_space(memory, dimension, 0);
    if (status < 0) goto done;
    if (status == 0 && kc_embdex_db_search(memory->db, memory->collection, vector,
            memory->config.candidates, floor, NULL, kc_hit, &search) != 0) {
        status = KC_FUNES_ESTORE;
        goto done;
    }
    if (search.status != 0) {
        status = search.status;
        goto done;
    }
    if (status == 0) {
        status = kc_node_read(memory, id, &current, learn);
        if (status < 0) goto done;
        if (status == 0) {
            const char *expected = text;

            if (kc_embdex_db_get(memory->db, memory->collection, id,
                    kc_exact, &expected) != 0 || expected != NULL) {
                status = KC_FUNES_EFORMAT;
                goto done;
            }
            if (kc_embdex_db_get(memory->db, memory->collection, id,
                    kc_hit_one, &search) != 0) {
                status = KC_FUNES_ESTORE;
                goto done;
            }
            if (search.status != 0) {
                status = search.status;
                goto done;
            }
        }
    }
    fresh = status == 1;
    if (search.count > 1)
        qsort(search.items, search.count, sizeof(*search.items), kc_rank);
    status = kc_expand(&search, floor);
    if (status != 0) goto done;
    if (!learn) kc_recency(&search, floor);
    if (search.count > 1)
        qsort(search.items, search.count, sizeof(*search.items), kc_rank);
    results = learn || search.count < memory->config.results ? search.count : memory->config.results;
    status = kc_space(memory, dimension, 1);
    if (status != 0) goto invalidate;
    if (learn && fresh) {
        status = kc_learn_order(memory, &current.learned);
        if (status != 0) goto invalidate;
        if (kc_embdex_db_set(memory->db, memory->collection, id, text, vector) != 0)
            goto write_failure;
    }
    if (learn && current.times < UINT_MAX) current.times++;
    for (size_t i = 0; i < results; i++) {
        status = kc_update_hit(&search, &search.items[i], &current, learn);
        if (status != 0) goto invalidate;
    }
    status = learn ? kc_node_write(memory, id, &current) :
        kc_note_search(memory, results != 0);
    if (status != 0) goto invalidate;
    if (kc_embdex_db_save(memory->db, memory->path) != 0) goto write_failure;
    if (!learn && visit != NULL)
        for (size_t i = 0; i < results; i++) visit(search.items[i].text, userdata);
    goto done;

write_failure:
    status = KC_FUNES_ESTORE;
invalidate:
    memory->invalid = 1;
done:
    for (size_t i = 0; i < search.count; i++) free(search.items[i].text);
    free(search.items);
    free(current.edges);
    kc_emb_free(vector);
    return status;
}

/**
 * Learn a text without returning any historical results.
 * @param memory Open memory.
 * @param text Original observation.
 * @return Funes status.
 */
int kc_funes_learn(kc_funes_t *memory, const char *text)
{
    return kc_interact(memory, text, 1, NULL, NULL);
}

/**
 * Recall memories without learning the query itself.
 * @param memory Open memory.
 * @param text Search query.
 * @param visit Optional result visitor.
 * @param userdata Visitor state.
 * @return Funes status.
 */
int kc_funes_search(kc_funes_t *memory, const char *text,
    kc_funes_visit_fn visit, void *userdata)
{
    return kc_interact(memory, text, 0, visit, userdata);
}

typedef struct {
    const char *expected;
    kc_funes_visit_fn visit;
    void *userdata;
    int status;
} kc_lookup_t;

typedef struct {
    kc_lookup_t lookup;
    kc_funes_t *memory;
    size_t skip;
    size_t remaining;
} kc_listing_t;

typedef struct {
    kc_funes_t *memory;
    const char *target;
    char (*ids)[KC_ID_SIZE];
    size_t count;
    size_t capacity;
    int status;
} kc_unlink_t;

/**
 * Verify a stored text and optionally deliver it without reinforcement.
 * @param entry Borrowed reference.
 * @param score Unused similarity score.
 * @param userdata Lookup state.
 * @return One to stop after this reference.
 */
static int kc_lookup_ref(const kc_embdex_entry_t *entry, double score,
    void *userdata)
{
    kc_lookup_t *lookup = userdata;
    char id[KC_ID_SIZE];

    (void)score;
    lookup->status = KC_FUNES_EFORMAT;
    if (!kc_text_valid(entry->reference)) return 1;
    kc_id(entry->reference, id);
    if (strcmp(id, entry->id) != 0 || (lookup->expected != NULL &&
            strcmp(entry->reference, lookup->expected) != 0)) return 1;
    lookup->status = 0;
    if (lookup->visit != NULL) lookup->visit(entry->reference, lookup->userdata);
    return 1;
}

/**
 * Read one validated reference by key.
 * @param memory Open memory.
 * @param id Record key.
 * @param lookup Lookup and result state.
 * @return Funes status.
 */
static int kc_lookup(kc_funes_t *memory, const char *id, kc_lookup_t *lookup)
{
    lookup->status = KC_FUNES_NOT_FOUND;
    if (kc_embdex_db_get(memory->db, memory->collection, id,
            kc_lookup_ref, lookup) != 0) return KC_FUNES_ESTORE;
    return lookup->status;
}

/**
 * Read an exact record without treating it as a recall event.
 * @param memory Open memory.
 * @param text Complete stored text.
 * @param visit Optional result visitor.
 * @param userdata Visitor state.
 * @return Funes status.
 */
int kc_funes_get(kc_funes_t *memory, const char *text,
    kc_funes_visit_fn visit, void *userdata)
{
    kc_lookup_t lookup = {.expected = text, .visit = visit, .userdata = userdata};
    kc_node_t node;
    char id[KC_ID_SIZE];
    int status;

    if (memory == NULL || memory->invalid || !kc_text_valid(text))
        return KC_FUNES_EINVAL;
    status = kc_space(memory, kc_emb_dimension(), 0);
    if (status != 0) return status;
    kc_id(text, id);
    status = kc_node_read(memory, id, &node, 0);
    if (status != 0) return status;
    return kc_lookup(memory, id, &lookup);
}

/**
 * List references only; collection settings are not memories.
 * @param record Borrowed record.
 * @param userdata Listing state.
 * @return Nonzero to stop enumeration.
 */
static int kc_list_record(const kc_embdex_record_t *record, void *userdata)
{
    kc_listing_t *list = userdata;
    kc_node_t node;

    if (record->references == 0) return 0;
    if (list->skip != 0) {
        list->skip--;
        return 0;
    }
    list->lookup.status = KC_FUNES_EFORMAT;
    if (record->references != 1 ||
        kc_node_read(list->memory, record->id, &node, 0) != 0) return 1;
    list->lookup.status = kc_lookup(list->memory, record->id, &list->lookup);
    return list->lookup.status != 0 || --list->remaining == 0;
}

/**
 * Visit a page without creating a search event.
 * @param memory Open memory.
 * @param offset Number of memories to skip.
 * @param limit Maximum memories to visit.
 * @param visit Result visitor.
 * @param userdata Visitor state.
 * @return Funes status.
 */
int kc_funes_list(kc_funes_t *memory, size_t offset, size_t limit,
    kc_funes_visit_fn visit, void *userdata)
{
    kc_listing_t list = {{.visit = visit, .userdata = userdata},
        memory, offset, limit};
    size_t total;
    int status;

    if (memory == NULL || memory->invalid || visit == NULL || limit == 0)
        return KC_FUNES_EINVAL;
    status = kc_space(memory, kc_emb_dimension(), 0);
    if (status != 0) return status > 0 ? 0 : status;
    if (kc_embdex_db_records(memory->db, memory->collection, NULL, 0, SIZE_MAX,
            kc_list_record, &list, &total) != 0) return KC_FUNES_ESTORE;
    return list.lookup.status;
}

/**
 * Collect only owners of links that would point at the removed record.
 * @param record Borrowed record.
 * @param userdata Unlinking state.
 * @return Nonzero on failure.
 */
static int kc_unlink_record(const kc_embdex_record_t *record, void *userdata)
{
    kc_unlink_t *unlink = userdata;
    kc_node_t node;
    int found = 0;

    if (record->references == 0 || strcmp(unlink->target, record->id) == 0)
        return 0;
    if (strlen(record->id) != KC_ID_SIZE - 1 || record->references != 1) {
        unlink->status = KC_FUNES_EFORMAT;
        return 1;
    }
    unlink->status = kc_node_read(unlink->memory, record->id, &node, 1);
    if (unlink->status != 0) return 1;
    for (size_t i = 0; i < node.count; i++)
        if (strcmp(node.edges[i].id, unlink->target) == 0) found = 1;
    free(node.edges);
    if (!found) return 0;
    if (unlink->count == unlink->capacity) {
        void *ids = kc_grow(unlink->ids, &unlink->capacity, sizeof(*unlink->ids));

        if (ids == NULL) {
            unlink->status = KC_FUNES_ENOMEM;
            return 1;
        }
        unlink->ids = ids;
    }
    memcpy(unlink->ids[unlink->count++], record->id, KC_ID_SIZE);
    return 0;
}

/**
 * Remove references to one key before the resulting graph is committed.
 * @param memory Open memory.
 * @param id Record key to remove.
 * @return Funes status.
 */
static int kc_unlink(kc_funes_t *memory, const char *id)
{
    kc_unlink_t unlink = {.memory = memory, .target = id};
    size_t total;
    int status;

    status = kc_embdex_db_records(memory->db, memory->collection, NULL, 0, SIZE_MAX,
        kc_unlink_record, &unlink, &total) == 0 ?
        unlink.status : KC_FUNES_ESTORE;
    for (size_t i = 0; i < unlink.count && status == 0; i++) {
        kc_node_t node;
        size_t kept = 0;

        status = kc_node_read(memory, unlink.ids[i], &node, 1);
        if (status != 0) break;
        for (size_t j = 0; j < node.count; j++)
            if (strcmp(node.edges[j].id, id) != 0) node.edges[kept++] = node.edges[j];
        node.count = kept;
        status = kc_node_write(memory, unlink.ids[i], &node);
        free(node.edges);
    }
    free(unlink.ids);
    return status > 0 ? KC_FUNES_EFORMAT : status;
}

/**
 * Attach a corrected memory to matching neighbors without reinforcing them.
 * @param memory Open memory.
 * @param text Replacement text.
 * @param id Replacement key.
 * @param vector Replacement embedding.
 * @param node Preserved memory counters and rebuilt links.
 * @return Funes status.
 */
static int kc_reconnect(kc_funes_t *memory, const char *text,
    const char *id, const float *vector, kc_node_t *node)
{
    kc_search_t search = {.memory = memory, .input = text, .id = id};
    int status;

    status = kc_embdex_db_search(memory->db, memory->collection, vector,
        memory->config.candidates, KC_ASSOCIATION_FLOOR, NULL,
        kc_hit, &search) == 0 ? search.status : KC_FUNES_ESTORE;
    for (size_t i = 0; i < search.count && status == 0; i++) {
        kc_node_t other;
        const char *key = search.items[i].id;

        status = kc_node_read(memory, key, &other, 1);
        if (status != 0) break;
        status = kc_link(node, key);
        if (status == 0) status = kc_link(&other, id);
        if (status == 0) status = kc_node_write(memory, key, &other);
        free(other.edges);
    }
    for (size_t i = 0; i < search.count; i++) free(search.items[i].text);
    free(search.items);
    return status > 0 ? KC_FUNES_EFORMAT : status;
}

/**
 * Remove or revise one exact record in a single durable save.
 * @param memory Open memory.
 * @param text Complete original text.
 * @param replacement Replacement text, or NULL for removal.
 * @return Funes status.
 */
static int kc_edit(kc_funes_t *memory, const char *text,
    const char *replacement)
{
    kc_node_t current;
    char id[KC_ID_SIZE], next[KC_ID_SIZE];
    float *vector = NULL;
    size_t dimension = 0;
    int status;

    if (replacement != NULL && !kc_text_valid(replacement))
        return KC_FUNES_EINVAL;
    status = kc_funes_get(memory, text, NULL, NULL);
    if (status != 0) return status;
    kc_id(text, id);
    status = kc_node_read(memory, id, &current, 0);
    if (status != 0) return status < 0 ? status : KC_FUNES_EFORMAT;
    if (replacement != NULL) {
        if (strcmp(text, replacement) == 0) return 0;
        kc_id(replacement, next);
        status = kc_funes_get(memory, replacement, NULL, NULL);
        if (status != KC_FUNES_NOT_FOUND)
            return status == 0 ? KC_FUNES_EXISTS : status;
        status = kc_vector(replacement, &vector, &dimension);
        if (status != 0) goto done;
    }
    status = kc_unlink(memory, id);
    if (status == 0 && kc_embdex_db_del(memory->db, memory->collection, id) != 0)
        status = KC_FUNES_ESTORE;
    if (status == 0 && replacement != NULL) {
        status = kc_reconnect(memory, replacement, next, vector, &current);
        if (status == 0 && kc_embdex_db_set(memory->db, memory->collection, next,
                replacement, vector) != 0) status = KC_FUNES_ESTORE;
        if (status == 0) status = kc_node_write(memory, next, &current);
    }
    if (status == 0 && kc_embdex_db_save(memory->db, memory->path) != 0)
        status = KC_FUNES_ESTORE;
    if (status != 0) memory->invalid = 1;
    free(current.edges);
done:
    kc_emb_free(vector);
    return status;
}

/**
 * Revise one memory without replacing an unrelated exact duplicate.
 * @param memory Open memory.
 * @param text Complete original text.
 * @param replacement Nonempty UTF-8 replacement.
 * @return Funes status.
 */
int kc_funes_revise(kc_funes_t *memory, const char *text,
    const char *replacement)
{
    if (replacement == NULL) return KC_FUNES_EINVAL;
    return kc_edit(memory, text, replacement);
}

/**
 * Forget one exact memory without touching another store.
 * @param memory Open memory.
 * @param text Complete original text.
 * @return Funes status.
 */
int kc_funes_forget(kc_funes_t *memory, const char *text)
{
    return kc_edit(memory, text, NULL);
}
