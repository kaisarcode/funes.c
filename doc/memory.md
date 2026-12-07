# How memory works

Funes stores text that a person or an agent explicitly chooses to
keep. It finds related entries from a query, returns their original
text, and records how they were retrieved. The record of a search can
change what a later search brings back, even when no new text was
learned.

The analogies below come from experiments on human recall and models
of that behavior. They explain the design choices. Funes does not use
a biological model of neurons or synapses, and the cited studies do
not validate its ranking algorithm.

## A cue can lead to another memory

In experiments on free recall, both semantic and temporal proximity
can affect which item a person recalls next. These are distinct
relationships, as [Howard and Kahana's recall study](https://www.sciencedirect.com/science/article/pii/S0749596X01927986)
illustrates.

In Funes, a query acts as a cue: the first pass finds text with similar
embeddings. Learning can connect the newly learned text with sufficiently
similar entries in both directions. When the direct matches leave room
for more results, Funes checks outgoing links from the best initial
match, starting with the strongest links. A linked entry need not be
similar enough to the query to appear as a direct match. This is a single
step through stored links, not a simulation of activity spreading through
a neural network.

## Recall changes what is easier to find

[Karpicke and Roediger](https://doi.org/10.1126/science.1152408) found
that repeated retrieval improved delayed recall in a vocabulary-learning
experiment. In Funes, retrieval has a simpler, specified effect: returning
an entry increments its use count, and reaching it through an association
strengthens the link used. The file keeps those updates. An exact `get`
or `list` does not reinforce anything.

A direct match's use count adds a bounded bonus to its similarity score.
For use count `u`, the fraction of the configured bonus is `u / (1 + u)`.
The first use makes a larger difference than the hundredth use.
Learning the exact same text tracks another learning event on the existing
record rather than creating a duplicate or resetting its original learning
order. The direct-match boost uses the use count, not the learning count.

## What decays is the recency bonus

[Howard and Kahana's temporal-context model](https://www.sciencedirect.com/science/article/pii/S0022249601913884)
addresses human recency and temporal contiguity. Funes borrows the
distinction between when an item was learned and the context in which
it is recalled. Its context is the set of direct matches for the current
query. It does not reconstruct a person's experience or implement
that model.

Funes orders eligible direct matches by when they were first learned.
Each later match contributes to an older match's distance in proportion
to its similarity to the query. For example, a later match halfway
between the similarity threshold and the strongest direct match adds
half a unit of distance. The recency bonus is divided by one plus the
accumulated distance. A match with no later eligible matches gets the
full configured bonus. A record without a known learning order gets
no bonus. Exact text matches take precedence over ranking boosts.

For the same set of direct matches, inserting unrelated memories between
two learning events leaves this calculation unchanged. Indirect matches
found through links do not contribute either. The recency bonus can
let a newer entry outrank an older, frequently recalled one without
removing it. The [regression tests](../src/test.c) cover this after reopening,
including a fixture with 2,048 unrelated entries and a partially
related entry whose similarity affects the ranking.

Nothing weakens just because time passes. There is no wall-clock
half-life, automatic eviction, or decay of stored use counts or links.
Recency affects ranking for a particular query; it does not erase
the underlying text. Removing an entry is a separate operation. See
[configuration](cli.md#configure-a-memory-file) for the per-file budgets
and boosts.

## Where it fits alongside documents and RAG

A Markdown file is an explicit, reviewable source. Read the relevant
document directly when you already know where a project rule or current
interface is defined. Reading it does not change its contents or
future lookup behavior.

[Retrieval-augmented generation](https://arxiv.org/abs/2005.11401) uses
retrieved material to inform generation. Funes can supply material
to such a workflow, but it does not generate a response or require a
document corpus. Its distinctive behavior is in the store: explicit
learning and recall update the ranking signals and associations that
future queries use. A returned entry is historical context, not proof
that a claim is true or still current.

## Copy and maintain a memory

Close the memory before copying it, and do not run competing writers
against the same file. Search is a writer because it persists recall
activity. A successful search records a count even on a miss; it does
not store the query text.

New stores identify their collection as `funes/memory`. Compatible files
already saved as `tr3/memory` remain readable and writable under their
original identifier. Opening or updating one does not migrate it.
Files that mix the identifiers or use an incompatible format are rejected.
