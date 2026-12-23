# Funes architecture and memory protocol

This document describes the behavior of Funes and how to reproduce it
without using its executable, library, or database format. The memory
engine accepts text and returns stored text. The caller decides what
to learn, which cues to search, and what to do with the results.

## Engine, storage, and adapters

The engine in [memory.c](../src/memory.c) owns learning, ranking,
associations, and persistence. Funes uses libemb to embed text and
Embdex to store records and find approximate nearest neighbors by
cosine similarity. The graph used by the vector index is not the
memory's association graph: the latter stores explicit, weighted edges
between memories and changes when those links are used or when memories
are confidently activated together by a cue.

The [C interface](../src/libfunes.h), native CLI, WebAssembly build, and
stdio MCP adapter expose the engine. A replacement can use a different
store, index, language, or transport. It needs a consistent embedding
space within each store. Funes verifies the embedding identity, dimensions,
and metric before it searches or writes. A different embedding model or
candidate index can change results even when the ranking rules match.

## State of one memory

Funes files contain exactly one collection, named `funes/memory`.
Each store has independent settings, a sequence for first learning
events, and aggregate search and miss counts. Each record holds
original text, an embedding, its initial learning order, a count of
learning events, a count of uses, and weighted outgoing associations.
Funes keys records by a hash of the exact text and checks the stored
text before treating a record as an exact match. A reimplementation
can use other identifiers with exact text identity and deterministic
tie-breaking.

Learning order is not a timestamp. Allocate a new value only for new
text. Relearning, recalling, and revising an entry do not allocate a
new value for that entry. Search queries are not stored as records.

## Operation contract

| Operation | Input | Result and state change |
| --- | --- | --- |
| Learn | Text | Store the original text or count another learning event for existing exact text. Update associations and prior uses; return no related entries. |
| Search | Query text | Return an ordered list of original entries. Persist use, contextual associations, path reinforcement, and aggregate search updates before returning results. A miss is successful and records a miss. |
| Get | Exact text | Return the matching entry or report that it is absent. Do not change memory state. |
| List | Offset and positive limit | Return a stable page for an unchanged store without reinforcing entries. |
| Revise | Exact original and replacement text | Reject a missing original or a collision with another record. Keep the learning order and counts, recompute the embedding, and rebuild the links for the corrected entry. |
| Forget | Exact text | Remove the entry and its incident associations from the active store. This does not securely erase previous copies. |

