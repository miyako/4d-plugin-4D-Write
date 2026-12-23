"""Hermetic packaging tests; fixtures explicitly provide reference-like configuration."""

from contextlib import ExitStack
import hashlib
import json
import os
from pathlib import Path, PureWindowsPath
import plistlib
import shutil
import struct
import sys
import unittest
from unittest.mock import patch
import uuid
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import package
import verify_distribution

CONFIG = {
    "schema": 1, "product": "get-icon", "source_dir": "get-icon", "build_dir": "get-icon/build",
    "test_project": "get-icon/get-icon-test/Project/get-icon.4DProject",
    "startup_method": "test_all", "sdk_dir": "4D-Plugin-SDK",
    "bundle_identifier": "com.example.get-icon", "macos_deployment_target": "11.0",
    "release_branch": "production", "signing_environment": "release-signing",
    "profile": "macos-universal-windows-x64", "signing_policy": "developer-id",
    "native_tests": True, "dependencies": [],
}
BINDING = dict(source_commit="a" * 40, sdk_commit="b" * 40, version="1.2.3")
DETAILS = (
    "CodeDirectory v=20500 flags=0x10000(runtime)\n"
    "Authority=Developer ID Application: Example (AB12345678)\n"
    "Authority=Developer ID Certification Authority\nAuthority=Apple Root CA\n"
    "Timestamp=Nov 3, 2026 at 8:00:00 PM\nTeamIdentifier=AB12345678\n"
)


def make_pe(imports=("KERNEL32.dll",), delay=(), machine=0x8664, magic=0x20B):
    """Synthetic PE32+ with one .idata section; machine at 68 and magic at 88."""
    rva, raw = 0x1000, 0x200
    body = bytearray(20 * (len(imports) + 1) + 32 * (len(delay) + 1))
    delay_start = 20 * (len(imports) + 1)
    for index, name in enumerate((*imports, *delay)):
        field = 20 * index + 12 if index < len(imports) else delay_start + 32 * (index - len(imports)) + 4
        struct.pack_into("<I", body, field, rva + len(body))
        body += name.encode() + b"\0"
    pe = bytearray(raw) + body
    pe[:2] = b"MZ"
    struct.pack_into("<I", pe, 60, 64)
    pe[64:68] = b"PE\0\0"
    struct.pack_into("<HH", pe, 68, machine, 1)
    struct.pack_into("<H", pe, 84, 240)
    struct.pack_into("<H", pe, 88, magic)
    struct.pack_into("<I", pe, 88 + 108, 16)
    if imports:
        struct.pack_into("<II", pe, 88 + 112 + 8, rva, 20 * (len(imports) + 1))
    if delay:
        struct.pack_into("<II", pe, 88 + 112 + 8 * 13, rva + delay_start, 32 * (len(delay) + 1))
    struct.pack_into("<IIII", pe, 328 + 8, len(body), rva, len(body), raw)
    return bytes(pe)


def make_signed_pe(unsigned):
    signed = bytearray(unsigned)
    padding = (-len(signed)) % 8
    signed += bytes(padding)
    start = len(signed)
    signed += struct.pack("<IHH", 8, 0x200, 2)
    _, security = package.pe_signature_fields(unsigned)
    struct.pack_into("<II", signed, security, start, 8)
    return bytes(signed)


def create_source(root, settings=CONFIG):
    (root / ".github").mkdir()
    package.write_json(root / ".github/plugin-pipeline.json", settings)
    source = root / settings["source_dir"]
    source.mkdir(parents=True, exist_ok=True)
    (source / "manifest.json").write_bytes(b'{"name":"fixture"}\n')
    (source / "constants.xlf").write_bytes(b'<xliff version="1.0"/>\n')
    project = root / settings["test_project"]
    project.parent.mkdir(parents=True)
    project.write_text('{"compatibilityVersion":2101}\n')
    (root / settings["build_dir"]).mkdir(parents=True, exist_ok=True)
    (root / settings["sdk_dir"]).mkdir()
    (root / "VERSION").write_bytes(b"1.2.3\n")
    plugins = project.parent.parent / "Plugins"
    product = settings["product"]
    mac = plugins / f"{product}.bundle/Contents"
    (mac / "MacOS").mkdir(parents=True)
    (mac / f"MacOS/{product}").write_bytes(b"fixture Mach-O")
    (mac / "Resources").mkdir()
    (mac / "Info.plist").write_bytes(plistlib.dumps({
        "CFBundlePackageType": "BNDL", "CFBundleExecutable": product,
        "CFBundleIdentifier": settings["bundle_identifier"],
        "CFBundleVersion": "1.2.3", "CFBundleShortVersionString": "1.2.3"}))
    win = plugins / f"{product}/Contents"
    (win / "Windows64").mkdir(parents=True)
    (win / "Resources").mkdir()
    (win / f"Windows64/{product}.4DX").write_bytes(make_pe())
    for contents in (mac, win):
        for name in ("manifest.json", "constants.xlf"):
            shutil.copyfile(source / name, contents / "Resources" / name)
    return plugins


class Fixture(unittest.TestCase):
    def setUp(self):
        self.root = Path(__file__).parent / (".package-fixture-" + uuid.uuid4().hex)
        self.root.mkdir()
        self.addCleanup(shutil.rmtree, self.root)
        self.stack = ExitStack()
        self.addCleanup(self.stack.close)
        self.stack.enter_context(patch.object(package, "ROOT", self.root))
        self.real_snapshot = package.snapshot
        self.snapshot = self.stack.enter_context(patch.object(package, "snapshot", return_value=BINDING))
        self.real_native = package.validate_macos
        self.native = self.stack.enter_context(patch.object(package, "validate_macos"))
        self.runner = self.stack.enter_context(patch.object(package, "run", side_effect=self.export))
        self.stack.enter_context(patch.object(package, "toolchain", return_value={
            "compiler_id": "Clang", "compiler_version": "17.0", "cmake": "cmake version 3.30.0"}))
        self.plugins = create_source(self.root)
        self.inputs, self.output = self.root / "inputs", self.root / "assembled"
        package.stage("macos", self.inputs)
        package.stage("windows", self.inputs)

    def export(self, args, cwd=None):
        if "-C" in args:
            return b"SDK license\n"
        if args[:2] == ["git", "ls-tree"]:
            target = self.root / args[-1]
            if "-r" not in args:
                return (args[-1].encode() + b"\n") if target.exists() else b""
            return b"".join(path.relative_to(self.root).as_posix().encode() + b"\0"
                            for path in sorted(target.rglob("*")) if path.is_file())
        if args[:2] == ["git", "show"] and args[2].split(":", 1)[1] != "LICENSE":
            return (self.root / args[2].split(":", 1)[1]).read_bytes()
        return b"plugin license\n"

    def assemble(self):
        package.assemble(self.inputs, self.output)
        return self.output / "payload"

    def assemble_windows_signed(self):
        source = self.inputs / "windows/payload" / package.layout()["win"]
        signed = self.root / "signed.4DX"
        signed.write_bytes(make_signed_pe(source.read_bytes()))
        package.assemble(self.inputs, self.output, signed_windows=signed)
        return self.output / "payload"

    def signed_payload(self, windows=False):
        payload = self.assemble_windows_signed() if windows else self.assemble()
        paths = package.layout()
        binary = payload / paths["mac"]
        binary.write_bytes(binary.read_bytes() + b"signed")
        signature = payload / paths["signature"]
        signature.parent.mkdir()
        signature.write_bytes(b"signature")
        package.inventory(payload, payload / "PROVENANCE.json", "AB12345678")
        return payload


RESOURCE_FILES = {
    "chart_dialogs.4dbase/Project/chart_dialogs.4DProject": b'{"compatibilityVersion":2100}\r\n',
    "chart_dialogs.4dbase/Project/Sources/Forms/window/form.4DForm": b"{}\n",
}


class BundleResourceFixture(Fixture):
    """A plugin declaring bundle_resources: committed files shipped in Contents/Resources."""

    def setUp(self):
        original = create_source

        def with_resources(root, settings=CONFIG):
            settings = {**settings, "bundle_resources": ["Internal Components"]}
            plugins = original(root, settings)
            for contents in (plugins / "get-icon.bundle/Contents", plugins / "get-icon/Contents",
                             root / "get-icon/resources"):
                base = contents if contents.name == "resources" else contents / "Resources"
                for name, data in RESOURCE_FILES.items():
                    target = base / "Internal Components" / name
                    target.parent.mkdir(parents=True, exist_ok=True)
                    target.write_bytes(data)
                if contents.name != "resources":
                    # The cache 4D writes when the integration test opens the component.
                    cache = base / "Internal Components/chart_dialogs.4dbase/Project/DerivedData"
                    cache.mkdir()
                    (cache / "formAttributes.json").write_bytes(b"{}")
            return plugins

        with patch(f"{__name__}.create_source", with_resources):
            super().setUp()


