# Package a game

A `.luna` bundle contains a directory's files under their relative names.
Luna reads those files directly. Use one bundle for a self-contained game or
keep large resources in companion bundles. Both arrangements expose the same
[Lua filesystem](fs-assets.md).

## Build one bundle

Start with the [hello game](../README.md#make-a-game) or a directory of your
own. Put `game.json` and `main.lua` immediately inside it. The directory name
itself does not appear inside the bundle.

```text
hello/
  game.json
  main.lua
```

From the repository root, use [the desktop tools](building.md). Keep the
input files stable during packaging.

```sh
./build/luna --root hello
./build/luna_pack create hello hello-v1.luna
./build/luna_pack verify hello-v1.luna
./build/luna --root hello-v1.luna
```

`verify` should print `Package verified`. Launching the result separately
checks the manifest, entry point and game behavior. The verifier checks
archive integrity only. Verify each companion too.

**Use a new output filename outside the input tree.** The packer builds a
temporary archive, verifies it, then publishes it using a hard link that
cannot overwrite an existing file. If the destination lacks hard-link
support, build on a local filesystem that supports it and copy the finished
bundle to the destination.

## game.json

```json
{
  "id": "org.example.hello",
  "entry": "main.lua"
}
```

| Field | Rules |
| --- | --- |
| `id` | Required in a manifest. Use a stable unique string of ASCII letters, digits, `.`, `-` and `_`. The names `.` and `..` are invalid. |
| `entry` | Optional path in the mounted game. Defaults to `main.lua`. Desktop `--script` overrides it. |
| `mounts` | Optional array of directories or packages to expose in the game. |

The desktop runtime accepts games without a manifest. The default ID then
becomes `luna-development`, so those games share saves. `--game-id` overrides
the desktop storage ID for one launch. Keep the same ID across releases if
players should keep their progress.

The [Android launcher](../android/README.md) lists bundles with a root
`game.json`. It uses the manifest ID for [saves and cache](../android/README.md#save-files)
whether the bundle is linked, imported or opened from external storage.
Give unrelated games different IDs even if their bundle names differ.

## Split resources into a companion

Suppose the game reads `images/title.png`. Arrange two input directories
as follows. Keep `game.json` only in the main one.

```text
script/
  game.json
  main.lua
art/
  title.png
```

Use this manifest in `script/game.json`. The prefix supplies `images/`, so
the member inside `art.luna` is simply `title.png`.

```json
{
  "id": "org.example.hello",
  "entry": "main.lua",
  "mounts": [
    {"type": "package", "path": "art.luna", "prefix": "images"}
  ]
}
```

```sh
./build/luna_pack create art art.luna
./build/luna_pack create script game.luna
./build/luna_pack verify art.luna
./build/luna_pack verify game.luna
./build/luna --root game.luna
```

Ship both files together. When launching a bundle by filename, Luna first
checks for the declared mount inside the bundle. If the path is missing,
it checks beside the bundle. Only declared mounts become visible. On Android,
link the folder containing both files or import both in one selection.

For a loose directory root, place `art.luna` inside that root. To use loose
art during development, change the mount to
`{"type":"directory","path":"art","prefix":"images"}` and put the `art`
directory inside the root. A mount path is resolved against the original
source, independent of earlier declarations.

## Mount order

A mount requires `path`. The defaults are `type = "directory"`, `prefix = "/"`
and integer `priority = 0`. Use `"/"` for the whole game or a relative prefix
such as `"images"` to expose files under a subdirectory.

1. Try matching prefixes from longest to shortest.
2. For equal prefixes, try higher priorities first. The original directory
   root has priority **−100** and the original archive root has **100**.
   Explicit mounts default to **0**, including package mounts.
3. Resolve ties in registration order. The original root is registered first.
   Continue to the next source only for `not_found`. Other errors stop lookup.

For example, a root-level patch at priority 0 overrides a loose root but
loses to a bundled root. Use a priority greater than 100 to override both
at the same prefix. A more specific `images` mount gets tried before either.

`list` returns the first successful directory listing. It does not combine
overlapping sources. A file can therefore be readable by its full path even
when absent from a parent listing.

## Diagnose a failed launch

| Symptom | Check |
| --- | --- |
| No Android library entry | Confirm the main bundle has root `game.json` and a `.luna` extension. Resource-only bundles have no entry. |
| Missing script or image | Compare the requested path with the member name plus prefix. Check spelling, case and duplicate directory levels. |
| Startup fails before Lua runs | Verify every package, then check manifest syntax and companion filenames. A missing declared mount is fatal. |
| A specific asset fails later | Run `verify` on the deployed copy. Payload checks happen on access. |
| Existing output rejected | Pick a new release name. Stop all readers before replacing an installed file. |

Keep mounted files immutable. In-place edits or truncation can invalidate
live mappings. Checksums detect accidental damage. They cannot prove who
created a bundle or that a companion is the one you intended to ship.
Run only trusted Lua games.

For custom tools and low-level diagnostics, see the [revision 2 format](archive-format.md)
and [package tests](testing.md#pixel-comparisons-and-benchmarks).
