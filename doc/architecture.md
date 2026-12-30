# Experience-driven associative memory

Funes accepts compact natural-language concepts. Every experience can
both evoke and modify memory. The returned group is contextual evidence,
not an answer or an instruction. The host's conversation is its working
context; Funes does not store or generate a conversation.

## Engine and file

The engine in [memory.c](../src/memory.c) owns associations, ranking and
persistence. It uses libemb for embeddings and Embdex for the existing
semantic index and portable store. The association graph is distinct
from the vector index.

One memory file has one collection, `funes/memory`. Concepts have
exact-text identities, stored vectors, observation counters, initial
and latest observation order, recall counts, and weighted semantic
edges. Each ordered distinct set of concepts forms an experience.
Its internal event identity, observation and recall counts, latest
occurrence and ordered member identities are stored as metadata.
A reverse membership index leads from a concept to its past events.

Repeated exact memberships converge on one event and increment its
observation count. Different orders remain distinct. Neither event IDs
nor relationships are required as user input. A node can participate
in many events without duplicating the concept. Similar text is not
necessarily the same observation, so the engine does not automatically
merge near-duplicates or overwrite contradictory historical states.

The revised embedding-space record identifies schema 2. Existing
schema 1 memories are accepted: their latest observation initially
falls back to first learning order. The first successful experience
upgrades the marker with the same atomic save, keeping old text,
vectors, counts and links. Existing links are not invented as past
episodes. An earlier unmodified binary cannot interpret the upgraded
embedding-space marker. Use a copy of an old file for rollback.
Unknown or incompatible embedding-space records are rejected before
experience writes.

## Experience operation

Validate and deduplicate up to 12 ordered compact concepts. Each
concept is at most 1,024 UTF-8 bytes with no ASCII control characters.
Embed each separately and perform recall on the same pre-experience
state. Every stimulus retains its own activation origin.

1. Retrieve direct candidates above cosine 0.665, including a verified
    exact match. Explore semantic graph edges for up to two hops using
    the strongest path per target and stimulus. Existing propagation
    is attenuated by 0.85 and by the edge's bounded strength. Independently
    propagate direct candidates through their prior event memberships,
    retaining a bounded frontier of strongest episodic paths per stimulus.
2. Discover candidate groups: single concepts, bounded neighborhoods
    along semantic links, and episodes referenced by either activation type.
    Inspect at most 12 reverse memberships per activated concept,
    ordered by most recent observation of the event. Older membership
    remains stored but is not expanded without reaching it through
    another candidate. All semantic and episodic exploration is
    bounded by the stimulus and candidate budgets.
3. For every group, take the maximum activation of any of its members
    separately for each stimulus, with zero for unsupported stimuli.
    Group relevance combines mean matching activation (60%) and mean
    activation of evoked, non-input concepts (40%). Independent member
    support, event recurrence and relative observation recency contribute
    bounded bonuses. A second event hop can connect different episodes
    without revisiting the same episode. Only distinct originating
    stimuli contribute jointly; a stimulus does not sum parallel paths.
    Multiply the group score by 0.60 plus 0.40 times the mean descriptive
    span of its non-input references. Span counts Unicode code points,
    saturates at 32, and is solely a bounded presentation heuristic.
    Short labels still activate and persist normally. This prevents
    a recent group consisting only of generic cue words from monopolizing
    recall when a similarly relevant group provides contextual descriptions.
    The metric is not an estimate of truth or biological importance.
    Choose the best coherent group instead of concatenating results.
4. Rank the winning group's members by joint activation, recency and
    bounded reinforcement. Event membership can propagate activation
    to a member even if its embedding did not match directly.
    Propagation is discounted by its distance in the ordered event.
    Do not echo supplied concepts. Return at most the configured
    result count (default six, hard ceiling 12) and 4,096 output bytes.
    Long legacy entries may activate related concepts but are not
    returned as arbitrary chunks.
5. Freeze the results before updating. Observe every input concept,
    refresh the observation order and exposure count, and record or
    reinforce the shared episode. Create semantic links between
    strongly similar observations and previous direct matches
    (cosine at least 0.78). Episode membership does not require
    similarity. Do not construct new events from recalled output.
6. Increase recall counts for returned concepts and reinforce their
    winning semantic edges and episode paths once per experience.
    Reinforce a returned episode once. Save all changes before delivering references.

The default candidate limit is 12 per distinct stimulus, capped at
12 even for older files with higher configuration settings. Repeated
paths compete rather than summing, while independent stimuli contribute
joint evidence. Empty results remain valid experiences. The C interface
is [libfunes.h](../src/libfunes.h); CLI, MCP and WASM use the same engine.

## Temporal state and consolidation

Observation order is a per-file sequence, not a timestamp. Concepts
observed in one experience share that order. Later observations among
the jointly activated candidates discount the recency bonus of earlier
ones in proportion to their activation. Unrelated intervening
experiences do not contribute. Recall does not change observation
order. The engine cannot verify which observation is currently true;
a more recent path or decision can contradict an older one. Preserve
both and let the agent verify the current state.

Exposure and recall counts are separate. A reminder is not proof of
correctness or successful use. No record is erased because it was
rarely recalled or because time passed. Exact event membership and
node identity are consolidated as experiences are incorporated.
`sleep` rewrites the current committed graph and episode metadata to
one complete snapshot instead of retaining journal history. It does
not modify associations, merge merely similar observations, or run a
model. The old snapshot is replaced only after the new one is saved.

## Isolation, concurrency, and inspection

A file is the scope of memory. Separate unrelated projects, or copy an
initial shared memory to create independent states.

Native operations acquire an exclusive operating-system lock on a
stable zero-byte sibling file, reload the committed database, and hold
the lock through mutation and result delivery. An idle handle does not
hold a lock. Distinct handles can operate concurrently; a visitor must
not access its own file or close its handle. WebAssembly instances
reload the virtual filesystem; hosts must serialize independent
instances sharing persistent backing storage.

Validate inputs before writing. Failed mutations invalidate the
affected handle; reopen it. Do not blindly retry an uncertain save.
Exact administrative removal repairs incident semantic edges and
episode memberships while retaining other observations. The legacy
Exact lookup and listing remain available for administrative inspection.
Legacy learning, search and replacement functions remain callable on
unmigrated files only, for compatibility during migration; they are
not permitted to change an experience-schema memory.

For an implementation-independent verification, exercise the actual
[regression suite](../src/test.c) and
[WebAssembly suite](../src/test-wasm.mjs). The key experiment is
multiple individually strong distractors versus one group supported
by a shared episode, including members semantically unrelated to the
stimuli. Verify scope, repetition, relative recency, failure atomicity,
concurrency, and persistence separately.
