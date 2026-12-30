/**
 * test.c - Funes.
 * Summary: Exercise natural text, persistence and both public surfaces.
 *
 * Author: KaisarCode
 * Website: https://kaisarcode.com
 * License: https://www.gnu.org/licenses/lgpl-3.0.html
 */

#include "libfunes.h"
#include "libembdex.h"
#include "libemb.h"
#include "libhnsw.h"

#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#define KC_TEST_CLI "funes.exe"
#define KC_TEST_OUTPUT " > NUL 2>&1"
#else
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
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
 * @param text Original reference.
 * @param vector Fixture coordinates.
 * @param order Learning event number.
 * @return Nonzero on success.
 */
static int kc_seed(kc_embdex_db_t *db, const char *text, const float *vector,
    unsigned int order)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    char id[17], json[96];

    for (const unsigned char *p = (const unsigned char *)text; *p; p++)
        hash = (hash ^ *p) * UINT64_C(1099511628211);
    snprintf(id, sizeof(id), "%016" PRIx64, hash);
    snprintf(json, sizeof(json), "{\"n\":1,\"use\":0,\"links\":\"\",\"learned\":%u}", order);
    return kc_embdex_db_set(db, "funes/memory", id, text, vector) == 0 &&
        kc_embdex_db_meta_set(db, "funes/memory", id, json) == 0;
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
 * Compute a fixture record key using Funes exact identity.
 * @param text Original text.
 * @param id Receives a hexadecimal key.
 * @return void
 */
static void kc_fixture_id(const char *text, char *id)
{
    uint64_t hash = UINT64_C(14695981039346656037);

    for (const unsigned char *p = (const unsigned char *)text; *p; p++)
        hash = (hash ^ *p) * UINT64_C(1099511628211);
    snprintf(id, 17, "%016" PRIx64, hash);
}

/**
 * Set two deterministic fixture edges without learning from the query.
 * @param db Fixture store.
 * @param name Origin text.
 * @param order Learning order.
 * @param first First destination.
 * @param weight First weight.
 * @param second Optional second destination.
 * @param other Second weight.
 * @return Nonzero on success.
 */
static int kc_fixture_edges(kc_embdex_db_t *db, const char *name, unsigned int order,
    const char *first, unsigned int weight, const char *second, unsigned int other)
{
    char id[17], a[17], b[17], links[96], json[192];

    kc_fixture_id(name, id);
    kc_fixture_id(first, a);
    if (second != NULL) {
        kc_fixture_id(second, b);
        snprintf(links, sizeof(links), "%s:%u,%s:%u", a, weight, b, other);
    } else snprintf(links, sizeof(links), "%s:%u", a, weight);
    snprintf(json, sizeof(json),
        "{\"n\":1,\"use\":0,\"links\":\"%s\",\"learned\":%u}", links, order);
    return kc_embdex_db_meta_set(db, "funes/memory", id, json) == 0;
}

/**
 * Check an edge weight through persisted metadata.
 * @param db Open fixture store.
 * @param from Origin text.
 * @param to Destination text.
 * @param weight Expected weight.
 * @return Nonzero if the exact edge weight matches.
 */
static int kc_fixture_weight(kc_embdex_db_t *db, const char *from, const char *to,
    unsigned int weight)
{
    char id[17], target[17], token[64];
    const char *value = NULL, *p;

    kc_fixture_id(from, id);
    kc_fixture_id(to, target);
    if (kc_embdex_db_meta_get(db, "funes/memory", id, &value) != 0 || value == NULL)
        return 0;
    snprintf(token, sizeof(token), "%s:%u", target, weight);
    p = strstr(value, token);
    return p != NULL && (p[strlen(token)] == ',' || p[strlen(token)] == '"');
}

/**
 * Verify an exact returned-record use count.
 * @param db Open fixture store.
 * @param text Memory text.
 * @param count Expected uses.
 * @return Nonzero if the use count matches.
 */
static int kc_fixture_uses(kc_embdex_db_t *db, const char *text, unsigned int count)
{
    char id[17], token[64];
    const char *value = NULL;

    kc_fixture_id(text, id);
    snprintf(token, sizeof(token), "\"use\":%u,", count);
    return kc_embdex_db_meta_get(db, "funes/memory", id, &value) == 0 &&
        value != NULL && strstr(value, token) != NULL;
}

typedef struct {
    const char **names;
    size_t count;
    unsigned int mask;
    size_t returned;
} kc_activation_probe_t;

/**
 * Capture each distinct result by its fixture identity.
 * @param text Returned text.
 * @param userdata Activation probe.
 * @return void
 */
static void kc_activation_capture(const char *text, void *userdata)
{
    kc_activation_probe_t *probe = userdata;

    probe->returned++;
    for (size_t i = 0; i < probe->count; i++)
        if (strcmp(text, probe->names[i]) == 0) probe->mask |= 1U << i;
}

/**
 * Verify multi-root activation, two hops, ranking and path reinforcement.
 * @param path Disposable base path.
 * @return Nonzero if bounded graph recall matches the fixture.
 */
