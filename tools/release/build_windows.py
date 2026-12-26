#!/usr/bin/env python3
"""Build Windows release and symbols ZIPs using the pinned LLVM-MinGW package.

Runs on Windows with Python 3.9+ and Go. No make, external MinGW installation,
or existing runtime build is used. --plan works on any host without downloads.
"""

import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import subprocess
import tempfile
import urllib.request
import zipfile


DIRECTORY = Path(__file__).resolve().parent
TARGETS = {"386": "i686-w64-windows-gnu", "amd64": "x86_64-w64-windows-gnu"}


def checksum(path):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def run(command, **kwargs):
    subprocess.run([str(word) for word in command], check=True, **kwargs)


def extract(archive, destination):
    with zipfile.ZipFile(archive) as package:
        for entry in package.infolist():
            path = PurePosixPath(entry.filename)
            if (path.is_absolute() or ".." in path.parts or
                    "\\" in entry.filename or ":" in entry.filename or
                    stat.S_ISLNK(entry.external_attr >> 16)):
                raise ValueError(f"unsafe archive member: {entry.filename}")
        package.extractall(destination)


def toolchain_archive(pin, asset, cache, download):
    archive = cache / asset["archive"]
    if not archive.exists():
        if not download:
            raise ValueError(f"missing {archive}; supply --download to fetch the pinned package")
        cache.mkdir(parents=True, exist_ok=True)
        url = f'https://github.com/mstorsjo/llvm-mingw/releases/download/{pin["release"]}/{asset["archive"]}'
        print(f"Downloading {url}", flush=True)
        temporary = archive.with_suffix(".download")
        try:
            request = urllib.request.Request(url, headers={"User-Agent": "vbvai-release"})
            with urllib.request.urlopen(request, timeout=120) as response, temporary.open("wb") as output:
                shutil.copyfileobj(response, output)
            if checksum(temporary) != asset["sha256"]:
                raise ValueError("LLVM-MinGW download checksum mismatch")
            temporary.replace(archive)
        finally:
            temporary.unlink(missing_ok=True)
    if checksum(archive) != asset["sha256"]:
        raise ValueError(f"LLVM-MinGW checksum mismatch: {archive}")
    return archive


def runtime_archives(source, toolchain, bundle, symbols, work, jobs):
    runtime = source / "runtime"
    sources = (runtime / "sources.txt").read_text(encoding="utf-8").split()
    if not sources or len(sources) != len(set(sources)):
        raise ValueError("runtime source manifest must be nonempty and contain no duplicates")
    for name in sources:
        path = PurePosixPath(name)
        if path.is_absolute() or ".." in path.parts or path.suffix != ".c":
            raise ValueError(f"invalid runtime source: {name}")
    tools = toolchain / "bin"
    archives = {}
    for arch, triple in TARGETS.items():
        print(f"Building O2 runtime for windows/{arch}", flush=True)
        objects = work / arch
        flags = [f"--target={triple}", "-std=c11", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
                 "-ffunction-sections", "-fdata-sections", "-fno-stack-protector",
                 "-D_WIN32_WINNT=0x0601", f'-DVBA_RUNTIME_POINTER_BITS={32 if arch == "386" else 64}',
                 f"-ffile-prefix-map={runtime}=runtime", f"-fdebug-prefix-map={work}=work"]
        if arch == "386":
            flags += ["-msse2", "-mfpmath=sse"]

        def compile_source(name):
            output = objects / Path(name).with_suffix(".o")
            output.parent.mkdir(parents=True, exist_ok=True)
            run([tools / "clang.exe", *flags, "-c", runtime / name, "-o", output])
            return output

        with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as executor:
            compiled = list(executor.map(compile_source, sources))
        relative = f"lib/windows-{arch}/libvambas_rt.a"
        unstripped = symbols / "runtime" / relative
        unstripped.parent.mkdir(parents=True, exist_ok=True)
        response = objects / "objects.rsp"
        response.write_text("\n".join('"' + path.as_posix() + '"' for path in compiled), encoding="utf-8")
        run([tools / "llvm-ar.exe", "rcs", unstripped, "@" + str(response)])
        shipped = bundle / "runtime" / relative
        shipped.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(unstripped, shipped)
        # Preserve the linkable symbol table and relocations; only debug data
        # leaves the runtime archive. --strip-all is for final executables.
        run([tools / "llvm-strip.exe", "--strip-debug", shipped])
        run([tools / "llvm-ar.exe", "s", shipped])
        archives[f"windows/{arch}"] = {"path": relative, "sha256": checksum(shipped)}
    return archives


