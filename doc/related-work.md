# Related work

Several memory systems use semantic retrieval, associations, or past
use to decide what to return. The useful comparison is what each
system changes after a recall and what it treats as recent.

## Memory systems for agents

[LongMemory](https://github.com/CaviraOSS/LongMemory), formerly
OpenMemory, is a local-first memory engine with associative retrieval
over typed relationships. Its current design documents explicit
reinforcement and can apply a decayed score during associative recall
without persisting the decay. Funes instead makes experience itself a
persistent reinforcement event. Returning an entry updates its use
count; reaching it through a link strengthens that link.
[LongMemory lifecycle changes](https://github.com/CaviraOSS/LongMemory/blob/main/CHANGELOG.md#deterministic-memory-lifecycle).

[MemoryBank](https://arxiv.org/html/2305.10250) strengthens an entry
when it is recalled and resets the elapsed-time variable in its
Ebbinghaus-inspired retention model. It is a close comparison for
reinforcement. Funes keeps the observation order after recall
and does not weaken entries simply because time has passed.

[A-MEM](https://papers.nips.cc/paper_files/paper/2025/hash/19909c36f51abc4856b4560aff3d36d6-Abstract-Conference.html)
links notes and uses a language model to enrich them. Adding a note
can update the context and attributes of earlier notes. In Funes,
experience updates retrieval signals and associations without
a generative model rewriting or interpreting the stored text. A later observation does not overwrite the earlier one.

[Generative Agents](https://arxiv.org/abs/2304.03442) combines semantic
relevance, importance, and a recency score that decays with time since
last retrieval. This keeps recently accessed memories prominent.
Funes separates those signals: recalling an older entry can strengthen
it without making it newly learned.

## What Funes adds

Funes measures recency within the jointly activated neighborhood.
Later observations count in proportion to their activation; unrelated
intervening experiences do not change the recency calculation. Ordered
episodes let several stimuli evoke a coherent past group independently
of pairwise semantic similarity. The [memory guide](memory.md) describes
these signals and the [architecture](architecture.md) specifies the rules.

An agent can keep decisions, preferences, and lessons in one
portable file outside a project's source tree and consult it in
a later session alongside the project documentation.
Funes returns the original entries and leaves interpretation and
answer generation to the caller.

This comparison describes design choices. It does not establish
performance or retrieval-quality differences between the systems.
