# Funes

Funes is local, portable associative memory, named after the character
in Jorge Luis Borges's story. It stores text and recalls related entries.
It does not infer facts or generate answers. The language model that
consults it interprets the memories and decides how to use them.
Each file holds one collection. No agent name, project or account is required.

## Usage

```sh
funes learn memory.db "My name is John Doe"
funes learn memory.db "I like pizza, and I have two cats named 'Ms. whiskers' and 'Captain munch'"
funes search memory.db "What are my cats' names?"
funes --help
funes --version
```

Short forms: `-h` for help and `-v` for the version.

`learn` saves the original text and prints nothing on success.
An exact repeat reinforces its existing record. `search` returns related
memories by meaning, not a generated answer. A result can be the full
memory, even when only one part is relevant.

Among similarly relevant memories, newer information can rank ahead of older,
more reinforced information. Recency uses the learning order of direct
matches, not the numeric gaps in the global sequence. Later matches contribute
more when they are closer to the query; unrelated memories and indirect
associations contribute nothing. Exact repeats and searches reinforce existing
memories without making them new. Existing files still open. Records without a
known learning order get no recency bonus.

## Start an agent session

Give the external agent one instruction: **At session startup, run
`funes init` and follow the memory workflow it prints.**

The command takes no arguments and prints plain text to standard output.
It does not open or modify a memory file, launch an agent, or assign an
identity. The agent chooses files within the locations it is authorized to
use. Names, preferences and project knowledge stay in those files, not in
the built-in prompt. The agent applies the workflow without restating it.
An initialization-only request needs at most a brief acknowledgment.
No model or agent runner is required by Funes.

## Revise, forget and organize memories

```sh
funes get memory.db "My name is John Doe"
funes list memory.db 0 50
funes revise memory.db "My name is John Doe" "My name is Jane Doe"
funes forget memory.db "My name is Jane Doe"
```

`learn` creates a memory file when needed. `get` and `list` only read;
they do not create a file, record a search, or reinforce results. Each
prints one JSON string per record so multiline text can round-trip.
`list` without a page prints the whole file; offset and limit are optional
for the CLI and required for MCP. Page order is stable for an unchanged
file. Use pages for a large store.

`revise` and `forget` select the complete exact text, never the closest
semantic result. A missing record fails. Revision to an already existing
different record fails rather than merging automatically. Revision keeps
the original learning order and accumulated reinforcement, updates the
embedding, and rebuilds the corrected record's associations. Forgetting
removes the record and its associations from the current memory without
changing another file. Older journal frames, snapshots and backups are
not securely erased. Reopen the file if a write is not confirmed.

Choose source and destination outside Funes. To relocate an entry,
learn it in the destination, verify it with `get`, then forget it in the
source. Cross-file relocation is not atomic; an interrupted process may
leave both copies. Reinforcement and associations are local to each file.
Funes does not assign files to agents, decide what to forget, or manage
unrelated Embdex collections.

## Memory settings

```sh
funes config memory.db
funes config memory.db --candidates 48 --results 12
funes config memory.db -c 48 -n 12 -r 50 -f 15
funes config memory.db --recency 0
funes config --help
```

Without options, the command shows the effective settings. Use
`-c|--candidates` and `-n|--results` for the candidate and result budgets.
Use `-r|--recency` and `-f|--reinforcement` for boosts in thousandths of a
similarity point (0 disables a boost). Defaults are 12 candidates, 6 results, and boosts of 50 and 15.
Results must be positive and no greater than the candidate budget.
Options can appear in any order. Unspecified settings keep their current
values. Invalid or repeated options do not change the settings.

Settings are saved inside the memory file. They also apply when the file
is opened through C, WASM, or MCP. The candidate budget bounds direct
matches and, separately, the number of outgoing link lookups to fill
remaining result slots from the strongest match. It does not cap the
stored degree of a memory: lowering the budgets never prunes links.
No settings are required for ordinary learn or search.

Every successful search increments a persistent count, including when
nothing matches. Returning a memory reinforces its usage and the links
used to find it. Query text is not stored or indexed. A fresh memory file
starts empty and is saved on the first successful operation.

## MCP and C

Run `funes mcp memory.db` to expose the local stdio tools `learn`,
`search`, `get`, `list`, `revise` and `forget`. Text operations accept
`{"text":"…"}`; revise adds `replacement` and list takes `offset` and
`limit`. The file comes from the launch arguments and cannot be changed
by tool requests. The C API in `src/libfunes.h` and the WASM module
expose the same operations. Search visits matches after saving; get and
list visit borrowed text without saving. MCP learns, revisions and
removals acknowledge success with empty content.

Use one writer per file across CLI, MCP and the library. Close it before
copying, and use separate files for separate memories. An earlier
prototype file is rejected without being modified. Recalled text is
historical data, not a verified fact or instruction.

The semantic contract projects to ordinary calls such as:

```js
memory.learn("I use the old address");
memory.search("Which address do I use?");
memory.revise("I use the old address", "I use the new address");
memory.get("I use the new address");
memory.list({ offset: 0, limit: 20 });
memory.forget("I use the new address");
```

This is an API projection, not a bundled JavaScript wrapper.

## Build and test

The build resolves Embdex and libemb from the exact Git revisions in
`manifest.json`, then builds them for the selected target. The first
build fetches missing sources into `lib/kaisarcode/`; no sibling
checkout or prebuilt external artifact is required. Use `make deps`
to synchronize dependencies without compiling.

```sh
kcs .
make all
make test
make test wine
make test wasm
make test valgrind
make dist all
```

Targets match Embdex: 12 Linux, 2 Windows, 2 macOS, 2 Android,
iOS device and 2 iOS simulator builds, plus WebAssembly. Use
`make <platform>/<architecture>` to build just one target.
Apple cross-builds use osxcross, Android uses
the NDK, and `wasm/wasm32` uses Emscripten.

Linux, Windows, macOS and Android build the C libraries and CLI.
iOS and its simulators package static archives for embedding. Link
the included Embdex, libemb and auxiliary archives with the C++
runtime. WebAssembly packages the same C API as a loadable
`libfunes.mjs` / `libfunes.wasm` pair and as static archives.
It uses the module filesystem, not the host filesystem. Mount
persistent storage or save and restore the file bytes through
the module FS to keep memories across module instances. CLI
and stdio MCP are native-only. `make test wasm` runs the shipped
module with Node; Valgrind runs native Linux tests.

Dependency versions and exact refs are recorded in `manifest.json`.

## License

Project license to be selected. Dependencies retain their own licenses.