def write_zip(directory, output):
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as package:
        for path in sorted(directory.rglob("*")):
            if not path.is_file():
                continue
            info = zipfile.ZipInfo((Path(directory.name) / path.relative_to(directory)).as_posix())
            info.compress_type = zipfile.ZIP_DEFLATED
            info.create_system = 0
            with path.open("rb") as source, package.open(info, "w", force_zip64=True) as target:
                shutil.copyfileobj(source, target)


def smoke(archive, work, version):
    # Exercise the actual ZIP after relocation, with no development toolchain on
    # PATH and no source runtime available. Both app optimization levels must
    # work with the same shipped O2 runtime, including an explicitly stripped app.
    relocated = work / "clean installation with spaces"
    extract(archive, relocated)
    installation, = relocated.iterdir()
    compiler = installation / "bin/vbvai.exe"
    project = work / "basic smoke"
    project.mkdir()
    (project / "Main.bas").write_text('''Option Explicit
Public Function Main() As Long
    Dim items As New Collection, value As Variant
    value = "bundle"
    items.Add value
    If CStr(items(1)) <> "bundle" Then Main = 1: Exit Function
    Debug.Print "vbvai bundle smoke"
    Main = 42
End Function
''', encoding="utf-8")
    env = dict(os.environ)
    # Windows os.environ uppercases keys; the copied dict is case-sensitive.
    windows = Path(env["SYSTEMROOT"])
    env["PATH"] = os.pathsep.join([str(windows / "System32"), str(windows)])
    for name in ("VBA_WINDOWS_SYSROOT", "VBA_WINDOWS_GCC_LIBDIR", "VBA_WINDOWS32_SYSROOT", "VBA_WINDOWS32_GCC_LIBDIR"):
        env[name] = str(work / "deliberately absent external toolchain")
    reported = subprocess.run([str(compiler), "--version"], cwd=work, env=env,
                              check=True, capture_output=True, text=True, timeout=30)
    expected = f"vbvai {version}"
    if reported.stdout.strip() != expected:
        raise ValueError(f"bundle compiler version mismatch: expected {expected!r}, got {reported.stdout!r}")
    print(reported.stdout.strip(), flush=True)
    for arch in TARGETS:
        for level in ("O0", "O2"):
            output = work / f"smoke-{arch}-{level}.exe"
            args = [compiler, "build", f"-target=windows/{arch}", "-" + level, "-o", output]
            if level == "O2":
                args.append("-strip")
            run([*args, project], cwd=work, env=env)
            result = subprocess.run([str(output)], cwd=work, env=env, capture_output=True, timeout=30)
            if result.returncode != 42 or b"vbvai bundle smoke" not in result.stderr:
                raise ValueError(f"windows/{arch} {level} bundle smoke failed: {result}")
            print(f"PASS relocated windows/{arch} {level}", flush=True)


