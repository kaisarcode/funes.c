# Contextual associative recall

## Objective

Make a cue activate a bounded network of related memories, including memories
that are not direct semantic matches. Experience should improve the connections
used in later sessions without increasing the amount of text returned to the agent.

Retain one executable, one mutable file, and the existing CLI, C, WebAssembly,
and MCP contracts. No new dependency, service, model, file format, or operator
setting is required.

## Evidence and diagnosis

The December 22 local experiment used Qwen4 in separate OpenCode sessions with
a small AGENTS.md and a new Funes file. It learned four synthetic memories and
recovered the correct facts after restarting the session. The recall of Nimbo's
release owner required a separate query, and the later staging question did not
recover that owner. The stored records had no association edges.

Using the pinned libemb build, cosine similarities between the Nimbo release
window, owner, and staging memories were 0.752, 0.767, and 0.676. None met the
0.780 association threshold. An unrelated project's deployment memory also
scored 0.727 and 0.748 against two Nimbo memories. Lowering the pairwise threshold
alone would risk creating unrelated links.

The current recall expands one hop only from the strongest direct candidate,
and only when there are fewer direct matches than the result limit. It cannot
discover a strong related memory when the direct list is full. It reinforces
one traversed edge but cannot strengthen a multi-edge path.

## Contextual association

Keep the existing strong pairwise associations formed by learn and revise.
Add contextual association as an outcome of successful search:

- Consider only returned direct matches whose raw similarity is a credible
    response to the same cue. Require both similarity above
    `floor + max(0.025, (peak - floor) / 3)` and pairwise cosine similarity
    at least the existing learning floor of 0.675.
- Connect qualifying pairs in both directions with the existing integer edge
    weight. A first co-activation creates a weak link; subsequent co-activations
    strengthen it. Add or increment each directed edge at most once per search.
- Never link records solely because they were accessed consecutively, because
    they were returned via graph expansion, or because of unrelated insertions.
    Do not store the query, conversation, or an implicit session record.
- Use the stored vectors from Embdex, not a second embedding of stored text.
    Copy borrowed vector data when needed; release it before returning.
- New connections are based on the completed result set, not on speculative
    candidates. They affect subsequent interactions, never the current search.

The confidence margin distinguishes a strong match from a record barely above
the search floor. The measured Spanish cue
`Nimbo publicación responsable de releases entorno homologación` gave Nimbo
scores 0.768, 0.729, and 0.806; Duna scored 0.668. Its confidence cutoff is
approximately 0.712, retaining the three Nimbo memories and excluding Duna
from new connections. These constants are regression-tested against that fixture,
not broadly calibrated against production data.

## Bounded activation

Use a priority frontier of activated memories rather than expanding only the
best direct match. All direct matches are seeds; exact text receives activation
1 and retains precedence in final ranking. Other seeds use their raw cosine
similarity, clamped to [0, 1]. Keep the current direct ranking, reinforcement
bonus, recency calculation, and deterministic tie-break.

For an existing directed edge of weight w, define:

    conductance(w) = 0.5 + 0.5 * w / (1 + w)
    activation(target) = activation(source) * conductance(w) * 0.85

The quantity is bounded and strictly decreases along a path. The first link
has conductance 0.75; repeated use increases conductance with diminishing
returns. An association cannot amplify activation indefinitely. Recency and
use bonuses affect final direct ranking, not propagation strength.

For search:

1. Obtain the existing direct candidates and verified exact match. Calculate
    direct ranks using the same recency neighborhood as before.
2. Expand the direct seeds, examining their highest-weight outgoing edges
    (ties by ID). Keep the strongest first-hop
    candidates and then expand that frontier once. No third-hop expansion.
3. Keep the strongest valid path for each distinct node at each depth, not the
    sum of all paths. Maintain the seed and intermediate identifier for the
    selected route. Skip cycles, duplicate results, self-loops, and paths with
    activation below half the search floor. Direct seeds retain their original
    direct rank even when reached indirectly.
