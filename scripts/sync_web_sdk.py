#!/usr/bin/env python3
"""Vendor the public AuroraView browser SDK from a built, clean SDK checkout."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

from build_legacy_bridge import checked_tool, generate as generate_legacy

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / 'Resources/sdk'
FILES = ('auroraview.js', 'LICENSE')
CORE_REPOSITORY = 'https://github.com/try-auroraview/auroraview'
REPOSITORY = 'https://github.com/try-auroraview/auroraview-web-sdk'
CORE_FILES = ('event_bridge.js', 'bridge_stub.js')
SDK_INPUTS = ('packages/auroraview-sdk/src', 'packages/auroraview-sdk/package.json',
              'packages/auroraview-sdk/tsup*.ts', 'packages/auroraview-sdk/tsconfig.json',
              'packages/auroraview-sdk/bun.lock', 'packages/auroraview-sdk/bun.lockb',
              'crates/auroraview-core/src/assets/js', 'crates/auroraview-extensions/src/assets/js',
              'justfile', 'vx.toml', 'package.json', 'bun.lock', 'pnpm-lock.yaml', 'LICENSE',
              'src', 'tsup*.ts', 'tsconfig.json', 'bunfig.toml')


def git(source: Path, *arguments: str) -> str:
    return subprocess.check_output(['vx', 'git', '-C', str(source), *arguments], text=True).strip()


def changed_inputs(source: Path) -> str:
    return git(source, 'status', '--porcelain', '--untracked-files=all', '--', *SDK_INPUTS)


def committed_file(source: Path, commit: str, relative: str) -> bytes:
    return subprocess.check_output(['vx', 'git', '-C', str(source), 'show', f'{commit}:{relative}'])


def write_manifest(path: Path, value: dict) -> None:
    path.write_bytes((json.dumps(value, indent=2) + '\n').encode('utf-8'))


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def check(root: Path = ROOT) -> dict:
    output = root / 'Resources/sdk'
    if output.is_symlink() or any((output / name).is_symlink() for name in (*FILES, 'manifest.json')):
        raise ValueError('Web SDK assets cannot be symlinks')
    manifest = json.loads((output / 'manifest.json').read_text(encoding='utf-8'))
    if (manifest.get('schema_version') != 1
            or manifest.get('package') != '@auroraview/sdk'
            or manifest.get('target') != 'chrome59'
            or manifest.get('repository') not in (REPOSITORY, CORE_REPOSITORY)
            or not isinstance(manifest.get('version'), str)
            or not re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+', manifest['version'])
            or not re.fullmatch(r'[0-9a-f]{40}', manifest.get('commit', ''))
            or set(manifest.get('files', {})) != set(FILES)):
        raise ValueError('Invalid public Web SDK provenance')
    for name in FILES:
        data = (output / name).read_bytes()
        if not data or digest(data) != manifest['files'][name]['sha256']:
            raise ValueError(f'Pinned Web SDK hash mismatch: {name}')
    if 'MIT License' not in (output / 'LICENSE').read_text(encoding='utf-8'):
        raise ValueError('Web SDK MIT notice is missing')
    core = json.loads((root / 'ThirdParty/AuroraViewCore/manifest.json').read_text(encoding='utf-8'))
    if core.get('commit') != manifest['commit'] or core.get('repository') != manifest['repository']:
        raise ValueError('Web SDK and Core bridge must come from the same source revision')
    if manifest['repository'] == REPOSITORY:
        if (root / 'ThirdParty/AuroraViewCore/LICENSE').read_bytes() != (output / 'LICENSE').read_bytes():
            raise ValueError('The injection bridge and browser client must share the SDK license')
        if set(core.get('files', {})) != set(CORE_FILES):
            raise ValueError('Incomplete release bridge')
        for name in CORE_FILES:
            path = root / 'ThirdParty/AuroraViewCore' / name
            entry = core['files'][name]
            if (path.is_symlink() or entry.get('source') != f'assets/core/{name}'
                    or digest(path.read_bytes()) != entry.get('sha256')):
                raise ValueError(f'Pinned bridge hash mismatch: {name}')
    return manifest


def sync(source: Path, esbuild: str | None) -> None:
    tool = checked_tool(esbuild)
    source = source.resolve()
    standalone = not (source / 'packages/auroraview-sdk/package.json').is_file()
    package = source if standalone else source / 'packages/auroraview-sdk'
    repository = REPOSITORY if standalone else CORE_REPOSITORY
    recipe = 'build-all' if standalone else 'sdk-build-all'
    metadata = json.loads((package / 'package.json').read_text(encoding='utf-8'))
    if metadata.get('name') != '@auroraview/sdk' or metadata['exports'].get('./browser') != './dist/auroraview.js':
        raise ValueError('Source must export the public AuroraView browser SDK')
    if changed_inputs(source):
        raise ValueError('Commit SDK source changes before pinning the browser build')
    commit = git(source, 'rev-parse', 'HEAD')
    if standalone:
        tag = 'sdk-v' + metadata['version']
        if not re.fullmatch(r'sdk-v[0-9]+\.[0-9]+\.[0-9]+', tag):
            raise ValueError('Expected a stable SDK release version')
        if git(source, 'rev-parse', 'refs/tags/' + tag + '^{commit}') != commit:
            raise ValueError('Checkout must match the SDK release tag')
        if metadata.get('repository', {}).get('url') != 'git+' + repository + '.git':
            raise ValueError('Unexpected SDK repository')
    # Build both the browser client and the injection layer from one checkout.
    subprocess.run(['vx', 'just', recipe], cwd=source, check=True)
    if git(source, 'rev-parse', 'HEAD') != commit or changed_inputs(source):
        raise ValueError('SDK source changed while compiling the public browser artifact')
    # License text has a canonical final newline; retain every notice verbatim.
    license_data = committed_file(source, commit, 'LICENSE').rstrip(b'\r\n') + b'\n'
    artifacts = {'auroraview.js': (package / 'dist/auroraview.js').read_bytes(), 'LICENSE': license_data}
    manifest = {'schema_version': 1, 'package': metadata['name'], 'version': metadata['version'],
                'repository': repository, 'commit': commit,
                'target': 'chrome59', 'build': 'vx just ' + recipe, 'files': {}}
    OUTPUT.mkdir(parents=True, exist_ok=True)
    for name, data in artifacts.items():
        (OUTPUT / name).write_bytes(data)
        manifest['files'][name] = {'sha256': digest(data)}
    write_manifest(OUTPUT / 'manifest.json', manifest)
    core_root = ROOT / 'ThirdParty/AuroraViewCore'
    core_manifest = {'repository': repository, 'commit': commit, 'license': 'MIT', 'files': {}}
    for name in CORE_FILES:
        if standalone:
            relative = f'assets/core/{name}'
            data = (source / relative).read_bytes()
        else:
            relative = f'crates/auroraview-core/src/assets/js/core/{name}'
            data = committed_file(source, commit, relative)
        (core_root / name).write_bytes(data)
        core_manifest['files'][name] = {'source': relative, 'sha256': digest(data)}
    (core_root / 'LICENSE').write_bytes(artifacts['LICENSE'])
    write_manifest(core_root / 'manifest.json', core_manifest)
    generate_legacy(tool)
    check()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk-root', type=Path, help='Clean Web SDK release checkout or legacy Core checkout')
    parser.add_argument('--esbuild', help='Exact esbuild executable required by the legacy bridge generator')
    arguments = parser.parse_args()
    if arguments.sdk_root:
        sync(arguments.sdk_root, arguments.esbuild)
    print(json.dumps({'status': 'pass', 'sdk': check()}))
