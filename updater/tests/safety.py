#!/usr/bin/env python3
"""Offline real-process security regression; no network or game assets required."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile

PACK_ASSET = 'enhanced-packs-linux.tar'


def run(*args):
    return subprocess.run(args, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def pack_tar(entries, compress=False):
    """Enhanced pack asset: (path, bytes) members; bytes None adds a directory entry."""
    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode='w:gz' if compress else 'w', format=tarfile.USTAR_FORMAT) as archive:
        for name, data in entries:
            entry = tarfile.TarInfo(name)
            if data is None:
                entry.type = tarfile.DIRTYPE
                archive.addfile(entry)
            else:
                entry.size, entry.mode = len(data), 0o644
                archive.addfile(entry, io.BytesIO(data))
    return buffer.getvalue()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--updater', required=True)
    parser.add_argument('--legacy-updater', help='optional published 0.1.5 c4-updater: proves it installs a release carrying packs')
    args = parser.parse_args()
    updater = str(Path(args.updater).resolve())
    with tempfile.TemporaryDirectory(prefix='c4-update-safety-') as temp:
        base = Path(temp)
        key, public = base / 'private.pem', base / 'public.pem'
        run('openssl', 'genpkey', '-algorithm', 'ED25519', '-out', str(key))
        run('openssl', 'pkey', '-in', str(key), '-pubout', '-out', str(public))
        root = base / 'installed'
        config = base / 'config.json'
        # Activation moves the game's runtime.conf between schema snapshots: never touch the real one.
        environment = dict(os.environ, XDG_CONFIG_HOME=str(base / 'xdg'), HOME=str(base / 'home'))
        conf = base / 'xdg/citroen-c4-robot/runtime.conf'
        config.write_text(json.dumps(dict(repository='offline/fixture', trusted_key=str(public), install_root=str(root), channel='stable')))
        payload = {f'bin/{name}': b'not executed: test payload\n' for name in ('citroen-c4-robot', 'c4-launcher', 'c4-updater')}
        runtime_payload = {
            'bin/qt.conf': b'[Paths]\nPrefix=..\nPlugins=plugins\n',
            'tools/innoextract': b'not executed: bundled extraction tool\n',
            'runtime/bin/python3': b'not executed: bundled Python interpreter\n',
            'share/citroen-c4-robot/runtime-manifest.json': b'{"schema_version":1}\n',
            'share/citroen-c4-robot/tools/original-assets.json': b'{"files":[]}\n',
            'lib/libQt6Core.so.6': b'not executed: bundled Qt library\n',
            'lib/libQt6Concurrent.so.6': b'not executed: bundled Qt Concurrent library\n',
            'lib/libvulkan.so.1': b'not executed: bundled Vulkan loader\n',
        }
        policy = json.loads((Path(__file__).resolve().parents[2] / 'packaging/runtime_policy.json').read_text())
        runtime_payload.update({
            name: b'not executed: bundled plugin ' + name.encode() + b'\n'
            for name in policy['plugins']
        })
        unauthorized_paths = {
            'unauthorized-lib': 'lib/evil.so',
            'unauthorized-qt-module': 'lib/libQt6Qml.so.6',
            'unauthorized-runtime': 'runtime/lib/evil.py',
            'unauthorized-catalog-neighbor': 'share/citroen-c4-robot/tools/evil.json',
            'unauthorized-gpu-icd': 'share/vulkan/icd.d/evil.json',
            'pattern-shader-extension': 'share/citroen-c4-robot/shaders/vulkan/evil.spv.so',
            'pattern-shader-subdirectory': 'share/citroen-c4-robot/shaders/vulkan/sub/evil.spv',
            'pattern-shader-charset': 'share/citroen-c4-robot/shaders/vulkan/evil$x.spv',
            'pattern-shader-empty-segment': 'share/citroen-c4-robot/shaders/vulkan/evil..spv',
            'pattern-doc-extension': 'share/doc/citroen-c4-robot/evil.sh',
            'pattern-doc-depth': 'share/doc/citroen-c4-robot/docs/sub/evil.md',
            'pattern-doc-leading-dash': 'share/doc/citroen-c4-robot/-evil.md',
            'pattern-doc-other-root': 'share/doc/other/evil.md',
            # Pack files never belong to the core inventory (0.1.5 updaters reject them there).
            'pack-in-core-appimage-path': 'share/citroen-c4-robot/enhanced/ui/manifest.json',
            'pack-in-core-managed-path': 'enhanced/ui/menu.png',
        }
        for group in sorted({str(Path(name).parent) for name in policy['plugins']}):
            unauthorized_paths['unauthorized-' + Path(group).name] = group + '/evil.so'
        shader_prefix = 'share/citroen-c4-robot/shaders/vulkan/'
        runtime_payload.update({
            shader_prefix + name: b'not executed: signed shader fixture ' + name.encode() + b'\n'
            for name in ('raster.vert.spv', 'raster.frag.spv', 'fullscreen.vert.spv', 'compose.frag.spv', 'rt.comp.spv', 'temporal.comp.spv')
        })
        # Files added after a release are accepted by name pattern, not by an updater-side list.
        runtime_payload.update({
            shader_prefix + 'future_pass.frag.spv': b'not executed: future signed shader fixture\n',
            'share/doc/citroen-c4-robot/NEW-GUIDE.md': b'# future top-level doc\n',
            'share/doc/citroen-c4-robot/docs/new.topic.md': b'# future docs/ page\n',
        })
        executable_paths = set(payload) | {'tools/innoextract', 'runtime/bin/python3'}

        def release(version, attack=None, bad_signature=False, runtime=False, enhanced=None, members=None,
                    compress_pack=False, mutate=None):
            """ENHANCED: signed pack files; MEMBERS: different tar contents; MUTATE(manifest) edits it before signing."""
            directory = Path(tempfile.mkdtemp(prefix=f'release-{version}-', dir=base))
            package = directory / 'native-linux-x86_64.tar.gz'
            files = dict(payload)
            if runtime:
                files.update(runtime_payload)
            if attack == 'partial-shaders':
                del files[shader_prefix + 'temporal.comp.spv']
            if attack in unauthorized_paths:
                files[unauthorized_paths[attack]] = b'signed but unauthorized runtime file\n'
            inventory = dict(files)
            if attack in ('traversal', 'absolute', 'backslash', 'unlisted'):
                files[{'traversal': '../escape', 'absolute': '/tmp/c4-escape', 'backslash': 'share\\escape', 'unlisted': 'unexpected'}[attack]] = b'evil'
            with tarfile.open(package, 'w:gz') as archive:
                for name, data in files.items():
                    entry = tarfile.TarInfo(name)
                    entry.mode = 0o777  # Signed archives cannot grant arbitrary permissions.
                    entry.size = len(data)
                    if attack == 'symlink' and name.endswith('c4-updater'):
                        entry.type, entry.linkname, entry.size = tarfile.SYMTYPE, '/tmp/escape', 0
                        archive.addfile(entry)
                    elif attack == 'hardlink' and name.endswith('c4-updater'):
                        entry.type, entry.linkname, entry.size = tarfile.LNKTYPE, 'bin/c4-launcher', 0
                        archive.addfile(entry)
                    elif attack == 'special' and name.endswith('c4-updater'):
                        entry.type, entry.size = tarfile.FIFOTYPE, 0
                        archive.addfile(entry)
                    else:
                        archive.addfile(entry, io.BytesIO(data))
                        if attack == 'duplicate' and name.endswith('c4-updater'):
                            archive.addfile(entry, io.BytesIO(data))
            content = package.read_bytes()
            manifest = dict(schema_version=1, version=version, os='linux', arch='x86_64', package=dict(name=package.name, size=len(content), sha256=hashlib.sha256(content).hexdigest()), files=[dict(path=name, size=len(data), sha256=hashlib.sha256(data).hexdigest()) for name, data in inventory.items()])
            if attack == 'oversize':
                manifest['files'][0]['size'] = 1024 ** 3 + 1
            if attack == 'hash':
                manifest['files'][0]['sha256'] = '0' * 64
            if enhanced is not None:
                pack = directory / PACK_ASSET
                pack.write_bytes(pack_tar(sorted(enhanced.items()) if members is None else members, compress_pack))
                manifest['enhanced'] = dict(
                    package=dict(name=PACK_ASSET, size=pack.stat().st_size, sha256=digest(pack.read_bytes())),
                    files=[dict(path=name, size=len(data), sha256=digest(data)) for name, data in sorted(enhanced.items())])
            if mutate:
                mutate(manifest)
            metadata = directory / 'manifest.json'
            metadata.write_text(json.dumps(manifest))
            run('openssl', 'pkeyutl', '-sign', '-rawin', '-inkey', str(key), '-in', str(metadata), '-out', str(directory / 'manifest.sig'))
            if bad_signature:
                (directory / 'manifest.sig').write_bytes(b'0' * 64)
            return directory

        def invoke(action, directory=None, success=True, events=None):
            command = [updater, '--config', str(config), action]
            if directory:
                command += ['--release-dir', str(directory)]
            result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=environment)
            answer = json.loads(result.stdout)
            assert (result.returncode == 0) == success, (command, result.returncode, answer, result.stderr)
            if events is not None:
                events.extend(json.loads(line) for line in result.stderr.splitlines())
            return answer

        first = release('1.0.0')
        assert invoke('--check', first)['update_available']
        invoke('--install', first)
        assert root.joinpath('current').readlink() == Path('versions/1.0.0')
        assert not invoke('--check', first)['update_available']
        original = root.joinpath('current/bin/c4-updater').read_bytes()
        for name, data in payload.items():
            installed = root / 'current' / name
            assert installed.read_bytes() == data
            assert installed.stat().st_mode & 0o7777 == 0o755
        for attack in ('traversal', 'absolute', 'backslash', 'symlink', 'hardlink', 'special', 'duplicate', 'oversize', 'hash', 'unlisted'):
            invoke('--install', release('2.0.0', attack), success=False)
            assert root.joinpath('current').readlink() == Path('versions/1.0.0')
            assert root.joinpath('current/bin/c4-updater').read_bytes() == original
        for attack in (*unauthorized_paths, 'partial-shaders'):
            directory = release('2.0.0', attack, runtime=True)
            invoke('--check', directory, success=False)
            invoke('--install', directory, success=False)
            assert root.joinpath('current').readlink() == Path('versions/1.0.0')
            assert root.joinpath('current/bin/c4-updater').read_bytes() == original
            assert not root.joinpath('versions/2.0.0').exists()
        invoke('--install', release('2.0.0', bad_signature=True), success=False)
        invoke('--check', release('01.0.0'), success=False)
        invoke('--check', release('2.0.0-alpha.1'), success=False)
        second = release('2.0.0', runtime=True)
        events = []
        downloaded = invoke('--download', second, events=events)
        candidate = root / 'versions/2.0.0'
        assert downloaded == dict(version='2.0.0', download_path=str(candidate.resolve()),
                                  downloaded=True, already_downloaded=False)
        assert root.joinpath('current').readlink() == Path('versions/1.0.0')
        assert not root.joinpath('previous').exists()
        assert root.joinpath('current/bin/c4-updater').read_bytes() == original
        assert candidate.joinpath('.c4-manifest.json').read_bytes() == second.joinpath('manifest.json').read_bytes()
        assert candidate.joinpath('.c4-manifest.sig').read_bytes() == second.joinpath('manifest.sig').read_bytes()
        for name, data in (payload | runtime_payload).items():
            assert candidate.joinpath(name).read_bytes() == data
            expected_mode = 0o755 if name in executable_paths else 0o644
            assert candidate.joinpath(name).stat().st_mode & 0o7777 == expected_mode, name
        package_size = second.joinpath('native-linux-x86_64.tar.gz').stat().st_size
        progress = [event for event in events if event['event'] == 'download_progress']
        assert progress[0]['received_bytes'] == 0
        assert progress[-1]['received_bytes'] == package_size
        assert all(event['total_bytes'] == package_size for event in progress)
        assert all(0 <= a['received_bytes'] <= b['received_bytes'] <= package_size
                   for a, b in zip(progress, progress[1:]))
        assert [event['stage'] for event in events if event['event'] == 'update_stage'] == ['verify', 'extract', 'preserve']
        # Reuse authenticates the full cached tree and exact signed metadata, not an archive or marker.
        second.joinpath('native-linux-x86_64.tar.gz').unlink()
        events = []
        assert invoke('--download', second, events=events)['already_downloaded'] is True
        assert not any(event['event'] == 'download_progress' for event in events)
        cached_executable = candidate / 'bin/c4-updater'
        cached_executable.write_bytes(b'corrupted inactive candidate')
        for action in ('--download', '--install'):
            invoke(action, second, success=False)
            assert root.joinpath('current').readlink() == Path('versions/1.0.0')
            assert not root.joinpath('previous').exists()
            assert root.joinpath('current/bin/c4-updater').read_bytes() == original
        cached_executable.write_bytes(payload['bin/c4-updater'])
        # Another valid signature for this version still cannot replace a preserved manifest.
        alternate = release('2.0.0', 'alternate', runtime=True)
        metadata = alternate / 'manifest.json'
        metadata.write_text(metadata.read_text() + '\n')
        run('openssl', 'pkeyutl', '-sign', '-rawin', '-inkey', str(key), '-in', str(metadata),
            '-out', str(alternate / 'manifest.sig'))
        for action in ('--download', '--install'):
            invoke(action, alternate, success=False)
            assert root.joinpath('current').readlink() == Path('versions/1.0.0')
            assert not root.joinpath('previous').exists()
        events = []
        invoke('--install', second, events=events)
        assert not any(event['event'] == 'download_progress' for event in events)
        assert root.joinpath('previous').readlink() == Path('versions/1.0.0')
        assert root.joinpath('current').readlink() == Path('versions/2.0.0')
        # Same-version reuse and refused downgrade also leave both activation links intact.
        assert invoke('--download', second)['already_downloaded'] is True
        assert invoke('--install', second)['updated'] is False
        invoke('--download', first, success=False)
        assert root.joinpath('current').readlink() == Path('versions/2.0.0')
        assert root.joinpath('previous').readlink() == Path('versions/1.0.0')
        for name, data in (payload | runtime_payload).items():
            installed = root / 'current' / name
            assert installed.read_bytes() == data
            expected_mode = 0o755 if name in executable_paths else 0o644
            assert installed.stat().st_mode & 0o7777 == expected_mode, name
        verified = invoke('--verify-current')
        assert verified['verified'] is True
        assert verified['version'] == '2.0.0'
        assert verified['enhanced'] == 'none'
        assert invoke('--install-enhanced') == dict(version='2.0.0', enhanced='none')
        assert not root.joinpath('enhanced').exists() or not any(root.joinpath('enhanced').iterdir())
        assert Path(verified['install_path']).resolve() == root.joinpath('versions/2.0.0').resolve()
        extra = root / 'current' / 'unlisted'
        extra.write_bytes(b'not in the signed inventory')
        invoke('--verify-current', success=False)
        extra.unlink()
        extra.mkdir()
        invoke('--verify-current', success=False)
        extra.rmdir()
        extra.symlink_to('bin/c4-updater')
        invoke('--verify-current', success=False)
        extra.unlink()
        os.mkfifo(extra)
        invoke('--verify-current', success=False)
        extra.unlink()
        executable = root / 'current' / 'bin/c4-updater'
        executable.chmod(0o644)
        invoke('--verify-current', success=False)
        executable.chmod(0o755)
        assert invoke('--verify-current')['verified'] is True
        assert root.joinpath('versions/1.0.0/bin/c4-updater').exists()
        invoke('--rollback')
        assert root.joinpath('current').readlink() == Path('versions/1.0.0')
        invoke('--rollback')
        assert root.joinpath('current').readlink() == Path('versions/2.0.0')
        # Simulate power loss after the atomic current rename, before previous repair.
        root.joinpath('previous').unlink()
        root.joinpath('previous').symlink_to('versions/2.0.0')
        root.joinpath('.activation.json').write_text(json.dumps({'from': '1.0.0', 'to': '2.0.0'}))
        invoke('--check', second)
        assert root.joinpath('previous').readlink() == Path('versions/1.0.0')
        assert not root.joinpath('.activation.json').exists()
        # Rollback must recover from a damaged active payload, not require it to work.
        root.joinpath('current/bin/c4-updater').write_bytes(b'corrupted')
        invoke('--check', second, success=False)
        invoke('--verify-current', success=False)
        invoke('--rollback')
        assert root.joinpath('current').readlink() == Path('versions/1.0.0')
        invoke('--rollback', success=False)  # damaged preserved payload may never activate
        # Existing unrelated files at managed link names must never be overwritten.
        root.joinpath('previous').unlink()
        root.joinpath('previous').write_bytes(b'preserve unrelated file')
        third = release('3.0.0')
        invoke('--install', third, success=False)
        assert root.joinpath('previous').read_bytes() == b'preserve unrelated file'
        assert root.joinpath('current').readlink() == Path('versions/1.0.0')
        # Reuse only a completely verified identical preserved tree after interruption.
        root.joinpath('previous').unlink()
        invoke('--install', third)
        assert root.joinpath('current').readlink() == Path('versions/3.0.0')
        # A trust anchor must not move or be replaced with the managed version.
        managed_key = root / 'managed-key.pem'
        managed_key.write_bytes(public.read_bytes())
        key_alias = base / 'key-alias.pem'
        key_alias.symlink_to(managed_key)
        valid_config = json.loads(config.read_text())
        for unsafe_key in (managed_key, key_alias):
            config.write_text(json.dumps({**valid_config, 'trusted_key': str(unsafe_key)}))
            invoke('--check', third, success=False)
            assert root.joinpath('current').readlink() == Path('versions/3.0.0')
        config.write_text(json.dumps(dict(repository='', trusted_key='', install_root=str(root), channel='stable')))
        invoke('--check', first, success=False)

        # runtime.conf across 0.1.5 <-> 0.1.4 (0.1.4 reads only version 1 files and refuses everything else).
        config.write_text(json.dumps(dict(repository='offline/fixture', trusted_key=str(public),
                                          install_root=str(base / 'legacy-installed'), channel='stable')))
        snapshot = lambda schema: conf.with_name(f'runtime.conf.v{schema}.bak')
        older, edited = b'version 1\nwidth 1024\nheight 768\n', b'version 1\nwidth 800\nheight 600\n'
        newer = b'version 2\ngame_dir ""\nrenderer "opengl"\nwidth 1024\nheight 768\nmusic_volume 40\n'
        conf.parent.mkdir(parents=True, exist_ok=True)
        conf.write_bytes(older)
        assert invoke('--install', release('0.1.4'))['runtime_conf'] == dict(action='unchanged', legacy_reader=True, path=str(conf))
        assert invoke('--install', release('0.1.5'))['runtime_conf'] == dict(action='unchanged', legacy_reader=False, path=str(conf))
        assert conf.read_bytes() == older
        # What 0.1.5's first save leaves (settings_test proves save_settings does this).
        snapshot(1).write_bytes(older)
        conf.write_bytes(newer)
        # A refused rollback moves no settings.
        legacy_updater = base / 'legacy-installed/versions/0.1.4/bin/c4-updater'
        legacy_updater.write_bytes(b'corrupted')
        invoke('--rollback', success=False)
        assert conf.read_bytes() == newer and snapshot(1).read_bytes() == older and not snapshot(2).exists()
        legacy_updater.write_bytes(payload['bin/c4-updater'])
        back = invoke('--rollback')
        assert back['version'] == '0.1.4' and back['runtime_conf'] == dict(
            action='restored', legacy_reader=True, path=str(conf), kept=str(snapshot(2)), kept_schema=2, restored_schema=1)
        assert conf.read_bytes() == older and snapshot(2).read_bytes() == newer and not snapshot(1).exists()
        conf.write_bytes(edited)  # 0.1.4 changes its own settings
        forward = invoke('--rollback')
        assert forward['version'] == '0.1.5' and forward['runtime_conf'] == dict(
            action='restored', legacy_reader=False, path=str(conf), kept=str(snapshot(1)), kept_schema=1, restored_schema=2)
        assert conf.read_bytes() == newer and snapshot(1).read_bytes() == edited and not snapshot(2).exists()
        # Without a version 1 snapshot (0.1.5 was the first install) 0.1.4 starts from defaults; nothing is lost.
        snapshot(1).unlink()
        reset = invoke('--rollback')['runtime_conf']
        assert reset == dict(action='reset', legacy_reader=True, path=str(conf), kept=str(snapshot(2)), kept_schema=2)
        assert not conf.exists() and snapshot(2).read_bytes() == newer
        assert invoke('--rollback')['runtime_conf'] == dict(action='unchanged', legacy_reader=False, path=str(conf))
        assert not conf.exists() and snapshot(2).read_bytes() == newer

        # Enhanced packs: a separate signed-by-hash asset installed to <root>/enhanced/<V>, never into versions/<V>.
        def use_root(name):
            config.write_text(json.dumps(dict(repository='offline/fixture', trusted_key=str(public),
                                              install_root=str(base / name), channel='stable')))
            return base / name

        packs = {
            'ui/manifest.json': b'{"format":"c4-ui-pack","version":1,"entries":[]}\n',
            'ui/GO_sonuc_evet0.tga.png': b'\x89PNG ui fixture\n',
            'world/manifest.json': b'{"format":"c4-ui-pack","version":1,"kind":"world","entries":[]}\n',
            'world/C_lastik_tex_256.dds-d8074908.png': b'\x89PNG world fixture\n',
        }

        def pack_state(directory):
            return {str(path.relative_to(directory)): path.read_bytes()
                    for path in sorted(directory.rglob('*')) if not path.is_dir()}

        def add_file(path, size=1, sha='0' * 64):
            return lambda manifest: manifest['enhanced']['files'].append(dict(path=path, size=size, sha256=sha))

        def set_package(key, value):
            return lambda manifest: manifest['enhanced']['package'].__setitem__(key, value)

        def drop_file(path):
            return lambda manifest: manifest['enhanced'].__setitem__(
                'files', [row for row in manifest['enhanced']['files'] if row['path'] != path])

        bad_sections = {
            'traversal': add_file('ui/../ui/x.png'), 'nested': add_file('ui/sub/x.png'),
            'other-kind': add_file('audio/x.png'), 'hidden': add_file('ui/.x.png'),
            'extension': add_file('ui/x.tga'), 'absolute': add_file('/ui/x.png'),
            'backslash': add_file('ui\\x.png'), 'newline': add_file('ui/x.png\n'),
            'manifest-case': add_file('ui/manifest.JSON'), 'bare-kind': add_file('ui'),
            'file-too-large': add_file('ui/x.png', size=128 * 1024 ** 2 + 1),
            'bad-file-hash': add_file('ui/x.png', sha='A' * 64),
            'duplicate': lambda manifest: manifest['enhanced']['files'].append(dict(manifest['enhanced']['files'][0])),
            'missing-world-manifest': drop_file('world/manifest.json'),
            'empty': lambda manifest: manifest['enhanced'].__setitem__('files', []),
            'package-name': set_package('name', PACK_ASSET + '.gz'),
            'package-hash': set_package('sha256', 'A' * 64),
            'package-too-large': set_package('size', 1024 ** 3 + 1),
            'files-exceed-package': set_package('size', 1),
            'not-object': lambda manifest: manifest.__setitem__('enhanced', []),
        }
        enhanced_root = use_root('enhanced-installed')
        for name, mutate in bad_sections.items():
            directory = release('1.0.0', enhanced=packs, mutate=mutate)
            invoke('--check', directory, success=False)
            invoke('--install', directory, success=False)
            assert not enhanced_root.joinpath('current').exists(), name
        # A kind may be absent when none of its files is listed.
        ui_only = {name: data for name, data in packs.items() if name.startswith('ui/')}
        assert invoke('--check', release('1.0.0', enhanced=ui_only))['version'] == '1.0.0'

        first_packs = release('1.0.0', enhanced=packs)
        events = []
        answer = invoke('--install', first_packs, events=events)
        assert answer['enhanced'] == 'installed' and answer['updated'] is True, answer
        managed = enhanced_root / 'enhanced/1.0.0'
        assert pack_state(managed) == packs
        assert all(managed.joinpath(name).stat().st_mode & 0o7777 == 0o644 for name in packs)
        # versions/<V> stays exactly the signed core payload: the 0.1.5 updater's verify still accepts it.
        versions_dir = enhanced_root / 'versions'
        assert not any('enhanced' in str(path.relative_to(versions_dir)) or path.suffix == '.png' for path in versions_dir.rglob('*'))
        stages = [event['stage'] for event in events if event['event'] == 'update_stage']
        assert stages == ['verify', 'extract', 'preserve', 'enhanced'], stages
        pack_size = first_packs.joinpath(PACK_ASSET).stat().st_size
        totals = [event['total_bytes'] for event in events if event['event'] == 'download_progress']
        assert totals[-1] == pack_size and pack_size in totals and totals[0] != pack_size
        assert all(len(event) == 3 for event in events if event['event'] == 'download_progress')
        assert invoke('--verify-current') | dict(install_path='') == dict(
            version='1.0.0', install_path='', verified=True, enhanced='verified')
        assert invoke('--install-enhanced') == dict(version='1.0.0', enhanced='verified')
        # Same-version --download keeps its exact 4-key reply (the 0.1.5 launcher requires it).
        assert set(invoke('--download', first_packs)) == {'version', 'download_path', 'downloaded', 'already_downloaded'}

        # A tampered, extended or replaced pack is reported (core still verifies) and repaired.
        target = managed / 'ui/GO_sonuc_evet0.tga.png'
        damage = {
            'content': lambda: target.write_bytes(b'\x89PNG tampered\n'),
            'mode': lambda: target.chmod(0o755),
            'extra-file': lambda: managed.joinpath('ui/extra.png').write_bytes(b'unlisted'),
            'extra-dir': lambda: managed.joinpath('ui/sub').mkdir(),
            'symlink': lambda: (target.unlink(), target.symlink_to(managed / 'world/C_lastik_tex_256.dds-d8074908.png')),
            'missing': lambda: target.unlink(),
            'whole-dir-symlink': lambda: (shutil.rmtree(managed), managed.symlink_to(base)),
        }
        for name, apply in damage.items():
            apply()
            answer = invoke('--verify-current')
            assert answer['verified'] is True and answer['enhanced'] == 'missing', name
            repaired = invoke('--install', first_packs) if name == 'content' else invoke('--install-enhanced', first_packs)
            assert repaired['enhanced'] == 'installed', (name, repaired)
            assert not managed.is_symlink() and pack_state(managed) == packs, name
            assert invoke('--verify-current')['enhanced'] == 'verified', name
        assert base.joinpath('installed').exists()  # the symlinked directory was set aside, never followed

        # Offline --install-enhanced verifies the whole tar and each extracted member.
        shutil.rmtree(managed)
        good_tar = first_packs.joinpath(PACK_ASSET).read_bytes()
        bad_tars = {
            'hash': good_tar[:-1] + bytes([good_tar[-1] ^ 1]),
            'truncated': good_tar[:-512],
            'missing': None,
        }
        for name, data in bad_tars.items():
            pack = first_packs / PACK_ASSET
            if data is None:
                pack.unlink()
            else:
                pack.write_bytes(data)
            invoke('--install-enhanced', first_packs, success=False)
            assert not managed.exists(), name
        first_packs.joinpath(PACK_ASSET).write_bytes(good_tar)
        signed_rows = sorted(packs.items())
        bad_members = {
            'unlisted': signed_rows + [('ui/extra.png', b'x')],
            'missing': signed_rows[1:],
            'duplicate': signed_rows + signed_rows[:1],
            'directory': [('ui', None)] + signed_rows,
            'swapped': [(signed_rows[0][0], signed_rows[1][1])] + signed_rows[1:],
            'traversal': signed_rows + [('../escape.png', b'x')],
        }
        # Signed tar hash matches but its members do not: extraction refuses, and the install activates nothing.
        for index, (name, members) in enumerate([*bad_members.items(), ('gzip', None)], start=1):
            directory = release(f'1.0.{index}', enhanced=packs, members=members, compress_pack=name == 'gzip')
            answer = invoke('--install', directory, success=False)
            assert enhanced_root.joinpath('current').readlink() == Path('versions/1.0.0'), (name, answer)
            assert not enhanced_root.joinpath(f'enhanced/1.0.{index}').exists(), name
            assert not managed.exists() and not base.joinpath('escape.png').exists(), name
        first_packs.joinpath(PACK_ASSET).write_bytes(good_tar)
        assert invoke('--install-enhanced', first_packs) == dict(version='1.0.0', enhanced='installed')
        assert pack_state(managed) == packs
        # Changed packs cannot be linked, so a broken asset fails the install.
        changed = dict(packs, **{'ui/GO_sonuc_evet0.tga.png': b'\x89PNG ui fixture v2\n'})
        answer = invoke('--install', release('2.0.0', enhanced=changed, members=sorted(changed.items())[1:]), success=False)
        assert enhanced_root.joinpath('current').readlink() == Path('versions/1.0.0'), answer
        assert not enhanced_root.joinpath('enhanced/2.0.0').exists()

        # Unchanged packs of a newer release are hard-linked from the installed version: no pack transfer.
        second_packs = release('1.1.0', enhanced=packs)
        second_packs.joinpath(PACK_ASSET).unlink()
        events = []
        downloaded = invoke('--download', second_packs, events=events)
        assert set(downloaded) == {'version', 'download_path', 'downloaded', 'already_downloaded'}, downloaded
        assert 'enhanced' not in [event.get('stage') for event in events]
        linked = enhanced_root / 'enhanced/1.1.0'
        assert pack_state(linked) == packs
        assert all(linked.joinpath(name).stat().st_nlink == 2 for name in packs)
        assert enhanced_root.joinpath('current').readlink() == Path('versions/1.0.0')
        answer = invoke('--install', second_packs)
        assert answer['enhanced'] == 'verified' and answer['updated'] is True, answer
        assert invoke('--verify-current')['enhanced'] == 'verified'  # link count > 1 is allowed
        # A tampered candidate is never linked: the asset is required again.
        third_packs = release('1.2.0', enhanced=packs)
        third_tar = third_packs.joinpath(PACK_ASSET).read_bytes()
        third_packs.joinpath(PACK_ASSET).unlink()
        world = 'world/C_lastik_tex_256.dds-d8074908.png'
        linked.joinpath(world).write_bytes(b'\x89PNG tampered world\n')  # shared inode: 1.0.0 and 1.1.0
        invoke('--install', third_packs, success=False)
        assert enhanced_root.joinpath('current').readlink() == Path('versions/1.1.0')
        assert not enhanced_root.joinpath('enhanced/1.2.0').exists()
        third_packs.joinpath(PACK_ASSET).write_bytes(third_tar)
        events = []
        assert invoke('--install', third_packs, events=events)['enhanced'] == 'installed'
        assert 'enhanced' in [event.get('stage') for event in events]
        assert pack_state(enhanced_root / 'enhanced/1.2.0') == packs
        # An unreadable older pack directory is no reason to fail: reuse skips it and the verified asset is extracted.
        # Root ignores directory permissions, so the unreadable state cannot be built there (e.g. root CI runners).
        unreadable_dirs = [enhanced_root / f'enhanced/{version}/ui' for version in ('1.0.0', '1.1.0', '1.2.0')]
        if os.geteuid() == 0:
            print('skip: unreadable pack directory case needs a non-root user')
        else:
            fourth_packs = release('1.3.0', enhanced=packs)
            for directory in unreadable_dirs:
                directory.chmod(0)
            try:
                events = []
                assert invoke('--install', fourth_packs, events=events)['enhanced'] == 'installed'
                assert 'enhanced' in [event.get('stage') for event in events]
                assert pack_state(enhanced_root / 'enhanced/1.3.0') == packs
            finally:
                for directory in unreadable_dirs:
                    directory.chmod(0o755)

        if args.legacy_updater:
            # The published 0.1.5 updater installs and verifies a release that carries packs, ignoring them;
            # this updater then fills them in for the active version.
            legacy = str(Path(args.legacy_updater).resolve())
            legacy_root = use_root('legacy-packs')
            def legacy_invoke(*command):
                result = subprocess.run([legacy, '--config', str(config), *command], stdout=subprocess.PIPE,
                                        stderr=subprocess.PIPE, text=True, env=environment)
                assert result.returncode == 0, (command, result.stdout, result.stderr)
                return json.loads(result.stdout)
            legacy_release = release('0.1.6', runtime=True, enhanced=packs)
            assert legacy_invoke('--install', '--release-dir', str(legacy_release))['version'] == '0.1.6'
            assert not legacy_root.joinpath('enhanced').exists()
            assert invoke('--verify-current')['enhanced'] == 'missing'
            assert invoke('--install-enhanced', legacy_release)['enhanced'] == 'installed'
            assert legacy_invoke('--verify-current')['verified'] is True
            assert invoke('--verify-current')['enhanced'] == 'verified'
            print('published updater accepted the release carrying an enhanced section')
    print('secure updater offline signature/archive/download/cache/install/rollback/enhanced-pack checks passed')


if __name__ == '__main__':
    main()
