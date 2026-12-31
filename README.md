# Funes

Funes is a local, portable associative memory system for AI agents. It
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

Download a compatible package from [releases](https://github.com/kaisarcode/funes.c/releases).
Extract the archive and open a terminal in its `funes/` directory.
The CLI uses the libraries included in the package; it does not require
an LLM service, agent framework, or account.

Alternatively, build from the source checkout. The first build fetches
the exact dependencies declared in `manifest.json`. On Linux x86-64:

```sh
make
cd bin/linux/x86_64
```

Run the following commands using either the extracted or built executable:

```sh
./funes memory.db "Funes validation" "Wine" "KCS" "Builds are in bin/"
./funes memory.db "Funes validation" "Wine"
```

The first invocation records a shared experience. The second evokes
historical concepts associated with that experience, for example:

```text
KCS
Builds are in bin/
```

Each experience can incorporate and evoke concepts at the same time.
Reuse the same file across sessions, or keep independent files for
unrelated domains. The optional `funes sleep memory.db` consolidates
the committed memory into a snapshot without changing its meaning.

## Documentation

- [Architecture and memory protocol](doc/architecture.md): joint activation, episode membership, and persistence.
- [Build and test](doc/build.md): prerequisites, targets, and packaging.
- [Command-line reference](doc/cli.md): conceptual experiences and sleep.
- [Connect an agent or application](doc/integration.md): startup, MCP, C, and WebAssembly.
- [How memory works](doc/memory.md): association, reinforcement, and recency.
- [Related work](doc/related-work.md): comparable memory systems and how Funes differs.
- [Changelog](CHANGELOG.md): version history and memory format compatibility.

## License

[![LGPLv3](https://www.gnu.org/graphics/lgplv3-147x51.png)](https://www.gnu.org/licenses/lgpl-3.0.html)

This project is distributed under the **GNU Lesser General Public License version 3 (LGPLv3)**.