4. Use the existing candidate limit C for the first-hop frontier, the final
    indirect candidates, and the number of edges examined per expansion. Once
    a frontier is full, replace its weakest candidate only with a stronger one.
    Expand at most C seeds (plus a possible extra exact match) and C first-hop
    nodes. Keep at most C direct and C indirect result candidates, plus the
    exact match. Preserve the first-hop paths until second-hop expansion ends.
    Bound allocations and handle integer overflow. Full metadata parsing may
    remain proportional to stored degree, but graph expansion must not recurse
    or grow with database size.
5. Combine direct ranks with indirect activation scores, sort deterministically,
    and return at most the existing result limit R. Indirect matches compete with
    weaker direct matches instead of just filling empty slots. Recency is applied
    only to direct matches; indirect matches cannot change the recency distance
    of the original seeds.

The current defaults remain C = 12 and R = 6. The depth, attenuation and cutoff
are internal engine policy. No new CLI switches or model-specific hooks are
needed. The result limit bounds returned records, not the number of tokens in an
individual record; the existing per-record text limit is unchanged.

## Reinforcement and persistence

Select and freeze the results and their winning paths before changing any state.

- Increment each returned record's use count once. Traversed nodes which are
    not returned do not gain a use count.
- Reinforce every directed edge on a winning path to a returned indirect
    memory, not only the final edge. Deduplicate shared path edges before
    updating. Edges visited only during exploration are not reinforced.
- Apply the contextual co-activation links above in the same atomic save.
    Deduplicate overlapping changes; saturate counters at their existing bounds.
- Keep learning order, text identity, original text, search/miss counts,
    collection validation, exact CRUD, and all file metadata compatible.
- Preserve the single-writer save invariant and failure behavior.
    No visitor receives a result before the save succeeds. Failed writes
    invalidate the affected handle. Exact get and list never reinforce.
- Revise and forget still remove obsolete incident associations. Revision
    recomputes semantic links for the corrected text without preserving context
    connections to the obsolete text.

## Acceptance

Use deterministic synthetic vectors and explicit graph fixtures as well as
the real libemb model. Test multi-seed discovery, two-hop recall, weak and
strong links, competing paths, cycles, shared path reinforcement, exact-match
precedence, result and traversal budgets, and failure atomicity. Verify no
unrelated association is introduced by a weak shared cue.

Repeat the Qwen4 experiment in the workspace with a fresh memory file for
each version, identical prompts, and new OpenCode sessions. Measure whether
a single focused cue can retrieve the release window, owner and staging
after a credible shared experience; inspect paths, returned entries, graph
weights, tool call count, response correctness, and latency. Related memories
from another project may appear when stored in the same file; the agent must
interpret their applicability. Use independent memory files when projects
should not share memories. A common memory can seed independent copies.
Do not claim faster retrieval without a controlled comparison. Keep the
original database for comparison.

Run native, Wine and WebAssembly validation where supported. Update the
architecture documentation only after the new behavior is implemented and
validated.

## Native operation isolation

The repeated Qwen4 experiment exposed an existing storage race: five
concurrent learning commands all exited successfully, but only one
record survived. The loaded database snapshots were stale and each save
could replace a newer state.

Serialize each native operation on a stable, empty sibling lock file,
reload the latest committed snapshot after acquisition, and hold the lock
until the operation and save are complete. Do not hold locks while an
MCP server is idle. Use the operating system's process-owned file locks
on POSIX and Windows, so process termination releases ownership. Do not
remove the sibling while any process may use it. The WebAssembly module
reloads its own virtual filesystem; hosts sharing separate instances'
backing storage must coordinate access externally.

Preserve the existing memory format and public interfaces. Partial CLI
configuration changes merge under the same lock. Test stale open handles,
parallel learning and recall, concurrent configuration changes, and exact
CRUD visibility. Repeat the Qwen4 experiment after validating the fix.
