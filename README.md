# Funes

Funes gives people and software agents a local memory they can carry
between sessions. Store a decision, a preference, or a lesson once.
Later, describe what you need in your own words and Funes can retrieve
related entries even when the wording is different.

For example, an agent joining a project can look up which database to
use for integration tests without loading its entire working history.
The project documentation still describes how to run the tests. Funes
can sit alongside documentation, skills, and other sources the agent
already uses. The memory lives in a file that you can keep outside the
repository and reuse with a different agent or model.

Funes returns the original text. The person or agent reading it decides
what is relevant and checks whether it still applies. The name comes from
Jorge Luis Borges's story *Funes the Memorious*.

## Quick start

From a source checkout, run `make` to build for your machine. The first
build fetches the dependencies listed in `manifest.json`. The example
below uses the Linux x86-64 binary; for other systems, see
[Build and test](doc/build.md).

```sh
make
./bin/linux/x86_64/funes learn memory.db "New services use the staging database for integration tests."
./bin/linux/x86_64/funes search memory.db "Which database should integration tests use?"
```

`learn` creates the file if needed and is silent on success. The search
returns the memory you stored:

```text
Related memories:
- New services use the staging database for integration tests.
```

Reuse the same file in a later session to recall what you learned.
Give each collection its own file when you want to keep its memories
separate.

## Documentation

- [Architecture and memory protocol](doc/architecture.md): engine behavior, reimplementation, and agent queries.
- [Build and test](doc/build.md): prerequisites, targets, and packaging.
- [Command-line reference](doc/cli.md): inspect, revise, forget, and configure memories.
- [Connect an agent or application](doc/integration.md): startup, MCP, C, and WebAssembly.
- [How memory works](doc/memory.md): association, reinforcement, and recency.
- [Related work](doc/related-work.md): comparable memory systems and how Funes differs.

## License

The project license has not been selected. Dependencies retain their
own licenses.
