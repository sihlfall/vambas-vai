<p align="center">
  <img src="assets/vambas-vai-otter.png" alt="Vambas-vai mascot: an otter in a blue scarf running with a BAS file" width="256">
</p>

<h1 align="center">Vambas-vai</h1>

<p align="center">
  <em>¡Vamos, básico! — vai!</em><br>
  <em>Build and test classic BASIC projects as native code</em>
</p>

> [!WARNING]
> **This project is alpha. We advise against production use without extensive testing.**

Vambas-vai brings a conventional command-line workflow and portability between
Windows and other platforms to classic BASIC&mdash;the language of 1990s-style
Windows application development and Office macros. Vambas-vai currently works
with `.vbp` projects and `.bas`, `.cls`, and `.frm` source files, with familiar
features such as class modules, `Variant`, properties, and `On Error`.

We hope that Vambas-vai can increase productivity by making projects easier to
build, check, and test from the command line. This supports automated build
pipelines and AI-assisted coding workflows.

Currently, Vambas-vai supports:

- **Native executables** for Windows and Linux, on 32-bit x86 and 64-bit x86.
- **Native tests** written in BASIC, using test annotations in the style of
  [Rubberduck 2](https://github.com/rubberduck-vba/Rubberduck), with filtering,
  JSON output, and JUnit reports.
- **Editor tooling** through a language server, including diagnostics, hover,
  go to definition, and semantic highlighting.

Vambas-vai also provides compiler services for companion tools: a separate
VS Code extension and a Jupyter kernel for running BASIC code in notebooks.

The compiler implements a large and growing subset of the language, including
support for native forms and Windows COM integration. Code using the portable
runtime can run on Windows and Linux; Windows API calls and COM automation
depend on the corresponding Windows components.

For Office projects, export the source modules first. Routines using supported
BASIC features and the portable runtime can be built and tested independently
of Office. Code that accesses Excel objects such as `Range`, `Worksheet`, or
`ThisWorkbook` currently needs mock objects for testing or an explicit
automation bridge to Excel on Windows. We hope to make this integration easier
in the future.

## Usage

### Basics

The `vbvai` command follows a Go-style workflow:

```sh
vbvai check path/to/project
vbvai build -O2 path/to/project
vbvai run path/to/project
vbvai test path/to/project
vbvai test -run Addition -json path/to/project
```

A project is a directory containing source modules or a `.vbp` file. Omitting
the project uses the current directory.

A `.vbp` file selects startup through its `Startup` setting:
`Startup="Sub Main"` selects a parameterless `Sub Main` in a standard module,
and `Startup="Form1"` selects a supported native form named `Form1`. Without a
startup setting, the compiler looks for a unique parameterless `Main` in a
standard module. Use `-entry Module.Procedure` to select an entry point
explicitly or override the project setting.

Use `-o FILE` to choose the executable's name, and `-target windows/amd64`,
`windows/386`, `linux/amd64`, or `linux/386` to select a target. Each target
requires a matching toolchain and target libraries. The Windows bundles
include these for both `windows/386` and `windows/amd64`.

`run` builds a temporary executable. Arguments after the project directory or
`.vbp` filename are passed to that executable; an optional `--` makes the
separation explicit:

```sh
vbvai run path/to/Example.vbp -- input.txt --verbose
```

Here, `input.txt` and `--verbose` are arguments to the compiled program. Put
compiler options before the project argument when using `run`.

Read the program's arguments with `Command$`, which returns a `String`, or
`Command`, which returns the same text in a `Variant`:

```vb
Public Sub Main()
    Debug.Print Command$
End Sub
```

Both return a single string containing the arguments after the executable name.
On Windows, the original quoting is retained. On Linux, the decoded arguments
are joined with spaces, so the shell's original quoting is no longer available.

### Advanced

To inspect compiler output, append `-ir` for LLVM IR or `-semantic-ir` for the
earlier typed representation. Both options write to standard output by default.
For example:

```sh
vbvai build -O2 path/to/project -ir > program.ll
```

To save IR alongside an executable, use `-o:ir FILE` or
`-o:semantic-ir FILE` instead. `-work` retains temporary build files, and
`-workdir DIR` chooses their parent directory.

Run `vbvai tool lsp` to start the language server over standard input and output.
Use `vbvai help` or `vbvai help COMMAND` for command details, `vbvai help targets`
for target information, and `vbvai help config` for configuration files and
named compiler profiles.

The local integration with
[Compiler Explorer](https://github.com/compiler-explorer/compiler-explorer),
by Matt Godbolt and contributors, lives in `tools/compiler-explorer/`. It lets
you compare BASIC source, semantic IR, LLVM IR, and generated assembly side by
side in a browser. It requires Go 1.23.1 or later, Node.js 22.22.1 or later with
npm, Git, and Bash. Clang 20 or later enables the native assembly view; the
semantic IR and LLVM IR views work without it.

From the repository root, run:

```sh
tools/compiler-explorer/start.sh
```

Then open [http://127.0.0.1:10240](http://127.0.0.1:10240). The first launch
downloads a pinned Compiler Explorer revision and installs its npm dependencies,
so it needs an internet connection. It also builds the local compiler. Use
**Add new… → Compiler** to compare output stages or optimization levels. Stop
the server with Ctrl+C.

## Installation

### Pre-built binaries

Download the Windows bundles for `v0.2.0-alpha.1`:

- [Windows x64](https://github.com/sihlfall/vambas-vai/releases/download/v0.2.0-alpha.1/vbvai-v0.2.0-alpha.1-windows-amd64.zip)
- [Windows x86](https://github.com/sihlfall/vambas-vai/releases/download/v0.2.0-alpha.1/vbvai-v0.2.0-alpha.1-windows-386.zip)

Each bundle includes
`vbvai`, Clang/LLD and its supporting files, target libraries, and runtime
archives for both x86 and x64. This supplies the native build toolchain without
requiring a separate Go or LLVM installation.

The bundled toolchain is limited to the LLVM backend tools and their required
DLLs, driver configuration, and x86/x64 CRT, Windows import libraries and compiler
builtins used by `vbvai`. C/C++ headers, ARM targets, debuggers, Python, analyzers
and sanitizers are omitted. Upstream licenses and notices remain in place;
`build.json` lists the shipped toolchain files. The release smoke check builds and
runs both targets at O0/O2 after relocation with a restricted PATH, checks the
exposed native tools, and runs a test module for targets the compiler host can run.

When using a bundle, extract the entire archive and keep its `bin`, `toolchain`,
and `runtime` directories together. Add `bin` to your `PATH`, or invoke
`bin/vbvai.exe` directly. Use `-target windows/386` or `-target windows/amd64`
to choose the architecture of the generated program.

### Building the compiler from source

To build from source, install [Go](https://go.dev/) 1.23.1 or later. From the
root of this repository:

```sh
cd src
go build -o ../bin/ ./cmd/vbvai
cd ..
```

Add the resulting `bin` directory to your `PATH`, or invoke `bin/vbvai` directly
(`bin/vbvai.exe` on Windows). The Go module lives in `src/`, alongside the C
runtime in `src/runtime/`.

The compiler frontend emits LLVM IR and requires only Go to build. The resulting
command can check projects and emit IR without a native backend. Creating native
executables and running tests additionally require Clang/LLVM 20, which
generates object files and drives linking, plus the chosen target's C toolchain
and system libraries. Windows targets need matching MinGW libraries.

Keep `src/runtime/` in place when using a source build: native builds compile
the C runtime sources if a suitable prebuilt archive is unavailable. Use
`-runtime DIR` to specify the runtime directory if you move the compiler.

## Background

Vambas-vai began with the idea of building a language server for classic BASIC,
drawing on [`typescript-go`](https://github.com/microsoft/typescript-go) for its
compiler and language-service architecture in Go. Some parts of the compiler
are derived from that project; others follow its design with implementations
for BASIC syntax and semantics.

The project grew into a native compiler and test runner. Editor tools and
compilation share the same parser, name binding, and type checking. The compiler
then lowers the program through a typed intermediate representation to LLVM IR,
with Clang handling native code generation and linking against Vambas-vai's
runtime.

Vambas-vai is licensed under the [Apache License 2.0](LICENSE). See [NOTICE](NOTICE)
for attribution and third-party notices. Development was heavily supported by AI.
