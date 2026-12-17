#!/usr/bin/env python3
"""Exercise actual SDL recovery code against deterministic AAudio failures."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "deps/SDL/src/audio/aaudio/SDL_aaudio.c").read_text()
functions = []
for signature in ("static void AAUDIO_errorCallback(",
                  "static bool AAUDIO_PlayDevice(", "static bool ResumeOneDevice("):
    start = source.index(signature)
    end = source.index("\n}", start) + 2
    functions.append(source[start:end])
with tempfile.TemporaryDirectory(prefix="luna-aaudio-test-") as directory:
    work = Path(directory)
    (work / "aaudio_under_test.inc").write_text("\n\n".join(functions))
    binary = work / "aaudio-resume"
    subprocess.run(["cc", "-std=c11", "-I" + directory,
                    str(ROOT / "test/aaudio_resume.c"), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

    # Verify clean extraction, idempotent re-preparation, and failure on drift.
    sys.path.insert(0, str(ROOT))
    from prepare import apply_patches
    sdl = work / "SDL"
    target = sdl / "src/audio/aaudio/SDL_aaudio.c"
    target.parent.mkdir(parents=True)
    target.write_text(source)
    events = sdl / "src/events/SDL_events.c"
    events.parent.mkdir(parents=True)
    events.write_text((ROOT / "deps/SDL/src/events/SDL_events.c").read_text())
    for patch in sorted((ROOT / "patches/SDL").glob("*.patch")):
        subprocess.run(["git", "apply", "--reverse", str(patch)], cwd=sdl, check=True)
    apply_patches("SDL", sdl)
    assert target.read_text() == source
    apply_patches("SDL", sdl)
    assert target.read_text() == source
    target.write_text("/* incompatible dependency revision */\n")
    try:
        apply_patches("SDL", sdl)
    except RuntimeError:
        pass
    else:
        raise AssertionError("incompatible dependency patch was silently ignored")
    print("SDL dependency patch preparation tests passed")
