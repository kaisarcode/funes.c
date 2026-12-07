/**
 * test.c - Funes.
 * Summary: Exercise natural text, persistence and both public surfaces.
 *
 * Author:  KaisarCode
 * Website: https://kaisarcode.com
 * License: Pending project license selection.
 */

#include "libfunes.h"
#include "libembdex.h"
#include "libemb.h"
#include "libhnsw.h"

#include <inttypes.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define KC_TEST_CLI "funes.exe"
#define KC_TEST_OUTPUT " > NUL 2>&1"
#else
#define KC_TEST_CLI "./funes"
#define KC_TEST_OUTPUT " > /dev/null 2>&1"
#endif

#define KC_BRANCH "La rama de desarrollo de KaisarCode se llama slave."
#define KC_QUERY "En qu\xc3\xa9 rama desarrolla KaisarCode?"
#define KC_OTHER "El ping\xc3\xbcino est\xc3\xa1 nadando en el oc\xc3\xa9" "ano."

typedef struct {
    const char *wanted;
    const char *also;
    size_t count;
    int found;
    int found_also;
    int wanted_first;
} kc_probe_t;

/**
 * Capture historical results from the test subject.
 * @param text One memory.
 * @param userdata Mutable probe.
 * @return void
 */
static void kc_capture(const char *text, void *userdata)
{
    kc_probe_t *probe = userdata;

    if (strcmp(text, probe->wanted) == 0) {
        probe->found = 1;
        if (probe->count == 0) probe->wanted_first = 1;
    }
    probe->count++;
    if (probe->also != NULL && strcmp(text, probe->also) == 0)
        probe->found_also = 1;
}

/**
 * Count references in a fixture.
 * @param record Persisted record.
 * @param userdata Receives an accumulated count and reinforced-edge flag.
 * @return Zero to continue.
 */
static int kc_record(const kc_embdex_record_t *record, void *userdata)
{
    size_t *refs = userdata;

    refs[0] += record->references;
    if (record->metadata != NULL && strstr(record->metadata, ":2\""))
        refs[1]++;
    return 0;
}

/**
 * Read the persisted scoped graph and verify exact deduplication.
 * @param path Disposable database.
 * @return Nonzero if counts and links match the fixture.
 */
static int kc_graph(const char *path)
{
    const char *scope = "funes/memory";
    const char *note = NULL;
    kc_embdex_db_t *db = NULL;
    size_t total = 0, matches = 0, refs[2] = {0};
    int ok = 0;

    if (kc_embdex_db_open_file(&db, path) != 0) return 0;
    if (kc_embdex_db_records(db, scope, NULL, 0, 4, kc_record, refs, &total) != 0 ||
        total != 5 || refs[0] != 2 || refs[1] != 2) goto done;
    if (kc_embdex_db_records(db, scope, "{\"n\":2,\"use\":2}", 0, 1,
            kc_record, refs, &matches) != 0 || matches != 1) goto done;
    if (kc_embdex_db_meta_get(db, scope, "searches", &note) == 0 &&
        note != NULL && strcmp(note, "{\"n\":3,\"misses\":2}") == 0) ok = 1;
done:
    kc_embdex_db_close(db);
    return ok;
}

/**
 * Learn and search in one file without recording queries as memories.
 * @param path Disposable database.
 * @return Nonzero if all checks held.
 */
static int kc_memory_test(const char *path)
{
    kc_funes_t *memory = NULL;
    kc_probe_t probe = {.wanted = KC_BRANCH};
    char other[1024];
    int ok = 0;

    if (kc_funes_open(&memory, path) != 0 ||
        kc_funes_learn(memory, "  ") != KC_FUNES_EINVAL ||
        kc_funes_search(memory, "\xc0\x80", kc_capture, &probe) !=
            KC_FUNES_EINVAL ||
        kc_funes_search(memory, KC_QUERY, kc_capture, &probe) != 0 ||
        probe.count != 0) goto done;
    kc_funes_close(memory);
    memory = NULL;
    if (kc_funes_open(&memory, path) != 0 ||
        kc_funes_learn(memory, KC_BRANCH) != 0 ||
        probe.count != 0 ||
        kc_funes_search(memory, KC_QUERY, kc_capture, &probe) != 0 ||
        probe.count != 1 || !probe.found ||
        kc_funes_learn(memory, KC_QUERY) != 0 ||
        kc_funes_learn(memory, KC_BRANCH) != 0) goto done;
    probe = (kc_probe_t){.wanted = KC_BRANCH};
    if (kc_funes_search(memory, KC_OTHER, kc_capture, &probe) != 0 ||
        probe.count != 0) goto done;
    kc_funes_close(memory);
    memory = NULL;
    snprintf(other, sizeof(other), "%s.other", path);
    if (kc_funes_open(&memory, other) != 0 ||
        kc_funes_search(memory, KC_BRANCH, kc_capture, &probe) != 0 ||
        probe.count != 0) goto done;
    kc_funes_close(memory);
    memory = NULL;
    ok = kc_graph(path);
done:
    kc_funes_close(memory);
    return ok;
}

/**
 * Recover whole memories from the operator's example questions.
 * @param path Disposable fixture base path.
 * @return Nonzero if related cues work and an unrelated cue misses.
 */