static int kc_activation_test(const char *path)
{
    const char *names[] = {"root A", "root B", "weak direct",
        "first A", "first B", "second shared", "third excluded"};
    const double scores[] = {0.99, 0.91, 0.67, 0.2, 0.2, 0.2, 0.2};
    const kc_funes_config_t config = {5, 5, 0, 0};
    kc_activation_probe_t probe = {names, 7, 0, 0};
    kc_funes_t *memory = NULL;
    kc_embdex_db_t *db = NULL;
    const char *cue = "test spreading activation";
    float *query = NULL, *vector = NULL;
    size_t dimension = 0;
    double norm = 0.0;
    char file[1024];
    int ok = 0;

    snprintf(file, sizeof(file), "%s.activation", path);
    if (kc_funes_open(&memory, file) != 0 || kc_funes_set_config(memory, &config) != 0 ||
        kc_emb_embed(cue, &query, &dimension) != 0 || dimension < 2) goto done;
    kc_funes_close(memory);
    memory = NULL;
    vector = malloc(dimension * sizeof(*vector));
    if (vector == NULL) goto done;
    for (size_t i = 0; i < dimension; i++) norm += (double)query[i] * query[i];
    norm = sqrt(norm);
    for (size_t i = 0; i < dimension; i++) query[i] = (float)(query[i] / norm);
    if (kc_embdex_db_open_file(&db, file) != 0) goto done;
    for (size_t i = 0; i < 7; i++) {
        kc_fixture_vector(query, dimension, scores[i], vector);
        if (!kc_seed(db, names[i], vector, (unsigned int)i + 1)) goto done;
    }
    if (!kc_fixture_edges(db, names[0], 1, names[3], 100, NULL, 0) ||
        !kc_fixture_edges(db, names[1], 2, names[4], 100, NULL, 0) ||
        !kc_fixture_edges(db, names[3], 4, names[5], 100, names[0], 100) ||
        !kc_fixture_edges(db, names[4], 5, names[5], 200, NULL, 0) ||
        !kc_fixture_edges(db, names[5], 6, names[6], 100, NULL, 0) ||
        kc_embdex_db_save(db, file) != 0) goto done;
    kc_embdex_db_close(db);
    db = NULL;
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_search(memory, cue, kc_activation_capture, &probe) != 0 ||
        probe.returned != 5 || probe.mask != 0x3bU) goto done;
    kc_funes_close(memory);
    memory = NULL;
    if (kc_embdex_db_open_file(&db, file) != 0) goto done;
    ok = kc_fixture_weight(db, names[0], names[3], 101) &&
        kc_fixture_weight(db, names[1], names[4], 101) &&
        kc_fixture_weight(db, names[3], names[5], 101) &&
        kc_fixture_weight(db, names[4], names[5], 200) &&
        kc_fixture_weight(db, names[3], names[0], 100) &&
        kc_fixture_weight(db, names[5], names[6], 100) &&
        kc_fixture_uses(db, names[2], 0) && kc_fixture_uses(db, names[5], 1) &&
        kc_fixture_uses(db, names[6], 0);
    if (!ok) goto done;
    kc_embdex_db_close(db);
    db = NULL;
    {
        const kc_funes_config_t limited = {5, 3, 0, 0};
        const kc_funes_config_t exact = {5, 1, 0, 0};

        probe = (kc_activation_probe_t){names, 7, 0, 0};
        ok = kc_funes_open(&memory, file) == 0 &&
            kc_funes_set_config(memory, &limited) == 0 &&
            kc_funes_search(memory, cue, kc_activation_capture, &probe) == 0 &&
            probe.returned == 3 && probe.mask == 0x0bU &&
            kc_funes_set_config(memory, &exact) == 0;
        if (!ok) goto done;
        probe = (kc_activation_probe_t){names, 7, 0, 0};
        ok = kc_funes_search(memory, names[6], kc_activation_capture, &probe) == 0 &&
            probe.returned == 1 && probe.mask == 0x40U;
    }
done:
    if (!ok) fprintf(stderr, "activation: returned=%zu mask=%x\n",
        probe.returned, probe.mask);
    free(vector);
    kc_emb_free(query);
    kc_embdex_db_close(db);
    kc_funes_close(memory);
    return ok;
}

/**
 * Reproduce the contextual recall experiment with actual stored embeddings.
 * @param path Disposable base path.
 * @return Nonzero if contextual links exclude the unrelated record.
 */