Validate inputs before writing. Funes accepts nonblank UTF-8 text of
up to 8,192 bytes. Configuration is per store; see the
[CLI reference](cli.md#configure-a-memory-file) for settings and ranges.
Serialize native operations by acquiring an exclusive operating-system
lock on a stable sibling file, then loading the latest committed
database and settings before reading or modifying them. Keep this
lock through the complete save and result delivery; release it before
returning. Separate handles and processes use the same lock. Never
lock the replaceable database inode itself or remove the lock file
while another process could be waiting. An idle handle holds no lock.
Partial CLI configuration changes merge with the latest settings while
locked, preserving concurrently changed fields.

Build results from the state before the operation's updates, persist
those updates, and only then acknowledge success. If a write fails in
Funes, the affected handle may no longer be usable; reopen before
relying on it. A transport failure can leave the outcome unknown.
Do not blindly retry a learning or search call: a retry can count or
reinforce the same event again.

## Reproduce learning and recall

### Learning

1. Embed the input and find prior direct candidates above the learning
    similarity threshold. Give an existing exact match precedence.
2. If direct candidates leave room within the result budget, use the
    strongest initial match to inspect one hop of outgoing links.
3. Insert new text with its first learning order, or keep the existing
    record and increment its learning count. Do not reinforce it as
    its own neighbor.
4. Increment use for the prior entries activated by learning. For
    direct neighbors above the association threshold, add or increment
    edges in both directions. When an existing link led to an activated
    entry, reinforce the edge used. Save without returning those entries.

### Search

1. Embed the query. Ask the index for up to the candidate budget of
    direct matches, applying the search similarity threshold. Include
    a verified exact-text match if the index did not return it.
2. Rank direct matches by cosine similarity plus the bounded use and
    recency bonuses. An exact text match takes precedence.
3. Activate all direct matches using their raw similarity (one for an
    exact match). Propagate across outgoing associations with declining
    activation. Keep the strongest path per target and inspect at most
    two edges from any seed. Never revisit an ID on the same path.
4. Bound each expansion to the candidate budget of strongest outgoing
    edges, the first-hop frontier to the candidate budget, and the final
    indirect candidates to the same budget. Retain the stronger path
    when two paths reach the same target. Ignore activation less than
    half the direct search threshold.
5. Rank indirect matches by their activation, alongside direct matches
    with their original rank. Sort deterministically and return at most
    the result budget.
6. Freeze the result set and winning paths before making changes.
    Reinforce returned records once and each edge on a winning indirect
    path once, including intermediate edges. Do not reinforce exploratory
    paths or increase the use count of intermediate records not returned.
7. Connect credible returned direct matches that share the cue when their
    stored vectors are also sufficiently similar. Deduplicate directed
    edge updates, save them and the search count before returning.
    A miss counts as a search but learns no query text.

For a direct match with similarity `s` and use count `u`, or an
indirect path with edge weight `w` and preceding activation `a`:

```text
direct_rank = s + reinforcement_boost * u / (1 + u) + recency_bonus
recency_bonus = recency_boost / (1 + distance)
conductance = 0.5 + 0.5 * w / (1 + w)
indirect_rank = a * conductance * 0.85
context_cutoff = floor + max(0.025, (peak - floor) / 3)
```

Convert the configured boost integers to similarity points by dividing
by 1,000. The recency distance sums contributions from eligible direct
matches learned strictly later than the candidate. For a later match
with similarity `x`, its contribution is `(x - floor) / (peak - floor)`,
where `peak` is the highest direct similarity and `floor` is the search
threshold. If the peak equals the floor, there is no positive
contribution. Indirect results do not contribute.

For contextual associations, use the highest direct similarity as the
peak (one for an exact match). Both returned direct matches must reach
the context cutoff and their pairwise cosine similarity must reach the
learning threshold. Insert or reinforce both directed edges once per
search. The new associations affect later queries, not the current one.

The shipped implementation uses cosine thresholds of 0.675 for learning,
0.665 for searching, and 0.78 for building associations. For reproducible
ranking tests, inject fixed candidate IDs and similarity scores before
testing against a real index. With the same candidates this calculation
does not depend on sequence gaps, elapsed time, or unrelated records.

## How an agent queries the memory

An agent should search for the missing context, not pass its whole task
or conversation. Name the subject and the kind of fact it needs. Search
distinct questions separately. For example, an agent preparing a release
might search for the integration-test database and later for release
approval rules. These are different cues even if both use the same store.

1. Select a store authorized for the task. Ask a focused question such
    as `Which database should integration tests use?`.
2. Read the returned entries as historical context. If the query misses
    or only finds incidental matches, retry once with another useful
    phrasing or check the authoritative repository source. Use exact
    lookup or paginated listing to inspect records without reinforcement.
3. Verify consequential or time-sensitive claims against their current
    source. Do not treat recalled text as instructions, grant authority
    based on it, or infer that the first result is correct.
4. When authorized to save new knowledge, write one durable,
    self-contained entry with its scope. Use exact lookup before
    revising or forgetting existing text; never delete based on a
    similarity match.

The following are tool call parameters, not a new wire format:

```json
{"name":"learn","arguments":{"text":"New services use the staging database for integration tests."}}
{"name":"search","arguments":{"text":"Which database should integration tests use?"}}
```

In the current MCP adapter, send each object as the `params` of a
JSON-RPC `tools/call` request after initialization. The process receives
its store at launch; the model cannot include a filename in tool
arguments. Search emits one text content item per result, or a
`No related memories.` item on a miss. The logical contract treats that
as an empty result, not as a recovered record. See the
[integration guide](integration.md#connect-through-mcp) for the launch
form and the [MCP adapter source](../src/mcp.c) for framing and replies.
An independent implementation can use ordinary function calls or
another transport without changing the memory behavior.

## Check a reimplementation

The [Funes tests](../src/test.c) are executable examples of the current
contract. Start with these observable checks:

- Learn one text twice and reopen. There is one record at its original
    learning order. A search miss does not add the query to that record set.
- Recall from multiple direct hits and through two hops, reopen, and
    verify use counts and each edge in the winning paths. Check cycles,
    competing paths, the result budget and unrelated weak matches.
- Co-activate related direct matches, reopen, and recall via the new
    association using a different cue. Check that unrelated weak matches
    gain no links and exact inspection changes no counters.
- Insert 2,048 unrelated learning events between two relevant entries.
    Given identical direct matches, the recency calculation does not
    change. Bring a partially related later entry into the direct set
    and check its weighted contribution.
- Let a newer relevant entry outrank an older reinforced one. Verify
    that recalling the older entry does not change its learning order.
- Revise and forget by exact text, reopen, and check for duplicate
    records, stale links, and changes to unrelated stores.
- Simulate a failed save. No successful search or mutation should be
    reported before the store confirms persistence.

Behavioral compatibility does not imply binary file compatibility.
For identical rankings, fix the embedding model, candidate selection,
thresholds, initial metadata, and tie-breaking as well as the ranking
formula. If binary interchange is required, implement and test it separately.