static int kc_examples(const char *path)
{
    const char *name = "My name is John Doe";
    const char *cats =
        "I like pizza, and I have two cats named 'Ms. whiskers' and 'Captain munch'";
    kc_funes_t *memory = NULL;
    kc_probe_t probe = {.wanted = name};
    char file[1024];
    int ok = 0;

    snprintf(file, sizeof(file), "%s.examples", path);
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_learn(memory, name) != 0 ||
        kc_funes_learn(memory, cats) != 0 ||
        kc_funes_search(memory, "What's my name?", kc_capture, &probe) != 0 ||
        probe.count != 1 || !probe.found) goto done;
    probe = (kc_probe_t){.wanted = cats};
    if (kc_funes_search(memory, "What are my cats' names?", kc_capture,
            &probe) != 0 || probe.count != 1 || !probe.found) goto done;
    probe = (kc_probe_t){.wanted = cats};
    if (kc_funes_search(memory, "What's my favorite color?", kc_capture,
            &probe) != 0 || probe.count != 0) goto done;
    kc_funes_close(memory);
    memory = NULL;
    snprintf(file, sizeof(file), "%s.associations", path);
    probe = (kc_probe_t){
        .wanted = "Kaisar tiene 30 a\xc3\xb1os",
        .also = "El nombre del usuario es Kaisar"
    };
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_learn(memory, "El nombre del usuario es Kaisar") != 0 ||
        kc_funes_learn(memory, probe.wanted) != 0 ||
        kc_funes_learn(memory, "Me gusta nadar en el oc\xc3\xa9" "ano") != 0)
        goto done;
    ok = kc_funes_search(memory, "Cuantos a\xc3\xb1os tiene el usuario?",
        kc_capture, &probe) == 0 && probe.count == 2 && probe.found && probe.found_also;
done:
    kc_funes_close(memory);
    return ok;
}

/**
 * Recall a newer observation above a reinforced, related older memory.
 * @param path Disposable fixture base path.
 * @return Nonzero if recency survives reinforcement and reopening.
 */
static int kc_recent(const char *path)
{
    const char *older = "My favorite color is blue";
    const char *newer = "My favorite color is green";
    const char *query = "What's my favorite color?";
    kc_funes_t *memory = NULL;
    char file[1024];
    int ok = 0;

    snprintf(file, sizeof(file), "%s.recency", path);
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_learn(memory, older) != 0) goto done;
    for (size_t i = 0; i < 8; i++)
        if (kc_funes_search(memory, query, NULL, NULL) != 0) goto done;
    if (kc_funes_learn(memory, newer) != 0) goto done;
    kc_funes_close(memory);
    memory = NULL;
    if (kc_funes_open(&memory, file) != 0) goto done;
    for (size_t i = 0; i < 2; i++) {
        kc_probe_t probe = {.wanted = newer, .also = older};

        if (kc_funes_search(memory, query, kc_capture, &probe) != 0 ||
            probe.count != 2 || !probe.wanted_first || !probe.found_also ||
            kc_funes_learn(memory, older) != 0) goto done;
    }
    kc_probe_t unrelated = {.wanted = newer};
    ok = kc_funes_search(memory, KC_OTHER, kc_capture, &unrelated) == 0 &&
        unrelated.count == 0;
done:
    kc_funes_close(memory);
    return ok;
}

/**
 * Seed a record with controlled similarity and its actual chronological order.
 * @param db Open fixture database.
 * @param collection Memory collection name.
 * @param text Original reference.
 * @param vector Fixture coordinates.
 * @param order Learning event number.
 * @return Nonzero on success.
 */
static int kc_seed(kc_embdex_db_t *db, const char *collection, const char *text,
    const float *vector, unsigned int order)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    char id[17], json[96];

    for (const unsigned char *p = (const unsigned char *)text; *p; p++)
        hash = (hash ^ *p) * UINT64_C(1099511628211);
    snprintf(id, sizeof(id), "%016" PRIx64, hash);
    snprintf(json, sizeof(json), "{\"n\":1,\"use\":0,\"links\":\"\",\"learned\":%u}", order);
    return kc_embdex_db_set(db, collection, id, text, vector) == 0 &&
        kc_embdex_db_meta_set(db, collection, id, json) == 0;
}

/**
 * Construct a vector whose query cosine is known independent of text wording.
 * @param query Query coordinates normalized to unit length.
 * @param dimension Coordinate count.
 * @param score Desired cosine score.
 * @param output Receives coordinates.
 * @return void
 */
static void kc_fixture_vector(const float *query, size_t dimension,
    double score, float *output)
{
    double side = sqrt((1.0 - score * score) / (1.0 - query[0] * query[0]));

    for (size_t i = 0; i < dimension; i++)
        output[i] = (float)(query[i] * (score - side * query[0]));
    output[0] += (float)side;
}

/**
 * Reopen a fixture and check exact result order and effective configuration.
 * @param path Fixture file.
 * @param first Expected first text.
 * @param also Another related memory.
 * @param count Expected number of returned memories.
 * @return Nonzero on success.
 */
