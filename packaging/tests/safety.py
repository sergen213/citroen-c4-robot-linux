#!/usr/bin/env python3
"""Offline stdlib checks: python3 packaging/tests/safety.py (requires cmake and openssl)."""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

spec = importlib.util.spec_from_file_location("package_native", Path(__file__).resolve().parents[1] / "package_native.py")
packager = importlib.util.module_from_spec(spec)
spec.loader.exec_module(packager)
from appimage import source_bundle
import enhanced_packs
ELF_HEADER = b"\x7fELF\x02\x01" + b"\x00" * 12 + b"\x3e\x00"
RUNTIME_MANIFEST = "share/citroen-c4-robot/runtime-manifest.json"


def command(*args):
    try:
        return subprocess.run(args, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    except subprocess.CalledProcessError as error:
        error.add_note("stdout:\n" + (error.stdout or b"").decode("utf-8", errors="replace")
                       + "\nstderr:\n" + (error.stderr or b"").decode("utf-8", errors="replace"))
        raise


def install_tree(root, with_runtime_manifest=False):
    paths = packager.ALLOWED_PATHS | ({RUNTIME_MANIFEST} if with_runtime_manifest else set())
    for name in sorted(paths):
        destination = root / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        if name == RUNTIME_MANIFEST:
            destination.write_text('{"components":[]}\n')
        else:
            destination.write_bytes(ELF_HEADER + b"fixture" if name in packager.BINARY_PATHS else b"project fixture\n")


def authoring_pack(directory, kind, images):
    """Tiny RLE TGA authoring pack shaped like work/ui-enhance/pack or work/world-pack/pack."""
    from PIL import Image
    directory.mkdir()
    entries = []
    for index, (name, mode, size) in enumerate(images):
        image = Image.new(mode, size)
        image.putdata([tuple((x * 37 + index * 11 + channel * 5) % 256 for channel in range(len(mode)))
                       for x in range(size[0] * size[1])])
        image.save(directory / name, format="TGA", compression="tga_rle")
        # Every field UiPack::UiPack requires; the restoration is exactly scale x original_size.
        entries.append({"name": f"kaynak.rc4::{name[:-4]}", "original_sha256": "1" * 64,
                        "original_size": [size[0] // 4, size[1] // 4], "scale": 4,
                        "restored": name, "restored_sha256": hashlib.sha256((directory / name).read_bytes()).hexdigest(),
                        "method": "fixture"})
    manifest = {"format": "c4-ui-pack", "version": 1, **({"kind": "world"} if kind == "world" else {}), "entries": entries}
    (directory / "manifest.json").write_text(json.dumps(manifest, indent=1) + "\n")
    return manifest


def make_packs(root):
    ui = root / "ui-pack"
    world = root / "world-pack"
    authoring_pack(ui, "ui", [("GO_sonuc_evet0.tga.tga", "RGBA", (8, 4)), ("menu.tga", "RGB", (4, 12))])
    authoring_pack(world, "world", [("C_lastik_tex_256.dds-d8074908.tga", "RGBA", (8, 8))])
    return ui, world


def cmake_fixture(test, root):
    source = root / "source"
    source_lock = root / "runtime-sources.lock.json"
    source_lock.write_text('{"format":1,"sources":[],"notices":[]}\n')
    source_readme = root / "source-README.txt"
    source_readme.write_text("Offline source packaging fixture\n")
    source_inputs = mock.patch.multiple(source_bundle, LOCK=source_lock, README=source_readme)
    source_inputs.start()
    test.addCleanup(source_inputs.stop)
    source.mkdir()
    install_tree(source, with_runtime_manifest=True)
    instructions = ["cmake_minimum_required(VERSION 3.20)", "project(PackageFixture LANGUAGES NONE)"]
    fixture_paths = packager.ALLOWED_PATHS | {RUNTIME_MANIFEST}
    for name in sorted(fixture_paths):
        instructions.append(f'install(FILES "{name}" DESTINATION "{Path(name).parent.as_posix()}")')
    (source / "CMakeLists.txt").write_text("\n".join(instructions) + "\n", encoding="utf-8")
    build = root / "build"
    command("cmake", "-S", str(source), "-B", str(build))
    key = root / "private.pem"
    command("openssl", "genpkey", "-algorithm", "ED25519", "-out", str(key))
    return build, key, fixture_paths


class EnhancedPacks(unittest.TestCase):
    def test_bit_exact_png_conversion(self):
        from PIL import Image
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            ui, world = make_packs(root)
            source_manifest = json.loads((ui / "manifest.json").read_text())
            self.assertEqual(enhanced_packs.build(ui, world, root / "out", jobs=1), {"ui": 2, "world": 1})
            self.assertEqual(sorted(path.name for path in (root / "out/ui").iterdir()),
                             ["GO_sonuc_evet0.tga.png", "manifest.json", "menu.png"])
            converted = json.loads((root / "out/ui/manifest.json").read_text())
            for before, after in zip(source_manifest["entries"], converted["entries"]):
                self.assertEqual(list(before), list(after))  # key order kept
                self.assertEqual(after["restored"], before["restored"][:-4] + ".png")
                self.assertEqual({k: v for k, v in before.items() if not k.startswith("restored")},
                                 {k: v for k, v in after.items() if not k.startswith("restored")})
                png = root / "out/ui" / after["restored"]
                self.assertEqual(after["restored_sha256"], hashlib.sha256(png.read_bytes()).hexdigest())
                with Image.open(png) as decoded, Image.open(ui / before["restored"]) as original:
                    self.assertEqual(decoded.format, "PNG")
                    self.assertEqual(decoded.convert("RGBA").tobytes(), original.convert("RGBA").tobytes())
            self.assertEqual(json.loads((root / "out/world/manifest.json").read_text())["kind"], "world")
            rows = enhanced_packs.records(root / "out")
            self.assertEqual([row["path"] for row in rows], sorted(row["path"] for row in rows))
            self.assertEqual({row["path"].split("/")[0] for row in rows}, {"ui", "world"})

    def test_rejects_inconsistent_authoring_packs(self):
        def unreferenced(ui, world):
            (ui / "stray.tga").write_bytes(b"not listed")

        def missing(ui, world):
            (ui / "menu.tga").unlink()

        def world_kind(ui, world):
            manifest = json.loads((world / "manifest.json").read_text())
            del manifest["kind"]
            (world / "manifest.json").write_text(json.dumps(manifest))

        def stale_hash(ui, world):
            (ui / "menu.tga").write_bytes((ui / "menu.tga").read_bytes() + b"\0")

        def unsafe_name(ui, world):
            manifest = json.loads((ui / "manifest.json").read_text())
            manifest["entries"][1]["restored"] = "../menu.tga"
            (ui / "manifest.json").write_text(json.dumps(manifest))

        def not_tga(ui, world):
            from PIL import Image
            target = ui / "menu.tga"
            Image.new("RGBA", (2, 2)).save(target, format="PNG")
            manifest = json.loads((ui / "manifest.json").read_text())
            manifest["entries"][1]["restored_sha256"] = hashlib.sha256(target.read_bytes()).hexdigest()
            (ui / "manifest.json").write_text(json.dumps(manifest))

        def symlink(ui, world):
            (ui / "menu.tga").unlink()
            (ui / "menu.tga").symlink_to(world / "C_lastik_tex_256.dds-d8074908.tga")

        def edit_entry(change):
            def damage(ui, world):
                manifest = json.loads((ui / "manifest.json").read_text())
                change(manifest["entries"])
                (ui / "manifest.json").write_text(json.dumps(manifest))
            damage.__name__ = change.__name__
            return damage

        # Packs the game's UiPack reader would refuse, or would never draw, are never signed.
        def no_original_size(entries): del entries[1]["original_size"]
        def bad_original_size(entries): entries[1]["original_size"] = [1, 0]
        def bad_scale(entries): entries[1]["scale"] = 9
        def boolean_scale(entries): entries[1]["scale"] = True
        def no_name(entries): del entries[1]["name"]
        def duplicate_name(entries): entries[1]["name"] = entries[0]["name"]
        def bad_original_sha(entries): entries[1]["original_sha256"] = "A" * 64
        def wrong_scaled_size(entries): entries[1]["original_size"] = [1, 4]

        for damage in (unreferenced, missing, world_kind, stale_hash, unsafe_name, not_tga, symlink,
                       *map(edit_entry, (no_original_size, bad_original_size, bad_scale, boolean_scale, no_name,
                                         duplicate_name, bad_original_sha, wrong_scaled_size))):
            with self.subTest(damage=damage.__name__), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                ui, world = make_packs(root)
                damage(ui, world)
                with self.assertRaises(ValueError):
                    enhanced_packs.build(ui, world, root / "out", jobs=1)

    @mock.patch.object(packager, "stage_runtime", return_value=[RUNTIME_MANIFEST])
    @mock.patch.dict(os.environ, {"PATH": os.environ.get("PATH") or os.defpath}, clear=True)
    def test_reproducible_release_with_packs(self, _deploy):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            build, key, fixture_paths = cmake_fixture(self, root)
            ui, world = make_packs(root)
            appimage_trees = []

            def fake_appimage(stage, output, version, epoch, tools_dir):
                tree = stage / "share/citroen-c4-robot/enhanced"
                appimage_trees.append({str(path.relative_to(tree)): path.read_bytes()
                                       for path in sorted(tree.rglob("*")) if path.is_file()})
                output.write_bytes(b"AppImage fixture\n")
                return output

            with mock.patch("appimage.build.create", fake_appimage):
                first, second = root / "first", root / "second"
                for output in (first, second):
                    packager.package(build, output, "0.1.6", key, 1234567890, appimage=True,
                                     enhanced_ui=ui, enhanced_world=world)
            for name in (enhanced_packs.ASSET_NAME, enhanced_packs.ASSET_NAME + ".sig", "manifest.json",
                         "manifest.sig", packager.PACKAGE_NAME):
                self.assertEqual((first / name).read_bytes(), (second / name).read_bytes(), name)
            manifest = json.loads((first / "manifest.json").read_bytes())
            asset = first / enhanced_packs.ASSET_NAME
            self.assertEqual(manifest["enhanced"]["package"], {
                "name": enhanced_packs.ASSET_NAME, "size": asset.stat().st_size,
                "sha256": hashlib.sha256(asset.read_bytes()).hexdigest()})
            # The core inventory stays pack-free, so published updaters still accept it.
            self.assertEqual({item["path"] for item in manifest["files"]}, fixture_paths)
            with tarfile.open(first / packager.PACKAGE_NAME) as archive:
                self.assertEqual(sorted(archive.getnames()), sorted(fixture_paths))
            with tarfile.open(asset) as archive:
                members = archive.getmembers()
                contents = {member.name: archive.extractfile(member).read() for member in members}
            self.assertEqual(asset.read_bytes()[257:263], b"ustar\0")
            self.assertEqual([member.name for member in members], sorted(contents))
            self.assertEqual([row["path"] for row in manifest["enhanced"]["files"]], sorted(contents))
            for member in members:
                self.assertTrue(member.isfile())
                self.assertEqual((member.uid, member.gid, member.uname, member.gname, member.mtime, member.mode),
                                 (0, 0, "", "", 1234567890, 0o644))
            for row in manifest["enhanced"]["files"]:
                data = contents[row["path"]]
                self.assertEqual((row["size"], row["sha256"]), (len(data), hashlib.sha256(data).hexdigest()))
                self.assertRegex(row["path"], r"^(ui|world)/(manifest\.json|[A-Za-z0-9][A-Za-z0-9._-]{0,200}\.png)$")
            self.assertEqual(appimage_trees, [contents, contents])  # AppImage carries the asset's exact bytes
            pub = root / "public.pem"
            command("openssl", "pkey", "-in", str(key), "-pubout", "-out", str(pub))
            command("openssl", "pkeyutl", "-verify", "-rawin", "-pubin", "-inkey", str(pub),
                    "-in", str(asset), "-sigfile", str(first / (asset.name + ".sig")))
            with self.assertRaises(ValueError):
                packager.package(build, root / "ui-only", "0.1.6", key, 0, enhanced_ui=ui)
            self.assertFalse((root / "ui-only").exists())


class PackageSafety(unittest.TestCase):
    def test_versions(self):
        for value in ("0.1.0", "1.2.3", "1.2.3-alpha.1", "1.2.3-0", "1.2.3-01a",
                      "999999999.999999999.999999999-18446744073709551615", "1.2.3-" + "a" * 122):
            self.assertEqual(packager.validate_version(value), value)
        for value in ("v1.2.3", "1.2", "01.2.3", "1.2.3+build", "1.2.3-01", "1.2.3-", "1.2.3\n", "1.2.3-a..b",
                      "1000000000.1.0", "1.2.3-18446744073709551616", "1.2.3-" + "a" * 123):
            with self.subTest(value=value), self.assertRaises(ValueError):
                packager.validate_version(value)

    def test_allowlist_missing_links_special_and_size(self):
        with tempfile.TemporaryDirectory() as temporary:
            stage = Path(temporary)
            install_tree(stage)
            self.assertEqual({item["path"] for item in packager.collect_files(stage)}, packager.ALLOWED_PATHS)
            previous_limit = packager.MAX_TOTAL
            packager.MAX_TOTAL = 1
            try:
                with self.assertRaises(ValueError):
                    packager.collect_files(stage)
            finally:
                packager.MAX_TOTAL = previous_limit
            unknown = stage / "share/citroen-c4-robot/original.bin"
            unknown.write_bytes(b"not redistributable")
            with self.assertRaises(ValueError):
                packager.collect_files(stage)
            unknown.unlink()
            binary = stage / "bin/c4-updater"
            binary.unlink()
            with self.assertRaises(ValueError):
                packager.collect_files(stage)
            binary.symlink_to("c4-launcher")
            with self.assertRaises(ValueError):
                packager.collect_files(stage)
            binary.unlink()
            os.mkfifo(binary)
            with self.assertRaises(ValueError):
                packager.collect_files(stage)
            binary.unlink()
            with binary.open("wb") as stream:
                stream.truncate(packager.MAX_FILE + 1)
            with self.assertRaises(ValueError):
                packager.collect_files(stage)
            binary.write_bytes(b"wrong architecture")
            with self.assertRaises(ValueError):
                packager.collect_files(stage)

    def test_exact_runtime_and_authored_shader_paths(self):
        with tempfile.TemporaryDirectory() as temporary:
            stage = Path(temporary)
            install_tree(stage)
            catalog = stage / "share/citroen-c4-robot/tools/original-assets.json"
            catalog_bytes = catalog.read_bytes()
            catalog.unlink()
            with self.assertRaises(ValueError):
                packager.collect_files(stage)
            catalog.write_bytes(catalog_bytes)
            with self.assertRaises(ValueError):
                packager.collect_files(stage, ["lib/liboriginal.dll.so.1"])
            runtime = stage / RUNTIME_MANIFEST
            runtime.parent.mkdir(parents=True, exist_ok=True)
            runtime.write_text("{}\n", encoding="utf-8")
            records = packager.collect_files(stage, [RUNTIME_MANIFEST])
            self.assertEqual({row["path"] for row in records},
                             packager.ALLOWED_PATHS | {RUNTIME_MANIFEST})
            names = sorted(packager.AUTHORED_SHADER_PATHS)
            for index, name in enumerate(names):
                target = stage / name
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(b"\x03\x02\x23\x07")
                if index + 1 < len(names):
                    with self.assertRaises(ValueError):
                        packager.collect_files(stage, [RUNTIME_MANIFEST])
            with self.assertRaises(ValueError):
                packager.collect_files(stage, [RUNTIME_MANIFEST])
            loader_name = "lib/libvulkan.so.1"
            loader = stage / loader_name
            loader.parent.mkdir()
            loader.write_bytes(ELF_HEADER + b"fixture")
            runtime_paths = [RUNTIME_MANIFEST, loader_name]
            self.assertEqual({row["path"] for row in packager.collect_files(stage, runtime_paths)},
                             packager.ALLOWED_PATHS | packager.AUTHORED_SHADER_PATHS | set(runtime_paths))
            fullscreen = stage / "share/citroen-c4-robot/shaders/vulkan/fullscreen.vert.spv"
            fullscreen.unlink()
            with self.assertRaises(ValueError):
                packager.collect_files(stage, runtime_paths)

    # Signing/USTAR fixture deliberately substitutes deployment; runtime policy
    # and real dependency deployment are exercised separately by release smoke.
    @mock.patch.object(packager, "stage_runtime", return_value=[RUNTIME_MANIFEST])
    @mock.patch.dict(os.environ, {"PATH": os.environ.get("PATH") or os.defpath}, clear=True)
    def test_reproducible_signed_cmake_install(self, _deploy):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            build, key, fixture_paths = cmake_fixture(self, root)
            first, second = root / "first", root / "second"
            old_destdir = os.environ.get("DESTDIR")
            os.environ["DESTDIR"] = str(root / "must-not-be-used")
            try:
                packager.package(build, first, "1.2.3-alpha.1", key, 1234567890)
                packager.package(build, second, "1.2.3-alpha.1", key, 1234567890)
            finally:
                if old_destdir is None:
                    del os.environ["DESTDIR"]
                else:
                    os.environ["DESTDIR"] = old_destdir
            for name in (packager.PACKAGE_NAME, "manifest.json", "manifest.sig",
                         "runtime-corresponding-source.tar.gz",
                         "runtime-corresponding-source.tar.gz.sig"):
                self.assertEqual((first / name).read_bytes(), (second / name).read_bytes())
            raw = (first / "manifest.json").read_bytes()
            manifest = json.loads(raw)
            self.assertEqual(manifest["version"], "1.2.3-alpha.1")
            self.assertNotIn("enhanced", manifest)  # CI passes no pack options: unchanged release shape
            self.assertFalse((first / enhanced_packs.ASSET_NAME).exists())
            self.assertEqual(manifest["package"]["sha256"], hashlib.sha256((first / packager.PACKAGE_NAME).read_bytes()).hexdigest())
            self.assertEqual((first / "manifest.sig").stat().st_size, 64)
            self.assertEqual((first / packager.PACKAGE_NAME).read_bytes()[4:8], bytes(4))
            with tarfile.open(first / packager.PACKAGE_NAME) as archive:
                members = archive.getmembers()
                self.assertEqual([item.name for item in members], sorted(fixture_paths))
                for member in members:
                    self.assertTrue(member.isfile())
                    self.assertEqual((member.uid, member.gid, member.mtime), (0, 0, 1234567890))
                    self.assertEqual(member.mode, 0o755 if member.name in packager.BINARY_PATHS else 0o644)
                    record = next(item for item in manifest["files"] if item["path"] == member.name)
                    content = archive.extractfile(member).read()
                    self.assertEqual((record["size"], record["sha256"]), (len(content), hashlib.sha256(content).hexdigest()))
            pub = root / "public.pem"
            command("openssl", "pkey", "-in", str(key), "-pubout", "-out", str(pub))
            command("openssl", "pkeyutl", "-verify", "-rawin", "-pubin", "-inkey", str(pub),
                    "-in", str(first / "manifest.json"), "-sigfile", str(first / "manifest.sig"))
            command("openssl", "pkeyutl", "-verify", "-rawin", "-pubin", "-inkey", str(pub),
                    "-in", str(first / "runtime-corresponding-source.tar.gz"),
                    "-sigfile", str(first / "runtime-corresponding-source.tar.gz.sig"))
            with tarfile.open(first / "runtime-corresponding-source.tar.gz") as archive:
                proof = json.loads(archive.extractfile(
                    source_bundle.ROOT + "/dependencies/provenance.json").read())
                self.assertEqual(proof["packages"], [])
            with self.assertRaises(FileExistsError):
                packager.package(build, first, "1.2.3", key, 0)
            rsa = root / "rsa.pem"
            command("openssl", "genpkey", "-algorithm", "RSA", "-pkeyopt", "rsa_keygen_bits:2048", "-out", str(rsa))
            with self.assertRaises(ValueError):
                packager.package(build, root / "bad-key", "1.2.3", rsa, 0)
            self.assertFalse((root / "bad-key").exists())
            previous_limit = packager.MAX_PACKAGE
            packager.MAX_PACKAGE = 1
            try:
                with self.assertRaises(ValueError):
                    packager.package(build, root / "oversize", "1.2.3", key, 0)
            finally:
                packager.MAX_PACKAGE = previous_limit
            self.assertFalse((root / "oversize").exists())
            unsigned = subprocess.run(["python3", str(Path(packager.__file__)), "--build-dir", str(build),
                                       "--output", str(root / "unsigned"), "--version", "1.2.3"],
                                      stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self.assertNotEqual(unsigned.returncode, 0)
            self.assertFalse((root / "unsigned").exists())


if __name__ == "__main__":
    unittest.main()