static int kc_context_test(const char *path)
{
    const char *names[] = {
        "El proyecto ficticio Nimbo tiene una ventana de publicaci\xc3\xb3n "
            "exclusivamente los mi\xc3\xa9rcoles a las 14:37.",
        "La responsable de autorizar releases del proyecto ficticio Nimbo es Vera Salcedo.",
        "El entorno de homologaci\xc3\xb3n (staging) del proyecto ficticio Nimbo "
            "se llama Aguamarina.",
        "El proyecto ficticio Duna usa el color coral en su interfaz y sus despliegues "
            "son los lunes."
    };
    const char *cue = "Nimbo publicaci\xc3\xb3n responsable de releases entorno "
        "homologaci\xc3\xb3n";
    kc_activation_probe_t probe = {names, 4, 0, 0};
    kc_funes_t *memory = NULL;
    kc_embdex_db_t *db = NULL;
    char file[1024], id[17];
    const char *meta = NULL;
    int ok = 0;

    snprintf(file, sizeof(file), "%s.context", path);
    if (kc_funes_open(&memory, file) != 0) goto done;
    for (size_t i = 0; i < 4; i++)
        if (kc_funes_learn(memory, names[i]) != 0) goto done;
    if (kc_funes_search(memory, "Nimbo", kc_activation_capture, &probe) != 0 ||
        probe.mask != 0x5U) goto done;
    probe = (kc_activation_probe_t){names, 4, 0, 0};
    if (kc_funes_search(memory, cue, kc_activation_capture, &probe) != 0 ||
        (probe.mask & 0x7U) != 0x7U) goto done;
    kc_funes_close(memory);
    memory = NULL;
    if (kc_embdex_db_open_file(&db, file) != 0) goto done;
    kc_fixture_id(names[3], id);
    if (kc_embdex_db_meta_get(db, "funes/memory", id, &meta) != 0 || meta == NULL ||
        strstr(meta, "\"links\":\"\"") == NULL ||
        !kc_fixture_weight(db, names[0], names[1], 1) ||
        !kc_fixture_weight(db, names[1], names[0], 1)) goto done;
    kc_embdex_db_close(db);
    db = NULL;
    probe = (kc_activation_probe_t){names, 4, 0, 0};
    ok = kc_funes_open(&memory, file) == 0 &&
        kc_funes_search(memory, "Nimbo", kc_activation_capture, &probe) == 0 &&
        probe.returned == 3 && probe.mask == 0x7U;
done:
    if (!ok) fprintf(stderr, "context: returned=%zu mask=%x\n", probe.returned, probe.mask);
    kc_embdex_db_close(db);
    kc_funes_close(memory);
    return ok;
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
    if (!kc_seed(db, older, vector, 1) || kc_embdex_db_save(db, file) != 0)
        goto done;
    kc_fixture_vector(query, dimension, 0.800, vector);
    if (!kc_seed(db, newer, vector, 2) || kc_embdex_db_save(db, control) != 0)
        goto done;
    kc_embdex_db_close(db);
    db = NULL;
    if (!kc_ordered(control, older, newer, 2) ||
        kc_embdex_db_open_file(&db, file) != 0) goto done;
    for (unsigned int i = 2; i < 2050; i++) {
        snprintf(text, sizeof(text), "Unrelated fixture observation %u", i);
        kc_fixture_vector(query, dimension, 0.34 + 0.31 * ((i * 829U) % 2053U) / 2053.0,
            vector);
        if (!kc_seed(db, text, vector, i)) goto done;
    }
    kc_fixture_vector(query, dimension, 0.800, vector);
    if (!kc_seed(db, newer, vector, 2051) || kc_embdex_db_save(db, file) != 0)
        goto done;
    kc_embdex_db_close(db);
    db = NULL;
    if (!kc_ordered(file, older, newer, 2) ||
        kc_embdex_db_open_file(&db, file) != 0) goto done;
    kc_fixture_vector(query, dimension, 0.675, vector);
    if (!kc_seed(db, partial, vector, 2050) || kc_embdex_db_save(db, file) != 0)
        goto done;
    kc_embdex_db_close(db);
    db = NULL;
    if (!kc_ordered(file, older, newer, 3) ||
        kc_embdex_db_open_file(&db, file) != 0) goto done;
    kc_fixture_vector(query, dimension, 0.720, vector);
    if (!kc_seed(db, partial, vector, 2050) || kc_embdex_db_save(db, file) != 0)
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
 * Reject a foreign collection without replacing it.
 * @param path Disposable base path.
 * @return Nonzero if the foreign file survives the rejection.
 */
static int kc_foreign(const char *path)
{
    kc_embdex_db_t *db = NULL;
    kc_funes_t *memory = NULL;
    char name[1024];
    const float vector[] = {1.0f, 0.0f};
    int ok = 0;

    snprintf(name, sizeof(name), "%s.foreign", path);
    if (kc_embdex_db_open_file(&db, name) == 0 &&
        kc_embdex_db_collection(db, "other/memory", "fixture", 2,
            KC_HNSW_METRIC_COSINE) == 0 &&
        kc_embdex_db_set(db, "other/memory", "one", "foreign", vector) == 0 &&
        kc_embdex_db_save(db, name) == 0) {
        kc_embdex_db_close(db);
        db = NULL;
        ok = kc_funes_open(&memory, name) == KC_FUNES_EFORMAT &&
            kc_embdex_db_open_file(&db, name) == 0 &&
            kc_embdex_db_dimension(db, "other/memory") == 2;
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
 * Reject a file containing a Funes collection alongside another collection.
 * @param path Disposable fixture base path.
 * @return Nonzero if opening the mixed file fails.
 */
static int kc_mixed(const char *path)
{
    kc_embdex_db_t *db = NULL;
    kc_funes_t *memory = NULL;
    char file[1024];
    int ok = 0;

    snprintf(file, sizeof(file), "%s.mixed", path);
    if (kc_embdex_db_open_file(&db, file) != 0 ||
        kc_embdex_db_collection(db, "funes/memory", "fixture", 2,
            KC_HNSW_METRIC_COSINE) != 0 ||
        kc_embdex_db_collection(db, "other/memory", "fixture", 2,
            KC_HNSW_METRIC_COSINE) != 0 || kc_embdex_db_save(db, file) != 0)
        goto done;
    kc_embdex_db_close(db);
    db = NULL;
    ok = kc_funes_open(&memory, file) == KC_FUNES_EFORMAT;
done:
    kc_funes_close(memory);
    kc_embdex_db_close(db);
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
            strstr(line, "\"id\":2") && strstr(line, "\"name\":\"experience\"") &&
            strstr(line, "\"name\":\"sleep\"") &&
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
            strstr(line, "\"name\":\"experience\"") && strstr(line, "\"name\":\"sleep\"") &&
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

#ifdef _WIN32
typedef HANDLE kc_child_t;
#else
typedef pid_t kc_child_t;
#endif

/**
 * Start a CLI operation without waiting for other processes.
 * @param path Fixture database.
 * @param command CLI operation.
 * @param text First argument.
 * @param extra Optional second argument.
 * @param child Receives the child process.
 * @return Nonzero on success.
 */
static int kc_child_start(const char *path, const char *command, const char *text,
    const char *extra, kc_child_t *child)
{
#ifdef _WIN32
    STARTUPINFOA startup = {0};
    PROCESS_INFORMATION process;
    SECURITY_ATTRIBUTES attributes = {sizeof(attributes), NULL, TRUE};
    HANDLE silent;
    char args[2048];
    int ok;

    silent = CreateFileA("NUL", GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, &attributes, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (silent == INVALID_HANDLE_VALUE) return 0;
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = silent;
    startup.hStdOutput = silent;
    startup.hStdError = silent;
    if (command == NULL)
        snprintf(args, sizeof(args), KC_TEST_CLI " %s \"%s\"%s%s%s",
            path, text, extra == NULL ? "" : " \"",
            extra == NULL ? "" : extra, extra == NULL ? "" : "\"");
    else snprintf(args, sizeof(args), KC_TEST_CLI " %s %s \"%s\"%s%s%s",
        command, path, text, extra == NULL ? "" : " \"",
        extra == NULL ? "" : extra, extra == NULL ? "" : "\"");
    ok = CreateProcessA(NULL, args, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &process);
    CloseHandle(silent);
    if (!ok) return 0;
    CloseHandle(process.hThread);
    *child = process.hProcess;
    return 1;
#else
    pid_t pid = fork();

    if (pid < 0) return 0;
    if (pid == 0) {
        int silent = open("/dev/null", O_WRONLY);

        if (silent < 0 || dup2(silent, STDOUT_FILENO) < 0 ||
            dup2(silent, STDERR_FILENO) < 0) _exit(127);
        if (silent > STDERR_FILENO) close(silent);
        if (command == NULL)
            execl(KC_TEST_CLI, KC_TEST_CLI, path, text, extra, (char *)NULL);
        else execl(KC_TEST_CLI, KC_TEST_CLI, command, path, text, extra, (char *)NULL);
        _exit(127);
    }
    *child = pid;
    return 1;
#endif
}

/**
 * Reap an operation and check its exit code.
 * @param child Started process.
 * @return Nonzero if the operation succeeded.
 */
static int kc_child_wait(kc_child_t child)
{
#ifdef _WIN32
    DWORD code = 1;
    int ok = WaitForSingleObject(child, INFINITE) == WAIT_OBJECT_0 &&
        GetExitCodeProcess(child, &code) && code == 0;

    CloseHandle(child);
    return ok;
#else
    int status;
    pid_t result;

    do {
        result = waitpid(child, &status, 0);
    } while (result < 0 && errno == EINTR);
    return result == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

/**
 * Count records without reinforcing them.
 * @param text Borrowed reference.
 * @param userdata Receives the count.
 * @return void
 */
static void kc_count_text(const char *text, void *userdata)
{
    size_t *count = userdata;

    (void)text;
    (*count)++;
}

/**
 * Exercise stale handles and overlapping processes on the same memory.
 * @param path Disposable fixture base path.
 * @return Nonzero if every acknowledged write remains visible.
 */
static int kc_concurrent_test(const char *path)
{
    const char *names[] = {"First concurrent observation", "Second concurrent observation",
        "Third concurrent observation", "Fourth concurrent observation",
        "Fifth concurrent observation"};
    kc_funes_t *a = NULL, *b = NULL;
    kc_embdex_db_t *db = NULL;
    const char *meta = NULL;
    kc_funes_config_t config;
    kc_child_t children[5];
    size_t started = 0, count = 0;
    char file[1024];
    int ok = 0;

    snprintf(file, sizeof(file), "%s.concurrent", path);
    if (kc_funes_open(&a, file) != 0 || kc_funes_open(&b, file) != 0 ||
        kc_funes_learn(a, "First open handle") != 0 ||
        kc_funes_learn(b, "Second open handle") != 0 ||
        kc_funes_get(a, "Second open handle", NULL, NULL) != 0 ||
        kc_funes_get(b, "First open handle", NULL, NULL) != 0) goto done;

    while (started < 5 && kc_child_start(file, "learn", names[started], NULL,
            &children[started])) started++;
    ok = started == 5;
    for (size_t i = 0; i < started; i++)
        if (!kc_child_wait(children[i])) ok = 0;
    if (!ok) goto done;

    for (size_t i = 0; i < 5; i++)
        if (kc_funes_get(a, names[i], NULL, NULL) != 0) {
            ok = 0;
            goto done;
        }
    ok = kc_funes_list(b, 0, SIZE_MAX, kc_count_text, &count) == 0 && count == 7;
    if (!ok) goto done;

    started = 0;
    while (started < 5 && kc_child_start(file, "search", "First open handle", NULL,
            &children[started])) started++;
    ok = started == 5;
    for (size_t i = 0; i < started; i++)
        if (!kc_child_wait(children[i])) ok = 0;
    if (!ok) goto done;
    ok = kc_embdex_db_open_file(&db, file) == 0 &&
        kc_embdex_db_meta_get(db, "funes/memory", "searches", &meta) == 0 &&
        meta != NULL && strcmp(meta, "{\"n\":5,\"misses\":0}") == 0;
    kc_embdex_db_close(db);
    db = NULL;
    if (!ok) goto done;

    started = 0;
    if (kc_child_start(file, "config", "--recency", "17", &children[started])) started++;
    if (started == 1 && kc_child_start(file, "config", "--reinforcement", "21",
            &children[started])) started++;
    ok = started == 2;
    for (size_t i = 0; i < started; i++)
        if (!kc_child_wait(children[i])) ok = 0;
    if (!ok) goto done;

    ok = kc_funes_get_config(a, &config) == 0 && config.recency == 17 &&
        config.reinforcement == 21 &&
        kc_funes_revise(b, names[0], "Revised by another handle") == 0 &&
        kc_funes_get(a, names[0], NULL, NULL) == KC_FUNES_NOT_FOUND &&
        kc_funes_get(a, "Revised by another handle", NULL, NULL) == 0 &&
        kc_funes_forget(a, names[1]) == 0 &&
        kc_funes_get(b, names[1], NULL, NULL) == KC_FUNES_NOT_FOUND;
done:
    if (!ok) fprintf(stderr, "concurrency: started=%zu records=%zu\n", started, count);
    kc_funes_close(a);
    kc_funes_close(b);
    return ok;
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
        !strstr(prompt, "funes FILE CONCEPT [CONCEPT ...]") ||
        strstr(prompt, "funes search FILE QUERY") || strstr(prompt, "funes learn FILE TEXT") ||
        strstr(prompt, "orchestrator.db")) return 0;
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " init %s" KC_TEST_OUTPUT, db);
    if (system(cmd) <= 0) return 0;
    stream = fopen(db, "rb");
    if (stream == NULL) return 1;
    fclose(stream);
    return 0;
}

/**
 * Check repeated episodes, dissimilar concepts, and isolated joint groups.
 * @param path Disposable fixture base.
 * @return Nonzero on success.
 */
static int kc_experience_test(const char *path)
{
    const char *nimbo[] = {"Nimbo", "Deployments", "Vera Salcedo approves Nimbo releases",
        "The release window is Wednesday at 14:37", "Staging is Aguamarina"};
    const char *duna[] = {"Duna", "Deployments", "Duna interface is coral",
        "Duna deploys on Mondays"};
    const char *cue[] = {"Nimbo", "Deployments"};
    const char *other[] = {"Duna", "Deployments"};
    const char *bad[] = {"invalid batch observation", "line\nbreak"};
    const char *duplicate[] = {"Repeated observation", "Repeated observation"};
    char file[1024], separate[1024], key[64], members[81] = {0}, id[17];
    kc_funes_t *memory = NULL, *isolated = NULL;
    kc_embdex_db_t *raw = NULL;
    kc_probe_t probe = {.wanted = nimbo[2], .also = nimbo[4]};
    const char *meta = NULL;
    int ok = 0;

    snprintf(file, sizeof(file), "%s.experience", path);
    snprintf(separate, sizeof(separate), "%s.independent", path);
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_experience(memory, nimbo, 5, kc_capture, &probe) != 0 ||
        probe.count != 0 || kc_funes_experience(memory, duna, 4, NULL, NULL) != 0 ||
        kc_funes_experience(memory, nimbo, 5, NULL, NULL) != 0 ||
        kc_funes_experience(memory, duplicate, 2, NULL, NULL) != 0 ||
        kc_funes_experience(memory, bad, 2, NULL, NULL) != KC_FUNES_EINVAL ||
        kc_funes_get(memory, bad[0], NULL, NULL) != KC_FUNES_NOT_FOUND) goto done;
    kc_funes_close(memory);
    memory = NULL;
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_experience(memory, cue, 2, kc_capture, &probe) != 0 ||
        !probe.found || !probe.found_also || probe.count != 3) goto done;
    probe = (kc_probe_t){.wanted = duna[2], .also = duna[3]};
    if (kc_funes_experience(memory, other, 2, kc_capture, &probe) != 0 ||
        !probe.found || !probe.found_also || probe.count != 2) goto done;
    for (size_t i = 0; i < 5; i++) {
        kc_fixture_id(nimbo[i], id);
        memcpy(members + 16 * i, id, 16);
    }
    kc_fixture_id(members, id);
    snprintf(key, sizeof(key), "event:%s", id);
    if (kc_embdex_db_open_file(&raw, file) != 0 ||
        kc_embdex_db_meta_get(raw, "funes/memory", key, &meta) != 0 ||
        meta == NULL || strncmp(meta, "{\"n\":2,", 7) != 0) goto done;
    kc_fixture_id(duplicate[0], id);
    if (kc_embdex_db_meta_get(raw, "funes/memory", id, &meta) != 0 ||
        meta == NULL || strncmp(meta, "{\"n\":1,", 7) != 0) goto done;
    kc_embdex_db_close(raw);
    raw = NULL;
    if (kc_funes_sleep(memory) != 0 ||
        kc_funes_open(&isolated, separate) != 0) goto done;
    probe = (kc_probe_t){.wanted = nimbo[2], .also = nimbo[4]};
    if (kc_funes_experience(isolated, cue, 2, kc_capture, &probe) != 0 ||
        probe.count != 0 ||
        kc_funes_experience(memory, cue, 2, kc_capture, &probe) != 0 ||
        !probe.found || !probe.found_also || probe.count != 3) goto done;
    if (kc_funes_forget(memory, nimbo[2]) != 0 ||
        kc_funes_get(memory, nimbo[2], NULL, NULL) != KC_FUNES_NOT_FOUND) goto done;
    probe = (kc_probe_t){.wanted = nimbo[2], .also = nimbo[4]};
    if (kc_funes_experience(memory, cue, 2, kc_capture, &probe) != 0 ||
        probe.found || !probe.found_also) goto done;
    ok = 1;
done:
    kc_embdex_db_close(raw);
    kc_funes_close(memory);
    kc_funes_close(isolated);
    return ok;
}

/**
 * Test joint recall against independently similar distractors.
 * @param path Disposable fixture base.
 * @return Nonzero on success.
 */
static int kc_experience_fixture(const char *path)
{
    const char *group[] = {"Unix permission bitmap", "Jasmine tea infusion",
        "The token is a violet pebble", "The route is called Aurora"};
    const char *cues[] = {group[0], group[1]};
    const char *distractors[] = {"An independent permissions memory",
        "An independent tea memory"};
    kc_funes_t *memory = NULL;
    kc_embdex_db_t *raw = NULL;
    float *a = NULL, *b = NULL, *opposite = NULL;
    size_t dim = 0, other_dim = 0;
    char file[1024];
    kc_probe_t probe = {.wanted = group[2], .also = group[3]};
    int ok = 0;

    snprintf(file, sizeof(file), "%s.joint-fixture", path);
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_experience(memory, group, 4, NULL, NULL) != 0) goto done;
    kc_funes_close(memory);
    memory = NULL;
    if (kc_emb_embed(cues[0], &a, &dim) != 0 || !dim ||
        kc_emb_embed(cues[1], &b, &other_dim) != 0 || dim != other_dim) goto done;
    opposite = malloc(dim * sizeof(*opposite));
    if (opposite == NULL) goto done;
    for (size_t i = 0; i < dim; i++) opposite[i] = -(a[i] + b[i]);
    if (kc_embdex_db_open_file(&raw, file) != 0 ||
        !kc_seed(raw, group[0], a, 1) || !kc_seed(raw, group[1], b, 1) ||
        !kc_seed(raw, group[2], opposite, 1) || !kc_seed(raw, group[3], opposite, 1) ||
        !kc_seed(raw, distractors[0], a, 2) || !kc_seed(raw, distractors[1], b, 3) ||
        kc_embdex_db_meta_set(raw, "funes/memory", "learn-order", "{\"n\":3}") != 0 ||
        kc_embdex_db_save(raw, file) != 0) goto done;
    kc_embdex_db_close(raw);
    raw = NULL;
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_experience(memory, cues, 2, kc_capture, &probe) != 0 ||
        !probe.found || !probe.found_also || probe.count != 2) goto done;
    ok = 1;
done:
    kc_embdex_db_close(raw);
    kc_funes_close(memory);
    kc_emb_free(a);
    kc_emb_free(b);
    free(opposite);
    return ok;
}

