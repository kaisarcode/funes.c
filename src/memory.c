/**
 * memory.c - Funes.
 * Summary: Retrieve and reinforce memories in one portable file.
 *
 * Author: KaisarCode
 * Website: https://kaisarcode.com
 * License: https://www.gnu.org/licenses/lgpl-3.0.html
 */

#include "surface.h"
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
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifdef _WIN32
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

#define KC_MEMORIES "funes/memory"
#define KC_ID_SIZE 17
#define KC_DEFAULT_RESULTS 6
#define KC_DEFAULT_CANDIDATES 12
#define KC_TEXT_FLOOR 0.675
#define KC_SEARCH_FLOOR 0.665
#define KC_ASSOCIATION_FLOOR 0.78
#define KC_DEFAULT_RECENCY 50
#define KC_DEFAULT_REINFORCEMENT 15
#define KC_BOOST_SCALE 1000
#define KC_ACTIVATION_DECAY 0.85
#define KC_CONTEXT_MARGIN 0.025
#define KC_EPISODE_BUDGET 12
#define KC_SPACE_V1 "{\"model\":\"libemb-" KC_FUNES_EMB_REF "\"}"
#define KC_SPACE_V2 "{\"model\":\"libemb-" KC_FUNES_EMB_REF "\",\"schema\":2}"

struct kc_funes {
    kc_embdex_db_t *db;
    char *path;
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
    unsigned int observed;
    size_t count;
    size_t capacity;
    kc_edge_t *edges;
} kc_node_t;

