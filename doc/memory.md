# How memory works

Funes treats a compact concept, not a chunk of arbitrary prose, as its
unit of memory. One experience can contain multiple concepts that evoke
a coherent group of previous observations. A concept may also point to
a document, location, or other source without retaining its full contents.

Funes is inspired by mechanisms of human memory, not a biological
simulation. The referenced studies motivate distinct association and
reinforcement signals; they do not validate the engine's scoring model.

## Associations

Both semantic and temporal proximity affect human recall, as illustrated
by [Howard and Kahana's recall study](https://www.sciencedirect.com/science/article/pii/S0749596X01927986).
In Funes, each stimulus activates memories with similar embeddings.
Other concepts can be evoked by associations rather than by similarity
to the stimulus.

Concepts encountered in one experience form a shared episode, whether
or not they are linguistically similar. Their order contributes to
proximity. An experience is not an arbitrary window cut from a document.

When several stimuli activate the same group, the group can win over
individually strong matches in different contexts. This makes co-occurrence
meaningful: the joint cue can evoke a remembered experience even when
some of its concepts have no direct semantic relationship to the cue.
Repeated generic cues leave traces too; group selection favors useful
contextual descriptions rather than mere clusters of cue words.

## Exposure, recall, and recency

[Karpicke and Roediger](https://doi.org/10.1126/science.1152408) observed
an effect of repeated retrieval on delayed recall. Funes applies a
simple bounded reinforcement signal when a memory or association is
evoked. Exposure is separate: a repeated observation refreshes its
observation order, and related experiences reinforce event membership.

The [temporal-context model](https://www.sciencedirect.com/science/article/pii/S0022249601913884)
informs the distinction between time and context. Funes applies recency
relative to the activated neighborhood. Later related experiences
discount an older observation's recency advantage. Unrelated activity
does not age that observation. A new concept is not inherently weak
just because it has not yet been repeated.

If a file was moved, the old path remains a historical observation.
Observing the new path creates a new memory. Recovering the older path
does not establish that the file is still there, or refresh its observation
order. The caller must verify facts when necessary.

No data decays by wall-clock time, and no observation is automatically
deleted for infrequent recall. Older observations can remain accessible
through an appropriate cue. See [architecture](architecture.md) for
the concrete operational contract.

## Documents and RAG

A document is an explicit source of content. A memory can evoke the
fact that the document exists and the reason to consult it, without
copying the entire document into the memory. Funes can supply references
to a retrieval-augmented generation system, but is not a document
indexer or generator. It changes its graph and observations through
ordinary experience.

## Scope, copying and sleep

Use separate memory files for unrelated domains. A common initial memory
can be copied to establish independent states that evolve independently.
An association within a file does not establish that a returned concept
applies to the current task.

Native operations acquire a stable sibling `FILE.lock` before reading
and modifying the committed file. The empty lock contains no memory
data. Leave it in place while a process may use the file. Close handles
and stop operations before copying or replacing a memory file. Older
non-cooperating writers and external file changes are not coordinated.

The optional `funes sleep memory.db` command consolidates the committed
snapshot and discards redundant journal representation. Identical concept
and event identities already consolidate during experience. It does not
edit the meanings, delete forgotten concepts, or require an AI model.