/**
 * Replay generic stimuli that previously eclipsed the original observations.
 * @param path Disposable fixture base.
 * @return Nonzero on success.
 */
static int kc_experience_context_test(const char *path)
{
    const char *nimbo[] = {"Nimbo", "ventana de publicación miércoles 14:37",
        "responsable de autorizar releases Vera Salcedo", "entorno de homologación Aguamarina"};
    const char *duna[] = {"Duna", "despliegues los lunes", "color de interfaz coral"};
    const char *cues[][5] = {
        {"Nimbo", "deploy", "release", "coordinación", "publicación"},
        {"Nimbo", "viernes", "ventana", "release", "autorización"},
        {"Nimbo", "homologación", "Aguamarina", "proceso", "pasos"},
        {"Nimbo", "entrega", "pruebas", "release", NULL}
    };
    const char *other[] = {"Duna", "despliegues"};
    char file[1024];
    kc_funes_t *memory = NULL;
    kc_probe_t probe;
    int ok = 0;

    snprintf(file, sizeof(file), "%s.episodic-context", path);
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_experience(memory, nimbo, 4, NULL, NULL) != 0 ||
        kc_funes_experience(memory, duna, 3, NULL, NULL) != 0) goto done;
    for (size_t i = 0; i < 4; i++) {
        probe = (kc_probe_t){.wanted = nimbo[2], .also = nimbo[3]};
        if (kc_funes_experience(memory, cues[i], i == 3 ? 4 : 5, kc_capture, &probe) != 0 ||
            !probe.found || !probe.found_also || probe.count != 3) goto done;
    }
    probe = (kc_probe_t){.wanted = duna[1], .also = duna[2]};
    if (kc_funes_experience(memory, other, 2, kc_capture, &probe) != 0 ||
        !probe.found || !probe.found_also || probe.count != 2 ||
        kc_funes_search(memory, "Duna", NULL, NULL) != KC_FUNES_EINVAL ||
        kc_funes_learn(memory, "Do not use legacy storage") != KC_FUNES_EINVAL)
        goto done;
    ok = 1;