static int kc_ordered(const char *path, const char *first, const char *also,
    size_t count)
{
    kc_funes_t *memory = NULL;
    kc_funes_config_t config;
    kc_probe_t probe = {.wanted = first, .also = also};
    int ok = kc_funes_open(&memory, path) == 0 &&
        kc_funes_get_config(memory, &config) == 0 &&
        config.candidates == 4096 && config.results == 18 &&
        config.recency == 50 && config.reinforcement == 0 &&
        kc_funes_search(memory, "test semantic recency", kc_capture, &probe) == 0 &&
        probe.count == count && probe.wanted_first && probe.found_also;

    if (!ok)
        fprintf(stderr, "recency: expected %s first among %zu, got %zu (first=%d, other=%d)\n",
            first, count, probe.count, probe.wanted_first, probe.found_also);
    kc_funes_close(memory);
    return ok;
}

/**
 * Unrelated intervening records must not change the order of related results.
 * @param path Disposable fixture base path.
 * @return Nonzero if unchanged with 2048 unrelated records and affected by a
 * partially relevant event.
 */
static int kc_relative(const char *path)
{
    const char *older = "First related observation";
    const char *newer = "Latest related observation";
    const char *partial = "Partially related observation";
    const kc_funes_config_t config = {4096, 18, 50, 0};
    kc_funes_t *memory = NULL;
    kc_embdex_db_t *db = NULL;
    float *query = NULL, *vector = NULL;
    double norm = 0;
    size_t dimension = 0;
    char file[1024], control[1024], text[64];
    int ok = 0;

    snprintf(file, sizeof(file), "%s.relative", path);
    snprintf(control, sizeof(control), "%s.relative-control", path);
    if (kc_emb_embed("test semantic recency", &query, &dimension) != 0 ||
        query == NULL || dimension < 2) goto done;
    vector = malloc(dimension * sizeof(*vector));
    if (vector == NULL) goto done;
    for (size_t i = 0; i < dimension; i++) norm += (double)query[i] * query[i];
    norm = sqrt(norm);
    for (size_t i = 0; i < dimension; i++) query[i] = (float)(query[i] / norm);
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_set_config(memory, &config) != 0) goto done;
    kc_funes_close(memory);
    memory = NULL;
    if (kc_embdex_db_open_file(&db, file) != 0) goto done;
    kc_fixture_vector(query, dimension, 0.826, vector);
    if (!kc_seed(db, "funes/memory", older, vector, 1) || kc_embdex_db_save(db, file) != 0)
        goto done;
    kc_fixture_vector(query, dimension, 0.800, vector);
    if (!kc_seed(db, "funes/memory", newer, vector, 2) || kc_embdex_db_save(db, control) != 0)
        goto done;
    kc_embdex_db_close(db);
    db = NULL;
    if (!kc_ordered(control, older, newer, 2) ||
        kc_embdex_db_open_file(&db, file) != 0) goto done;
    for (unsigned int i = 2; i < 2050; i++) {
        snprintf(text, sizeof(text), "Unrelated fixture observation %u", i);
        kc_fixture_vector(query, dimension, 0.34 + 0.31 * ((i * 829U) % 2053U) / 2053.0,
            vector);
        if (!kc_seed(db, "funes/memory", text, vector, i)) goto done;
    }
    kc_fixture_vector(query, dimension, 0.800, vector);
    if (!kc_seed(db, "funes/memory", newer, vector, 2051) || kc_embdex_db_save(db, file) != 0)
        goto done;
    kc_embdex_db_close(db);
    db = NULL;
    if (!kc_ordered(file, older, newer, 2) ||
        kc_embdex_db_open_file(&db, file) != 0) goto done;
    kc_fixture_vector(query, dimension, 0.675, vector);
    if (!kc_seed(db, "funes/memory", partial, vector, 2050) || kc_embdex_db_save(db, file) != 0)
        goto done;
    kc_embdex_db_close(db);
    db = NULL;
    if (!kc_ordered(file, older, newer, 3) ||
        kc_embdex_db_open_file(&db, file) != 0) goto done;
    kc_fixture_vector(query, dimension, 0.720, vector);
    if (!kc_seed(db, "funes/memory", partial, vector, 2050) || kc_embdex_db_save(db, file) != 0)
        goto done;
    kc_embdex_db_close(db);
    db = NULL;
    ok = kc_ordered(file, newer, older, 3);
done:
    free(vector);
    kc_emb_free(query);
    kc_embdex_db_close(db);
    kc_funes_close(memory);
    return ok;
}

/**
 * Count the greatest stored degree without relying on a result budget.
 * @param record Persisted metadata record.
 * @param userdata Receives the greatest degree.
 * @return Zero to continue.
 */
static int kc_degree(const kc_embdex_record_t *record, void *userdata)
{
    size_t *max = userdata;
    const char *p = record->metadata == NULL ? NULL :
        strstr(record->metadata, "\"links\":\"");
    size_t degree = 0;

    if (p != NULL)
        for (p += 9; *p && *p != '"'; p++)
            if (*p == ':') degree++;
    if (degree > *max) *max = degree;
    return 0;
}

/**
 * Verify that file settings control retrieval but never prune links.
 * @param path Disposable fixture base path.
 * @return Nonzero if limits persist and the graph grows beyond four edges.
 */
