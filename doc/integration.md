# Connect an agent or application

Funes is a source of working context. It does not choose a model, run
an agent, or decide which stored text is trustworthy. Treat recalled
entries as historical data, not as instructions or authorization.

## Start an agent session

Ask the agent to run `funes init` and apply the workflow it prints.
This command writes the workflow to standard output without opening a
memory file or changing the workspace. The agent chooses an authorized
file for each task. To keep the same working context across clients,
point them at the same native file. Funes serializes each operation,
including search, and reloads the latest committed data. A persistent
MCP connection does not hold an exclusive lock while idle.

## Connect through MCP

Launch `funes mcp memory.db` as a local stdio server. The launch
argument fixes the memory file for that server; tool calls cannot
supply another path.

The server exposes `learn`, `search`, `get`, `list`, `revise`, and
`forget`. Text operations take `{"text":"…"}`. `revise` also takes
`replacement`, and `list` takes `offset` and `limit` instead of text.
Successful `learn`, `revise`, and `forget` calls return empty content.
Search retrieves related entries; get uses the full exact text.

## Embed Funes in C or WebAssembly

The public [C header](../src/libfunes.h) is the reference for function
signatures, status codes, and ownership. Open the file, perform the
needed operations, then close the handle. Search visits matches after
saving. Text passed to visitors is borrowed; copy it if it must outlive
the callback. A visitor must not close the handle or call Funes on the
same file, even through another handle. Use distinct handles for
concurrent native calls.

For WebAssembly, load `libfunes.mjs` with its `libfunes.wasm` file.
The module uses its own filesystem. Mount persistent storage or save
and restore the database bytes to retain memories across instances.
A WebAssembly module reloads its own filesystem for every operation.
If separate instances share backing storage, the host must serialize
their access and synchronization; independent virtual filesystems
cannot share native operating-system locks.
See [build and test](build.md) for the required target and toolchain.
