#!/usr/bin/env python3
"""Build pinned Skia/Vulkan dependencies for both Android ABIs using vcpkg.

Set VCPKG_ROOT and ANDROID_NDK_HOME; curl/git honor the caller's proxy settings.
The result lives under ignored android/deps and can be reused across APK builds.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--abi', choices=['arm64-v8a', 'x86_64'], action='append')
    args = parser.parse_args()
    vcpkg_root = os.environ.get('VCPKG_ROOT')
    vcpkg = str(Path(vcpkg_root) / 'vcpkg') if vcpkg_root else shutil.which('vcpkg')
    if not vcpkg or not Path(vcpkg).is_file():
        parser.error('Set VCPKG_ROOT to a bootstrapped vcpkg checkout.')
    ndk = os.environ.get('ANDROID_NDK_HOME')
    if not ndk or not (Path(ndk) / 'build/cmake/android.toolchain.cmake').is_file():
        parser.error('Set ANDROID_NDK_HOME to the NDK used in app/build.gradle.')
    triplets = {'arm64-v8a': 'arm64-android-luna', 'x86_64': 'x64-android-luna'}
    # Separate manifests per ABI: vcpkg removes packages from other triplets
    # when reconciling a single manifest installation.
    for abi in args.abi or triplets:
        subprocess.run([
            vcpkg, 'install',
            f'--x-manifest-root={ROOT / "skia-deps"}',
            f'--x-install-root={ROOT / "deps/skia-installed" / abi}',
            f'--overlay-ports={ROOT.parent / "vcpkg-ports"}',
            f'--overlay-triplets={ROOT / "skia-deps/triplets"}',
            f'--triplet={triplets[abi]}',
        ], check=True)
    print('Android Skia dependencies ready.')


if __name__ == '__main__':
    main()