done:
    kc_funes_close(memory);
    return ok;
}

/**
 * Copy a closed memory fixture to establish an independent state.
 * @param source Committed database path.
 * @param target Fresh fixture path.
 * @return Nonzero on success.
 */
static int kc_copy_fixture(const char *source, const char *target)
{
    unsigned char buffer[4096];
    FILE *from = fopen(source, "rb"), *to = NULL;
    size_t n;
    int ok = 0;

    if (from == NULL) return 0;
    to = fopen(target, "wb");
    if (to != NULL) {
        ok = 1;
        while ((n = fread(buffer, 1, sizeof(buffer), from)) != 0) {
            if (fwrite(buffer, 1, n, to) != n) {
                ok = 0;
                break;
            }
        }
        if (ferror(from)) ok = 0;
        if (fclose(to) != 0) ok = 0;
    }
    fclose(from);
    return ok;
}

/**
 * Verify input bounds, failed output atomicity, and independent cloned states.
 * @param path Disposable fixture base.
 * @return Nonzero on success.
 */
static int kc_experience_bounds(const char *path)
{
    char file[1024], clone[1024], missing[1024], large[KC_FUNES_CONCEPT_MAX + 2];
    const char *concepts[] = {"Shared base concept", "Independent seed"};
    const char *cue[] = {"Shared base concept"};
    const char *only[] = {"Clone-only fact"};
    const char *invalid[] = {"Rejected observation", large};
    kc_funes_t *memory = NULL, *other = NULL, *failure = NULL;
    kc_probe_t probe = {.wanted = concepts[1]};
    int ok = 0;

    memset(large, 'x', sizeof(large) - 1);
    large[sizeof(large) - 1] = 0;
    snprintf(file, sizeof(file), "%s.base", path);
    snprintf(clone, sizeof(clone), "%s.clone", path);
    snprintf(missing, sizeof(missing), "%s.missing/memory", path);
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_experience(memory, concepts, 2, NULL, NULL) != 0 ||
        kc_funes_experience(memory, invalid, 2, kc_capture, &probe) != KC_FUNES_EINVAL ||
        probe.count != 0 || kc_funes_get(memory, invalid[0], NULL, NULL) != KC_FUNES_NOT_FOUND ||
        kc_funes_sleep(memory) != 0) goto done;
    kc_funes_close(memory);
    memory = NULL;
    if (!kc_copy_fixture(file, clone) || kc_funes_open(&memory, file) != 0 ||
        kc_funes_open(&other, clone) != 0 ||
        kc_funes_experience(other, cue, 1, kc_capture, &probe) != 0 ||
        !probe.found || kc_funes_experience(other, only, 1, NULL, NULL) != 0 ||
        kc_funes_get(memory, only[0], NULL, NULL) != KC_FUNES_NOT_FOUND ||
        kc_funes_open(&failure, missing) != 0) goto done;
    probe = (kc_probe_t){.wanted = concepts[1]};
    if (kc_funes_experience(failure, concepts, 2, kc_capture, &probe) >= 0 ||
        probe.count != 0) goto done;
    ok = 1;
