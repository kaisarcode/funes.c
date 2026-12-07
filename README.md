# Funes

Funes is a local, portable semantic memory system for AI agents. It
allows agents to retain knowledge across sessions, learn from previous
work and build upon their accumulated experience.

Each agent can develop its own memory over time, consolidating
knowledge and retrieving relevant information without loading its
entire working history. Memories are independent of the underlying AI
model and can be transferred, shared or reused across different
agentic environments.

The project takes its name from *Funes the Memorious*, a short story
by Jorge Luis Borges.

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

[![LGPLv3](https://www.gnu.org/graphics/lgplv3-147x51.png)](https://www.gnu.org/licenses/lgpl-3.0.html)

This project is distributed under the **GNU Lesser General Public License version 3 (LGPLv3)**.