class BundleResourceTests(BundleResourceFixture):
    KEY = "get-icon.bundle/Contents/Resources/Internal Components/"

    def test_resources_staged_without_derived_data_and_roundtrip(self):
        for platform in ("macos", "windows"):
            files = package.read_json(self.inputs / platform / "manifest.json")["files"]
            for name in RESOURCE_FILES:
                self.assertIn(self.KEY + name, files)
            self.assertFalse([key for key in files if "DerivedData" in key])
        payload = self.assemble()
        self.assertEqual((payload / self.KEY / next(iter(RESOURCE_FILES))).read_bytes(),
                         next(iter(RESOURCE_FILES.values())))
        package.inventory(payload, payload / "PROVENANCE.json")
        package.verify(payload, payload / "PROVENANCE.json")

    def test_missing_or_changed_resource_rejected(self):
        bundle = self.plugins / "get-icon.bundle/Contents/Resources/Internal Components"
        target = bundle / next(iter(RESOURCE_FILES))
        target.write_bytes(b"edited after build")
        with self.assertRaisesRegex(package.PackageError, "differs from clean source"):
            package.stage("macos", self.inputs)
        target.unlink()
        with self.assertRaisesRegex(package.PackageError, "layout mismatch"):
            package.stage("macos", self.inputs)

    def test_undeclared_file_in_resource_rejected(self):
        extra = self.plugins / "get-icon/Contents/Resources/Internal Components/extra.txt"
        extra.write_bytes(b"not committed")
        with self.assertRaisesRegex(package.PackageError, "layout mismatch"):
            package.stage("windows", self.inputs)

    def test_committed_derived_data_rejected(self):
        cache = self.root / "get-icon/resources/Internal Components/x/Project/DerivedData/a.json"
        cache.parent.mkdir(parents=True)
        cache.write_bytes(b"{}")
        with self.assertRaisesRegex(package.PackageError, "DerivedData"):
            package.layouts()

    def test_extra_resource_in_inputs_rejected_at_assembly(self):
        extra = self.inputs / "windows/payload" / self.KEY / "extra.txt"
        extra.write_bytes(b"extra")
        with self.assertRaises(package.PackageError):
            self.assemble()


LIBRARIES = {"macos": ("Frameworks", "libhelper.dylib", b"prebuilt Mach-O"),
             "windows": ("Windows64", "helper.dll", make_pe())}
LIBRARY_PROFILE = {
    "profile": "static", "windows": "none", "notices_dir": "THIRD-PARTY-NOTICES",
    "allowed_licenses": ["MIT"], "copyleft_acknowledged": [],
    "components": {"helper": {"license": "MIT", "notice": "helper.txt", "platforms": ["macos", "windows"]}}}


def library_entry():
    return {"component": "helper", **{
        platform: {"name": name, "sha256": hashlib.sha256(data).hexdigest()}
        for platform, (_, name, data) in LIBRARIES.items()}}


class BundleLibraryTests(Fixture):
    """A plugin declaring bundle_libraries: prebuilt, loaded at run time, never linked."""

    def setUp(self):
        original = create_source

        def with_libraries(root, settings=CONFIG):
            plugins = original(root, {**settings, "dependencies": LIBRARY_PROFILE,
                                      "bundle_libraries": [library_entry()]})
            for platform, folder in (("macos", "get-icon.bundle"), ("windows", "get-icon")):
                place, name, data = LIBRARIES[platform]
                target = plugins / folder / "Contents" / place / name
                target.parent.mkdir(exist_ok=True)
                target.write_bytes(data)
            return plugins

        with patch(f"{__name__}.create_source", with_libraries), \
                patch.object(package, "committed_notices", return_value={"helper.txt": b"MIT\n"}):
            super().setUp()
        self.stack.enter_context(patch.object(package, "committed_notices", return_value={"helper.txt": b"MIT\n"}))
        self.mac = "get-icon.bundle/Contents/Frameworks/libhelper.dylib"
        self.win = "get-icon.bundle/Contents/Windows64/helper.dll"

    def test_libraries_staged_shipped_and_listed_for_signing(self):
        payload = self.assemble_windows_signed()
        self.assertEqual((payload / self.win).read_bytes(), LIBRARIES["windows"][2])
        record = package.read_json(payload / package.THIRD_PARTY_RECORD)
        self.assertEqual(record["bundled_libraries"], [library_entry()])
        with patch("sys.stdout") as out:
            package.signable_libraries(payload)
        self.assertEqual(out.write.call_args[0][0], str(payload / self.mac) + "\0")
        library = payload / self.mac
        library.write_bytes(library.read_bytes() + b"signed")
        package.inventory(payload, payload / "PROVENANCE.json")
        package.verify(payload, payload / "PROVENANCE.json")

    def test_library_other_than_pinned_rejected(self):
        for platform, folder in (("macos", "get-icon.bundle"), ("windows", "get-icon")):
            place, name, data = LIBRARIES[platform]
            path = self.plugins / folder / "Contents" / place / name
            with self.subTest(platform=platform):
                path.write_bytes(data + b"x")
                shutil.rmtree(self.inputs / platform)
                with self.assertRaisesRegex(package.PackageError, "pinned SHA-256"):
                    package.stage(platform, self.inputs)
                path.unlink()
                with self.assertRaisesRegex(package.PackageError, "layout mismatch"):
                    package.stage(platform, self.inputs)

    def test_library_changed_after_staging_rejected(self):
        for platform, key in (("macos", self.mac), ("windows", self.win)):
            with self.subTest(platform=platform):
                path = self.inputs / platform / "payload" / key
                original = path.read_bytes()
                path.write_bytes(original + b"x")
                with self.assertRaises(package.PackageError):
                    self.assemble()
                path.write_bytes(original)
        payload = self.assemble()
        (payload / self.win).write_bytes(LIBRARIES["windows"][2] + b"x")
        with self.assertRaisesRegex(package.PackageError, "pinned SHA-256"):
            package.inventory(payload, payload / "PROVENANCE.json")

    def test_undeclared_library_rejected(self):
        (self.plugins / "get-icon/Contents/Windows64/other.dll").write_bytes(make_pe())
        with self.assertRaisesRegex(package.PackageError, "layout mismatch"):
            package.stage("windows", self.inputs)

    def test_dll_with_foreign_imports_rejected(self):
        data = make_pe(("KERNEL32.dll", "VCRUNTIME140.dll"))
        entry = library_entry()
        entry["windows"]["sha256"] = hashlib.sha256(data).hexdigest()
        settings = package.read_json(self.root / ".github/plugin-pipeline.json")
        package.write_json(self.root / ".github/plugin-pipeline.json", {**settings, "bundle_libraries": [entry]})
        (self.plugins / "get-icon/Contents/Windows64/helper.dll").write_bytes(data)
        with self.assertRaisesRegex(package.PackageError, "runtime import forbidden"):
            package.stage("windows", self.inputs)

    def test_only_a_library_may_name_itself_by_rpath(self):
        listing = ("lib:\n\t@rpath/libhelper.dylib (compatibility version 0.0.0)\n"
                   "\t/usr/lib/libSystem.B.dylib (compatibility version 1.0.0)\n").encode()
        answers = {"lipo": b"arm64 x86_64", "otool -L": listing, "otool -l": b""}
        with patch.object(package, "run", side_effect=lambda args: answers[args[0] if args[0] == "lipo" else " ".join(args[:2])]), \
                patch.object(sys, "platform", "darwin"):
            self.real_native(Path("libhelper.dylib"), library=True)
            for path, library in ((Path("libhelper.dylib"), False), (Path("libother.dylib"), True)):
                with self.subTest(path=path), self.assertRaisesRegex(package.PackageError, "Non-system"):
                    self.real_native(path, library=library)

    def test_config_contract(self):
        path = self.root / ".github/plugin-pipeline.json"
        settings, good = package.read_json(path), library_entry()
        bad_name = {**good, "windows": {**good["windows"], "name": "../helper.dll"}}
        bad_hash = {**good, "macos": {**good["macos"], "sha256": "0" * 63}}
        for value in (None, "helper", [1], [{}], [good, good], [{**good, "component": "other"}], [bad_name], [bad_hash],
                      [{"component": "helper", "macos": good["macos"]}], [{**good, "linux": good["macos"]}]):
            with self.subTest(value=value):
                package.write_json(path, {**settings, "bundle_libraries": value})
                with self.assertRaisesRegex(package.PackageError, "bundle_libraries"):
                    package.config()
        package.write_json(path, {**settings, "dependencies": [], "bundle_libraries": [good]})
        with self.assertRaisesRegex(package.PackageError, "bundle_libraries"):
            package.config()


COMPONENT = "Component/Kit"


def make_component_archive(entries=None):
    """A compiled Kit.4DZ: the project file and compiled code."""
    import io
    stream = io.BytesIO()
    with zipfile.ZipFile(stream, "w") as archive:
        for name, data in (entries or {
                "Project/Kit.4DProject": b'{"compatibilityVersion":2100}',
                "Project/DerivedData/CompiledCode/MX64 1": b"code",
                "Project/Sources/settings.4DSettings": b"<preferences/>"}).items():
            archive.writestr(name, data)
    return stream.getvalue()


class ComponentFixture(Fixture):
    """A plugin declaring a component, compiled into <build_dir>/components/Kit.4dbase."""

    def setUp(self):
        original = create_source

        def with_component(root, settings=CONFIG):
            plugins = original(root, {**settings, "components": [COMPONENT]})
            source = root / COMPONENT
            (source / "Project").mkdir(parents=True)
            (source / "Project/Kit.4DProject").write_bytes(b'{"compatibilityVersion":2100}\n')
            (source / "Documentation/Classes").mkdir(parents=True)
            (source / "Documentation/Classes/Area.md").write_bytes(b"# Area\n")
            built = root / settings["build_dir"] / "components/Kit.4dbase"
            (built / "Libraries").mkdir(parents=True)
            (built / "Kit.4DZ").write_bytes(make_component_archive())
            (built / package.COMPONENT_LIBRARY).write_bytes(b"arm64 library")
            (built / "Resources/en.lproj").mkdir(parents=True)
            (built / package.COMPONENT_SYNTAX).write_bytes(b"{}")
            (built / "Documentation/Classes").mkdir(parents=True)
            (built / "Documentation/Classes/Area.md").write_bytes(b"# Area\n")
            return plugins

        self.library_check = patch.object(package, "validate_component_library").start()
        self.addCleanup(patch.stopall)
        with patch(f"{__name__}.create_source", with_component):
            super().setUp()


