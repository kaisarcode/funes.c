# Command-line reference

Funes accepts a local memory filename followed by one or more compact
concepts. Quote concepts and paths containing spaces.

```sh
funes memory.db "Funes cross-compilation" "Wine validation" "KCS standards"
funes memory.db "Funes Windows validation" "Wine"
funes sleep memory.db
```

Each invocation records one experience and returns a coherent group of
historical concepts as plain text, one per line. If no relevant prior
concepts exist, the command succeeds silently. New concepts never echo
back from their own experience, and repeated concepts share exact nodes.

Supply up to 12 concepts per experience. Each is a single line of
nonblank UTF-8 up to 1,024 bytes. Supply concise meanings with relevant
qualifiers or factual references, not arbitrary document fragments.
A call returns at most six entries by default, capped at 12, with a
total output of at most 4,096 bytes. Errors produce a nonzero exit
status; successful recall is emitted only after the experience commits.

To explore an evoked idea, share that concept with additional context.
There is no separate cognitive search, learning, or lookup step.

`sleep` consolidates the committed graph and episodes into a compact
snapshot without changing the concepts, associations, or observation
orders. It is optional and does not require a model or schedule.

Use `funes -h` or `funes --help` for supported ordinary forms and
`funes -v` or `funes --version` for the version.

## Integration

`funes mcp memory.db` serves one memory over standard input and output.
See [integration](integration.md) for the experience and sleep tools.

## Administrative and compatibility operations

Existing applications can still call earlier exact inspection and
management commands, including `get`, `list`, `forget`, and `config`.
They are not part of ordinary experience-based interaction. An exact
administrative removal also removes the concept from its episodes;
remaining episode members are retained. Removal does not erase backups
or historical data in old files. Corrections to experienced concepts
should be submitted as new observations. Legacy exact replacement
rejects an observation belonging to an episode.

The earlier `learn` and `search` entry points are retained for clients
migrating to the experience contract but are not advertised as ordinary
commands or MCP tools. Learning, searching and replacement through
those old operations are rejected once a file has recorded an experience.
The earlier `funes init` integration now prints the concise experience
workflow.

## Configure a memory file

```sh
funes config memory.db
funes config memory.db --candidates 12 --results 6
```

Stored configuration is compatible with existing files. Experience
operations apply the bounded candidate and result limits above even
when an earlier configuration specifies higher values. Recency and
reinforcement remain configurable independently in thousandths of a
similarity point. Zero disables the corresponding bonus.