static int kc_config_test(const char *path)
{
    const char *query = "Which TCP port does the public test server listen on?";
    kc_funes_config_t config = {24, 18, 50, 15};
    kc_funes_t *memory = NULL;
    kc_embdex_db_t *db = NULL;
    kc_probe_t probe = {.wanted = query};
    size_t degree = 0, total = 0;
    char file[1024], text[128];
    int ok = 0;

    snprintf(file, sizeof(file), "%s.config", path);
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_set_config(memory, &config) != 0) goto done;
    for (unsigned int i = 8000; i < 8014; i++) {
        snprintf(text, sizeof(text), "The public test server listens on TCP port %u.", i);
        if (kc_funes_learn(memory, text) != 0) goto done;
    }
    if (kc_funes_search(memory, query, kc_capture, &probe) != 0 ||
        probe.count != 14) goto done;
    config = (kc_funes_config_t){2, 3, 50, 15};
    if (kc_funes_set_config(memory, &config) != KC_FUNES_EINVAL) goto done;
    config.results = 1;
    if (kc_funes_set_config(memory, &config) != 0) goto done;
    kc_funes_close(memory);
    memory = NULL;
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_get_config(memory, &config) != 0 ||
        config.candidates != 2 || config.results != 1) goto done;
    probe.count = 0;
    if (kc_funes_search(memory, query, kc_capture, &probe) != 0 ||
        probe.count != 1) goto done;
    kc_funes_close(memory);
    memory = NULL;
    ok = kc_embdex_db_open_file(&db, file) == 0 &&
        kc_embdex_db_records(db, "funes/memory", NULL, 0, 32,
            kc_degree, &degree, &total) == 0 && degree > 4;
done:
    kc_embdex_db_close(db);
    kc_funes_close(memory);
    return ok;
}

/**
 * Recover a memory through a strong neighbor, below direct similarity.
 * @param path Disposable fixture base path.
 * @return Nonzero if the linked recall works.
 */
static int kc_links(const char *path)
{
    const char *text = "D\xc3\xb3nde dice KaisarCode c\xc3\xb3mo publicar software?";
    kc_funes_t *memory = NULL;
    kc_probe_t probe = {.wanted = KC_BRANCH};
    char file[1024];
    int ok = 0;

    snprintf(file, sizeof(file), "%s.links", path);
    if (kc_funes_open(&memory, file) == 0 &&
        kc_funes_learn(memory, KC_BRANCH) == 0 &&
        kc_funes_learn(memory, KC_QUERY) == 0) {
        kc_funes_close(memory);
        memory = NULL;
        ok = kc_funes_open(&memory, file) == 0 &&
            kc_funes_search(memory, text, kc_capture, &probe) == 0 &&
            probe.count == 2 && probe.found;
    }
    kc_funes_close(memory);
    return ok;
}

/**
 * Ensure a failed save does not deliver a successful interaction.
 * @param path Disposable base path.
 * @return Nonzero if persistence failure propagated.
 */
static int kc_failure(const char *path)
{
    kc_funes_t *memory = NULL;
    kc_probe_t probe = {.wanted = KC_BRANCH};
    char name[1024];
    int ok = 0;

    snprintf(name, sizeof(name), "%s.missing/file", path);
    if (kc_funes_open(&memory, name) == 0) {
        ok = kc_funes_search(memory, KC_BRANCH, kc_capture, &probe)
            == KC_FUNES_ESTORE && probe.count == 0 &&
            kc_funes_search(memory, KC_BRANCH, kc_capture, &probe)
            == KC_FUNES_EINVAL;
    }
    kc_funes_close(memory);
    return ok;
}

/**
 * Reject a legacy prototype file without replacing it.
 * @param path Disposable base path.
 * @return Nonzero if legacy data survives the rejection.
 */
static int kc_legacy(const char *path)
{
    kc_embdex_db_t *db = NULL;
    kc_funes_t *memory = NULL;
    char name[1024];
    const float vector[] = {1.0f, 0.0f};
    int ok = 0;

    snprintf(name, sizeof(name), "%s.legacy", path);
    if (kc_embdex_db_open_file(&db, name) == 0 &&
        kc_embdex_db_collection(db, "tr2/agent/project", "fixture", 2,
            KC_HNSW_METRIC_COSINE) == 0 &&
        kc_embdex_db_set(db, "tr2/agent/project", "one", "legacy", vector) == 0 &&
        kc_embdex_db_save(db, name) == 0) {
        kc_embdex_db_close(db);
        db = NULL;
        ok = kc_funes_open(&memory, name) == KC_FUNES_EFORMAT &&
            kc_embdex_db_open_file(&db, name) == 0 &&
            kc_embdex_db_dimension(db, "tr2/agent/project") == 2;
    }
    kc_embdex_db_close(db);
    db = NULL;
    if (ok) {
        snprintf(name, sizeof(name), "%s.foreign-empty", path);
        ok = kc_embdex_db_open(&db, NULL, 0) == 0 &&
            kc_embdex_db_save(db, name) == 0 &&
            kc_funes_open(&memory, name) == KC_FUNES_EFORMAT;
    }
    kc_funes_close(memory);
    kc_embdex_db_close(db);
    return ok;
}

