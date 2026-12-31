# Changelog

## Version 1.0.0

Stable release of Funes with experience-driven associative memory.

- Record ordered groups of concepts as experiences and evoke coherent
  groups through semantic and episodic associations.
- Combine recall, observation, and reinforcement in one operation without
  requiring a generative model to manage memory.
- Preserve observation order independently of recall, and rank recency
  within the activated neighborhood instead of by elapsed time.
- Consolidate memory snapshots with sleep and support concurrent native
  access through stable file locking.
- Expose the experience workflow through CLI, MCP, C, and WebAssembly.

Existing schema 1 memory files can be upgraded by the first successful
experience. Back up the file before upgrading; older binaries cannot read
the upgraded schema.

## Version 0.1.0

Initial pre-release of Funes, a local, portable memory for AI agents.

- Store and retrieve related memories from a local file without relying
  on a language model.
- Rank memories by semantic relevance, association, reinforcement, and
  recency within the relevant semantic neighborhood.
- Inspect, revise, and forget stored memories, and configure retrieval
  for each memory file.
- Access memory through the command line, MCP, C, and WebAssembly.
