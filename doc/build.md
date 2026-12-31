# Build and test Funes

Build from a checkout with Git, Make, CMake 3.19 or later, Ninja, and the C
and C++ toolchains for the selected target. The first build fetches the
exact Embdex and libemb revisions declared in [manifest.json](../manifest.json).
The checkouts live under `lib/kaisarcode/`. No sibling project checkout
or prebuilt dependency is required.

## Choose a target

Run `make` for the native target, or build an explicit target such as
`make linux/aarch64`. Run `make deps` to synchronize the declared
dependencies without building them. Output goes under
`bin/<platform>/<architecture>/`.

`make all` builds the target matrix defined in the [Makefile](../Makefile).
Linux, Windows, macOS, and Android targets build the CLI and libraries.
iOS device and simulator targets package static archives. WebAssembly
produces a loadable module and static archives. CLI and stdio MCP run
only on native targets that ship the executable.

Apple cross-builds use osxcross, Android builds use the NDK, and the
`wasm/wasm32` target uses Emscripten. Each target requires its compiler
and SDK to be installed before building.

## Run checks and package artifacts

Run the project style validator with `kcs .`. Build the corresponding
target before invoking its tests. Native and Wine test commands compile the
contract test executable against the already built libraries and CLI, without
rebuilding the product:

```sh
make
make test
make windows/x86_64
make test wine
make wasm/wasm32
make test wasm
```

Windows runtime tests use Wine. WebAssembly tests use Node.js.
On native Linux, `make test valgrind` runs the native suite under
Valgrind. Use `make dist` to package the native build or `make dist all`
to package the available builds after `make all`. Packaging requires
`zip` and does not rebuild, install, or publish the product.

Archives are written to `dist/funes-<platform>-<architecture>.zip`.
Each contains one `funes/` directory with the target's artifacts, C
header, and dependency licenses. Extract the matching archive; for
native CLI targets, keep the bundled libraries alongside the executable
and run `./funes --version` (or `funes.exe --version` on Windows).

iOS packages contain static libraries rather than an executable.
WebAssembly packages contain the module and its static libraries.
See [integration](integration.md) for library and MCP usage.

Use `make clean` to remove generated build and packaging outputs, including
those of the dependencies declared by this project and their nested
dependencies. The source checkouts, pinned revisions, and Git metadata are
preserved. Cleaning does not access the network. This also removes CMake
caches that retain an old absolute source path after moving the checkout.
