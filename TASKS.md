# Contextual associative recall

- [x] Extend search candidates with bounded activation and deterministic winning
    paths across multiple direct seeds. Keep direct ranking and exact match
    precedence; enforce candidate, expansion, and result budgets.
- [x] Create weak contextual associations from credible direct co-activation.
    Use existing embeddings, counters and edges with no format or API changes.
    Exclude unrelated and indirect-only matches from link creation.
- [x] Persist only the selected records' reinforcement and all used path edges
    exactly once per search. Preserve atomic save, failure propagation, CRUD,
    reopening, and read-only inspection semantics.
- [x] Test graph fixtures including cycles, multiple roots and paths, weak and
    strong edges, full direct result sets, bounded expansion, shared path
    updates, missed cues, and unrelated co-activation.
- [x] Serialize native operations with a stable lock, reload committed data,
    and preserve partial settings updates, including across persistent handles.
- [x] Validate concurrent learns, searches, settings and stale handle visibility
    through native and Wine tests, and sequential handles through WebAssembly.
- [x] Reproduce the Qwen4 Nimbo experiment against the baseline. Compare
    fresh-session correctness, association formation, result relevance,
    tool calls, and retrieval latency.
- [x] Assess cross-project recall: Qwen correctly distinguishes Duna from Nimbo.
    Related memories may be recalled from the same file; independent projects
    can use independent memory files seeded from a common state.
- [x] Synchronize documentation with the actual implementation and run the
    available native, Wine, and WebAssembly checks.

Validation after native locking: KCS passed, all 22 targets built, native
and Wine each passed eight tests, and WebAssembly passed four checks. Wine
ran on the L15 host using the compiled Windows executable because Wine is
not installed in KaisarCode. Five simultaneous CLI learns of the actual
lost experiment's statements all survived in a fresh file.

Qwen4 retry: five individually learned facts survived. After a shared
experience, three independent search invocations were sufficient for the
release question (5.40 seconds, compared with four invocations in 6.97
seconds in the initial experiment). The staging question also recovered
the three correct facts; it performed ten search invocations. Both answers
correctly separated Nimbo from Duna, although related Duna records were
returned by the engine. All 26 search events from the retry persisted,
including overlapping searches. This is exploratory agent behavior, not a
controlled performance comparison.