class ComponentTests(ComponentFixture):
    KEYS = {"Kit.4dbase/Kit.4DZ", "Kit.4dbase/Libraries/lib4d-arm64.dylib",
            "Kit.4dbase/Resources/en.lproj/syntaxEN.json", "Kit.4dbase/Documentation/Classes/Area.md"}

    def test_component_staged_on_macos_and_shipped(self):
        mac = package.read_json(self.inputs / "macos/manifest.json")["files"]
        windows = package.read_json(self.inputs / "windows/manifest.json")["files"]
        self.assertTrue(self.KEYS <= set(mac))
        self.assertFalse([key for key in windows if key.startswith("Kit.4dbase/")])
        payload = self.assemble()
        package.inventory(payload, payload / "PROVENANCE.json")
        package.verify(payload, payload / "PROVENANCE.json")
        with patch("sys.stdout") as out:
            package.signable_libraries(payload)
        self.assertEqual(out.write.call_args[0][0], str(payload / "Kit.4dbase/Libraries/lib4d-arm64.dylib") + "\0")

    def test_signed_library_accepted_other_changes_rejected(self):
        payload = self.assemble()
        library = payload / "Kit.4dbase" / package.COMPONENT_LIBRARY
        library.write_bytes(library.read_bytes() + b"signed")
        package.inventory(payload, payload / "PROVENANCE.json")
        (payload / "PROVENANCE.json").unlink()
        documentation = payload / "Kit.4dbase/Documentation/Classes/Area.md"
        documentation.write_bytes(b"edited")
        with self.assertRaisesRegex(package.PackageError, "Pre-sign input differs"):
            package.inventory(payload, payload / "PROVENANCE.json")

    def restage(self):
        shutil.rmtree(self.inputs / "macos")
        package.stage("macos", self.inputs)

    def test_archive_with_sources_or_without_code_rejected(self):
        built = self.root / CONFIG["build_dir"] / "components/Kit.4dbase/Kit.4DZ"
        for entries, message in (
                ({"Project/Kit.4DProject": b"{}", "Project/DerivedData/CompiledCode/MX64 1": b"x",
                  "Project/Sources/Classes/Area.4dm": b"source"}, "source code"),
                ({"Project/Kit.4DProject": b"{}"}, "no compiled code"),
                ({"Project/DerivedData/CompiledCode/MX64 1": b"x"}, "no Project/Kit.4DProject")):
            with self.subTest(message=message):
                built.write_bytes(make_component_archive(entries))
                with self.assertRaisesRegex(package.PackageError, message):
                    self.restage()

    def test_changed_or_missing_component_files_rejected(self):
        built = self.root / CONFIG["build_dir"] / "components/Kit.4dbase"
        (built / "Documentation/Classes/Area.md").write_bytes(b"stale")
        with self.assertRaisesRegex(package.PackageError, "differs from clean source"):
            self.restage()
        (built / package.COMPONENT_SYNTAX).unlink()
        with self.assertRaisesRegex(package.PackageError, "layout mismatch"):
            self.restage()
        shutil.rmtree(built)
        with self.assertRaisesRegex(package.PackageError, "compile-components"):
            self.restage()

    def test_committed_syntax_file_rejected(self):
        syntax = self.root / COMPONENT / package.COMPONENT_SYNTAX
        syntax.parent.mkdir(parents=True)
        syntax.write_bytes(b"{}")
        with self.assertRaisesRegex(package.PackageError, "generated syntax"):
            package.layouts()

    @unittest.skipUnless(sys.platform == "darwin", "compile-components runs on macOS")
    def test_compile_components_packs_the_compiled_project(self):
        # A stand-in tool4d: reads the request, writes compiled outputs and a success status.
        tool = self.root / "tool4d"
        tool.write_text(
            "#!/usr/bin/env python3\n"
            "import json, sys, pathlib\n"
            "request = next(a.split('=', 1)[1] for a in sys.argv if a.startswith('--user-param='))\n"
            "r = json.loads(pathlib.Path(request).read_text())\n"
            "component = pathlib.Path(r['project']).parent.parent\n"
            "assert (component / 'Plugins').is_dir()\n"
            "code = component / 'Project/DerivedData/CompiledCode'\n"
            "code.mkdir(parents=True)\n"
            "(code / 'MX64 1').write_bytes(b'code')\n"
            "(component / 'Libraries').mkdir()\n"
            "(component / 'Libraries/lib4d-arm64.dylib').write_bytes(b'arm64')\n"
            "(component / 'Resources/en.lproj').mkdir(parents=True, exist_ok=True)\n"
            "(component / 'Resources/en.lproj/syntaxEN.json').write_bytes(b'{}')\n"
            "pathlib.Path(r['status']).write_text(json.dumps({'success': True, 'errors': [], 'targets': r['targets']}))\n")
        tool.chmod(0o755)
        # git does not list the generated syntax file (ignored); the fixture lists files on disk.
        def committed(args, cwd=None):
            result = self.export(args, cwd)
            if args[:2] == ["git", "ls-tree"]:
                result = b"".join(entry + b"\0" for entry in result.split(b"\0")
                                  if entry and not entry.endswith(b"syntaxEN.json"))
            return result
        self.runner.side_effect = committed
        package.compile_components(tool)
        built = self.root / CONFIG["build_dir"] / "components/Kit.4dbase"
        with zipfile.ZipFile(built / "Kit.4DZ") as archive:
            names = archive.namelist()
        self.assertIn("Project/Kit.4DProject", names)
        self.assertIn("Project/DerivedData/CompiledCode/MX64 1", names)
        self.assertEqual((built / package.COMPONENT_LIBRARY).read_bytes(), b"arm64")
        self.assertEqual((built / "Documentation/Classes/Area.md").read_bytes(), b"# Area\n")
        self.assertFalse((self.root / COMPONENT / "Plugins").exists())  # the plugin copy is removed
        # A failed compilation stops packaging.
        tool.write_text(tool.read_text().replace("'success': True", "'success': False"))
        with self.assertRaisesRegex(package.PackageError, "compilation failed"):
            package.compile_components(tool)

    def test_invalid_components_config_rejected(self):
        settings = package.read_json(self.root / ".github/plugin-pipeline.json")
        for value in ("Component/Kit", ["../Kit"], ["b/Kit", "a/Kit"], ["a/Kit", "b/kit"], [".hidden/Kit"], ["x/1Kit"]):
            with self.subTest(value=value):
                package.write_json(self.root / ".github/plugin-pipeline.json", {**settings, "components": value})
                with self.assertRaisesRegex(package.PackageError, "components"):
                    package.config()