/**
 * Preserve the compatible prototype namespace without rewriting its format.
 * @param path Existing Funes fixture used to read the embedding identity.
 * @return Nonzero if the old and new identifiers remain isolated.
 */
static int kc_compatible(const char *path)
{
    const char *legacy = "tr3/memory", *current = "funes/memory", *space = NULL;
    const char *text = "A previously learned fact.";
    kc_embdex_db_t *source = NULL, *db = NULL;
    kc_funes_t *memory = NULL;
    kc_probe_t probe = {.wanted = text};
    float *vector = NULL;
    size_t dimension = 0;
    char file[1024];
    int ok = 0;

    snprintf(file, sizeof(file), "%s.compatible", path);
    if (kc_embdex_db_open_file(&source, path) != 0 ||
        kc_embdex_db_collection_count(source) != 1 ||
        kc_embdex_db_meta_get(source, current, "space", &space) != 0 ||
        space == NULL || kc_emb_embed(text, &vector, &dimension) != 0 ||
        kc_embdex_db_open_file(&db, file) != 0 ||
        kc_embdex_db_collection(db, legacy, kc_emb_version(), dimension,
            KC_HNSW_METRIC_COSINE) != 0 ||
        kc_embdex_db_meta_set(db, legacy, "space", space) != 0 ||
        !kc_seed(db, legacy, text, vector, 1) ||
        kc_embdex_db_meta_set(db, legacy, "learn-order", "{\"n\":1}") != 0 ||
        kc_embdex_db_save(db, file) != 0) goto done;
    kc_embdex_db_close(db);
    db = NULL;
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_search(memory, text, kc_capture, &probe) != 0 || !probe.found ||
        kc_funes_learn(memory, "A new memory in the older file.") != 0) goto done;
    kc_funes_close(memory);
    memory = NULL;
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_get(memory, "A new memory in the older file.", NULL, NULL) != 0)
        goto done;
    kc_funes_close(memory);
    memory = NULL;
    if (kc_embdex_db_open_file(&db, file) != 0 ||
        kc_embdex_db_collection_count(db) != 1 ||
        kc_embdex_db_dimension(db, legacy) != dimension ||
        kc_embdex_db_collection(db, current, kc_emb_version(), dimension,
            KC_HNSW_METRIC_COSINE) != 0 ||
        kc_embdex_db_save(db, file) != 0) goto done;
    kc_embdex_db_close(db);
    db = NULL;
    ok = kc_funes_open(&memory, file) == KC_FUNES_EFORMAT;
done:
    kc_funes_close(memory);
    kc_embdex_db_close(db);
    kc_embdex_db_close(source);
    kc_emb_free(vector);
    return ok;
}

/**
 * Check exact changes, page boundaries, persistence and isolation.
 * @param path Disposable fixture base path.
 * @return Nonzero if management did not simulate recall or touch a second file.
 */
static int kc_crud_test(const char *path)
{
    const char *corrected = "La rama de desarrollo de KaisarCode se llama slave.\nRegla vigente.";
    kc_funes_t *memory = NULL, *other = NULL;
    kc_embdex_db_t *db = NULL;
    kc_probe_t probe = {.wanted = corrected, .also = KC_QUERY};
    char file[1024], separate[1024];
    const char *trace = NULL;
    size_t refs[2] = {0}, total = 0;
    int ok = 0;

    snprintf(file, sizeof(file), "%s.crud", path);
    snprintf(separate, sizeof(separate), "%s.separate", path);
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_open(&other, separate) != 0 ||
        kc_funes_get(memory, KC_BRANCH, NULL, NULL) != KC_FUNES_NOT_FOUND ||
        kc_funes_list(memory, 0, 1, kc_capture, &probe) != 0 ||
        probe.count != 0 ||
        kc_funes_forget(memory, KC_BRANCH) != KC_FUNES_NOT_FOUND ||
        kc_funes_learn(memory, KC_BRANCH) != 0 ||
        kc_funes_learn(memory, KC_BRANCH) != 0 ||
        kc_funes_learn(memory, KC_QUERY) != 0 ||
        kc_funes_learn(other, KC_BRANCH) != 0 ||
        kc_funes_revise(memory, KC_BRANCH, KC_QUERY) != KC_FUNES_EXISTS ||
        kc_funes_revise(memory, KC_BRANCH, KC_BRANCH) != 0 ||
        kc_funes_revise(memory, KC_BRANCH, "  ") != KC_FUNES_EINVAL ||
        kc_funes_revise(memory, KC_BRANCH, corrected) != 0 ||
        kc_funes_get(memory, KC_BRANCH, NULL, NULL) != KC_FUNES_NOT_FOUND ||
        kc_funes_get(other, KC_BRANCH, NULL, NULL) != 0 ||
        kc_funes_get(other, corrected, NULL, NULL) != KC_FUNES_NOT_FOUND ||
        kc_funes_get(memory, corrected, kc_capture, &probe) != 0 ||
        !probe.found || probe.count != 1) goto done;
    kc_funes_close(memory);
    memory = NULL;
    if (kc_embdex_db_open_file(&db, file) != 0 ||
        kc_embdex_db_meta_get(db, "funes/memory", "searches", &trace) != 0 ||
        trace != NULL || kc_embdex_db_records(db, "funes/memory",
            "{\"n\":2,\"learned\":1}", 0, 1, kc_record, refs, &total) != 0 ||
        total != 1 || refs[0] != 1) goto done;
    kc_embdex_db_close(db);
    db = NULL;
    probe = (kc_probe_t){.wanted = corrected, .also = KC_QUERY};
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_list(memory, 0, 1, kc_capture, &probe) != 0 ||
        probe.count != 1 ||
        kc_funes_list(memory, 1, 1, kc_capture, &probe) != 0 ||
        probe.count != 2 || !probe.found || !probe.found_also ||
        kc_funes_list(memory, 2, 1, kc_capture, &probe) != 0 ||
        probe.count != 2 ||
        kc_funes_forget(memory, corrected) != 0 ||
        kc_funes_forget(memory, corrected) != KC_FUNES_NOT_FOUND) goto done;
    kc_funes_close(memory);
    memory = NULL;
    refs[0] = 0;
    if (kc_embdex_db_open_file(&db, file) != 0 ||
        kc_embdex_db_records(db, "funes/memory", "{\"links\":\"\"}", 0, 2,
            kc_record, refs, &total) != 0 || total != 1 || refs[0] != 1 ||
        kc_funes_open(&memory, file) != 0) goto done;
    probe = (kc_probe_t){.wanted = corrected, .also = KC_QUERY};
    ok = kc_funes_search(memory, corrected, kc_capture, &probe) == 0 &&
        !probe.found && kc_funes_get(memory, KC_QUERY, NULL, NULL) == 0 &&
        kc_funes_get(other, KC_BRANCH, NULL, NULL) == 0;