done:
    kc_funes_close(memory);
    kc_funes_close(other);
    kc_funes_close(failure);
    return ok;
}

/**
 * Verify newer observations outrank reinforced old locations without rewriting.
 * @param path Disposable fixture base.
 * @return Nonzero on success.
 */
static int kc_experience_recency_test(const char *path)
{
    const char *older[] = {"test.md is at /home/bob/test.md"};
    const char *newer[] = {"test.md is at /home/bob/archive/test.md"};
    const char *cue[] = {"test.md"};
    char file[1024];
    kc_funes_t *memory = NULL;
    kc_probe_t probe = {.wanted = newer[0], .also = older[0]};
    int ok = 0;

    snprintf(file, sizeof(file), "%s.observations", path);
    if (kc_funes_open(&memory, file) != 0 ||
        kc_funes_learn(memory, older[0]) != 0) goto done;
    for (size_t i = 0; i < 15; i++)
        if (kc_funes_experience(memory, cue, 1, NULL, NULL) != 0) goto done;
    if (kc_funes_experience(memory, newer, 1, NULL, NULL) != 0 ||
        kc_funes_experience(memory, cue, 1, kc_capture, &probe) != 0 ||
        !probe.wanted_first || !probe.found_also ||
        kc_funes_get(memory, older[0], NULL, NULL) != 0 ||
        kc_funes_get(memory, newer[0], NULL, NULL) != 0 ||
        kc_funes_revise(memory, newer[0], "different path") != KC_FUNES_EINVAL)
        goto done;
    ok = 1;
done:
    kc_funes_close(memory);
    return ok;
}

