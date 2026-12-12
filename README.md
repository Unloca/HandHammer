# HandHammer

**HandHammer** is a native C++ desktop **engineering workspace** for Ubuntu with a token-frugal
AI coding agent. Inspired by Source Insight's instant navigation, it lazy-loads large directory
trees and indexes in the background so the UI stays responsive, and it keeps prompt costs low by
sending file pointers and selections on demand instead of whole files. It also fits real-world
multi-disciplinary project folders: PDF and Office documents open in their own applications from
a double-click, and any other file—KiCad or FreeCAD projects included—can be handed to its
system default program from the right-click menu.

Under the hood it is Qt 6 + libclang: open a directory and it indexes the tree, giving you a
fast file browser, symbol search, full-text content search, and an AI agent that reads, edits,
and patches files with your review and a command allow list.

## Features

- **File browsing**: lazy-loaded tree, large-directory aware, hex view for binary files.
- **Indexing**: libclang-based symbol index, full-text search, "find callers / references".
- **Editing**: syntax highlighting, search & replace, edit preview before anything is written
  to disk, per-file edit history.
- **AI assistant**: works with any OpenAI-compatible chat endpoint. The model can call tools
  (search, read, patch, run allowed commands) and you approve or reject each change.
- **Safety rails**: patch staging with syntax check, command allow-list with a sandbox,
  workspace checkpoints and rollback, optional TLS certificate pinning.
- **Localized UI**: English source strings with Simplified Chinese, Spanish and Portuguese
  translations.
  On first run the UI language follows the system locale.

## Requirements

- Linux (developed on Ubuntu)
- CMake 3.16+, a C++17 compiler, Ninja (optional)
- Qt 6.2 or newer: Widgets, Concurrent, Network, Core5Compat, Sql
- libclang 14 or newer (LLVM C API)

On Debian/Ubuntu:

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build \
  qt6-base-dev qt6-5compat-dev qt6-l10n-tools libqt6sql6-sqlite libclang-dev
```

## Build

```bash
./build.sh          # incremental build into ./build
./build.sh -f       # wipe ./build and configure from scratch
./build.sh -c       # clean build directories
```

The binary is written to `build/handhammer`.

Manual CMake build works too:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Run

```bash
./build/handhammer
```

Open a directory (Ctrl+O), and indexing starts in the background.

To use the AI assistant, open Settings and add an OpenAI-compatible endpoint (base URL,
model name, API key). Credentials are stored locally in your user settings, never in this
repository.

## Privacy

HandHammer does not send anything anywhere by itself. When you use the AI assistant, the
text of the files the model asks to read, plus your prompts, are sent to the endpoint you
configured. Everything else (index, settings, checkpoints) stays on your disk.

## Tests

```bash
./scripts/verify.sh
```

This builds the UI/behaviour probes in `verification/` and runs them through `ctest`.
`verification/eval` and `verification/index_tools` hold the AI-agent evaluation harness and
index regression fixtures.

## Project layout

| Path | Contents |
| --- | --- |
| `src/` | Application source (Qt widgets, indexing, AI agent loop, tools) |
| `verification/` | Probe programs and evaluation harness |
| `translations/` | Qt `.ts`/`.qm` translation files |
| `third_party/` | Vendored md4c Markdown parser |
| `prompts/` | Tool instruction text handed to the model |
| `build.sh` | Convenience wrapper around CMake |

## License

Apache License 2.0 — see [LICENSE](LICENSE) and [NOTICE](NOTICE).
Redistributions must keep the `NOTICE` file and the author attributions.

Third-party components:

- Qt 6 — LGPLv3 (dynamically linked)
- libclang / LLVM — Apache-2.0 with LLVM exception
- md4c — MIT
