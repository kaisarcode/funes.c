# Funes MVP

One file is one associative memory, with no agent or project partition.
Expose learning, semantic recall and exact memory management on the C API,
CLI, WASM and local stdio MCP.

- Learn stores the entire input as one memory, deduplicates exact
    repeats and returns no memories.
- Search returns related memories and reinforces usage without storing
    the query as a searchable memory. Count all searches, including misses.
- Rank recency by the relevance of later direct activations, not by gaps
    in the global learning order. Only new records receive an order.
- Persist candidate, result, and boost settings per file. Allow relevant
    links to accumulate without a fixed per-record cap. Keep existing
    files readable.

Use the existing pinned libemb and Embdex composition. Commit an
interaction to storage before returning its results. Keep one writer per file. Reject old prototype
formats without modifying them.

Validate the user-facing CLI, shared MCP behavior, persistence and failure
semantics through KCS, all builds, native tests, Wine and Valgrind.

Match the Embdex target matrix using the same local toolchains and pinned
dependencies. Keep existing files, C entry points and CLI commands compatible.
Use static libraries on iOS and a single Emscripten module on WASM.
Resolve dependency sources through the manifest, following REDP2P.
Verify target builds and packages plus native, Wine and WASM behavior.

## Memory maintenance

- Use full exact memory text for administration, never a semantic match or
    an internal index key. Keep learn and search output compatible.
- Read without reinforcement; revise embeddings and incident associations
    while preserving learning order and counters; remove entries and
    their links from one store only.
- Keep file selection and agent orchestration outside Funes. Verify a
    destination copy before any authorized cross-file removal.