class PackageTests(Fixture):
    def central_fixture(self):
        source = self.inputs / "windows/payload" / package.layout()["win"]
        unsigned = source.read_bytes()
        signed = make_signed_pe(unsigned)
        output = self.root / "central"
        for folder, data in (("original", unsigned), ("signed", signed)):
            (output / folder).mkdir(parents=True)
            (output / folder / "get-icon.4DX").write_bytes(data)
        env = {
            "GITHUB_REPOSITORY": "owner/plugin", "GITHUB_REPOSITORY_ID": "123",
            "GITHUB_REPOSITORY_OWNER_ID": "456",
            "GITHUB_WORKFLOW_REF": "owner/plugin/.github/workflows/release.yml@refs/heads/main",
            "GITHUB_REF": "refs/heads/main", "GITHUB_EVENT_NAME": "workflow_dispatch",
            "GITHUB_RUN_ID": "789", "GITHUB_RUN_ATTEMPT": "1",
            "UNSIGNED_ARTIFACT_ID": "432", "UNSIGNED_ARTIFACT_DIGEST": "a" * 64,
        }
        evidence = {
            "schema_version": 1,
            "source": {
                "repository": env["GITHUB_REPOSITORY"], "repository_id": "123",
                "owner_id": "456", "workflow_ref": env["GITHUB_WORKFLOW_REF"],
                "service_workflow_ref": package.CENTRAL_WORKFLOW, "ref": env["GITHUB_REF"],
                "event": "workflow_dispatch", "commit": BINDING["source_commit"],
                "run_id": "789", "run_attempt": "1", "artifact_id": "432",
                "artifact_sha256": "a" * 64,
                "policy_ref": "miyako/4d-windows-signing@refs/heads/main", "policy_sha": "b" * 40,
            },
            "files": [{
                "path": "get-icon.4DX", "original_sha256": hashlib.sha256(unsigned).hexdigest(),
                "signed_sha256": hashlib.sha256(signed).hexdigest(),
                "signature": {
                    "valid": True, "timestamped": True, "profile_eku": package.CENTRAL_PROFILE_EKU,
                    "signer_root_sha256": package.CENTRAL_ROOT,
                    "timestamp_root_sha256": package.CENTRAL_ROOT,
                },
            }],
        }
        package.write_json(output / "evidence.json", evidence)
        return output, env, evidence

    def test_central_output_accepts_only_same_run_bound_signing(self):
        output, env, evidence = self.central_fixture()
        with patch.dict(os.environ, env, clear=True):
            package.verify_central_output(self.inputs / "windows", output)
            for key, value in (("run_attempt", "2"), ("service_workflow_ref", "wrong"),
                               ("artifact_id", "999"), ("artifact_sha256", "0" * 64)):
                altered = json.loads(json.dumps(evidence))
                altered["source"][key] = value
                package.write_json(output / "evidence.json", altered)
                with self.subTest(key=key), self.assertRaisesRegex(package.PackageError, "this run"):
                    package.verify_central_output(self.inputs / "windows", output)
            package.write_json(output / "evidence.json", evidence)
            (output / "signed/get-icon.4DX").write_bytes(b"tampered")
            with self.assertRaisesRegex(package.PackageError, "file hashes"):
                package.verify_central_output(self.inputs / "windows", output)

    def test_central_output_rejects_wrong_profile_and_extra_files(self):
        output, env, evidence = self.central_fixture()
        with patch.dict(os.environ, env, clear=True):
            evidence["files"][0]["signature"]["profile_eku"] = "wrong"
            package.write_json(output / "evidence.json", evidence)
            with self.assertRaisesRegex(package.PackageError, "approved profile"):
                package.verify_central_output(self.inputs / "windows", output)
            (output / "extra").write_bytes(b"x")
            with self.assertRaisesRegex(package.PackageError, "layout mismatch"):
                package.verify_central_output(self.inputs / "windows", output)

    def test_windows_signature_binds_exact_tested_binary(self):
        package.verify_windows_input(self.inputs / "windows")
        payload = self.assemble_windows_signed()
        package.inventory(payload, payload / "PROVENANCE.json", None)
        package.verify(payload, payload / "PROVENANCE.json")
        signed = payload / package.layout()["win"]
        original = signed.read_bytes()
        data = bytearray(original)
        data[-1] ^= 1
        signed.write_bytes(data)
        with self.assertRaisesRegex(package.PackageError, "Signed Windows SHA-256"):
            package.validate_payload_content(payload, package.build_provenance(payload))
        signed.write_bytes(original)
        build = package.build_provenance(payload)
        data = bytearray(original)
        data[100] ^= 1
        build["windows_signing"]["signed_sha256"] = hashlib.sha256(data).hexdigest()
        signed.write_bytes(data)
        with self.assertRaisesRegex(package.PackageError, "differs from tested input"):
            package.validate_payload_content(payload, build)

    def test_windows_binding_rejects_unsigned_and_malformed_certificate(self):
        unsigned = make_pe()
        signed = make_signed_pe(unsigned)
        with self.assertRaisesRegex(package.PackageError, "certificate table"):
            package.windows_signature_binding(unsigned, unsigned)
        with self.assertRaisesRegex(package.PackageError, "unsigned"):
            package.windows_signature_binding(signed, signed)
        with self.assertRaisesRegex(package.PackageError, "certificate table"):
            package.windows_signature_binding(unsigned, signed + b"extra")

    def test_windows_input_rejects_tampering_before_signing(self):
        source = self.inputs / "windows/payload" / package.layout()["win"]
        source.write_bytes(source.read_bytes() + b"changed")
        with self.assertRaisesRegex(package.PackageError, "SHA-256"):
            package.verify_windows_input(self.inputs / "windows")

    def test_signed_roundtrip(self):
        payload = self.signed_payload()
        package.verify(payload, payload / "PROVENANCE.json")
        data = package.read_json(payload / "PROVENANCE.json")
        before = package.read_json(payload / "BUILD-PROVENANCE.json")
        self.assertNotEqual(data["files"][package.layout()["mac"]],
                            before["inputs"]["macos"]["files"][package.layout()["mac"]])
        self.assertEqual(data["expected_team"], "AB12345678")

    def test_unsigned_roundtrip(self):
        payload = self.assemble()
        package.inventory(payload, payload / "PROVENANCE.json")
        package.verify(payload, payload / "PROVENANCE.json")

    def test_config_no_default(self):
        (self.root / ".github/plugin-pipeline.json").unlink()
        with self.assertRaises(FileNotFoundError):
            package.config()

    def test_reject_unsupported_config(self):
        for key, value in (("schema", True), ("profile", "linux"), ("signing_policy", "adhoc"),
                           ("dependencies", ["openssl"]), ("native_tests", "true"),
                           ("source_dir", "../escape"), ("release_branch", "a..b"),
                           ("product", "a/b"), ("bundle_identifier", "invalid")):
            with self.subTest(key=key):
                package.write_json(self.root / ".github/plugin-pipeline.json", {**CONFIG, key: value})
                with self.assertRaises(package.PackageError):
                    package.config()

    def test_duplicate_config_keys(self):
        (self.root / ".github/plugin-pipeline.json").write_text('{"schema":1,"schema":1}')
        with self.assertRaisesRegex(package.PackageError, "Duplicate"):
            package.config()

    def test_config_generator_value_contract(self):
        path = self.root / ".github/plugin-pipeline.json"
        for key, value in (("product", "P" * 64), ("startup_method", "s" * 31),
                           ("bundle_identifier", "org.example--.plugin-"),
                           ("macos_deployment_target", "10.13"),
                           ("macos_deployment_target", "26.0"),
                           ("release_branch", "release/2_0"),
                           ("signing_environment", "S" * 64)):
            with self.subTest(key=key, value=value):
                package.write_json(path, {**CONFIG, key: value})
                self.assertEqual(package.config()[key], value)
        for key, value in (("product", "P" * 65), ("startup_method", "s" * 32),
                           ("signing_environment", "S" * 65), ("signing_environment", "sign;echo"),
                           ("macos_deployment_target", "10.12"),
                           ("macos_deployment_target", "11.0.1"),
                           ("release_branch", "release.name"), ("source_dir", "source dir"),
                           ("build_dir", "outside/build"), ("test_project", "outside/Project/test.4DProject"),
                           ("sdk_dir", "get-icon/sdk"), ("sdk_dir", "get-icon"),
                           ("build_dir", "get-icon/get-icon-test"),
                           ("source_dir", "NUL"), ("sdk_dir", "vendor/trailing."),
                           ("sdk_dir", "vendor/.hidden"), ("sdk_dir", "vendor/-option")):
            with self.subTest(key=key, value=value):
                package.write_json(path, {**CONFIG, key: value})
                with self.assertRaises(package.PackageError):
                    package.config()

    def test_config_drives_product_and_paths(self):
        settings = {**CONFIG, "product": "Sample", "source_dir": "native",
                    "build_dir": "native/build", "test_project": "native/tests/Project/Sample.4DProject",
                    "sdk_dir": "sdk", "bundle_identifier": "org.example.Sample"}
        other = self.root / "custom"
        other.mkdir()
        create_source(other, settings)
        with patch.object(package, "ROOT", other):
            package.stage("macos", other / "inputs")
            package.stage("windows", other / "inputs")
            package.assemble(other / "inputs", other / "output")
            self.assertTrue((other / "output/payload/Sample.bundle/Contents/MacOS/Sample").exists())

    def test_consumer_workflow_config_contract(self):
        path = self.root / ".github/plugin-pipeline.json"
        package.write_json(path, {**CONFIG, "consumer_workflows": ["pipeline-drift.yml"]})
        self.assertEqual(package.config()["consumer_workflows"], ["pipeline-drift.yml"])
        for value in (None, "checks.yml", ["test.yml"], ["../checks.yml"],
                      ["checks.yml", "checks.yml"], ["z.yml", "a.yml"], [{}]):
            with self.subTest(value=value):
                package.write_json(path, {**CONFIG, "consumer_workflows": value})
                with self.assertRaisesRegex(ValueError, "consumer_workflows"):
                    package.config()

    def test_bundle_resources_config_contract(self):
        path = self.root / ".github/plugin-pipeline.json"
        package.write_json(path, {**CONFIG, "bundle_resources": ["Internal Components", "dialogs"]})
        self.assertEqual(package.config()["bundle_resources"], ["Internal Components", "dialogs"])
        for value in (None, "dialogs", ["../escape"], ["a/b"], ["dialogs", "dialogs"],
                      ["z", "a"], ["manifest.json"], [".hidden"], ["trailing."], [{}]):
            with self.subTest(value=value):
                package.write_json(path, {**CONFIG, "bundle_resources": value})
                with self.assertRaisesRegex(package.PackageError, "bundle_resources"):
                    package.config()

    def test_binding_rejected(self):
        path = self.inputs / "windows/manifest.json"
        original = package.read_json(path)
        for key in package.BINDING:
            with self.subTest(key=key):
                package.write_json(path, {**original, key: "different"})
                with self.assertRaisesRegex(package.PackageError, key):
                    self.assemble()

    def test_input_hash_mutation(self):
        path = self.inputs / "windows/payload" / package.layout()["win"]
        path.write_bytes(path.read_bytes() + b"tampered")
        with self.assertRaisesRegex(package.PackageError, "SHA-256"):
            self.assemble()

    def test_rehashed_resource_must_match_source(self):
        payload = self.inputs / "windows/payload"
        (payload / package.layout()["resource"]).write_bytes(b"different resource")
        path = self.inputs / "windows/manifest.json"
        data = package.read_json(path)
        data["files"] = package.hashes(payload)
        package.write_json(path, data)
        with self.assertRaisesRegex(package.PackageError, "differs from clean source"):
            self.assemble()

    def test_extra_file_and_empty_directory(self):
        for path in (self.inputs / "extra", self.inputs / "macos/extra-dir"):
            with self.subTest(path=path):
                if path.suffix or path.name == "extra":
                    path.write_bytes(b"extra")
                else:
                    path.mkdir()
                with self.assertRaises(package.PackageError):
                    self.assemble()
                if path.is_dir():
                    path.rmdir()
                else:
                    path.unlink()

    def test_symlink_and_case_collision(self):
        (self.inputs / "link").symlink_to(self.inputs / "windows")
        with self.assertRaisesRegex(package.PackageError, "Symlink"):
            package.files_in(self.inputs)
        (self.inputs / "link").unlink()
        # Filesystem-independent portable path check covers Windows serialization.
        root = PureWindowsPath(r"C:\payload")
        self.assertEqual(package.portable_relative(root / r"get-icon.bundle\Contents\Info.plist", root),
                         package.layout()["plist"])

    def test_unsafe_paths(self):
        for value in ("../escape", "/absolute", r"C:\native\file", "a\\b", "a//b",
                      "a/./b", "a/../b", "NUL.txt", "a/b.", "a/b ", "a/\n"):
            with self.subTest(value=value), self.assertRaises(package.PackageError):
                package.safe_path(value)

    def test_pe_architecture(self):
        path = self.inputs / "windows/payload" / package.layout()["win"]
        for machine, magic in ((0x14C, 0x20B), (0x8664, 0x10B)):
            data = bytearray(path.read_bytes())
            struct.pack_into("<H", data, 68, machine)
            struct.pack_into("<H", data, 88, magic)
            path.write_bytes(data)
            with self.assertRaisesRegex(package.PackageError, "AMD64"):
                package.validate_pe(path)

    def test_pe_system_imports_accepted(self):
        path = self.root / "system.4DX"
        path.write_bytes(make_pe(
            ("KERNEL32.dll", "user32.DLL", "GDI32.dll", "ADVAPI32.dll", "SHELL32.dll", "ole32.dll",
             "OLEAUT32.dll", "SHLWAPI.dll", "WS2_32.dll", "api-ms-win-crt-runtime-l1-1-0.dll",
             "api-ms-win-core-synch-l1-2-0.dll"),
            delay=("ext-ms-win-ntuser-window-l1-1-0.dll", "bcrypt.dll")))
        self.assertEqual(len(package.validate_pe(path)), 13)

    def test_pe_rust_standard_library_imports_accepted(self):
        # Rust 1.78+ imports ProcessPrng from bcryptprimitives.dll (System32, Windows 10+).
        path = self.root / "rust.4DX"
        path.write_bytes(make_pe(("KERNEL32.dll", "ntdll.dll", "USERENV.dll", "WS2_32.dll",
                                  "dbghelp.dll", "bcryptprimitives.dll",
                                  "api-ms-win-core-synch-l1-2-0.dll")))
        self.assertEqual(len(package.validate_pe(path)), 7)

    def test_pe_rejects_runtime_and_third_party_imports(self):
        path = self.root / "bad.4DX"
        for name in ("VCRUNTIME140.dll", "vcruntime140_1.dll", "MSVCP140.dll", "msvcp140_atomic_wait.dll",
                     "CONCRT140.dll", "VCOMP140.DLL", "vccorlib140.dll", "MSVCR120.dll",
                     "ucrtbased.dll", "VCRUNTIME140D.dll"):
            for delay in (False, True):
                path.write_bytes(make_pe(("KERNEL32.dll",), (name,)) if delay
                                 else make_pe(("KERNEL32.dll", name)))
                with self.subTest(name=name, delay=delay), \
                        self.assertRaisesRegex(package.PackageError, "VC\\+\\+ runtime import forbidden"):
                    package.validate_pe(path)
        for name in ("cairo-2.dll", "gobject-2.0-0.dll", "poppler-glib.dll", "libcrypto-3-x64.dll",
                     "zlib1.dll", "kernel32.dll.evil.dll", "api-ms-win-crt-runtime.dll"):
            path.write_bytes(make_pe(("KERNEL32.dll", name)))
            with self.subTest(name=name), self.assertRaisesRegex(package.PackageError, "Non-system"):
                package.validate_pe(path)
        path.write_bytes(make_pe(("KERNEL32.dll",), ("cairo-2.dll",)))
        with self.assertRaisesRegex(package.PackageError, "Non-system Windows import: cairo-2.dll"):
            package.validate_pe(path)

    def test_pe_malformed_import_tables_fail_closed(self):
        path = self.root / "malformed.4DX"
        valid = make_pe()
        cases = {
            "no imports": (make_pe(()), "no imports"),
            "truncated": (valid[:300], "optional header|section table"),
            "unmapped import directory": (None, "Unmapped PE RVA"),
            "unterminated name": (valid.rstrip(b"\0"), "exceeds file"),
            "unterminated in section": (valid[:-1] + b"X", "Invalid PE import name"),
            "non-ascii name": (valid.replace(b"KERNEL32", b"KERN\xc9L32"), "Invalid PE import name"),
            "path in name": (make_pe(("..\\evil.dll",)), "Invalid PE import name"),
            "bad e_lfanew": (None, "PE header offset"),
            "sections": (None, "optional header"),
        }
        for label, (data, message) in cases.items():
            if label == "unmapped import directory":
                data = bytearray(valid)
                struct.pack_into("<I", data, 88 + 120, 0x9000)
            elif label == "bad e_lfanew":
                data = bytearray(valid)
                struct.pack_into("<I", data, 60, len(valid) + 4)
            elif label == "sections":
                data = bytearray(valid)
                struct.pack_into("<H", data, 70, 0)
            path.write_bytes(bytes(data))
            with self.subTest(case=label), self.assertRaisesRegex(package.PackageError, message):
                package.validate_pe(path)

    def test_non_system_import_rejected_at_stage_and_assembly(self):
        source = self.plugins / "get-icon/Contents/Windows64/get-icon.4DX"
        source.write_bytes(make_pe(("KERNEL32.dll", "cairo-2.dll")))
        with self.assertRaisesRegex(package.PackageError, "Non-system Windows import"):
            package.stage("windows", self.root / "other-inputs")
        staged = self.inputs / "windows/payload" / package.layout()["win"]
        staged.write_bytes(make_pe(("KERNEL32.dll", "VCRUNTIME140.dll")))
        manifest = self.inputs / "windows/manifest.json"
        data = package.read_json(manifest)
        data["files"] = package.hashes(self.inputs / "windows/payload")
        package.write_json(manifest, data)
        with self.assertRaisesRegex(package.PackageError, "VC\\+\\+ runtime"):
            self.assemble()

    def test_plist_identifier(self):
        path = self.inputs / "macos/payload" / package.layout()["plist"]
        data = plistlib.loads(path.read_bytes())
        data["CFBundleIdentifier"] = "wrong.identifier"
        path.write_bytes(plistlib.dumps(data))
        manifest = self.inputs / "macos/manifest.json"
        metadata = package.read_json(manifest)
        metadata["files"] = package.hashes(self.inputs / "macos/payload")
        package.write_json(manifest, metadata)
        with self.assertRaisesRegex(package.PackageError, "CFBundleIdentifier"):
            self.assemble()

    def test_final_mutation_and_extra(self):
        payload = self.signed_payload()
        (payload / "LICENSE").write_bytes(b"changed")
        with self.assertRaisesRegex(package.PackageError, "SHA-256"):
            package.verify(payload, payload / "PROVENANCE.json")

    def test_rehashed_license_still_source_bound(self):
        payload = self.signed_payload()
        (payload / "LICENSE").write_bytes(b"changed")
        path = payload / "PROVENANCE.json"
        data = package.read_json(path)
        data["files"] = package.hashes(payload, ("PROVENANCE.json",))
        package.write_json(path, data)
        with self.assertRaisesRegex(package.PackageError, "license mismatch"):
            package.verify(payload, path)

    def test_recomputed_final_inventory_cannot_accept_unchanged_input_drift(self):
        payload = self.signed_payload()
        final = payload / "PROVENANCE.json"
        original_inventory = final.read_bytes()
        paths = package.layout()
        for key, message in (("win", "Pre-sign input differs"), ("resource", "differs from clean source"),
                             ("constants", "differs from clean source"), ("plist", "Pre-sign input differs"),
                             ("LICENSE", "Source license mismatch"), ("SDK-LICENSE.md", "Source license mismatch")):
            name = paths.get(key, key)
            target = payload / name
            original = target.read_bytes()
            if key == "plist":
                changed = plistlib.loads(original)
                changed["UnrelatedRepackagingField"] = "changed"
                target.write_bytes(plistlib.dumps(changed))
            else:
                target.write_bytes(original + b"repackaged")
            data = package.read_json(final)
            data["files"] = package.hashes(payload, ("PROVENANCE.json",))
            package.write_json(final, data)
            with self.subTest(file=name), self.assertRaisesRegex(package.PackageError, message):
                package.verify(payload, final)
            target.write_bytes(original)
            final.write_bytes(original_inventory)

    def test_inventory_refuses_drift_before_writing_recomputed_inventory(self):
        payload = self.signed_payload()
        final = payload / "PROVENANCE.json"
        original_inventory = final.read_bytes()
        paths = package.layout()
        for key in ("win", "resource", "constants", "plist", "LICENSE", "SDK-LICENSE.md"):
            name = paths.get(key, key)
            target = payload / name
            original = target.read_bytes()
            if key == "plist":
                changed = plistlib.loads(original)
                changed["RepackagingField"] = True
                target.write_bytes(plistlib.dumps(changed))
            else:
                target.write_bytes(original + b"drift")
            final.unlink()
            with self.subTest(file=name), self.assertRaises(package.PackageError):
                package.inventory(payload, final, "AB12345678")
            self.assertFalse(final.exists())
            target.write_bytes(original)
            final.write_bytes(original_inventory)

    def test_recomputed_final_inventory_rechecks_native_and_plist_files(self):
        payload = self.signed_payload()
        final = payload / "PROVENANCE.json"
        paths = package.layout()
        self.native.reset_mock()
        package.verify(payload, final)
        if sys.platform == "darwin":
            self.native.assert_called_once_with(payload / paths["mac"])
        original_inventory = final.read_bytes()
        for key, message in (("win", "AMD64"), ("plist", "CFBundleIdentifier")):
            target = payload / paths[key]
            original = target.read_bytes()
            if key == "win":
                changed = bytearray(original)
                struct.pack_into("<H", changed, 68, 0x14C)
                target.write_bytes(changed)
            else:
                changed = plistlib.loads(original)
                changed["CFBundleIdentifier"] = "wrong.identifier"
                target.write_bytes(plistlib.dumps(changed))
            data = package.read_json(final)
            data["files"] = package.hashes(payload, ("PROVENANCE.json",))
            package.write_json(final, data)
            with self.subTest(file=key), self.assertRaisesRegex(package.PackageError, message):
                package.verify(payload, final)
            target.write_bytes(original)
            final.write_bytes(original_inventory)
        with patch.object(sys, "platform", "darwin"):
            self.native.side_effect = package.PackageError("Final Mach-O architecture/dependency check failed")
            with self.assertRaisesRegex(package.PackageError, "Final Mach-O"):
                package.verify(payload, final)
            final.unlink()
            with self.assertRaisesRegex(package.PackageError, "Final Mach-O"):
                package.inventory(payload, final, "AB12345678")

    def test_inventory_requires_signature_and_correct_output(self):
        payload = self.assemble()
        with self.assertRaisesRegex(package.PackageError, "Missing signed"):
            package.inventory(payload, payload / "PROVENANCE.json", "AB12345678")
        with self.assertRaisesRegex(package.PackageError, "must be"):
            package.inventory(payload, payload / "other.json")

    @unittest.skipIf(os.name == "nt", "Windows file systems have no POSIX executable bit")
    def test_inventory_requires_macos_executable_permission(self):
        payload = self.assemble()
        paths = package.layout()
        signature = payload / paths["signature"]
        signature.parent.mkdir()
        signature.write_bytes(b"signature")
        (payload / paths["mac"]).chmod(0o644)
        with self.assertRaisesRegex(package.PackageError, "executable permission"):
            package.inventory(payload, payload / "PROVENANCE.json", "AB12345678")

    def test_fresh_output(self):
        self.output.mkdir()
        with self.assertRaisesRegex(package.PackageError, "already exists"):
            self.assemble()

    def test_snapshot_gitlink_dirty_and_version(self):
        def git(args, cwd=None):
            if args[1:3] == ["rev-parse", "HEAD"]:
                return (BINDING["source_commit"] + "\n").encode()
            if args[1] == "ls-tree":
                return f'160000 commit {BINDING["sdk_commit"]}\t4D-Plugin-SDK\0'.encode()
            if "-C" in args:
                return (BINDING["sdk_commit"] + "\n").encode()
            if args[1] == "status":
                return b""
            if args[-1].endswith(":.github/plugin-pipeline.json"):
                return (self.root / ".github/plugin-pipeline.json").read_bytes()
            return b"1.2.3\n"
        with patch.object(package, "run", side_effect=git):
            self.assertEqual(self.real_snapshot(), BINDING)
            (self.root / "VERSION").write_bytes(b"1.2.4\n")
            with self.assertRaisesRegex(package.PackageError, "immutable"):
                self.real_snapshot()
        (self.root / "VERSION").write_bytes(b"1.2.3\n")
        for which, replacement, message in (("ls-tree", b"100644 blob a\t4D-Plugin-SDK\0", "gitlink"),
                                             ("status", b" M file\n", "dirty")):
            with patch.object(package, "run", side_effect=lambda a: replacement if a[1] == which else git(a)):
                with self.assertRaisesRegex(package.PackageError, message):
                    self.real_snapshot()

    def test_configured_sdk_binding_and_license_reads(self):
        sdk_dir = "vendor/custom-sdk"
        package.write_json(self.root / ".github/plugin-pipeline.json", {**CONFIG, "sdk_dir": sdk_dir})
        commands = []

        def git(args, cwd=None):
            commands.append(args)
            if args[1] == "ls-tree":
                return f'160000 commit {BINDING["sdk_commit"]}\t{sdk_dir}\0'.encode()
            if args[:3] == ["git", "-C", sdk_dir]:
                return (BINDING["sdk_commit"] + "\n").encode()
            if args[1] == "status":
                return b""
            if args[1] == "show":
                if args[-1].endswith(":.github/plugin-pipeline.json"):
                    return (self.root / ".github/plugin-pipeline.json").read_bytes()
                return b"1.2.3\n"
            return (BINDING["source_commit"] + "\n").encode()

        with patch.object(package, "run", side_effect=git):
            self.assertEqual(self.real_snapshot(), BINDING)
        self.assertIn(["git", "ls-tree", "-z", BINDING["source_commit"], "--", sdk_dir], commands)
        self.assertIn(["git", "-C", sdk_dir, "rev-parse", "HEAD"], commands)
        self.runner.reset_mock()
        payload = self.assemble()
        package.inventory(payload, payload / "PROVENANCE.json")
        package.verify(payload, payload / "PROVENANCE.json")
        sdk_reads = [call.args[0] for call in self.runner.call_args_list if "-C" in call.args[0]]
        self.assertEqual(len(sdk_reads), 3)
        self.assertTrue(all(args == ["git", "-C", sdk_dir, "show",
                                     f'{BINDING["sdk_commit"]}:LICENSE.md'] for args in sdk_reads))

    def test_snapshot_config_and_numeric_version_are_immutable(self):
        path = self.root / ".github/plugin-pipeline.json"
        committed_config = path.read_bytes()

        def git(args, cwd=None):
            if args[1] == "rev-parse":
                return (BINDING["source_commit"] + "\n").encode()
            if args[-1].endswith(":.github/plugin-pipeline.json"):
                return committed_config
            if args[1] == "ls-tree":
                return f'160000 commit {BINDING["sdk_commit"]}\t4D-Plugin-SDK\0'.encode()
            if "-C" in args:
                return (BINDING["sdk_commit"] + "\n").encode()
            if args[1] == "status":
                return b""
            return (self.root / "VERSION").read_bytes()

        with patch.object(package, "run", side_effect=git):
            for version in (b"1.2.3-rc.1\n", b"1.2.3+build\n", b"01.2.3\n", b" 1.2.3\n"):
                (self.root / "VERSION").write_bytes(version)
                with self.subTest(version=version), self.assertRaisesRegex(package.PackageError, "semantic version"):
                    self.real_snapshot()
            package.write_json(path, {**CONFIG, "release_branch": "other"})
            with self.assertRaisesRegex(package.PackageError, "config bytes differ"):
                self.real_snapshot()

    def test_native_system_dependency_rules(self):
        for imports, commands, architectures, valid in (
            ("binary:\n\t/usr/lib/libSystem.B.dylib (compatibility version 1)\n", "", "arm64 x86_64", True),
            ("binary:\n\t@rpath/libfoo.dylib (compatibility version 1)\n", "", "arm64 x86_64", False),
            ("binary:\n\t/usr/lib/libSystem.B.dylib (compatibility version 1)\n", "cmd LC_RPATH", "arm64 x86_64", False),
            ("binary:\n\t/usr/lib/libSystem.B.dylib (compatibility version 1)\n", "", "arm64", False)):
            with patch.object(sys, "platform", "darwin"), patch.object(package, "run", side_effect=lambda args:
                    (architectures if args[0] == "lipo" else imports if args[1] == "-L" else commands).encode()):
                if valid:
                    self.real_native(Path("fixture"))
                else:
                    with self.assertRaises(package.PackageError):
                        self.real_native(Path("fixture"))


