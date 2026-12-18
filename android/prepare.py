#!/usr/bin/env python3
"""Download checksum-pinned sources used by both Gradle and CMake (Python 3.12+)."""
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import tarfile
import tempfile
import subprocess

ROOT = Path(__file__).resolve().parent


def apply_patches(name, destination):
    # These extracted sources are not Git worktrees. Prevent discovery of Luna's
    # parent repository, which would silently skip paths outside its cwd prefix.
    environment = dict(os.environ, GIT_CEILING_DIRECTORIES=str(destination.parent))
    for patch in sorted((ROOT / 'patches' / name).glob('*.patch')):
        command = ['git', 'apply', '--check', str(patch)]
        forward = subprocess.run(command, cwd=destination, env=environment, capture_output=True)
        if forward.returncode == 0:
            subprocess.run(['git', 'apply', str(patch)], cwd=destination, env=environment, check=True)
        elif subprocess.run(['git', 'apply', '--reverse', '--check', str(patch)],
                            cwd=destination, env=environment, capture_output=True).returncode != 0:
            raise RuntimeError('Cannot apply dependency patch: ' + str(patch))


def main():
    deps = ROOT / 'deps'
    deps.mkdir(exist_ok=True)
    for dep in json.loads((ROOT / 'dependencies.json').read_text()):
        destination = deps / dep['name']
        marker = destination / '.luna-source-sha256'
        if 'file' in dep:
            target = destination / dep['file']
            if target.is_file() and hashlib.sha256(target.read_bytes()).hexdigest() == dep['sha256']:
                continue
        elif marker.exists() and marker.read_text() == dep['sha256']:
            apply_patches(dep['name'], destination)
            continue
        print('Preparing ' + dep['name'], flush=True)
        # curl honors ALL_PROXY, including socks5h proxies with remote DNS.
        data = subprocess.check_output([
            'curl', '--fail', '--location', '--silent', '--show-error',
            '--connect-timeout', '30', '--max-time', '300', dep['url']])
        if hashlib.sha256(data).hexdigest() != dep['sha256']:
            raise RuntimeError('Checksum mismatch for ' + dep['name'])
        if 'file' in dep:
            destination.mkdir(exist_ok=True)
            target.write_bytes(data)
            continue
        with tempfile.TemporaryDirectory(dir=deps) as temporary:
            with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as archive:
                archive.extractall(temporary, filter='data')
            source, = Path(temporary).iterdir()
            if destination.exists():
                shutil.rmtree(destination)
            source.rename(destination)
        marker.write_text(dep['sha256'])
        apply_patches(dep['name'], destination)
    for module in ('luajit/src/lj_arch.h', 'asmjit/CMakeLists.txt', 'blend2d/CMakeLists.txt'):
        if not (ROOT.parent / 'vendor' / module).is_file():
            raise RuntimeError('Initialize the repository submodules: git submodule update --init --recursive')
    print('Android dependencies ready.')


if __name__ == '__main__':
    main()
