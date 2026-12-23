# 4D Write

English | [日本語](README.ja.md)

A word processor for [4D](https://www.4d.com). People write letters and reports in a form. Code fills them from records, prints them and saves them as Word, RTF, HTML or PDF files.

![The editor](docs/manual/images/editor.png)

```4d
$doc:=cs.Write.Document.new()
$doc.paragraph("Dear ").expression("name").text(",")
$doc.paragraph("We meet on Thursday.")
$doc.merge($members; {folder: $folder; name: "id"; extension: ".pdf"})
$doc.close()
```

It has the 109 commands of the 4D Write plug-in that came with 4D 2004, and 49 older ones, so old code runs again. Documents saved by that plug-in have to be converted first; the [migration guide](docs/migration/README.md) shows how.

## Install

Copy `Write.bundle` to your project's `Plugins` folder, and `WriteKit.4dbase` to `Components` if you want the classes. You need 4D 21 LTS or later.

It is made for macOS 14 or later (Apple silicon and Intel) and Windows x64. The Windows version builds and passes its automated tests, but not every check by hand was done. [Status](docs/STATUS.md) says what was tested.

## Learn

- [Tutorial project](Samples/WriteTutorial/README.md): ten lessons to run
- [Manual](docs/manual/README.md) and [command reference](docs/manual/reference/README.md)
- [Migration guide](docs/migration/README.md) from 4D Write 2004
- [Brochure](docs/brochure/4D-Write-brochure.pdf), also in [Japanese](docs/brochure/4D-Write-brochure.ja.pdf)

## Build on macOS

You need Xcode and CMake.

```bash
git submodule update --init
```

```bash
cmake -S Write -B Write/build -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build Write/build --parallel
```

```bash
ctest --test-dir Write/build --output-on-failure
```

The plug-in is written to `Write/Write-test/Plugins/Write.bundle`. For Windows, start with the [handover](docs/WINDOWS-HANDOVER.md).

`Write/` is the plug-in, `Component/WriteKit` the classes, `contracts/` the commands and codes that code and manual are generated from, `DESIGN.md` the specification.

## Release

The **Bump version** and **Build** workflows make releases. Read the next section before changing them.

## The 4D plug-in pipeline

Start with the canonical [agent skill](SKILL.md) and
[pipeline generation guide](docs/plugin-pipeline.md).
The historical [example](https://github.com/miyako/4d-plugin-template/tree/example)
branch is not synchronized with this contract; do not copy its release recipes.

Canonical [plugin development guidance](.github/instructions/plugin-dev.instructions.md#required-github-secrets-for-release) includes release-credential setup with the bundled user-run `scripts/set-release-secrets.sh` helper.

Canonical [native-plugin pipeline generation](docs/plugin-pipeline.md) is owned
here on `main`: tracked templates, controlled configuration, shared acceptance
helpers, and deterministic generation checks. The two release-facing actions are
**Bump version** (source-only) and **Build** (no version/tag input).
The separate **Build and Test** workflow provides unsigned checks.
Build preflights the immutable dispatch revision and version availability before
native work, and publishes `vVERSION` only after package verification.
The `example` branch remains the runnable scaffold and is updated separately;
the older `miyako-4d-plugin-tutorial` branch is historical, not a generation source.

The **Canonical checks** workflow tests/lints this source repository without
building, signing or publishing plugins.

The worked tutorial lives in [4d-plugin-example](https://github.com/miyako/4d-plugin-example)
and pins this canonical source as a submodule. See the
[repository compatibility notes](docs/plugin-pipeline.md#repository-identity-and-submodule-compatibility)
before changing repository names or consumer URLs.

## Licence

[MIT](LICENSE). Skia, lexbor and the other libraries keep [their own licences](THIRD-PARTY-NOTICES). 4D is a trademark of 4D SAS.
