# Portable memory for agent workflows

Working draft. Funes is the project name for the memory system
explored in the prototype. The publication format is open.

## Proposal

A developer should be able to carry an agent's working context between
projects without adding it to each project's source tree. The repository
owns its code, tests, build instructions, public contracts, and
documentation. Those artifacts describe the project and remain part of
its source. A developer's editorial preferences, delegation strategy,
review procedures, and lessons from earlier sessions belong to the
developer's working environment.

The distinction matters when repositories are shared. A project rule
can specify which checks a contribution must pass without specifying the
contributor's agent roster, models, or prompts. One contributor may use
predefined specialists while another runs fresh general-purpose instances
against a shared memory. Both can deliver to the same project contract.
Keeping private working context outside repository publication also
reduces the chance of committing personal notes, private paths, or
developer-specific instructions by accident. It does not make a memory
file confidential. An operator still has to control who can read or
receive it.

## Working model

Funes stores discrete text entries and their associations in a local
file. An agent starts with an assignment and a short memory entry point.
It queries the procedure or preference needed for the task, then checks
the live code and documentation for project facts. Search returns
related entries for the agent to interpret; it does not answer the
question or authorize an action. Learning and correction happen through
explicit operations. The agent or operator chooses what is worth
retaining.

Reusing an entry can reinforce it. Chronological order still reflects
when it was learned; recalling an old entry does not make it new. A
correction can revise the exact entry or replace obsolete guidance,
while reaffirming a fact leaves its learning order intact. A reusable
convention often needs a literal example: a help screen with specific
labels and spacing carries information that a note saying “follow the
standard CLI format” leaves out.

The memory file travels independently of the project. It can coexist
with Markdown skills, document retrieval, and existing agent runtimes.
It may take over particular jobs, such as retrieving a validation
procedure, where that is useful. It does not require a replacement
agent runtime, a fixed roster, or the migration of project
documentation. An orchestrator is one way to coordinate independent
parallel assignments. Each instance can query the protocol it needs.

Portability has an observability cost. Exact entries can be inspected
with `get` and `list`, but a database snapshot does not offer the
line-by-line review and commit history of plain text in Git. Searches
can modify reinforcement, so concurrent use of one file needs
coordination. A project document remains the appropriate place to
review and version a change to the project itself.

## Preliminary evaluation

Four assignments were run with fresh agents: two questions about
engineering procedures, one implementation of a small C library and
CLI, and one utility whose prompt did not specify a language. The
comparison uses the archived Markdown Work controls and the prototype memory workflow.
The task prompts were the same. Agents using the prototype
received disposable copies of the developer memory; the shared original
was not modified by the runs. No agent saw the scoring rubric.

| Assignment | Markdown Work | Prototype memory |
| --- | --- | --- |
| Procedure questions | 151.6 s combined; 12/12 criteria | 93.9 s combined; 12/12 criteria |
| C library and CLI | 224.7 s; 8/8 criteria | 187.4 s; 8/8 criteria |
| Utility with no language specified | 187.5 s; chose C11 | 178.3 s; chose C11 |
| Returned context across all tasks | 514,668 bytes; 114 accesses | 165,635 bytes; 32 accesses |
| Local source access across all tasks | 0.30 s | 3.29 s |

The library assignments covered source and artifact naming, exact help
and version output, numbered tests, and actual KCS, build, native, Wine,
and WASM checks. Both agents initially got a successful WASM command
without running the compiled C tests. Both identified the gap and fixed
the runner. The final logs verified the C and JavaScript tests. The
utility checks differed across optional platforms, so their elapsed
times are not a comparable speed measurement.

The final answers passed 20 of 20 scored criteria for each system. A
review against the available rules, logs, and artifact probes found no
material contradictory claim in those answers. The study did not
estimate a hallucination rate. It did not include enough cases with
missing, stale, or conflicting evidence to do so.

The tools took longer to query the prototype than to read the Markdown
sources. End-to-end time still fell on the scored procedure and library
tasks, alongside the reduction in returned context. Returned bytes are
not model tokens. Timings include reasoning, tool waits, builds, and
retries. These are single observations against historical controls,
rather than a controlled estimate of the effect of the file format.
The evaluation did not test delegation in any particular agent client.

## Further evaluation

A repeated comparison should freeze both knowledge sources, model and
tool configuration, then randomize run order and repeat each task.
Match the validation matrix across variants. Record lookup time,
context returned, actual model token use when available, and complete
task time separately. Score factual claims against independent
evidence, including cases where the correct result is to report a gap.

A learning experiment should measure the specific benefit of a
correction. Introduce a failure that can be reproduced, store the
missing rule or example, and use an unseen task with a fresh agent to
test transfer. Compare that with refining the canonical Markdown
instructions. Observability can be tested in parallel: measure whether
another developer can explain why a rule was retrieved, find its
source, and identify what changed between snapshots.

The local prototype benchmark archive has a
`COMPARISON.md` that consolidates the baseline and the final run. The tasks,
rubrics, per-run answers, command logs, and independent CLI probes
remain in that archive. Publishing a paper would require selecting and
sanitizing evidence separately.