done:
    kc_funes_close(memory);
    kc_funes_close(other);
    kc_embdex_db_close(db);
    return ok;
}

/**
 * Exercise both public commands and both MCP tools against the same file.
 * @param path Disposable base path with shell-safe characters only.
 * @return Nonzero for valid protocol and shared persistence.
 */
static int kc_surface_test(const char *path)
{
    char db[1024], input[1024], output[1024], cmd[3200], line[16384];
    FILE *stream;
    int ok = 0;

    snprintf(db, sizeof(db), "%s.surface", path);
    snprintf(input, sizeof(input), "%s.input", path);
    snprintf(output, sizeof(output), "%s.output", path);
    const char *invalid[] = {
        "--results", "--unknown 8", "-r -1", "-c 999999999999999999999999",
        "24 18", "-f 2 --reinforcement 3", "--results 28 --candidates 27"
    };

    snprintf(cmd, sizeof(cmd),
        KC_TEST_CLI " config %s --recency 50 --results 16"
        " --reinforcement 15 --candidates 24", db);
    if (system(cmd) != 0) return 0;
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " config %s -r 55 -c 26 -n 17 -f 10", db);
    if (system(cmd) != 0) return 0;
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " config %s --results 18", db);
    if (system(cmd) != 0) return 0;
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        snprintf(cmd, sizeof(cmd), KC_TEST_CLI " config %s %s" KC_TEST_OUTPUT,
            db, invalid[i]);
        if (system(cmd) <= 0) return 0;
    }
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " config %s > %s", db, output);
    if (system(cmd) != 0) return 0;
    stream = fopen(output, "rb");
    if (stream == NULL) return 0;
    ok = fgets(line, sizeof(line), stream) != NULL && strstr(line, "candidates=26") &&
        fgets(line, sizeof(line), stream) != NULL && strstr(line, "results=18") &&
        fgets(line, sizeof(line), stream) != NULL && strstr(line, "recency=55") &&
        fgets(line, sizeof(line), stream) != NULL && strstr(line, "reinforcement=10");
    fclose(stream);
    if (!ok) return 0;
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " learn %s \"%s\" > %s",
        db, KC_BRANCH, output);
    if (system(cmd) != 0) return 0;
    stream = fopen(output, "rb");
    if (stream == NULL) return 0;
    ok = fgetc(stream) == EOF && feof(stream);
    fclose(stream);
    if (!ok) return 0;
    if (system(cmd) != 0) return 0;
    stream = fopen(output, "rb");
    if (stream == NULL) return 0;
    ok = fgetc(stream) == EOF && feof(stream);
    fclose(stream);
    if (!ok) return 0;
    stream = fopen(input, "wb");
    if (stream == NULL) return 0;
    fputs("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\","
        "\"params\":{\"protocolVersion\":\"2025-06-18\",\"clientInfo\":"
        "{\"name\":\"test\",\"version\":\"1\"},\"capabilities\":{}}}\n"
        "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\","
        "\"params\":{\"name\":\"search\",\"arguments\":"
        "{\"text\":\"En qu\\u00e9 rama desarrolla KaisarCode?\"}}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\","
        "\"params\":{\"name\":\"learn\",\"arguments\":"
        "{\"text\":\"En qu\\u00e9 rama desarrolla KaisarCode?\"}}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\","
        "\"params\":{\"name\":\"search\",\"arguments\":"
        "{\"text\":\"No guardar\",\"path\":\"untrusted\"}}}\n",
        stream);
    if (fclose(stream) != 0) return 0;
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " mcp %s < %s > %s",
        db, input, output);
    if (system(cmd) != 0) return 0;
    stream = fopen(output, "rb");
    if (stream == NULL) return 0;
    ok = fgets(line, sizeof(line), stream) != NULL &&
            strstr(line, "\"id\":1") && strstr(line, "\"protocolVersion\"") &&
        fgets(line, sizeof(line), stream) != NULL &&
            strstr(line, "\"id\":2") && strstr(line, "\"name\":\"search\"") &&
            strstr(line, "\"name\":\"learn\"") &&
        fgets(line, sizeof(line), stream) != NULL &&
            strstr(line, "\"id\":3") && strstr(line, KC_BRANCH) &&
        fgets(line, sizeof(line), stream) != NULL &&
            strstr(line, "\"id\":4") && strstr(line, "\"isError\":false") &&
            strstr(line, "\"content\":[]") && strstr(line, KC_BRANCH) == NULL &&
        fgets(line, sizeof(line), stream) != NULL &&
            strstr(line, "\"id\":5") && strstr(line, "-32602") &&
        fgets(line, sizeof(line), stream) == NULL;
    fclose(stream);
    if (!ok) return 0;
    snprintf(cmd, sizeof(cmd),
        KC_TEST_CLI " search %s \"En que rama desarrolla KaisarCode?\" > %s",
        db, output);
    if (system(cmd) != 0) return 0;
    stream = fopen(output, "rb");
    if (stream == NULL) return 0;
    ok = 0;
    while (fgets(line, sizeof(line), stream) != NULL)
        if (strstr(line, KC_QUERY) != NULL) ok = 1;
    fclose(stream);
    return ok;
}

