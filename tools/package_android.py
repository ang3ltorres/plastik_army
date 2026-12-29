"""Assemble the SDL activity, native libraries and reviewed files into one test APK."""

import argparse
import hashlib
import os
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZipFile


def command(*args):
    run(args, check=True)


def debug_key():
    # Keep the local signing identity across rebuilds, including clean builds.
    # This conventional Android debug password is public. Never use this for releases.
    key = Path.home() / ".android/plastik-army-debug.keystore"
    if not key.is_file():
        key.parent.mkdir(parents=True, exist_ok=True)
        previous = os.umask(0o077)
        try:
            command("keytool", "-genkeypair", "-keystore", key, "-alias", "androiddebugkey",
                    "-storepass", "android", "-keypass", "android", "-keyalg", "RSA",
                    "-keysize", "2048", "-validity", "10000", "-dname", "CN=Android Debug,O=Android,C=US")
        finally:
            os.umask(previous)
    return key


def build(args, work, *, launcher=None):
    app = Path(__file__).resolve().parents[1] / "android"
    if launcher is None:
        launcher = app / "PlastikActivity.java"
    manifest = launcher.with_name("AndroidManifest.xml")
    tools = args.sdk / "build-tools/37.0.0"
    sdk = args.sdk / "platforms/android-37.0/android.jar"
    if not sdk.is_file():
        sdk = args.sdk / "platforms/android-37/android.jar"
    if not sdk.is_file() or not (tools / "aapt2").exists():
        raise SystemExit("Install Android platform 37 and build-tools 37.0.0 in " + str(args.sdk))
    strip = args.ndk / "toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip"
    java = Path((args.build / args.abis[0] / "sdl-java.txt").read_text().strip())
    sources = [*sorted(java.rglob("*.java")), launcher]
    content = (args.build / "assets.txt").read_text().splitlines()
    libraries = [args.build / abi / "lib" / name
                 for abi in args.abis for name in ("libmain.so", "libSDL3.so")]
    apk = args.build / "plastik_army.apk"
    key = debug_key()
    inputs = [Path(__file__), key, *sources, manifest, *(app / "res").rglob("*.xml"), *libraries,
              args.build / "assets.txt", *(args.assets / name for name in content)]
    if apk.is_file() and all(path.stat().st_mtime_ns <= apk.stat().st_mtime_ns for path in inputs):
        with ZipFile(apk) as archive:
            if {path.split('/')[1] for path in archive.namelist() if path.startswith("lib/")} == set(args.abis):
                print("Up to date:", apk)
                return

    # The activity and JNI library must come from the very same SDL revision.
    classes = work / "classes"
    classes.mkdir()
    command("javac", "--release", "17", "-encoding", "UTF-8", "-cp", sdk, "-d", classes, *sources)
    command(tools / "d8", "--release", "--min-api", "26", "--lib", sdk,
            "--output", work, *sorted(classes.rglob("*.class")))
    resources = work / "resources.zip"
    unsigned = work / "base.apk"
    command(tools / "aapt2", "compile", "--dir", app / "res", "-o", resources)
    command(tools / "aapt2", "link", "-I", sdk, "--manifest", manifest,
            "-o", unsigned, resources)
    with ZipFile(unsigned, "a", ZIP_DEFLATED, compresslevel=6) as package:
        package.write(work / "classes.dex", "classes.dex")
        for library in libraries:
            stripped = work / library.name
            command(strip, "--strip-unneeded", "-o", stripped, library)
            package.write(stripped, f"lib/{library.parent.parent.name}/{library.name}")
        # The index invalidates the private extraction cache on content changes.
        version = hashlib.sha256()
        entries = []
        for name in content:
            data = (args.assets / name).read_bytes()
            if data.startswith(b"version https://git-lfs.github.com/spec/"):
                raise SystemExit(f"{name} is an LFS pointer. Run git lfs pull.")
            version.update(name.encode())
            version.update(data)
            package.writestr("assets/" + name, data)
            entries.append(f"{len(data)} {name}\n")
        package.writestr("assets/asset-index.txt", version.hexdigest() + "\n" + "".join(entries))

    aligned, signed = work / "aligned.apk", work / "signed.apk"
    command(tools / "zipalign", "-P", "16", "4", unsigned, aligned)
    command(tools / "apksigner", "sign", "--ks", key, "--ks-pass", "pass:android",
            "--ks-key-alias", "androiddebugkey", "--v4-signing-enabled", "false",
            "--out", signed, aligned)
    command(tools / "apksigner", "verify", signed)
    command(tools / "zipalign", "-c", "-P", "16", "4", signed)
    signed.replace(apk)
    print("Verified debug-signed APK:", apk)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("sdk", "ndk", "build", "assets"):
        parser.add_argument("--" + flag, required=True, type=Path)
    parser.add_argument("--abis", nargs="+", required=True)
    options = parser.parse_args()
    with TemporaryDirectory(dir=options.build) as scratch:
        build(options, Path(scratch))