STATIC = {
    "profile": "static", "windows": "vcpkg", "notices_dir": "THIRD-PARTY-NOTICES",
    "allowed_licenses": ["LGPL-2.1-or-later", "MIT", "Zlib"],
    "copyleft_acknowledged": ["LGPL-2.1-or-later"],
    "components": {
        "glib": {"license": "LGPL-2.1-or-later", "notice": "glib.txt", "platforms": ["windows"]},
        "zlib": {"license": "Zlib", "notice": "zlib.txt", "platforms": ["macos", "windows"]},
    },
}
VCPKG_JSON = {"name": "fixture", "dependencies": ["glib", "zlib"],
              "builtin-baseline": "c" * 40,
              "overrides": [{"name": "zlib", "version": "1.3.1"}]}


class StaticProfileTests(Fixture):
    """Static third-party profile: closure, notices, copyleft and pinned vcpkg inputs."""

    def setUp(self):
        super().setUp()
        self.settings = {**CONFIG, "dependencies": json.loads(json.dumps(STATIC))}
        self.write_config()
        notices = self.root / "THIRD-PARTY-NOTICES"
        notices.mkdir()
        (notices / "glib.txt").write_bytes(b"GLib LGPL-2.1-or-later notice\n")
        (notices / "zlib.txt").write_bytes(b"zlib license notice\n")
        self.write_vcpkg(VCPKG_JSON)
        self.installed = self.root / CONFIG["build_dir"] / "vcpkg_installed"
        self.port("glib", "2.86.0", "LGPL-2.1-or-later")
        self.port("zlib", "1.3.1", "Zlib")
        self.port("vcpkg-cmake", "2024-04-23", "MIT")
        self.port("pkgconf", "2.4.3", "ISC", triplet=package.VCPKG_HOST_TRIPLET)
        self.inputs = self.root / "static-inputs"
        self.stage_all()

    def write_config(self):
        package.write_json(self.root / ".github/plugin-pipeline.json", self.settings)

    def write_vcpkg(self, manifest):
        (self.root / "vcpkg.json").write_bytes((json.dumps(manifest, indent=2) + "\n").encode())

    def port(self, name, version, license, triplet=package.VCPKG_TRIPLET):
        info = self.installed / "vcpkg/info"
        info.mkdir(parents=True, exist_ok=True)
        (info / f"{name}_{version}_{triplet}.list").write_text(f"{triplet}/share/{name}/\n")
        share = self.installed / triplet / "share" / name
        share.mkdir(parents=True, exist_ok=True)
        package.write_json(share / "vcpkg.spdx.json", {"packages": [
            {"SPDXID": "SPDXRef-port", "name": name, "versionInfo": version,
             "licenseConcluded": license},
            {"SPDXID": "SPDXRef-binary", "name": name, "licenseConcluded": "NOASSERTION"}]})

    def stage_all(self, platforms=("macos", "windows")):
        if self.inputs.exists():
            shutil.rmtree(self.inputs)
        for platform in platforms:
            package.stage(platform, self.inputs)

    def assert_stage_fails(self, message, platform="windows"):
        with self.assertRaisesRegex(package.PackageError, message):
            self.stage_all((platform,))

    def test_static_roundtrip_records_closure_notices_and_pins(self):
        manifest = package.read_json(self.inputs / "windows/manifest.json")
        self.assertEqual(manifest["dependencies"], {"triplet": "x64-windows-static-release", "ports": {
            "glib": {"license": "LGPL-2.1-or-later", "version": "2.86.0"},
            "zlib": {"license": "Zlib", "version": "1.3.1"}}})
        self.assertNotIn("dependencies", package.read_json(self.inputs / "macos/manifest.json"))
        payload = self.signed_payload()
        package.verify(payload, payload / "PROVENANCE.json")
        self.assertEqual((payload / "THIRD-PARTY-NOTICES/glib.txt").read_bytes(),
                         b"GLib LGPL-2.1-or-later notice\n")
        record = package.read_json(payload / "THIRD-PARTY.json")
        self.assertEqual(record["vcpkg"]["baseline"], "c" * 40)
        self.assertEqual(record["vcpkg"]["overrides"], [{"name": "zlib", "version": "1.3.1"}])
        self.assertEqual(record["vcpkg"]["triplet"], "x64-windows-static-release")
        self.assertEqual(record["copyleft_acknowledged"], ["LGPL-2.1-or-later"])
        self.assertEqual(record["components"]["zlib"]["notice"], "THIRD-PARTY-NOTICES/zlib.txt")
        self.assertIn(BINDING["source_commit"], record["corresponding_source"])
        data = package.read_json(payload / "PROVENANCE.json")
        self.assertIn("THIRD-PARTY.json", data["files"])

    def test_windows_closure_must_equal_declared_components(self):
        self.port("brotli", "1.2.1", "MIT")
        self.assert_stage_fails("Undeclared vcpkg port in Windows closure: brotli")
        shutil.rmtree(self.installed)
        self.port("glib", "2.86.0", "LGPL-2.1-or-later")
        self.assert_stage_fails(r"missing from vcpkg closure: \['zlib'\]")
        shutil.rmtree(self.installed)
        self.assert_stage_fails("Missing vcpkg install metadata")

    def test_windows_closure_license_must_match(self):
        self.port("zlib", "1.3.1", "GPL-2.0-only")
        self.assert_stage_fails("vcpkg license for zlib is GPL-2.0-only; declared Zlib")
        self.port("zlib", "1.3.1", "NOASSERTION")
        self.stage_all(("windows",))
        spdx = self.installed / package.VCPKG_TRIPLET / "share/zlib/vcpkg.spdx.json"
        package.write_json(spdx, {"packages": []})
        self.assert_stage_fails("Missing vcpkg SPDX port record: zlib")

    def test_macos_only_component_not_required_in_windows_closure(self):
        self.settings["dependencies"]["components"]["zlib"]["platforms"] = ["macos"]
        self.write_config()
        self.assert_stage_fails("Undeclared vcpkg port in Windows closure: zlib")
        shutil.rmtree(self.installed / "vcpkg/info")
        self.port("glib", "2.86.0", "LGPL-2.1-or-later")
        self.stage_all()

    def test_notices_are_exact_and_non_empty(self):
        notices = self.root / "THIRD-PARTY-NOTICES"
        (notices / "zlib.txt").unlink()
        for platform in ("macos", "windows"):
            self.assert_stage_fails(r"missing=\['zlib.txt'\]", platform)
        (notices / "zlib.txt").write_bytes(b"\n")
        self.assert_stage_fails("Empty third-party notice: zlib.txt", "macos")
        (notices / "zlib.txt").write_bytes(b"zlib license notice\n")
        (notices / "stale.txt").write_bytes(b"stale\n")
        self.assert_stage_fails(r"additional=\['stale.txt'\]", "macos")

    def test_pinned_vcpkg_manifest_required(self):
        bad = [
            ({k: v for k, v in VCPKG_JSON.items() if k != "builtin-baseline"}, "builtin-baseline"),
            ({**VCPKG_JSON, "builtin-baseline": "main"}, "builtin-baseline"),
            ({**VCPKG_JSON, "vcpkg-configuration": {"overlay-ports": ["ports"]}}, "unsupported fields"),
            ({**VCPKG_JSON, "overrides": [{"name": "zlib", "version>=": "1.3"}]}, "exact versions"),
            ({**VCPKG_JSON, "overrides": [{"name": "zlib", "version": "1"}] * 2}, "Duplicate"),
        ]
        for manifest, message in bad:
            with self.subTest(message=message):
                self.write_vcpkg(manifest)
                self.assert_stage_fails(message)
                with self.assertRaisesRegex(package.PackageError, message):
                    package.vcpkg_baseline()
        self.write_vcpkg(VCPKG_JSON)
        (self.root / "vcpkg.json").write_bytes((self.root / "vcpkg.json").read_bytes().replace(b"\n", b"\r\n"))
        self.assert_stage_fails("LF line endings")
        self.write_vcpkg(VCPKG_JSON)
        (self.root / "vcpkg-configuration.json").write_text("{}\n")
        self.assert_stage_fails("vcpkg-configuration.json is forbidden")
        with self.assertRaisesRegex(package.PackageError, "forbidden"):
            package.vcpkg_baseline()

    def test_vcpkg_baseline_command(self):
        with patch("builtins.print") as printed:
            package.vcpkg_baseline()
        printed.assert_called_once_with("c" * 40)
        self.settings["dependencies"]["windows"] = "none"
        self.write_config()
        with self.assertRaisesRegex(package.PackageError, "does not enable"):
            package.vcpkg_baseline()

    def test_windows_none_static_profile_has_no_vcpkg_inputs(self):
        self.settings["dependencies"]["windows"] = "none"
        self.write_config()
        shutil.rmtree(self.installed)
        (self.root / "vcpkg.json").unlink()
        self.stage_all()
        self.assertNotIn("dependencies", package.read_json(self.inputs / "windows/manifest.json"))
        payload = self.assemble()
        package.inventory(payload, payload / "PROVENANCE.json")
        package.verify(payload, payload / "PROVENANCE.json")
        self.assertIsNone(package.read_json(payload / "THIRD-PARTY.json")["vcpkg"])

    def test_static_payload_tampering_rejected(self):
        payload = self.assemble()
        package.inventory(payload, payload / "PROVENANCE.json")
        for name, message in (("THIRD-PARTY.json", "THIRD-PARTY.json differs"),
                              ("THIRD-PARTY-NOTICES/glib.txt", "notice mismatch")):
            with self.subTest(name=name):
                path = payload / name
                original = path.read_bytes()
                path.write_bytes(original + b" ")
                with self.assertRaisesRegex(package.PackageError, message):
                    package.validate_payload_content(payload, package.build_provenance(payload))
                path.write_bytes(original)
        (payload / "THIRD-PARTY-NOTICES/glib.txt").unlink()
        with self.assertRaisesRegex(package.PackageError, "layout mismatch"):
            package.verify(payload, payload / "PROVENANCE.json")

    def test_input_closure_tampering_rejected(self):
        path = self.inputs / "windows/manifest.json"
        manifest = package.read_json(path)
        manifest["dependencies"]["ports"].pop("zlib")
        package.write_json(path, manifest)
        with self.assertRaisesRegex(package.PackageError, "closure differs"):
            self.assemble()
        manifest.pop("dependencies")
        package.write_json(path, manifest)
        with self.assertRaisesRegex(package.PackageError, "Unexpected input manifest fields"):
            self.assemble()

    def test_dependency_profile_config_rules(self):
        def mutate(change):
            dependencies = json.loads(json.dumps(STATIC))
            change(dependencies)
            return dependencies
        bad = {
            "empty object": {},
            "non-empty list": ["openssl"],
            "unknown field": mutate(lambda d: d.update(registry="x")),
            "dynamic profile": mutate(lambda d: d.update(profile="dynamic")),
            "windows mode": mutate(lambda d: d.update(windows="conan")),
            "agpl": mutate(lambda d: d["allowed_licenses"].append("AGPL-3.0-only")),
            "unsorted": mutate(lambda d: d["allowed_licenses"].reverse()),
            "unacknowledged": mutate(lambda d: d.update(copyleft_acknowledged=[])),
            "extra acknowledgement": mutate(lambda d: d["copyleft_acknowledged"].append("GPL-3.0-only")),
            "disallowed": mutate(lambda d: d["components"]["zlib"].update(license="Apache-2.0")),
            "expression": mutate(lambda d: d["components"]["zlib"].update(license="Zlib OR")),
            "noassertion": mutate(lambda d: d["components"]["zlib"].update(license="NOASSERTION")),
            "port name": mutate(lambda d: d["components"].update(Zlib=d["components"].pop("zlib"))),
            "helper port": mutate(lambda d: d["components"].update({"vcpkg-cmake": d["components"].pop("zlib")})),
            "notice path": mutate(lambda d: d["components"]["zlib"].update(notice="../zlib.txt")),
            "platform": mutate(lambda d: d["components"]["zlib"].update(platforms=["linux"])),
            "notices overlap": mutate(lambda d: d.update(notices_dir="get-icon/build/notices")),
            "notices dir": mutate(lambda d: d.update(notices_dir="../notices")),
            "no windows component": mutate(lambda d: [c.update(platforms=["macos"])
                                                      for c in d["components"].values()]),
        }
        for label, dependencies in bad.items():
            with self.subTest(label=label):
                self.settings["dependencies"] = dependencies
                self.write_config()
                with self.assertRaises(package.PackageError):
                    package.config()
        self.settings["dependencies"] = mutate(lambda d: d["components"]["glib"].update(
            license="(LGPL-2.1-or-later OR MIT) AND Zlib WITH Autoconf-exception-2.0"))
        self.write_config()
        self.assertEqual(package.config()["dependencies"]["components"]["glib"]["license"],
                         "(LGPL-2.1-or-later OR MIT) AND Zlib WITH Autoconf-exception-2.0")