/**
 * Exercise administrative CLI output and tools on a disposable store.
 * @param path Disposable fixture base path.
 * @return Nonzero if CLI and MCP expose the same exact operations.
 */
static int kc_crud_surface(const char *path)
{
    char db[1024], input[1024], output[1024], cmd[3300], line[4096];
    const char *original = "The old record is blue.";
    FILE *stream;
    int ok;

    snprintf(db, sizeof(db), "%s.crudcli", path);
    snprintf(input, sizeof(input), "%s.crudin", path);
    snprintf(output, sizeof(output), "%s.crudout", path);
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " learn %s \"%s\"", db, original);
    if (system(cmd) != 0) return 0;
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " list %s 0 1 > %s", db, output);
    if (system(cmd) != 0) return 0;
    stream = fopen(output, "rb");
    if (stream == NULL) return 0;
    ok = fgets(line, sizeof(line), stream) != NULL &&
        strstr(line, "\"The old record is blue.\"") != NULL &&
        fgets(line, sizeof(line), stream) == NULL;
    fclose(stream);
    if (!ok) return 0;
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " revise %s \"%s\" \"The record is blue.\"",
        db, original);
    if (system(cmd) != 0) return 0;
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " get %s \"The record is blue.\" > %s",
        db, output);
    if (system(cmd) != 0) return 0;
    stream = fopen(output, "rb");
    if (stream == NULL) return 0;
    ok = fgets(line, sizeof(line), stream) != NULL &&
        strstr(line, "\"The record is blue.\"") != NULL;
    fclose(stream);
    if (!ok) return 0;
    stream = fopen(input, "wb");
    if (stream == NULL) return 0;
    fputs("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\","
        "\"params\":{\"protocolVersion\":\"2025-06-18\"}}\n"
        "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\","
        "\"params\":{\"name\":\"get\",\"arguments\":{\"text\":\"The record is blue.\"}}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\","
        "\"params\":{\"name\":\"revise\",\"arguments\":{\"text\":\"The record is blue.\","
        "\"replacement\":\"The record is green.\\nConfirmed.\"}}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\","
        "\"params\":{\"name\":\"list\",\"arguments\":{\"offset\":0,\"limit\":1}}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\","
        "\"params\":{\"name\":\"forget\",\"arguments\":{\"text\":\"The record is green.\\nConfirmed.\"}}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\","
        "\"params\":{\"name\":\"get\",\"arguments\":{\"text\":\"The record is green.\\nConfirmed.\"}}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\","
        "\"params\":{\"name\":\"list\",\"arguments\":{\"offset\":0,\"limit\":1,\"path\":\"elsewhere\"}}}\n",
        stream);
    if (fclose(stream) != 0) return 0;
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " mcp %s < %s > %s", db, input, output);
    if (system(cmd) != 0) return 0;
    stream = fopen(output, "rb");
    if (stream == NULL) return 0;
    ok = fgets(line, sizeof(line), stream) != NULL && strstr(line, "\"id\":1") &&
        fgets(line, sizeof(line), stream) != NULL && strstr(line, "\"id\":2") &&
            strstr(line, "\"name\":\"get\"") && strstr(line, "\"name\":\"list\"") &&
            strstr(line, "\"name\":\"revise\"") && strstr(line, "\"name\":\"forget\"") &&
        fgets(line, sizeof(line), stream) != NULL && strstr(line, "\"id\":3") &&
            strstr(line, "\"text\":\"The record is blue.\"") &&
        fgets(line, sizeof(line), stream) != NULL && strstr(line, "\"id\":4") &&
            strstr(line, "\"isError\":false") &&
        fgets(line, sizeof(line), stream) != NULL && strstr(line, "\"id\":5") &&
            strstr(line, "The record is green.\\nConfirmed.") &&
        fgets(line, sizeof(line), stream) != NULL && strstr(line, "\"id\":6") &&
            strstr(line, "\"isError\":false") &&
        fgets(line, sizeof(line), stream) != NULL && strstr(line, "\"id\":7") &&
            strstr(line, "Memory not found.") &&
        fgets(line, sizeof(line), stream) != NULL && strstr(line, "\"id\":8") &&
            strstr(line, "-32602") && fgets(line, sizeof(line), stream) == NULL;
    fclose(stream);
    if (!ok) return 0;
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " forget %s \"%s\"" KC_TEST_OUTPUT,
        db, original);
    return system(cmd) > 0;
}