/**
 * Validate overlapping two-concept CLI experiences.
 * @param path Disposable fixture base.
 * @return Nonzero on success.
 */
static int kc_experience_concurrent(const char *path)
{
    const char *names[] = {"First different episode", "Second different episode",
        "Third different episode", "Fourth different episode", "Fifth different episode"};
    const char *shared = "Shared episode cue";
    char file[1024], key[64], id[17], members[33], event[17];
    kc_child_t children[5];
    kc_funes_t *memory = NULL;
    kc_embdex_db_t *raw = NULL;
    const char *meta = NULL;
    size_t started = 0, count = 0;
    int ok;

    snprintf(file, sizeof(file), "%s.experiences", path);
    while (started < 5 && kc_child_start(file, NULL, shared, names[started],
            &children[started])) started++;
    ok = started == 5;
    for (size_t i = 0; i < started; i++)
        if (!kc_child_wait(children[i])) ok = 0;
    if (!ok || kc_funes_open(&memory, file) != 0 ||
        kc_funes_list(memory, 0, SIZE_MAX, kc_count_text, &count) != 0 ||
        count != 6 || kc_embdex_db_open_file(&raw, file) != 0) {
        ok = 0;
        goto done;
    }
    kc_fixture_id(shared, id);
    snprintf(key, sizeof(key), "member:%s", id);
    if (kc_embdex_db_meta_get(raw, "funes/memory", key, &meta) != 0 ||
        meta == NULL) {
        ok = 0;
        goto done;
    }
    memcpy(members, id, 16);
    for (size_t i = 0; i < 5; i++) {
        kc_fixture_id(names[i], id);
        memcpy(members + 16, id, 17);
        kc_fixture_id(members, event);
        if (strstr(meta, event) == NULL ||
            kc_funes_get(memory, names[i], NULL, NULL) != 0) ok = 0;
    }
done:
    kc_embdex_db_close(raw);
    kc_funes_close(memory);
    return ok;
}