typedef struct {
    char id[KC_ID_SIZE];
    char via[KC_ID_SIZE];
    char root[KC_ID_SIZE];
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

typedef struct {
    char id[KC_ID_SIZE];
    char root[KC_ID_SIZE];
    char via[KC_ID_SIZE];
    double score;
} kc_activation_t;

typedef struct {
    kc_activation_t *items;
    size_t count;
    size_t capacity;
    size_t limit;
} kc_frontier_t;

typedef struct {
    char from[KC_ID_SIZE];
    char to[KC_ID_SIZE];
} kc_change_t;

typedef struct {
    kc_change_t *items;
    size_t count;
    size_t capacity;
} kc_changes_t;

typedef struct {
    float *data;
    size_t dimension;
    int status;
} kc_coordinates_t;

typedef struct {
#ifdef _WIN32
    HANDLE handle;
#else
    int fd;
#endif
} kc_lock_t;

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
    if (kc_embdex_db_dimension(memory->db, KC_MEMORIES) == 0) return 0;
    if (kc_embdex_db_meta_get(memory->db, KC_MEMORIES, "limits", &p) != 0)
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
    if (kc_embdex_db_meta_get(memory->db, KC_MEMORIES, id, &p) != 0)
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
    if (strncmp(p, ",\"learned\":", 11) != 0) goto malformed;
    p += 11;
    if (!kc_count(&p, &node->learned) || !node->learned) goto malformed;
    if (strncmp(p, ",\"observed\":", 12) == 0) {
        p += 12;
        if (!kc_count(&p, &node->observed) || node->observed < node->learned)
            goto malformed;
    }
    if (strcmp(p, "}") == 0) return 0;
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

    if (node->count > (SIZE_MAX - 128) / width) return KC_FUNES_ENOMEM;
    capacity = 128 + node->count * width;
    json = malloc(capacity);
    if (json == NULL) return KC_FUNES_ENOMEM;
    size = (size_t)snprintf(json, capacity, "{\"n\":%u,\"use\":%u,\"links\":\"",
        node->times, node->use);
    for (size_t i = 0; i < node->count; i++)
        size += (size_t)snprintf(json + size, capacity - size,
            "%s%s:%u", i == 0 ? "" : ",", node->edges[i].id,
            node->edges[i].weight);
    size += (size_t)snprintf(json + size, capacity - size,
        "\",\"learned\":%u", node->learned);
    if (node->observed != 0)
        size += (size_t)snprintf(json + size, capacity - size,
            ",\"observed\":%u", node->observed);
    snprintf(json + size, capacity - size, "}");
    status = kc_embdex_db_meta_set(memory->db, KC_MEMORIES, id, json) == 0 ?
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
    hit->learned = node.observed ? node.observed : node.learned;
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
static int kc_expand_learn(kc_search_t *search, double floor)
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

        if (kc_embdex_db_get(search->memory->db, KC_MEMORIES,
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
 * Compare activation by strength and stable path identity.
 * @param a First candidate.
 * @param b Second candidate.
 * @return Nonzero when a is preferred.
 */
static int kc_activation_better(const kc_activation_t *a, const kc_activation_t *b)
{
    int cmp;

    if (a->score != b->score) return a->score > b->score;
    cmp = strcmp(a->id, b->id);
    if (cmp != 0) return cmp < 0;
    cmp = strcmp(a->root, b->root);
    if (cmp != 0) return cmp < 0;
    return strcmp(a->via, b->via) < 0;
}

/**
 * Retain the strongest path per target within a bounded frontier.
 * @param frontier Owned candidate buffer.
 * @param item Incoming activation.
 * @return Funes status.
 */
static int kc_frontier_add(kc_frontier_t *frontier, const kc_activation_t *item)
{
    size_t weakest = 0;

    for (size_t i = 0; i < frontier->count; i++) {
        kc_activation_t *prior = &frontier->items[i];

        if (strcmp(prior->id, item->id) == 0) {
            if (kc_activation_better(item, prior)) *prior = *item;
            return 0;
        }
        if (kc_activation_better(&frontier->items[weakest], prior)) weakest = i;
    }
    if (frontier->count == frontier->limit) {
        if (frontier->count && kc_activation_better(item, &frontier->items[weakest]))
            frontier->items[weakest] = *item;
        return 0;
    }
    if (frontier->count == frontier->capacity) {
        kc_activation_t *items = kc_grow(frontier->items, &frontier->capacity,
            sizeof(*items));

        if (items == NULL) return KC_FUNES_ENOMEM;
        frontier->items = items;
    }
    frontier->items[frontier->count++] = *item;
    return 0;
}

/**
 * Determine whether a node is already a direct result.
 * @param search Direct hit collection.
 * @param id Destination key.
 * @return Nonzero for direct candidates.
 */
static int kc_direct(const kc_search_t *search, const char *id)
{
    for (size_t i = 0; i < search->count; i++)
        if (strcmp(search->items[i].id, id) == 0) return 1;
    return 0;
}

/**
 * Expand one activation across a bounded set of edges.
 * @param search Current direct candidates.
 * @param origin Activated node and path.
 * @param frontier Destination candidate set.
 * @param floor Minimum propagated activation.
 * @param indirect_only Exclude direct results at the final level.
 * @return Funes status.
 */
static int kc_propagate(const kc_search_t *search, const kc_activation_t *origin,
    kc_frontier_t *frontier, double floor, int indirect_only)
{
    kc_node_t node;
    int status = kc_node_read(search->memory, origin->id, &node, 1);

    if (status != 0) return status < 0 ? status : KC_FUNES_EFORMAT;
    if (node.count > 1) qsort(node.edges, node.count, sizeof(*node.edges), kc_edge_rank);
    for (size_t i = 0; i < node.count && i < search->memory->config.candidates; i++) {
        const kc_edge_t *edge = &node.edges[i];
        kc_activation_t item = {0};
        double weight = edge->weight;

        if (strcmp(edge->id, origin->id) == 0 ||
            strcmp(edge->id, origin->root) == 0 ||
            (indirect_only && kc_direct(search, edge->id))) continue;
        item.score = origin->score * KC_ACTIVATION_DECAY *
            (0.5 + 0.5 * weight / (1.0 + weight));
        if (item.score < floor) continue;
        memcpy(item.id, edge->id, KC_ID_SIZE);
        memcpy(item.root, origin->root, KC_ID_SIZE);
        memcpy(item.via, origin->id, KC_ID_SIZE);
        status = kc_frontier_add(frontier, &item);
        if (status != 0) break;
    }
    free(node.edges);
    return status;
}

/**
 * Find indirect candidates from all direct seeds and at most two edges.
 * @param search Direct hits extended by the strongest indirect candidates.
 * @param floor Direct similarity floor.
 * @return Funes status.
 */
static int kc_expand_search(kc_search_t *search, double floor)
{
    kc_frontier_t first = {.limit = search->memory->config.candidates};
    kc_frontier_t final = {.limit = first.limit};
    int status = 0;

    for (size_t i = 0; i < search->count && status == 0; i++) {
        kc_hit_t *hit = &search->items[i];
        kc_activation_t seed = {0};

        memcpy(seed.id, hit->id, KC_ID_SIZE);
        memcpy(seed.root, hit->id, KC_ID_SIZE);
        seed.score = strcmp(hit->id, search->id) == 0 ? 1.0 :
            fmin(1.0, fmax(0.0, hit->score));
        status = kc_propagate(search, &seed, &first, floor / 2.0, 0);
    }
    for (size_t i = 0; i < first.count && status == 0; i++) {
        kc_activation_t *item = &first.items[i];

        if (!kc_direct(search, item->id)) status = kc_frontier_add(&final, item);
        if (status == 0) status = kc_propagate(search, item, &final, floor / 2.0, 1);
    }
    for (size_t i = 0; i < final.count && status == 0; i++) {
        kc_activation_t *item = &final.items[i];
        size_t old = search->count;

        if (kc_embdex_db_get(search->memory->db, KC_MEMORIES, item->id,
                kc_hit_one, search) != 0) status = KC_FUNES_ESTORE;
        else if (search->status != 0) status = search->status;
        else if (search->count == old) status = KC_FUNES_EFORMAT;
        else {
            kc_hit_t *hit = &search->items[old];

            hit->rank = item->score;
            memcpy(hit->via, item->via, KC_ID_SIZE);
            if (strcmp(item->root, item->via) != 0)
                memcpy(hit->root, item->root, KC_ID_SIZE);
        }
    }
    free(first.items);
    free(final.items);
    return status;
}

/**
 * Collect a unique directed edge update for the current interaction.
 * @param changes Pending changes.
 * @param from Origin ID.
 * @param to Destination ID.
 * @return Funes status.
 */
static int kc_change_add(kc_changes_t *changes, const char *from, const char *to)
{
    for (size_t i = 0; i < changes->count; i++)
        if (strcmp(changes->items[i].from, from) == 0 &&
            strcmp(changes->items[i].to, to) == 0) return 0;
    if (changes->count == changes->capacity) {
        kc_change_t *items = kc_grow(changes->items, &changes->capacity, sizeof(*items));

        if (items == NULL) return KC_FUNES_ENOMEM;
        changes->items = items;
    }
    memcpy(changes->items[changes->count].from, from, KC_ID_SIZE);
    memcpy(changes->items[changes->count].to, to, KC_ID_SIZE);
    changes->count++;
    return 0;
}

/**
 * Copy a borrowed stored embedding for pairwise comparison.
 * @param entry Stored record.
 * @param score Unused backend score.
 * @param userdata Coordinates to populate.
 * @return One to stop the lookup.
 */
static int kc_coordinates(const kc_embdex_entry_t *entry, double score, void *userdata)
{
    kc_coordinates_t *coords = userdata;

    (void)score;
    if (entry->vector == NULL || entry->dimension == 0 ||
        entry->dimension > SIZE_MAX / sizeof(float)) {
        coords->status = KC_FUNES_EFORMAT;
        return 1;
    }
    coords->data = malloc(entry->dimension * sizeof(float));
    if (coords->data == NULL) coords->status = KC_FUNES_ENOMEM;
    else {
        coords->dimension = entry->dimension;
        memcpy(coords->data, entry->vector, entry->dimension * sizeof(float));
    }
    return 1;
}

/**
 * Compare two stored embeddings without embedding their text again.
 * @param a First vector.
 * @param b Second vector.
 * @return Cosine similarity, or minus one for invalid coordinates.
 */
static double kc_similarity(const kc_coordinates_t *a, const kc_coordinates_t *b)
{
    double dot = 0.0, aa = 0.0, bb = 0.0;

    if (a->dimension != b->dimension) return -1.0;
    for (size_t i = 0; i < a->dimension; i++) {
        double x = a->data[i], y = b->data[i];

        dot += x * y;
        aa += x * x;
        bb += y * y;
    }
    if (aa <= 0.0 || bb <= 0.0) return -1.0;
    return dot / (sqrt(aa) * sqrt(bb));
}

/**
 * Freeze path reinforcement and credible shared-cue associations.
 * @param search Ranked candidates before state changes.
 * @param results Number of returned records.
 * @param changes Receives unique directed updates.
 * @return Funes status.
 */
static int kc_search_changes(const kc_search_t *search, size_t results, kc_changes_t *changes)
{
    double peak = KC_SEARCH_FLOOR, cutoff;
    kc_coordinates_t *vectors;
    int status = 0;

    if (results == 0) return 0;
    if (results > SIZE_MAX / sizeof(*vectors)) return KC_FUNES_ENOMEM;
    vectors = calloc(results, sizeof(*vectors));
    if (vectors == NULL) return KC_FUNES_ENOMEM;
    for (size_t i = 0; i < search->count; i++) {
        const kc_hit_t *hit = &search->items[i];
        double score = strcmp(hit->id, search->id) == 0 ? 1.0 : hit->score;

        if (*hit->via == 0 && score > peak) peak = score;
    }
    cutoff = KC_SEARCH_FLOOR + fmax(KC_CONTEXT_MARGIN, (peak - KC_SEARCH_FLOOR) / 3.0);
    for (size_t i = 0; i < results && status == 0; i++) {
        const kc_hit_t *hit = &search->items[i];
        double score = strcmp(hit->id, search->id) == 0 ? 1.0 : hit->score;

        if (*hit->via != 0) {
            status = kc_change_add(changes, hit->via, hit->id);
            if (status == 0 && *hit->root != 0)
                status = kc_change_add(changes, hit->root, hit->via);
        } else if (score >= cutoff) {
            if (kc_embdex_db_get(search->memory->db, KC_MEMORIES, hit->id,
                    kc_coordinates, &vectors[i]) != 0) status = KC_FUNES_ESTORE;
            else if (vectors[i].status != 0) status = vectors[i].status;
            else if (vectors[i].data == NULL) status = KC_FUNES_EFORMAT;
        }
    }
    for (size_t i = 0; i < results && status == 0; i++) {
        if (vectors[i].data == NULL) continue;
        for (size_t j = i + 1; j < results && status == 0; j++) {
            if (vectors[j].data == NULL ||
                !(kc_similarity(&vectors[i], &vectors[j]) >= KC_TEXT_FLOOR)) continue;
            status = kc_change_add(changes, search->items[i].id, search->items[j].id);
            if (status == 0)
                status = kc_change_add(changes, search->items[j].id, search->items[i].id);
        }
    }
    for (size_t i = 0; i < results; i++) free(vectors[i].data);
    free(vectors);
    return status;
}

/**
 * Apply each frozen directed change once, preserving current node counters.
 * @param memory Open memory.
 * @param changes Pending edge updates.
 * @return Funes status.
 */
static int kc_apply_changes(kc_funes_t *memory, const kc_changes_t *changes)
{
    for (size_t i = 0; i < changes->count; i++) {
        const kc_change_t *change = &changes->items[i];
        kc_node_t node;
        int status = kc_node_read(memory, change->from, &node, 1);

        if (status != 0) return status < 0 ? status : KC_FUNES_EFORMAT;
        status = kc_link(&node, change->to);
        if (status == 0) status = kc_node_write(memory, change->from, &node);
        free(node.edges);
        if (status != 0) return status;
    }
    return 0;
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
 * Acquire a stable per-path OS lock before reading a native database.
 * The lock file is never removed: snapshot compaction may replace the database,
 * and removing a lock file could separate waiters onto different inodes.
 * @param path Database filename.
 * @param lock Receives the owned lock on success.
 * @param absent Receives nonzero if a parent directory is missing.
 * @return Funes status.
 */
static int kc_lock_acquire(const char *path, kc_lock_t *lock, int *absent)
{
    *absent = 0;
#ifdef __EMSCRIPTEN__
    (void)path;
    lock->fd = -1;
    return 0;
#else
    size_t length = strlen(path);
    char *name;
    int status = KC_FUNES_ESTORE;

    if (length > SIZE_MAX - sizeof(".lock")) return KC_FUNES_ENOMEM;
    name = malloc(length + sizeof(".lock"));
    if (name == NULL) return KC_FUNES_ENOMEM;
    memcpy(name, path, length);
    memcpy(name + length, ".lock", sizeof(".lock"));
#ifdef _WIN32
    OVERLAPPED offset = {0};

    lock->handle = CreateFileA(name, GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (lock->handle == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();

        *absent = error == ERROR_PATH_NOT_FOUND || error == ERROR_FILE_NOT_FOUND;
    } else if (LockFileEx(lock->handle, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &offset)) {
        status = 0;
    } else CloseHandle(lock->handle);
#else
    int flags = O_RDWR | O_CREAT;

#ifdef O_CLOEXEC
    flags |= O_CLOEXEC;
#endif
    lock->fd = open(name, flags, 0600);
    if (lock->fd < 0) *absent = errno == ENOENT;
    else {
        int result;

#ifndef O_CLOEXEC
        if (fcntl(lock->fd, F_SETFD, FD_CLOEXEC) < 0) {
            close(lock->fd);
            free(name);
            return KC_FUNES_ESTORE;
        }
#endif
        do {
            result = flock(lock->fd, LOCK_EX);
        } while (result < 0 && errno == EINTR);
        if (result == 0) status = 0;
        else close(lock->fd);
    }
#endif
    free(name);
    return status;
#endif
}

/**
 * Release an acquired lock without removing the stable lock file.
 * @param lock Owned operation lock.
 * @return void
 */
static void kc_lock_release(kc_lock_t *lock)
{
#ifdef __EMSCRIPTEN__
    (void)lock;
#elif defined(_WIN32)
    OVERLAPPED offset = {0};

    UnlockFileEx(lock->handle, 0, 1, 0, &offset);
    CloseHandle(lock->handle);
#else
    close(lock->fd);
#endif
}

/**
 * Reload the current committed database and settings under the operation lock.
 * @param memory Existing handle.
 * @return Funes status.
 */
static int kc_load(kc_funes_t *memory)
{
    kc_funes_t next = {.path = memory->path};
    size_t collections;
    int status = KC_FUNES_ESTORE;

    if (kc_embdex_db_open_file(&next.db, next.path) != 0) goto done;
    collections = kc_embdex_db_collection_count(next.db);
    if (collections == 0) {
        FILE *existing = fopen(next.path, "rb");

        if (existing != NULL) {
            fclose(existing);
            status = KC_FUNES_EFORMAT;
            goto done;
        }
        if (errno != ENOENT) goto done;
    } else {
        const char *name = kc_embdex_db_collection_name(next.db, 0);

        if (collections != 1 || name == NULL || strcmp(name, KC_MEMORIES) != 0) {
            status = KC_FUNES_EFORMAT;
            goto done;
        }
    }
    status = kc_limits_read(&next);
    if (status == 0) {
        kc_embdex_db_close(memory->db);
        memory->db = next.db;
        memory->config = next.config;
        next.db = NULL;
    }
done:
    kc_embdex_db_close(next.db);
    return status;
}

/**
 * Serialize the complete read-modify-save operation, even on old handles.
 * @param memory Existing handle.
 * @param lock Receives an operation lock on success.
 * @return Funes status.
 */
static int kc_begin(kc_funes_t *memory, kc_lock_t *lock)
{
    int absent, status;

    if (memory == NULL || memory->invalid) return KC_FUNES_EINVAL;
    status = kc_lock_acquire(memory->path, lock, &absent);
    if (status == 0) {
        status = kc_load(memory);
        if (status != 0) kc_lock_release(lock);
    }
    if (status != 0) memory->invalid = 1;
    return status;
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
    kc_lock_t lock;
    int absent, status;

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
    status = kc_lock_acquire(path, &lock, &absent);
    if (status == 0) {
        status = kc_load(memory);
        kc_lock_release(&lock);
    } else if (absent) {
        status = kc_load(memory);
    }
    if (status != 0) goto fail;
    *out = memory;
    return 0;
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
    size_t current = kc_embdex_db_dimension(memory->db, KC_MEMORIES);
    const char *space = KC_SPACE_V1;

    if (current == 0) {
        if (!create) return 1;
        if (kc_embdex_db_collection(memory->db, KC_MEMORIES,
                kc_emb_version(), dimension, KC_HNSW_METRIC_COSINE) != 0 ||
            kc_embdex_db_meta_set(memory->db, KC_MEMORIES, "space", space) != 0)
            return KC_FUNES_ESTORE;
        return KC_FUNES_OK;
    }
    if (current != dimension ||
        kc_embdex_db_metric(memory->db, KC_MEMORIES) != KC_HNSW_METRIC_COSINE ||
        kc_embdex_db_meta_get(memory->db, KC_MEMORIES, "space", &stored) != 0 ||
        stored == NULL || (strcmp(stored, KC_SPACE_V1) != 0 &&
        strcmp(stored, KC_SPACE_V2) != 0))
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
    kc_lock_t lock;
    int status;

    if (config == NULL) return KC_FUNES_EINVAL;
    status = kc_begin(memory, &lock);
    if (status == 0) {
        *config = memory->config;
        kc_lock_release(&lock);
    }
    return status;
}

/**
 * Save settings in the same file without learning any text.
 * @param memory Open memory.
 * @param config Settings to save.
 * @return Funes status.
 */
static int kc_set_config(kc_funes_t *memory, const kc_funes_config_t *config)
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
        if (kc_embdex_db_meta_set(memory->db, KC_MEMORIES, "limits", json) != 0 ||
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
 * Replace all settings as one serialized operation.
 * @param memory Open memory.
 * @param config Complete desired settings.
 * @return Funes status.
 */
int kc_funes_set_config(kc_funes_t *memory, const kc_funes_config_t *config)
{
    kc_lock_t lock;
    int status;

    if (!kc_config_valid(config)) return KC_FUNES_EINVAL;
    status = kc_begin(memory, &lock);
    if (status == 0) {
        status = kc_set_config(memory, config);
        kc_lock_release(&lock);
    }
    return status;
}

/**
 * Apply only CLI-specified fields to the latest settings atomically.
 * @param memory Open memory.
 * @param config Requested field values.
 * @param mask Bit mask in candidates, results, recency, reinforcement order.
 * @return Funes status.
 */
int kc_funes_patch_config(kc_funes_t *memory, const kc_funes_config_t *config,
    unsigned int mask)
{
    kc_lock_t lock;
    kc_funes_config_t updated;
    int status;

    if (config == NULL || mask == 0 || (mask & ~15U) != 0) return KC_FUNES_EINVAL;
    status = kc_begin(memory, &lock);
    if (status == 0) {
        updated = memory->config;
        if (mask & 1U) updated.candidates = config->candidates;
        if (mask & 2U) updated.results = config->results;
        if (mask & 4U) updated.recency = config->recency;
        if (mask & 8U) updated.reinforcement = config->reinforcement;
        status = kc_set_config(memory, &updated);
        kc_lock_release(&lock);
    }
    return status;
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

    if (kc_embdex_db_meta_get(memory->db, KC_MEMORIES, "searches", &p) != 0)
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
    return kc_embdex_db_meta_set(memory->db, KC_MEMORIES, "searches", json) == 0 ?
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

    if (kc_embdex_db_meta_get(memory->db, KC_MEMORIES, "learn-order", &p) != 0)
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
    return kc_embdex_db_meta_set(memory->db, KC_MEMORIES, "learn-order",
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
    if (learn && status == 0 && *hit->via != 0) {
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
    kc_changes_t changes = {0};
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
    if (status == 0 && kc_embdex_db_search(memory->db, KC_MEMORIES, vector,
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

            if (kc_embdex_db_get(memory->db, KC_MEMORIES, id,
                    kc_exact, &expected) != 0 || expected != NULL) {
                status = KC_FUNES_EFORMAT;
                goto done;
            }
            if (kc_embdex_db_get(memory->db, KC_MEMORIES, id,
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
    if (learn) status = kc_expand_learn(&search, floor);
    else {
        kc_recency(&search, floor);
        status = kc_expand_search(&search, floor);
    }
    if (status != 0) goto done;
    if (search.count > 1)
        qsort(search.items, search.count, sizeof(*search.items), kc_rank);
    results = learn || search.count < memory->config.results ? search.count : memory->config.results;
    if (!learn) {
        status = kc_search_changes(&search, results, &changes);
        if (status != 0) goto done;
    }
    status = kc_space(memory, dimension, 1);
    if (status != 0) goto invalidate;
    if (learn && fresh) {
        status = kc_learn_order(memory, &current.learned);
        if (status != 0) goto invalidate;
        if (kc_embdex_db_set(memory->db, KC_MEMORIES, id, text, vector) != 0)
            goto write_failure;
    }
    if (learn && current.times < UINT_MAX) current.times++;
    for (size_t i = 0; i < results; i++) {
        status = kc_update_hit(&search, &search.items[i], &current, learn);
        if (status != 0) goto invalidate;
    }
    if (!learn) {
        status = kc_apply_changes(memory, &changes);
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
    free(changes.items);
    kc_emb_free(vector);
    return status;
}

/**
 * Permit legacy cognitive operations only on unmigrated memory files.
 * @param memory Open memory.
 * @return Funes status.
 */
static int kc_legacy(kc_funes_t *memory)
{
    const char *space = NULL;

    if (kc_embdex_db_dimension(memory->db, KC_MEMORIES) == 0) return 0;
    if (kc_embdex_db_meta_get(memory->db, KC_MEMORIES, "space", &space) != 0)
        return KC_FUNES_ESTORE;
    return space != NULL && strcmp(space, KC_SPACE_V2) == 0 ? KC_FUNES_EINVAL : 0;
}

/**
 * Learn a text without returning any historical results.
 * @param memory Open memory.
 * @param text Original observation.
 * @return Funes status.
 */
int kc_funes_learn(kc_funes_t *memory, const char *text)
{
    kc_lock_t lock;
    int status;

    if (!kc_text_valid(text)) return KC_FUNES_EINVAL;
    status = kc_begin(memory, &lock);
    if (status == 0) {
        status = kc_legacy(memory);
        if (status == 0) status = kc_interact(memory, text, 1, NULL, NULL);
        kc_lock_release(&lock);
    }
    return status;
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
    kc_lock_t lock;
    int status;

    if (!kc_text_valid(text)) return KC_FUNES_EINVAL;
    status = kc_begin(memory, &lock);
    if (status == 0) {
        status = kc_legacy(memory);
        if (status == 0) status = kc_interact(memory, text, 0, visit, userdata);
        kc_lock_release(&lock);
    }
    return status;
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
    if (kc_embdex_db_get(memory->db, KC_MEMORIES, id,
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
static int kc_get(kc_funes_t *memory, const char *text,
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
static int kc_list(kc_funes_t *memory, size_t offset, size_t limit,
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
    if (kc_embdex_db_records(memory->db, KC_MEMORIES, NULL, 0, SIZE_MAX,
            kc_list_record, &list, &total) != 0) return KC_FUNES_ESTORE;
    return list.lookup.status;
}

/**
 * Read an exact record from the current committed snapshot.
 * @param memory Open memory.
 * @param text Complete stored text.
 * @param visit Optional result visitor.
 * @param userdata Visitor state.
 * @return Funes status.
 */
int kc_funes_get(kc_funes_t *memory, const char *text,
    kc_funes_visit_fn visit, void *userdata)
{
    kc_lock_t lock;
    int status;

    if (!kc_text_valid(text)) return KC_FUNES_EINVAL;
    status = kc_begin(memory, &lock);
    if (status == 0) {
        status = kc_get(memory, text, visit, userdata);
        kc_lock_release(&lock);
    }
    return status;
}

/**
 * Visit a page within a consistent committed snapshot.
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
    kc_lock_t lock;
    int status;

    if (visit == NULL || limit == 0) return KC_FUNES_EINVAL;
    status = kc_begin(memory, &lock);
    if (status == 0) {
        status = kc_list(memory, offset, limit, visit, userdata);
        kc_lock_release(&lock);
    }
    return status;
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

    status = kc_embdex_db_records(memory->db, KC_MEMORIES, NULL, 0, SIZE_MAX,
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

    status = kc_embdex_db_search(memory->db, KC_MEMORIES, vector,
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

static int kc_episode_detach(kc_funes_t *memory, const char *id, int revise);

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
    status = kc_get(memory, text, NULL, NULL);
    if (status != 0) return status;
    kc_id(text, id);
    status = kc_node_read(memory, id, &current, 0);
    if (status != 0) return status < 0 ? status : KC_FUNES_EFORMAT;
    if (replacement != NULL) {
        if (strcmp(text, replacement) == 0) return 0;
        kc_id(replacement, next);
        status = kc_get(memory, replacement, NULL, NULL);
        if (status != KC_FUNES_NOT_FOUND)
            return status == 0 ? KC_FUNES_EXISTS : status;
        status = kc_vector(replacement, &vector, &dimension);
        if (status != 0) goto done;
    }
    status = kc_episode_detach(memory, id, replacement != NULL);
    if (status == KC_FUNES_EINVAL) goto done;
    if (status == 0) status = kc_unlink(memory, id);
    if (status == 0 && kc_embdex_db_del(memory->db, KC_MEMORIES, id) != 0)
        status = KC_FUNES_ESTORE;
    if (status == 0 && replacement != NULL) {
        status = kc_reconnect(memory, replacement, next, vector, &current);
        if (status == 0 && kc_embdex_db_set(memory->db, KC_MEMORIES, next,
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
    kc_lock_t lock;
    int status;

    if (!kc_text_valid(text) || !kc_text_valid(replacement)) return KC_FUNES_EINVAL;
    status = kc_begin(memory, &lock);
    if (status == 0) {
        status = kc_legacy(memory);
        if (status == 0) status = kc_edit(memory, text, replacement);
        kc_lock_release(&lock);
    }
    return status;
}

/**
 * Forget one exact memory without touching another store.
 * @param memory Open memory.
 * @param text Complete original text.
 * @return Funes status.
 */
int kc_funes_forget(kc_funes_t *memory, const char *text)
{
    kc_lock_t lock;
    int status;

    if (!kc_text_valid(text)) return KC_FUNES_EINVAL;
    status = kc_begin(memory, &lock);
    if (status == 0) {
        status = kc_edit(memory, text, NULL);
        kc_lock_release(&lock);
    }
    return status;
}

typedef struct {
    char (*ids)[KC_ID_SIZE];
    size_t count;
    size_t capacity;
} kc_ids_t;

typedef struct {
    char id[KC_ID_SIZE];
    char members[KC_FUNES_EXPERIENCE_MAX][KC_ID_SIZE];
    size_t count;
    unsigned int times;
    unsigned int use;
    unsigned int last;
} kc_episode_t;

typedef struct {
    const char *text;
    char id[KC_ID_SIZE];
    float *vector;
    size_t dimension;
    kc_search_t search;
    kc_frontier_t episodes;
} kc_stimulus_t;

#define KC_GROUP_MEMBERS (KC_EPISODE_BUDGET + 1)

typedef struct {
    char ids[KC_GROUP_MEMBERS][KC_ID_SIZE];
    size_t count;
    kc_episode_t episode;
    double score;
} kc_group_t;

typedef struct {
    char id[KC_ID_SIZE];
    double span;
} kc_detail_t;

typedef struct {
    kc_funes_t *memory;
    kc_stimulus_t *stimuli;
    size_t count;
    kc_group_t best;
    kc_detail_t *details;
    size_t detail_count;
    size_t detail_capacity;
    unsigned int orders[KC_FUNES_EXPERIENCE_MAX * (3 * KC_EPISODE_BUDGET + 1)];
    double activity[KC_FUNES_EXPERIENCE_MAX * (3 * KC_EPISODE_BUDGET + 1)];
    size_t active;
} kc_experience_t;

/**
 * Append a unique ID to an expandable list.
 * @param list List of IDs.
 * @param id Identifier to add.
 * @return Funes status.
 */
static int kc_ids_add(kc_ids_t *list, const char *id)
{
    for (size_t i = 0; i < list->count; i++)
        if (!strcmp(list->ids[i], id)) return 0;
    if (list->count == list->capacity) {
        void *next = kc_grow(list->ids, &list->capacity, sizeof(*list->ids));

        if (next == NULL) return KC_FUNES_ENOMEM;
        list->ids = next;
    }
    memcpy(list->ids[list->count++], id, KC_ID_SIZE);
    return 0;
}

/**
 * Read comma-separated fixed-width identities from metadata.
 * @param cursor Input positioned at first identifier or closing quote.
 * @param list Receives distinct IDs in encountered order.
 * @param limit Maximum number of IDs retained.
 * @return Funes status.
 */
static int kc_ids_read(const char **cursor, kc_ids_t *list, size_t limit)
{
    const char *p = *cursor;
    int status = 0;

    while (*p != '"') {
        char id[KC_ID_SIZE];

        if (strspn(p, "0123456789abcdef") != KC_ID_SIZE - 1)
            return KC_FUNES_EFORMAT;
        memcpy(id, p, KC_ID_SIZE - 1);
        id[KC_ID_SIZE - 1] = 0;
        p += KC_ID_SIZE - 1;
        if (list->count < limit) status = kc_ids_add(list, id);
        if (status != 0) return status;
        if (*p != '"' && (*p++ != ',' || *p == '"')) return KC_FUNES_EFORMAT;
    }
    *cursor = p + 1;
    return 0;
}

/**
 * Read an individual's reverse membership index, newest occurrence first.
 * @param memory Open memory.
 * @param id Concept identifier.
 * @param ids Receives the event identities.
 * @param limit Maximum events retained.
 * @return Funes status.
 */
static int kc_memberships(kc_funes_t *memory, const char *id, kc_ids_t *ids, size_t limit)
{
    char key[KC_ID_SIZE + 8];
    const char *p = NULL;
    int status;

    snprintf(key, sizeof(key), "member:%s", id);
    if (kc_embdex_db_meta_get(memory->db, KC_MEMORIES, key, &p) != 0)
        return KC_FUNES_ESTORE;
    if (p == NULL) return 0;
    if (strncmp(p, "{\"events\":\"", 11) != 0) return KC_FUNES_EFORMAT;
    p += 11;
    status = kc_ids_read(&p, ids, limit);
    return status != 0 ? status : strcmp(p, "}") == 0 ? 0 : KC_FUNES_EFORMAT;
}

/**
 * Update one reverse index without duplicating event references.
 * @param memory Open memory.
 * @param id Concept identifier.
 * @param event Episode identity.
 * @param add Nonzero to place the event first, zero to remove it.
 * @return Funes status.
 */
static int kc_membership_update(kc_funes_t *memory, const char *id, const char *event,
    int add)
{
    kc_ids_t ids = {0};
    char key[KC_ID_SIZE + 8], *json = NULL;
    size_t size = 0, used = 0;
    int status = kc_memberships(memory, id, &ids, SIZE_MAX);

    if (status != 0) goto done;
    if (ids.count > (SIZE_MAX - 64) / KC_ID_SIZE) {
        status = KC_FUNES_ENOMEM;
        goto done;
    }
    size = 64 + ids.count * KC_ID_SIZE;
    json = malloc(size);
    if (json == NULL) {
        status = KC_FUNES_ENOMEM;
        goto done;
    }
    used = (size_t)snprintf(json, size, "{\"events\":\"%s", add ? event : "");
    int any = add;
    for (size_t i = 0; i < ids.count; i++) {
        if (!strcmp(ids.ids[i], event)) continue;
        used += (size_t)snprintf(json + used, size - used, "%s%s",
            any ? "," : "", ids.ids[i]);
        any = 1;
    }
    snprintf(json + used, size - used, "\"}");
    snprintf(key, sizeof(key), "member:%s", id);
    if (kc_embdex_db_meta_set(memory->db, KC_MEMORIES, key, any ? json : NULL) != 0)
        status = KC_FUNES_ESTORE;
done:
    free(json);
    free(ids.ids);
    return status;
}

/**
 * Identify an ordered membership without indexing it as semantic text.
 * @param episode Episode with distinct ordered member IDs.
 * @return void
 */
static void kc_episode_id(kc_episode_t *episode)
{
    char members[KC_ID_SIZE * KC_FUNES_EXPERIENCE_MAX] = {0};

    for (size_t i = 0; i < episode->count; i++)
        memcpy(members + i * (KC_ID_SIZE - 1), episode->members[i], KC_ID_SIZE - 1);
    kc_id(members, episode->id);
}

/**
 * Read the complete, bounded record of an episode.
 * @param memory Open memory.
 * @param id Internal event identity.
 * @param episode Receives persisted event information.
 * @return Zero, one if absent, or a negative error.
 */
static int kc_episode_read(kc_funes_t *memory, const char *id, kc_episode_t *episode)
{
    char key[KC_ID_SIZE + 8];
    const char *p = NULL;
    kc_ids_t members = {0};
    int status = KC_FUNES_EFORMAT;

    memset(episode, 0, sizeof(*episode));
    snprintf(key, sizeof(key), "event:%s", id);
    if (kc_embdex_db_meta_get(memory->db, KC_MEMORIES, key, &p) != 0)
        return KC_FUNES_ESTORE;
    if (p == NULL) return KC_FUNES_NOT_FOUND;
    if (strncmp(p, "{\"n\":", 5) != 0) return status;
    p += 5;
    if (!kc_count(&p, &episode->times) || !episode->times ||
        strncmp(p, ",\"use\":", 7) != 0) return status;
    p += 7;
    if (!kc_count(&p, &episode->use) || strncmp(p, ",\"last\":", 8) != 0)
        return status;
    p += 8;
    if (!kc_count(&p, &episode->last) || !episode->last ||
        strncmp(p, ",\"members\":\"", 12) != 0) return status;
    p += 12;
    status = kc_ids_read(&p, &members, KC_FUNES_EXPERIENCE_MAX + 1);
    if (status == 0 && (!members.count || members.count > KC_FUNES_EXPERIENCE_MAX ||
            strcmp(p, "}") != 0)) status = KC_FUNES_EFORMAT;
    if (status == 0) {
        episode->count = members.count;
        memcpy(episode->members, members.ids, members.count * sizeof(*members.ids));
        kc_episode_id(episode);
        if (strcmp(id, episode->id) != 0) status = KC_FUNES_EFORMAT;
    }
    free(members.ids);
    return status;
}

/**
 * Persist one episode independently of the similarity index.
 * @param memory Open memory.
 * @param episode Complete event state.
 * @return Funes status.
 */
static int kc_episode_write(kc_funes_t *memory, const kc_episode_t *episode)
{
    char key[KC_ID_SIZE + 8], json[128 + KC_ID_SIZE * KC_FUNES_EXPERIENCE_MAX];
    size_t size = (size_t)snprintf(json, sizeof(json),
        "{\"n\":%u,\"use\":%u,\"last\":%u,\"members\":\"",
        episode->times, episode->use, episode->last);

    for (size_t i = 0; i < episode->count; i++)
        size += (size_t)snprintf(json + size, sizeof(json) - size, "%s%s",
            i ? "," : "", episode->members[i]);
    snprintf(json + size, sizeof(json) - size, "\"}");
    snprintf(key, sizeof(key), "event:%s", episode->id);
    return kc_embdex_db_meta_set(memory->db, KC_MEMORIES, key, json) == 0 ?
        0 : KC_FUNES_ESTORE;
}

/**
 * Saturate arithmetic for persistent event counters.
 * @param a First count.
 * @param b Second count.
 * @return Combined count.
 */
static unsigned int kc_saturate(unsigned int a, unsigned int b)
{
    return a > UINT_MAX - b ? UINT_MAX : a + b;
}

/**
 * Merge an observed episode and maintain its reverse membership index.
 * @param memory Open memory.
 * @param episode State to merge.
 * @return Funes status.
 */
static int kc_episode_merge(kc_funes_t *memory, kc_episode_t *episode)
{
    kc_episode_t existing;
    int status;

    kc_episode_id(episode);
    status = kc_episode_read(memory, episode->id, &existing);
    if (status == 0) {
        if (existing.count != episode->count ||
            memcmp(existing.members, episode->members,
                episode->count * KC_ID_SIZE) != 0) return KC_FUNES_EFORMAT;
        episode->times = kc_saturate(existing.times, episode->times);
        episode->use = kc_saturate(existing.use, episode->use);
        if (existing.last > episode->last) episode->last = existing.last;
    } else if (status != KC_FUNES_NOT_FOUND) return status;
    status = kc_episode_write(memory, episode);
    for (size_t i = 0; i < episode->count && status == 0; i++)
        status = kc_membership_update(memory, episode->members[i], episode->id, 1);
    return status;
}

/**
 * Remove a concept from its episodes without discarding their other members.
 * @param memory Open memory.
 * @param id Concept selected for removal.
 * @param revise Nonzero for legacy replacement.
 * @return Funes status.
 */
static int kc_episode_detach(kc_funes_t *memory, const char *id, int revise)
{
    kc_ids_t events = {0};
    int status = kc_memberships(memory, id, &events, SIZE_MAX);

    if (status == 0 && revise && events.count) status = KC_FUNES_EINVAL;
    for (size_t i = 0; i < events.count && status == 0; i++) {
        kc_episode_t event, reduced;
        char key[KC_ID_SIZE + 8];

        status = kc_episode_read(memory, events.ids[i], &event);
        if (status != 0) break;
        reduced = event;
        reduced.count = 0;
        for (size_t j = 0; j < event.count && status == 0; j++) {
            status = kc_membership_update(memory, event.members[j], event.id, 0);
            if (strcmp(id, event.members[j]) != 0)
                memcpy(reduced.members[reduced.count++], event.members[j], KC_ID_SIZE);
        }
        if (status == 0 && reduced.count == event.count) status = KC_FUNES_EFORMAT;
        snprintf(key, sizeof(key), "event:%s", event.id);
        if (status == 0 && kc_embdex_db_meta_set(memory->db, KC_MEMORIES, key, NULL) != 0)
            status = KC_FUNES_ESTORE;
        if (status == 0 && reduced.count > 0) status = kc_episode_merge(memory, &reduced);
    }
    free(events.ids);
    return status > 0 ? KC_FUNES_EFORMAT : status;
}

/**
 * Get one stimulus-specific candidate before any state changes.
 * @param stimulus Stimulus search.
 * @param id Candidate ID.
 * @return Matching candidate or NULL.
 */
static const kc_hit_t *kc_experience_hit(const kc_stimulus_t *stimulus, const char *id)
{
    for (size_t i = 0; i < stimulus->search.count; i++)
        if (!strcmp(stimulus->search.items[i].id, id))
            return &stimulus->search.items[i];
    return NULL;
}

/**
 * Read activation without recency or repetition bonuses.
 * @param stimulus Origin stimulus.
 * @param hit Matching candidate or NULL.
 * @return Bounded activation.
 */
static double kc_strength(const kc_stimulus_t *stimulus, const kc_hit_t *hit)
{
    if (hit == NULL) return 0.0;
    if (!strcmp(stimulus->id, hit->id)) return 1.0;
    return fmin(1.0, fmax(0.0, *hit->via ? hit->rank : hit->score));
}

/**
 * Retrieve the strongest episodic activation for one stimulus and node.
 * @param stimulus Input origin.
 * @param id Target concept.
 * @return Winning event path or NULL.
 */
static const kc_activation_t *kc_event_hit(const kc_stimulus_t *stimulus, const char *id)
{
    for (size_t i = 0; i < stimulus->episodes.count; i++)
        if (!strcmp(stimulus->episodes.items[i].id, id)) return &stimulus->episodes.items[i];
    return NULL;
}

/**
 * Combine semantic and episodic activation, retaining the strongest path.
 * @param stimulus Input origin.
 * @param id Target concept.
 * @return Bounded activation.
 */
static double kc_joint_strength(const kc_stimulus_t *stimulus, const char *id)
{
    const kc_activation_t *event = kc_event_hit(stimulus, id);

    return fmax(kc_strength(stimulus, kc_experience_hit(stimulus, id)),
        event == NULL ? 0.0 : event->score);
}

/**
 * Propagate a stimulus through historical event membership.
 * @param memory Open memory.
 * @param stimulus Input origin and its direct candidates.
 * @return Funes status.
 */
static int kc_experience_episodes(kc_funes_t *memory, kc_stimulus_t *stimulus)
{
    kc_search_t *search = &stimulus->search;
    kc_frontier_t *frontier = &stimulus->episodes;
    int status = 0;

    frontier->limit = memory->config.candidates;
    for (size_t i = 0; i < search->count && status == 0; i++) {
        const kc_hit_t *seed = &search->items[i];
        kc_ids_t memberships = {0};

        if (*seed->via != 0) continue;
        status = kc_memberships(memory, seed->id, &memberships, KC_EPISODE_BUDGET);
        for (size_t j = 0; j < memberships.count && status == 0; j++) {
            kc_episode_t event;
            size_t origin = 0;

            status = kc_episode_read(memory, memberships.ids[j], &event);
            if (status != 0) break;
            while (origin < event.count && strcmp(seed->id, event.members[origin]) != 0)
                origin++;
            if (origin == event.count) {
                status = KC_FUNES_EFORMAT;
                break;
            }
            for (size_t k = 0; k < event.count && status == 0; k++) {
                kc_activation_t item = {0};
                double distance = (double)(k > origin ? k - origin : origin - k);
                double weight = event.times + (double)event.use;

                if (k == origin) continue;
                item.score = kc_strength(stimulus, seed) * KC_ACTIVATION_DECAY *
                    (0.5 + 0.5 * weight / (1.0 + weight)) / (1.0 + 0.12 * distance);
                if (item.score < KC_SEARCH_FLOOR / 2.0) continue;
                memcpy(item.id, event.members[k], KC_ID_SIZE);
                memcpy(item.root, event.id, KC_ID_SIZE);
                memcpy(item.via, seed->id, KC_ID_SIZE);
                status = kc_frontier_add(frontier, &item);
            }
        }
        free(memberships.ids);
    }
    return status > 0 ? KC_FUNES_EFORMAT : status;
}

/**
 * Determine whether an ID belongs to the current experience.
 * @param experience Current stimuli.
 * @param id Candidate ID.
 * @return Nonzero for supplied concepts.
 */
static int kc_experience_input(const kc_experience_t *experience, const char *id)
{
    for (size_t i = 0; i < experience->count; i++)
        if (!strcmp(experience->stimuli[i].id, id)) return 1;
    return 0;
}

/**
 * Get historical candidates and their strongest bounded semantic paths.
 * @param memory Open memory.
 * @param stimulus Valid stimulus with an embedding.
 * @return Funes status.
 */
static int kc_stimulus_recall(kc_funes_t *memory, kc_stimulus_t *stimulus)
{
    kc_search_t *search = &stimulus->search;
    kc_node_t node;
    int status = kc_space(memory, stimulus->dimension, 0);

    *search = (kc_search_t){.memory = memory, .id = stimulus->id, .input = stimulus->text};
    if (status == 1) return 0;
    if (status != 0) return status;
    if (kc_embdex_db_search(memory->db, KC_MEMORIES, stimulus->vector,
            memory->config.candidates, KC_SEARCH_FLOOR, NULL, kc_hit, search) != 0)
        return KC_FUNES_ESTORE;
    if (search->status != 0) return search->status;
    status = kc_node_read(memory, stimulus->id, &node, 0);
    if (status == 0) {
        const char *expected = stimulus->text;

        if (kc_embdex_db_get(memory->db, KC_MEMORIES, stimulus->id, kc_exact,
                &expected) != 0 || expected != NULL) return KC_FUNES_EFORMAT;
        if (kc_embdex_db_get(memory->db, KC_MEMORIES, stimulus->id,
                kc_hit_one, search) != 0) return KC_FUNES_ESTORE;
        if (search->status != 0) return search->status;
    } else if (status < 0) return status;
    return kc_expand_search(search, KC_SEARCH_FLOOR);
}

/**
 * Relative observation recency among conceptually activated records.
 * @param experience Current activation.
 * @param order Last observed sequence number.
 * @return Bounded recency fraction.
 */
static double kc_experience_recency(const kc_experience_t *experience,
    unsigned int order)
{
    double distance = 0.0;

    for (size_t i = 0; i < experience->active; i++)
        if (experience->orders[i] > order) distance += experience->activity[i];
    return 1.0 / (1.0 + distance);
}

/**
 * Activate a member through its own match or a prior episode.
 * @param stimulus One input origin.
 * @param group Candidate historical group.
 * @param member Target member index.
 * @param semantic Receives a winning semantic path, or NULL.
 * @param event Receives a winning prior event ID, or NULL.
 * @return Strongest bounded member activation.
 */
static double kc_member_strength(const kc_stimulus_t *stimulus,
    const kc_group_t *group, size_t member, const kc_hit_t **semantic, const char **event)
{
    const kc_hit_t *match = kc_experience_hit(stimulus, group->ids[member]);
    const kc_activation_t *direct = kc_event_hit(stimulus, group->ids[member]);
    double best = kc_strength(stimulus, match);
    const char *prior_event = NULL;

    if (direct != NULL && direct->score > best) {
        best = direct->score;
        prior_event = direct->root;
        match = NULL;
    }
    for (size_t k = 0; k < group->count && group->episode.count > 0; k++) {
        const kc_hit_t *hit = kc_experience_hit(stimulus, group->ids[k]);
        const kc_activation_t *prior = kc_event_hit(stimulus, group->ids[k]);
        double distance = (double)(member > k ? member - k : k - member);
        double weight = group->episode.times + (double)group->episode.use;
        double source = hit != NULL && *hit->root == 0 ? kc_strength(stimulus, hit) : 0.0;
        const char *root = NULL;

        if (prior != NULL && strcmp(prior->root, group->episode.id) != 0 &&
            strcmp(prior->via, group->ids[member]) != 0 && prior->score > source) {
            source = prior->score;
            root = prior->root;
        }
        double path = source * KC_ACTIVATION_DECAY *
            (0.5 + 0.5 * weight / (1.0 + weight)) / (1.0 + 0.12 * distance);

        if (path > best) {
            best = path;
            prior_event = root;
            match = root != NULL ? NULL : hit;
        }
    }
    if (semantic != NULL) *semantic = match;
    if (event != NULL) *event = prior_event;
    return best;
}

/**
 * Estimate descriptive span without classifying or deleting concepts.
 * @param text Historical reference, or NULL if reached only by association.
 * @return Small bounded preference for contextual descriptions over bare cues.
 */
static double kc_description_span(const char *text)
{
    size_t width = 0;

    if (text == NULL) return 0.5;
    for (const unsigned char *p = (const unsigned char *)text; *p && width < 32; p++)
        if ((*p & 0xc0) != 0x80) width++;
    return fmax(0.0, ((double)width - 6.0) / 26.0);
}

/**
 * Read the descriptive span of an actual stored concept.
 * @param entry Borrowed database reference.
 * @param score Unused index score.
 * @param userdata Receives the descriptive span, or -1 for a long entry.
 * @return One to stop iteration.
 */
static int kc_detail_ref(const kc_embdex_entry_t *entry, double score, void *userdata)
{
    double *span = userdata;

    (void)score;
    *span = strlen(entry->reference) <= KC_FUNES_CONCEPT_MAX ?
        kc_description_span(entry->reference) : -1.0;
    return 1;
}

/**
 * Resolve and cache the span even for a concept reached only by an episode.
 * @param experience Current activation.
 * @param id Candidate identity.
 * @param span Receives a bounded span or -1 for an ineligible long entry.
 * @return Funes status.
 */
static int kc_detail(kc_experience_t *experience, const char *id, double *span)
{
    for (size_t i = 0; i < experience->detail_count; i++) {
        if (!strcmp(experience->details[i].id, id)) {
            *span = experience->details[i].span;
            return 0;
        }
    }
    *span = -2.0;
    if (kc_embdex_db_get(experience->memory->db, KC_MEMORIES, id,
            kc_detail_ref, span) != 0) return KC_FUNES_ESTORE;
    if (*span < -1.0) return KC_FUNES_EFORMAT;
    if (experience->detail_count == experience->detail_capacity) {
        kc_detail_t *next = kc_grow(experience->details, &experience->detail_capacity,
            sizeof(*next));

        if (next == NULL) return KC_FUNES_ENOMEM;
        experience->details = next;
    }
    kc_detail_t *detail = &experience->details[experience->detail_count++];

    memcpy(detail->id, id, KC_ID_SIZE);
    detail->span = *span;
    return 0;
}

/**
 * Evaluate one coherent candidate group against every distinct stimulus.
 * @param experience Current activation.
 * @param group Candidate neighborhood or event.
 * @return Funes status.
 */
static int kc_group_consider(kc_experience_t *experience, kc_group_t *group)
{
    unsigned int recent = 0;
    double total = 0.0, evoked = 0.0, span = 0.0;
    size_t coverage = 0, distinct = 0, available = 0;
    unsigned int members = 0;

    for (size_t j = 0; j < group->count; j++) {
        double detail;
        int status;

        if (kc_experience_input(experience, group->ids[j])) continue;
        status = kc_detail(experience, group->ids[j], &detail);
        if (status != 0) return status;
        if (detail < 0.0) continue;
        span += detail;
        available++;
    }
    if (!available) return 0;
    for (size_t i = 0; i < experience->count; i++) {
        const kc_stimulus_t *stimulus = &experience->stimuli[i];
        double best = 0.0, output = 0.0;
        size_t member = 0;

        for (size_t j = 0; j < group->count; j++) {
            const kc_hit_t *hit = kc_experience_hit(stimulus, group->ids[j]);
            double strength = kc_joint_strength(stimulus, group->ids[j]);

            if (strength > best) {
                best = strength;
                member = j;
            }
            if (hit != NULL && hit->learned > recent) recent = hit->learned;
            if (!kc_experience_input(experience, group->ids[j]))
                output = fmax(output, kc_member_strength(stimulus, group, j, NULL, NULL));
        }
        evoked += output;
        if (best > 0.0) {
            coverage++;
            if (!(members & (1u << member))) {
                members |= 1u << member;
                distinct++;
            }
        }
        total += best;
    }
    if (coverage == 0) return 0;
    group->score = (0.60 * total + 0.40 * evoked) / experience->count;
    group->score += 0.025 * distinct / experience->count;
    if (group->episode.count > 0) {
        double weight = (double)group->episode.times + group->episode.use;

        group->score += 0.020 * weight / (1.0 + weight);
        recent = group->episode.last;
    }
    group->score += (double)experience->memory->config.recency / KC_BOOST_SCALE *
        kc_experience_recency(experience, recent);
    group->score *= 0.60 + 0.40 * span / available;
    if (group->score > experience->best.score ||
        (group->score == experience->best.score &&
            strcmp(group->ids[0], experience->best.ids[0]) < 0))
        experience->best = *group;
    return 0;
}

/**
 * Add a member to a bounded local neighborhood.
 * @param group Candidate group.
 * @param id Member identifier.
 * @return void
 */
static void kc_group_add(kc_group_t *group, const char *id)
{
    for (size_t i = 0; i < group->count; i++)
        if (!strcmp(group->ids[i], id)) return;
    if (group->count < KC_GROUP_MEMBERS)
        memcpy(group->ids[group->count++], id, KC_ID_SIZE);
}

/**
 * Compare neighborhoods and prior events, retaining only the best group.
 * @param experience Current activation.
 * @return Funes status.
 */
static int kc_groups(kc_experience_t *experience)
{
    kc_ids_t nodes = {0}, events = {0};
    int status = 0;

    for (size_t i = 0; i < experience->count && status == 0; i++) {
        const kc_search_t *search = &experience->stimuli[i].search;

        for (size_t j = 0; j < search->count && status == 0; j++)
            status = kc_ids_add(&nodes, search->items[j].id);
        const kc_frontier_t *episodes = &experience->stimuli[i].episodes;

        for (size_t j = 0; j < episodes->count && status == 0; j++)
            status = kc_ids_add(&nodes, episodes->items[j].id);
    }
    for (size_t i = 0; i < nodes.count && status == 0; i++) {
        unsigned int order = 0;
        double activity = 0.0;

        for (size_t j = 0; j < experience->count; j++) {
            const kc_stimulus_t *stimulus = &experience->stimuli[j];
            const kc_hit_t *hit = kc_experience_hit(stimulus, nodes.ids[i]);

            if (hit != NULL) order = hit->learned;
            activity = fmax(activity, kc_joint_strength(stimulus, nodes.ids[i]));
        }
        if (order == 0) {
            kc_node_t node;

            status = kc_node_read(experience->memory, nodes.ids[i], &node, 0);
            if (status != 0) {
                if (status > 0) status = KC_FUNES_EFORMAT;
                break;
            }
            order = node.observed ? node.observed : node.learned;
        }
        if (experience->active >= sizeof(experience->orders) / sizeof(*experience->orders)) {
            status = KC_FUNES_EFORMAT;
            break;
        }
        experience->orders[experience->active] = order;
        experience->activity[experience->active++] = activity;
    }
    for (size_t i = 0; i < nodes.count && status == 0; i++) {
        kc_group_t group = {0};
        kc_ids_t memberships = {0};
        kc_node_t node;

        kc_group_add(&group, nodes.ids[i]);
        status = kc_group_consider(experience, &group);
        if (status != 0) break;
        status = kc_node_read(experience->memory, nodes.ids[i], &node, 1);
        if (status != 0) {
            if (status > 0) status = KC_FUNES_EFORMAT;
            break;
        }
        if (node.count > 1) qsort(node.edges, node.count, sizeof(*node.edges), kc_edge_rank);
        for (size_t j = 0; j < node.count && j < KC_EPISODE_BUDGET; j++) {
            for (size_t k = 0; k < experience->count; k++)
                if (kc_experience_hit(&experience->stimuli[k], node.edges[j].id) != NULL)
                    kc_group_add(&group, node.edges[j].id);
        }
        free(node.edges);
        for (size_t j = 0; j < experience->count; j++) {
            const kc_search_t *search = &experience->stimuli[j].search;

            for (size_t k = 0; k < search->count; k++) {
                const kc_hit_t *hit = &search->items[k];

                if (!strcmp(hit->root, nodes.ids[i]) || !strcmp(hit->via, nodes.ids[i]))
                    kc_group_add(&group, hit->id);
            }
        }
        status = kc_group_consider(experience, &group);
        if (status == 0) status = kc_memberships(experience->memory, nodes.ids[i],
            &memberships, KC_EPISODE_BUDGET);
        for (size_t j = 0; j < memberships.count && status == 0; j++)
            status = kc_ids_add(&events, memberships.ids[j]);
        free(memberships.ids);
    }
    for (size_t i = 0; i < events.count && status == 0; i++) {
        kc_group_t group = {0};

        status = kc_episode_read(experience->memory, events.ids[i], &group.episode);
        if (status != 0) {
            if (status > 0) status = KC_FUNES_EFORMAT;
            break;
        }
        for (size_t j = 0; j < group.episode.count; j++)
            kc_group_add(&group, group.episode.members[j]);
        status = kc_group_consider(experience, &group);
    }
    free(nodes.ids);
    free(events.ids);
    return status;
}

/**
 * Rank members by joint support, episodic activation, and relative recency.
 * @param experience Current experience after selecting a group.
 * @param results Historical candidate list to construct.
 * @return Funes status.
 */
static int kc_group_results(kc_experience_t *experience, kc_search_t *results)
{
    const kc_group_t *group = &experience->best;
    int status = 0;

    *results = (kc_search_t){.memory = experience->memory, .input = "", .id = ""};
    for (size_t j = 0; j < group->count && status == 0; j++) {
        double strength = 0.0;
        kc_node_t node;
        size_t old = results->count;

        if (kc_experience_input(experience, group->ids[j])) continue;
        for (size_t i = 0; i < experience->count; i++) {
            const kc_stimulus_t *stimulus = &experience->stimuli[i];
            double best = kc_member_strength(stimulus, group, j, NULL, NULL);

            strength += best;
        }
        if (strength / experience->count < KC_SEARCH_FLOOR / 2.0 &&
            group->episode.count == 0) continue;
        if (strength == 0.0) continue;
        if (kc_embdex_db_get(experience->memory->db, KC_MEMORIES, group->ids[j],
                kc_hit_one, results) != 0) return KC_FUNES_ESTORE;
        if (results->status != 0) return results->status;
        if (results->count == old) return KC_FUNES_EFORMAT;
        status = kc_node_read(experience->memory, group->ids[j], &node, 0);
        if (status != 0) return status < 0 ? status : KC_FUNES_EFORMAT;
        results->items[old].rank = strength / experience->count +
            (double)experience->memory->config.recency / KC_BOOST_SCALE *
            kc_experience_recency(experience, node.observed ? node.observed : node.learned) +
            (double)experience->memory->config.reinforcement / KC_BOOST_SCALE *
            node.use / (1.0 + node.use);
    }
    if (results->count > 1)
        qsort(results->items, results->count, sizeof(*results->items), kc_rank);
    return status;
}

/**
 * Release historical text and candidate allocations.
 * @param search Search result owner.
 * @return void
 */
static void kc_search_free(kc_search_t *search)
{
    for (size_t i = 0; i < search->count; i++) free(search->items[i].text);
    free(search->items);
}

/**
 * Observe one compact concept, refreshing only its observation order.
 * @param memory Open memory.
 * @param stimulus Incoming concept.
 * @param order Current experience order.
 * @param changes Pending unique semantic edge updates.
 * @return Funes status.
 */
static int kc_observe(kc_funes_t *memory, const kc_stimulus_t *stimulus,
    unsigned int order, kc_changes_t *changes)
{
    kc_node_t node;
    int status = kc_node_read(memory, stimulus->id, &node, 1);

    if (status == KC_FUNES_NOT_FOUND) {
        node.learned = order;
        status = kc_embdex_db_set(memory->db, KC_MEMORIES, stimulus->id,
            stimulus->text, stimulus->vector) == 0 ? 0 : KC_FUNES_ESTORE;
    }
    if (status == 0) {
        node.observed = order;
        node.times = kc_saturate(node.times, 1);
        status = kc_node_write(memory, stimulus->id, &node);
    }
    free(node.edges);
    for (size_t i = 0; i < stimulus->search.count && status == 0; i++) {
        const kc_hit_t *hit = &stimulus->search.items[i];

        if (*hit->via || hit->score < KC_ASSOCIATION_FLOOR ||
            !strcmp(hit->id, stimulus->id)) continue;
        status = kc_change_add(changes, stimulus->id, hit->id);
        if (status == 0) status = kc_change_add(changes, hit->id, stimulus->id);
    }
    return status;
}

/**
 * Validate a compact one-line UTF-8 concept.
 * @param text Conceptual observation.
 * @return Nonzero for a bounded, nonblank concept.
 */
static int kc_concept_valid(const char *text)
{
    if (!kc_text_valid(text) || strlen(text) > KC_FUNES_CONCEPT_MAX) return 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++)
        if (*p < ' ' || *p == 0x7f) return 0;
    return 1;
}

/**
 * Observe multiple concepts and recall their shared context atomically.
 * @param memory Open memory.
 * @param concepts Ordered conceptual stimuli.
 * @param count Number of stimuli.
 * @param visit Optional historical result visitor.
 * @param userdata Caller state.
 * @return Funes status.
 */
int kc_funes_experience(kc_funes_t *memory, const char *const *concepts,
    size_t count, kc_funes_visit_fn visit, void *userdata)
{
    kc_stimulus_t stimuli[KC_FUNES_EXPERIENCE_MAX] = {0};
    kc_experience_t experience = {.memory = memory, .stimuli = stimuli};
    kc_search_t results = {0};
    kc_changes_t changes = {0};
    kc_ids_t event_changes = {0};
    kc_episode_t event = {.times = 1};
    kc_lock_t lock;
    kc_funes_config_t config;
    unsigned int order = 0;
    size_t selected = 0, bytes = 0;
    int status;

    if (concepts == NULL || !count || count > KC_FUNES_EXPERIENCE_MAX)
        return KC_FUNES_EINVAL;
    for (size_t i = 0; i < count; i++) {
        char id[KC_ID_SIZE];

        if (!kc_concept_valid(concepts[i])) return KC_FUNES_EINVAL;
        kc_id(concepts[i], id);
        size_t j = 0;

        while (j < experience.count && strcmp(stimuli[j].id, id) != 0) j++;
        if (j < experience.count) {
            if (strcmp(stimuli[j].text, concepts[i]) != 0) return KC_FUNES_EFORMAT;
            continue;
        }
        stimuli[j].text = concepts[i];
        memcpy(stimuli[j].id, id, KC_ID_SIZE);
        memcpy(event.members[j], id, KC_ID_SIZE);
        experience.count++;
    }
    event.count = experience.count;
    status = kc_begin(memory, &lock);
    if (status != 0) return status;
    config = memory->config;
    memory->config.candidates = config.candidates > KC_EPISODE_BUDGET ?
        KC_EPISODE_BUDGET : config.candidates;
    for (size_t i = 0; i < experience.count && status == 0; i++) {
        kc_stimulus_t *stimulus = &stimuli[i];

        status = kc_vector(stimulus->text, &stimulus->vector, &stimulus->dimension);
        if (status == 0) status = kc_stimulus_recall(memory, stimulus);
        if (status == 0) status = kc_experience_episodes(memory, stimulus);
    }
    if (status == 0) status = kc_groups(&experience);
    if (status == 0) status = kc_group_results(&experience, &results);
    if (status != 0) goto done;
    for (size_t i = 0; i < results.count; i++) {
        kc_hit_t *hit = &results.items[i];
        size_t size = strlen(hit->text) + 1;

        if (!kc_concept_valid(hit->text) || size > KC_FUNES_RECALL_MAX - bytes)
            continue;
        if (selected >= config.results || selected >= KC_EPISODE_BUDGET) break;
        if (selected != i) {
            kc_hit_t other = results.items[selected];

            results.items[selected] = *hit;
            *hit = other;
        }
        bytes += size;
        selected++;
    }
    if (selected && experience.best.episode.count)
        status = kc_ids_add(&event_changes, experience.best.episode.id);
    for (size_t i = 0; i < selected && status == 0; i++) {
        size_t member = 0;

        while (member < experience.best.count &&
            strcmp(experience.best.ids[member], results.items[i].id) != 0) member++;
        if (member == experience.best.count) {
            status = KC_FUNES_EFORMAT;
            break;
        }
        for (size_t j = 0; j < experience.count && status == 0; j++) {
            const kc_hit_t *hit = NULL;
            const char *prior = NULL;

            kc_member_strength(&stimuli[j], &experience.best, member, &hit, &prior);
            if (prior != NULL) status = kc_ids_add(&event_changes, prior);
            if (status != 0 || hit == NULL || !*hit->via) continue;
            status = kc_change_add(&changes, hit->via, hit->id);
            if (status == 0 && *hit->root)
                status = kc_change_add(&changes, hit->root, hit->via);
        }
    }
    if (status != 0) goto done;
    status = kc_space(memory, stimuli[0].dimension, 1);
    if (status == 0 && kc_embdex_db_meta_set(memory->db, KC_MEMORIES,
            "space", KC_SPACE_V2) != 0) status = KC_FUNES_ESTORE;
    if (status == 0) status = kc_learn_order(memory, &order);
    event.last = order;
    for (size_t i = 0; i < experience.count && status == 0; i++)
        status = kc_observe(memory, &stimuli[i], order, &changes);
    for (size_t i = 0; i < experience.count && status == 0; i++) {
        for (size_t j = i + 1; j < experience.count && status == 0; j++) {
            kc_coordinates_t a = {stimuli[i].vector, stimuli[i].dimension, 0};
            kc_coordinates_t b = {stimuli[j].vector, stimuli[j].dimension, 0};

            if (kc_similarity(&a, &b) < KC_ASSOCIATION_FLOOR) continue;
            status = kc_change_add(&changes, stimuli[i].id, stimuli[j].id);
            if (status == 0) status = kc_change_add(&changes, stimuli[j].id, stimuli[i].id);
        }
    }
    if (status == 0) status = kc_apply_changes(memory, &changes);
    for (size_t i = 0; i < selected && status == 0; i++) {
        kc_node_t node;

        status = kc_node_read(memory, results.items[i].id, &node, 1);
        if (status == 0) {
            node.use = kc_saturate(node.use, 1);
            status = kc_node_write(memory, results.items[i].id, &node);
        }
        free(node.edges);
    }
    for (size_t i = 0; i < event_changes.count && status == 0; i++) {
        kc_episode_t prior;

        status = kc_episode_read(memory, event_changes.ids[i], &prior);
        if (status == 0) {
            prior.use = kc_saturate(prior.use, 1);
            status = kc_episode_write(memory, &prior);
        }
    }
    if (status == 0) status = kc_episode_merge(memory, &event);
    if (status == 0) status = kc_note_search(memory, selected != 0);
    if (status == 0 && kc_embdex_db_save(memory->db, memory->path) != 0)
        status = KC_FUNES_ESTORE;
    if (status != 0) memory->invalid = 1;
    else if (visit != NULL)
        for (size_t i = 0; i < selected; i++) visit(results.items[i].text, userdata);
done:
    memory->config = config;
    for (size_t i = 0; i < experience.count; i++) {
        kc_emb_free(stimuli[i].vector);
        kc_search_free(&stimuli[i].search);
        free(stimuli[i].episodes.items);
    }
    kc_search_free(&results);
    free(changes.items);
    free(experience.details);
    free(event_changes.ids);
    kc_lock_release(&lock);
    return status > 0 ? KC_FUNES_EFORMAT : status;
}

/**
 * Consolidate the journal into one replacement snapshot under the native lock.
 * @param memory Open memory.
 * @return Funes status.
 */
int kc_funes_sleep(kc_funes_t *memory)
{
    kc_lock_t lock;
    char *dir = NULL, *path = NULL;
    size_t size;
    int status = kc_begin(memory, &lock), created = 0;

    if (status != 0) return status;
    status = kc_space(memory, kc_emb_dimension(), 0);
    if (status == 1) status = 0;
    else if (status == 0) {
        size = strlen(memory->path);
        if (size > SIZE_MAX - 32) {
            status = KC_FUNES_ENOMEM;
            goto done;
        }
        dir = malloc(size + 7);
        path = malloc(size + 16);
        if (dir == NULL || path == NULL) {
            status = KC_FUNES_ENOMEM;
            goto done;
        }
        snprintf(dir, size + 7, "%s.sleep", memory->path);
        snprintf(path, size + 16, "%s/memory", dir);
#ifdef _WIN32
        created = CreateDirectoryA(dir, NULL) != 0;
#else
        created = mkdir(dir, 0700) == 0;
#endif
        if (!created || kc_embdex_db_save(memory->db, path) != 0) status = KC_FUNES_ESTORE;
        if (status == 0) {
#ifdef _WIN32
            if (!MoveFileExA(path, memory->path,
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                status = KC_FUNES_ESTORE;
#else
            struct stat info;

            if (stat(memory->path, &info) != 0 ||
                chmod(path, info.st_mode & 0777) != 0 ||
                rename(path, memory->path) != 0) status = KC_FUNES_ESTORE;
#endif
        }
    }
done:
    if (created) {
        remove(path);
#ifdef _WIN32
        RemoveDirectoryA(dir);
#else
        rmdir(dir);
#endif
    }
    free(dir);
    free(path);
    kc_lock_release(&lock);
    return status;
}
