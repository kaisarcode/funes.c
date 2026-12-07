# Command-line reference

The CLI accepts a local memory file and plain text. Quote text and
filenames that contain spaces. Use `funes -h` or `funes --help` to see
the command forms and `funes -v` or `funes --version` to print the version.

## Store and retrieve memories

```sh
funes learn memory.db "The integration tests use the staging database."
funes search memory.db "Which database should integration tests use?"
funes get memory.db "The integration tests use the staging database."
funes list memory.db 0 20
```

`learn` is silent on success. `search` returns related entries and
reinforces them. It does not store the query. A search with no matches
prints `No related memories.` and still counts as a successful search.

`get` uses the full exact text. `get` and `list` emit one JSON string
per result without reinforcing memories or creating a file. Run
`list FILE` to show all entries or pass an offset and limit to page
through a large file. Listing order stays stable while the file is
unchanged.

## Correct, remove, or move an entry

```sh
funes revise memory.db "The integration tests use the staging database." "The integration tests use a disposable database."
funes forget memory.db "The integration tests use a disposable database."
```

Both commands require the complete stored text, not a similarity match.
They are silent on success. A missing original or a revision that would
duplicate a different entry fails. Errors produce a nonzero exit status.

To move an entry, learn it in the destination file, verify it with
`get`, then forget it in the source. This is not atomic: interruption
can leave both copies. Reinforcement and associations stay local to
each file. Forgetting removes the entry from current memory, not from
old journals, snapshots, or backups.

## Configure a memory file

```sh
funes config memory.db
funes config memory.db --candidates 48 --results 12
funes config memory.db --recency 0
funes config --help
```

Without options, `config` prints the effective settings as `key=value`
lines. Set only what you want to change. Options may appear in any order;
unknown, invalid, or repeated options do not change the settings.

| Option | Setting | Default |
| --- | --- | --- |
| `-c`, `--candidates` | Maximum direct candidates considered | 12 |
| `-n`, `--results` | Maximum memories returned | 6 |
| `-r`, `--recency` | Recency boost | 50 |
| `-f`, `--reinforcement` | Reinforcement boost | 15 |

The result limit must be positive and no greater than the candidate
budget. Each boost is expressed in thousandths of a similarity point
and accepts values from 0 to 1000. Zero disables that boost. Settings
are stored in the file and used through the CLI, MCP, C, and WebAssembly.