def build(args, pin, asset, source, work):
    archive = toolchain_archive(pin, asset, args.cache, args.download)
    extracted = work / "upstream"
    extract(archive, extracted)
    toolchain = extracted / Path(asset["archive"]).stem
    for name in ("clang.exe", "ld.lld.exe", "llvm-ar.exe", "llvm-strip.exe"):
        if not (toolchain / "bin" / name).is_file():
            raise ValueError(f"pinned package is missing bin/{name}")
    licenses = [path for path in toolchain.rglob("*") if path.is_file() and
                path.name.lower().startswith(("license", "copying", "copyright"))]
    if not licenses:
        raise ValueError("upstream license files are missing")
    name = f"vbvai-{args.version}-windows-{args.host_arch}"
    bundle, symbols = work / name, work / (name + "-symbols")
    (bundle / "bin").mkdir(parents=True)
    (symbols / "bin").mkdir(parents=True)
    # Retain the upstream layout, support DLLs, resource files, all target CRTs,
    # compiler-rt libraries and license files. Trim only after clean-host testing.
    shutil.copytree(toolchain, bundle / "toolchain")
    archives = runtime_archives(source, toolchain, bundle, symbols, work / "objects", args.jobs)
    manifest = {"version": 1, "toolchain": f'llvm-mingw-{pin["release"]}-{pin["crt"]}',
                "crt": pin["crt"], "optimization": "O2", "archives": archives}
    (bundle / "runtime/bundle.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    env = dict(os.environ, GOOS="windows", GOARCH=args.host_arch, CGO_ENABLED="0")
    version = f"-X=sihlfall.ch/vambas-vai/internal/vbvaicli.Version={args.version}"
    for output, flags in ((symbols, version), (bundle, "-s -w " + version)):
        run(["go", "build", "-trimpath", "-buildvcs=false", "-ldflags", flags,
             "-o", output / "bin/vbvai.exe", "./cmd/vbvai"], cwd=source, env=env)
    root = source if (source / "LICENSE").is_file() else source.parent
    metadata = {"version": args.version, "host": "windows/" + args.host_arch,
                "toolchain": pin, "asset": asset,
                "commit": os.environ.get("GITHUB_SHA", "unknown"),
                "go": subprocess.check_output(["go", "version"], text=True).strip()}
    goroot = Path(subprocess.check_output(["go", "env", "GOROOT"], text=True).strip())
    for directory in (bundle, symbols):
        shutil.copyfile(root / "LICENSE", directory / "LICENSE")
        (directory / "licenses").mkdir()
        shutil.copyfile(goroot / "LICENSE", directory / "licenses/Go-LICENSE")
        shutil.copyfile(source / "internal/vbalocale/localedata/LICENSE.unicode",
                        directory / "licenses/Unicode-LICENSE")
        notice = (root / "NOTICE").read_text(encoding="utf-8")
        notice += "\nGo and Unicode license texts are included under licenses/.\n"
        if directory == bundle:
            notice += "\nThe bundled LLVM-MinGW toolchain has its own licenses and notices, retained under toolchain/.\n"
        (directory / "NOTICE").write_text(notice, encoding="utf-8")
        (directory / "build.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
    (bundle / "README.md").write_text('''# vbvai for Windows

Extract the whole directory. Run `bin/vbvai.exe help`.
`bin/vbvai.exe build -O2 -strip -o app.exe PROJECT` builds a release executable.
`-target windows/386` and `-target windows/amd64` select the target architecture.
The bundled UCRT/LLVM-MinGW toolchain and two O2 runtime archives are used without
PATH, LLVM, MinGW, make, or Go installations. The application optimization level
is independent of the prebuilt runtime's O2 optimization.

Unused sections are removed during linking; symbol stripping is opt-in with
`-strip`. Use `-work` to keep application IR and object files. The separate symbols
ZIP contains the unstripped compiler and runtime archives with debug information.
The toolchain is initially untrimmed; its licenses and notices remain in place.
See build.json for pinned toolchain provenance. No clean-Windows certification
is implied by the CI smoke test; hosted runners also have development tools.
''', encoding="utf-8")
    release_zip = work / (name + ".zip")
    symbols_zip = work / (name + "-symbols.zip")
    write_zip(bundle, release_zip)
    write_zip(symbols, symbols_zip)
    if args.smoke:
        smoke(release_zip, work, args.version)
    args.output.mkdir(parents=True, exist_ok=True)
    for path in (release_zip, symbols_zip):
        destination = args.output / path.name
        # The checkout and Windows temporary directory can be on different drives.
        with tempfile.NamedTemporaryFile(dir=args.output, delete=False) as output:
            staged = Path(output.name)
        try:
            shutil.copyfile(path, staged)
            staged.replace(destination)
        finally:
            staged.unlink(missing_ok=True)
        (args.output / (path.name + ".sha256")).write_text(
            checksum(destination) + "  " + path.name + "\n", encoding="utf-8")
        print(f"Created {destination}", flush=True)


def main(argv=None):
    root = DIRECTORY.parents[1]
    source = root / "src" if (root / "src/go.mod").is_file() else root
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True)
    parser.add_argument("--host-arch", choices=("amd64", "386"), default="amd64")
    parser.add_argument("--source", type=Path, default=source)
    parser.add_argument("--output", type=Path, default=root / "dist")
    parser.add_argument("--cache", type=Path, default=Path(tempfile.gettempdir()) / "vbvai-toolchains")
    parser.add_argument("--download", action="store_true")
    parser.add_argument("--smoke", action="store_true", help="test the relocated ZIP without development toolchain paths")
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--plan", action="store_true", help="show inputs without downloading or building")
    args = parser.parse_args(argv)
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,63}", args.version) or args.jobs < 1:
        parser.error("use a filename-safe version and a positive job count")
    pin = json.loads((DIRECTORY / "llvm-mingw.json").read_text(encoding="utf-8"))
    asset = pin["windows"][args.host_arch]
    if args.plan:
        print(json.dumps({"version": args.version, "host": args.host_arch, "targets": TARGETS,
                          "source": str(args.source), "toolchain": pin, "asset": asset}, indent=2))
        return 0
    if os.name != "nt":
        parser.error("Windows bundles are built on Windows; use the publication repository's GitHub Actions workflow")
    args.output, args.cache = args.output.resolve(), args.cache.resolve()
    try:
        with tempfile.TemporaryDirectory(prefix="vbvai-release-") as temporary:
            build(args, pin, asset, args.source.resolve(), Path(temporary))
    except (OSError, ValueError, subprocess.SubprocessError, zipfile.BadZipFile) as error:
        parser.exit(1, str(error) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