/**
 * Verify the new experience CLI and MCP surface, including silent misses.
 * @param path Disposable fixture base.
 * @return Nonzero on success.
 */
static int kc_experience_surface(const char *path)
{
    char db[1024], input[1024], output[1024], cmd[3200], line[4096];
    FILE *stream;
    int ok;

    snprintf(db, sizeof(db), "%s.surface-experience", path);
    snprintf(input, sizeof(input), "%s.experience-request", path);
    snprintf(output, sizeof(output), "%s.experience-response", path);
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " %s \"music cue\" \"violet pebble\" > %s",
        db, output);
    if (system(cmd) != 0) return 0;
    stream = fopen(output, "rb");
    if (stream == NULL) return 0;
    ok = fgetc(stream) == EOF && feof(stream);
    fclose(stream);
    if (!ok) return 0;
    stream = fopen(input, "wb");
    if (stream == NULL) return 0;
    fputs("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\","
        "\"params\":{\"protocolVersion\":\"2025-06-18\"}}\n"
        "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\","
        "\"params\":{\"name\":\"experience\",\"arguments\":{\"concepts\":[\"music cue\"]}}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\","
        "\"params\":{\"name\":\"sleep\",\"arguments\":{}}}\n", stream);
    if (fclose(stream) != 0) return 0;
    snprintf(cmd, sizeof(cmd), KC_TEST_CLI " mcp %s < %s > %s", db, input, output);
    if (system(cmd) != 0) return 0;
    stream = fopen(output, "rb");
    if (stream == NULL) return 0;
    ok = fgets(line, sizeof(line), stream) != NULL && strstr(line, "\"id\":1") &&
        fgets(line, sizeof(line), stream) != NULL && strstr(line, "\"id\":2") &&
        strstr(line, "\"name\":\"experience\"") && strstr(line, "\"name\":\"sleep\"") &&
        !strstr(line, "\"name\":\"search\"") && !strstr(line, "\"name\":\"learn\"") &&
        fgets(line, sizeof(line), stream) != NULL && strstr(line, "\"id\":3") &&
        strstr(line, "violet pebble") &&
        fgets(line, sizeof(line), stream) != NULL && strstr(line, "\"id\":4") &&
        strstr(line, "\"isError\":false") && fgets(line, sizeof(line), stream) == NULL;
    fclose(stream);
    return ok;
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
    int activation = kc_activation_test(argv[1]) && kc_context_test(argv[1]);
    int memory = graph && config && relative;
    if (!memory)
        fprintf(stderr, "memory: graph=%d configuration=%d semantic recency=%d\n",
            graph, config, relative);
    int failure = kc_failure(argv[1]) && kc_foreign(argv[1]) && kc_mixed(argv[1]);
    int surface = kc_surface_test(argv[1]) && kc_crud_surface(argv[1]);
    int crud = kc_crud_test(argv[1]);
    int concurrent = kc_concurrent_test(argv[1]);
    int experience = kc_experience_test(argv[1]) && kc_experience_fixture(argv[1]);
    int context = kc_experience_context_test(argv[1]);
    int bounds = kc_experience_bounds(argv[1]);
    int observed = kc_experience_recency_test(argv[1]);
    int parallel = kc_experience_concurrent(argv[1]);
    int experience_surface = kc_experience_surface(argv[1]);
    int failed = !version + !help + !memory + !failure + !surface + !crud + !activation +
        !concurrent + !experience + !observed + !parallel + !experience_surface + !bounds +
        !context;

    printf("[%s] library: version matches manifest\n", version ? "PASS" : "FAIL");
    printf("[%s] CLI: help, startup prompt and invalid arguments\n",
        help ? "PASS" : "FAIL");
    printf("[%s] memory: learn, search traces, recency, graph and file isolation\n",
        memory ? "PASS" : "FAIL");
    printf("[%s] memory: foreign stores, mixed stores and failed writes\n",
        failure ? "PASS" : "FAIL");
    printf("[%s] CLI and MCP: shared memory and pinned file\n",
        surface ? "PASS" : "FAIL");
    printf("[%s] memory: exact CRUD, pagination, graph repair and isolation\n",
        crud ? "PASS" : "FAIL");
    printf("[%s] memory: contextual links, bounded activation and path reinforcement\n",
        activation ? "PASS" : "FAIL");
    printf("[%s] memory: concurrent CLI writes, settings and stale handles\n",
        concurrent ? "PASS" : "FAIL");
    printf("[%s] experience: joint episodes, deduplication, isolation and sleep\n",
        experience ? "PASS" : "FAIL");
    printf("[%s] experience: latest observation and historical state\n",
        observed ? "PASS" : "FAIL");
    printf("[%s] experience: parallel multi-concept CLI commits\n",
        parallel ? "PASS" : "FAIL");
    printf("[%s] experience: natural CLI and MCP surface\n",
        experience_surface ? "PASS" : "FAIL");
    printf("[%s] experience: bounds, failed commits and cloned memory states\n",
        bounds ? "PASS" : "FAIL");
    printf("[%s] experience: evocation survives repeated superficial cues\n",
        context ? "PASS" : "FAIL");
    printf("14 tests run, %d failed\n", failed);
    return failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