/**
 * Check the startup output and reject a memory argument without opening it.
 * @param path Disposable fixture base path.
 * @return Nonzero if the standalone prompt contract holds.
 */
static int kc_init_test(const char *path)
{
    char db[1024], output[1024], cmd[2200], prompt[4096];
    FILE *stream;
    size_t length;
    int complete;

    snprintf(db, sizeof(db), "%s.initdb", path);
    snprintf(output, sizeof(output), "%s.prompt", path);
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " init > %s", output);
    if (system(cmd) != 0) return 0;
    stream = fopen(output, "rb");
    if (stream == NULL) return 0;
    length = fread(prompt, 1, sizeof(prompt) - 1, stream);
    complete = feof(stream) && !ferror(stream);
    fclose(stream);
    prompt[length] = 0;
    if (!complete || !strstr(prompt, "# Funes memory workflow") ||
        !strstr(prompt, "Adopt this workflow silently.") ||
        !strstr(prompt, "Do not quote, retell, or summarize it") ||
        !strstr(prompt, "request, acknowledge briefly and wait.") ||
        !strstr(prompt, "funes search FILE QUERY") ||
        !strstr(prompt, "funes learn FILE TEXT") ||
        !strstr(prompt, "funes revise FILE TEXT REPLACEMENT") ||
        !strstr(prompt, "funes forget FILE TEXT") ||
        strstr(prompt, "orchestrator.db")) return 0;
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " init %s" KC_TEST_OUTPUT, db);
    if (system(cmd) <= 0) return 0;
    stream = fopen(db, "rb");
    if (stream == NULL) return 1;
    fclose(stream);
    return 0;
}

/**
 * Run all focused contract checks.
 * @param argc Argument count.
 * @param argv Contains the disposable memory path.
 * @return Process exit status.
 */
int main(int argc, char **argv)
{
    if (argc != 2 || strlen(argv[1]) >= 900 ||
        argv[1][strspn(argv[1],
            "./-0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_")])
        return EXIT_FAILURE;
    int version = strcmp(kc_funes_version(), KC_FUNES_VERSION) == 0;
    int help = system(KC_TEST_CLI " -h" KC_TEST_OUTPUT) == 0 &&
        system(KC_TEST_CLI " --help" KC_TEST_OUTPUT) == 0 &&
        system(KC_TEST_CLI " -v" KC_TEST_OUTPUT) == 0 &&
        system(KC_TEST_CLI " --version" KC_TEST_OUTPUT) == 0 &&
        system(KC_TEST_CLI " config -h" KC_TEST_OUTPUT) == 0 &&
        system(KC_TEST_CLI " config --help" KC_TEST_OUTPUT) == 0 &&
        system(KC_TEST_CLI " --unknown" KC_TEST_OUTPUT) > 0 &&
        kc_init_test(argv[1]);
    int graph = kc_memory_test(argv[1]) && kc_links(argv[1]) &&
        kc_examples(argv[1]) && kc_recent(argv[1]);
    int config = kc_config_test(argv[1]);
    int relative = kc_relative(argv[1]);
    int memory = graph && config && relative;
    if (!memory)
        fprintf(stderr, "memory: graph=%d configuration=%d semantic recency=%d\n",
            graph, config, relative);
    int failure = kc_failure(argv[1]) && kc_legacy(argv[1]) && kc_compatible(argv[1]);
    int surface = kc_surface_test(argv[1]) && kc_crud_surface(argv[1]);
    int crud = kc_crud_test(argv[1]);
    int failed = !version + !help + !memory + !failure + !surface + !crud;

    printf("[%s] library: version matches manifest\n", version ? "PASS" : "FAIL");
    printf("[%s] CLI: help, startup prompt and invalid arguments\n",
        help ? "PASS" : "FAIL");
    printf("[%s] memory: learn, search traces, recency, graph and file isolation\n",
        memory ? "PASS" : "FAIL");
    printf("[%s] memory: format compatibility, mixed stores and failed writes\n",
        failure ? "PASS" : "FAIL");
    printf("[%s] CLI and MCP: shared memory and pinned file\n",
        surface ? "PASS" : "FAIL");
    printf("[%s] memory: exact CRUD, pagination, graph repair and isolation\n",
        crud ? "PASS" : "FAIL");
    printf("6 tests run, %d failed\n", failed);
    return failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
