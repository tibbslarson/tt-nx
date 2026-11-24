#!/usr/bin/env python3
"""Fetches Microsoft's DirectX Shader Compiler for Renut's renderer (step 7).

Renut's build compiles its host shaders with DXC, and its translator (reblue-XenosRecomp) links DXC's library to compile
the game's shaders. sa2-nx's tree carries the folder for it (app/thirdparty/reblue-XenosRecomp/thirdparty/dxc-bin) but
not the binaries (the translator's .gitignore leaves bin/ and x64/ out). This puts DXC 1.8.2407 (the release Renut's
PC shaders were made with) there, in the layout dxc-bin/CMakeLists.txt expects:

  Windows: bin/x64/dxc.exe, bin/x64/dxcompiler.dll, bin/x64/dxil.dll, lib/x64/dxcompiler.lib
  Linux:   bin/x64/dxc-linux, lib/x64/libdxcompiler.so, lib/x64/libdxil.so

The download is checked against its SHA-256. Run it once:   python tools/fetch_dxc.py
"""
import hashlib
import io
import os
import shutil
import stat
import sys
import tarfile
import urllib.request
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEST = os.path.join(ROOT, 'app', 'thirdparty', 'reblue-XenosRecomp', 'thirdparty', 'dxc-bin')
BASE = 'https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.8.2407/'
WINDOWS = ('dxc_2024_07_31.zip', 'e2627f004f0f9424d8c71ea1314d04f38c5a5096884ae9217f1f18bd320267b5')
LINUX = ('linux_dxc_2024_07_31.x86_64.tar.gz', 'b58725ac191df0686994fb9d54d27ee8dd3f180b023d562733112a499ea1195c')


def download(name, sha256):
    print(f'downloading {BASE}{name}')
    data = urllib.request.urlopen(BASE + name).read()
    got = hashlib.sha256(data).hexdigest()
    if got != sha256:
        sys.exit(f'{name}: SHA-256 {got}, expected {sha256}')
    return data


def write(path, data, executable=False):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)
    if executable:
        os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    print(f'  {os.path.relpath(path, ROOT)}')


def main():
    if sys.platform == 'win32':
        archive = zipfile.ZipFile(io.BytesIO(download(*WINDOWS)))
        for member in ('bin/x64/dxc.exe', 'bin/x64/dxcompiler.dll', 'bin/x64/dxil.dll', 'lib/x64/dxcompiler.lib'):
            write(os.path.join(DEST, *member.split('/')), archive.read(member))
    else:
        archive = tarfile.open(fileobj=io.BytesIO(download(*LINUX)))
        files = {'./bin/dxc': ('bin/x64/dxc-linux', True), './lib/libdxcompiler.so': ('lib/x64/libdxcompiler.so', False),
                 './lib/libdxil.so': ('lib/x64/libdxil.so', False)}
        for member, (target, executable) in files.items():
            write(os.path.join(DEST, *target.split('/')), archive.extractfile(member).read(), executable)
    print('DXC is in place.')


if __name__ == '__main__':
    main()