class DistributionTests(Fixture):
    def setUp(self):
        super().setUp()
        import release_checks
        self.payload = self.signed_payload(windows=True)
        self.distribution = self.root / "distribution"
        self.distribution.mkdir()
        self.zip = self.distribution / "get-icon-1.2.3.zip"
        with zipfile.ZipFile(self.zip, "w") as zipped:
            for name, path in package.files_in(self.payload).items():
                zipped.write(path, name)
        (self.distribution / "get-icon-1.2.3.dmg").write_bytes(b"fake DMG")
        shutil.copyfile(self.payload / "PROVENANCE.json", self.distribution / "PROVENANCE.json")
        for format in ("zip", "dmg"):
            package.write_json(self.distribution / f"{format}-notarization.json", {"id": "request", "status": "Accepted"})
        release_checks.checksums(self.distribution)
        self.extract = self.root / "extracted"
        self.stack.enter_context(patch.object(sys, "platform", "darwin"))
        self.tools = self.stack.enter_context(patch.object(verify_distribution, "native", return_value=DETAILS))

    def test_roundtrip_all_native_gates(self):
        result = verify_distribution.verify_distribution(self.distribution, self.extract)
        self.assertTrue(result["distribution_verified"])
        self.assertEqual(result["bundle"], str(self.extract.absolute() / "get-icon.bundle"))
        commands = [call.args[0] for call in self.tools.call_args_list]
        self.assertTrue(any(args[:3] == ["xcrun", "stapler", "validate"] for args in commands))
        self.assertTrue(any(args[0] == "spctl" for args in commands))
        self.assertEqual(sum(args[:3] == ["codesign", "--verify", "--strict"] for args in commands), 3)

    def test_windows_distribution_preserves_bound_binary(self):
        import verify_windows_distribution
        path = verify_windows_distribution.verify_windows_distribution(self.distribution, self.extract)
        self.assertEqual(path.read_bytes(), (self.payload / package.layout()["win"]).read_bytes())

    def test_checksum_mutation_prevents_extraction(self):
        self.zip.write_bytes(self.zip.read_bytes() + b"changed")
        with self.assertRaisesRegex(package.PackageError, "SHA-256"):
            verify_distribution.verify_distribution(self.distribution, self.extract)
        self.assertFalse(self.extract.exists())

    def test_checksum_duplicate_or_missing(self):
        sums = self.distribution / "SHA256SUMS"
        sums.write_bytes(sums.read_bytes() + sums.read_bytes().splitlines(keepends=True)[0])
        with self.assertRaisesRegex(package.PackageError, "Duplicate"):
            verify_distribution.verify_distribution(self.distribution, self.extract)

    def test_not_accepted(self):
        import release_checks
        package.write_json(self.distribution / "dmg-notarization.json", {"id": "request", "status": "Invalid"})
        release_checks.checksums(self.distribution)
        with self.assertRaisesRegex(package.PackageError, "Accepted"):
            verify_distribution.verify_distribution(self.distribution, self.extract)

    def test_native_failure_is_fatal(self):
        import subprocess
        self.tools.side_effect = subprocess.CalledProcessError(1, "codesign")
        with self.assertRaises(subprocess.CalledProcessError):
            verify_distribution.verify_distribution(self.distribution, self.extract)

    def test_zip_traversal_rejected_before_extraction(self):
        with zipfile.ZipFile(self.zip, "a") as zipped:
            zipped.writestr("../escape", b"no")
        with self.assertRaises(package.PackageError):
            verify_distribution.extract_zip(self.zip, self.extract, package.hashes(self.payload, ("PROVENANCE.json",)))
        self.assertFalse(self.extract.exists())

    def test_zip_symlink_rejected(self):
        with zipfile.ZipFile(self.zip, "a") as zipped:
            entry = zipfile.ZipInfo("link")
            entry.external_attr = (0o120777 << 16)
            zipped.writestr(entry, b"../escape")
        with self.assertRaisesRegex(package.PackageError, "Non-regular"):
            verify_distribution.extract_zip(self.zip, self.extract, package.hashes(self.payload, ("PROVENANCE.json",)))

    def test_existing_output_rejected(self):
        self.extract.mkdir()
        with self.assertRaisesRegex(package.PackageError, "already exists"):
            verify_distribution.verify_distribution(self.distribution, self.extract)

    def rewrite_archive(self, omit=None, tamper=None):
        with zipfile.ZipFile(self.zip, "w") as zipped:
            for name, path in package.files_in(self.payload).items():
                if name != omit:
                    zipped.writestr(name, b"tampered" if name == tamper else path.read_bytes())
        import release_checks
        release_checks.checksums(self.distribution)

    def test_missing_signed_file_rejected(self):
        self.rewrite_archive(omit=package.layout()["signature"])
        with self.assertRaisesRegex(package.PackageError, "ZIP layout mismatch"):
            verify_distribution.verify_distribution(self.distribution, self.extract)
        self.assertFalse(self.extract.exists())
        self.tools.assert_not_called()

    def test_rechecksummed_archive_tampering_rejected(self):
        self.rewrite_archive(tamper=package.layout()["mac"])
        with self.assertRaisesRegex(package.PackageError, "SHA-256 mismatch"):
            verify_distribution.verify_distribution(self.distribution, self.extract)
        self.tools.assert_not_called()

    def test_archived_inventory_must_match_external_inventory(self):
        import release_checks
        path = self.distribution / "PROVENANCE.json"
        data = package.read_json(path)
        data["expected_team"] = "CD12345678"
        package.write_json(path, data)
        release_checks.checksums(self.distribution)
        with self.assertRaisesRegex(package.PackageError, "Archived inventory differs"):
            verify_distribution.verify_distribution(self.distribution, self.extract)
        self.tools.assert_not_called()

    def test_zip_appledouble_metadata_is_not_silently_extracted(self):
        with zipfile.ZipFile(self.zip, "a") as zipped:
            zipped.writestr("__MACOSX/._get-icon.bundle", b"resource fork")
        with self.assertRaisesRegex(package.PackageError, "ZIP layout mismatch"):
            verify_distribution.extract_zip(self.zip, self.extract, package.hashes(self.payload, ("PROVENANCE.json",)))
        self.assertFalse(self.extract.exists())

    def test_distribution_native_signature_notary_and_gatekeeper_failures(self):
        import subprocess
        for failure in ("team", "runtime", "stapler", "spctl"):
            def native(args):
                if failure == "stapler" and args[0] == "xcrun":
                    raise subprocess.CalledProcessError(1, args)
                if failure == "spctl" and args[0] == "spctl":
                    raise subprocess.CalledProcessError(1, args)
                if failure == "team":
                    return DETAILS.replace("AB12345678", "CD12345678")
                if failure == "runtime":
                    return DETAILS.replace("flags=0x10000(runtime)", "flags=0x0(none)")
                return DETAILS
            self.tools.side_effect = native
            with self.subTest(failure=failure), self.assertRaises((package.PackageError, subprocess.CalledProcessError)):
                verify_distribution.verify_distribution(self.distribution, self.extract)
            if self.extract.exists():
                shutil.rmtree(self.extract)


if __name__ == "__main__":
    unittest.main()
