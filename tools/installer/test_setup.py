#!/usr/bin/env python3
"""Unit tests for the installer's helpers (no game files, no network): python3 test_setup.py"""
import hashlib
import io
import json
import os
import ssl
import struct
import sys
import tempfile
import unittest
from argparse import Namespace
from pathlib import Path
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import setup  # noqa: E402

KEY_HEX = "0011223344556677" "8899aabbccddeeff"  # made-up test value


class Cinematic(unittest.TestCase):
    def test_invalid_selection_keeps_settings_and_clear_restores_wii_u(self):
        with tempfile.TemporaryDirectory(prefix="Player QA ") as tmp:
            folder = Path(tmp)
            settings = folder / "user" / "settings.ini"
            settings.parent.mkdir()
            original = "# Settings\npromptStyle=PlayStation\nattractVideo=old.mkv\n"
            settings.write_text(original, encoding="utf-8")
            iso = folder / "GameCube disc.iso"
            iso.write_bytes(b"invalid")
            with self.assertRaisesRegex(setup.SetupError, "supported USA Twilight Princess"):
                setup.save_cinematic(settings, str(iso), "")
            self.assertEqual(settings.read_text(encoding="utf-8"), original)

            header = bytearray(0x440)
            header[:6] = b"GZ2E01"
            struct.pack_into(">I", header, 0x1c, 0xc2339f3d)
            iso.write_bytes(header)
            with mock.patch.object(setup.shutil, "which", return_value=None):
                with self.assertRaisesRegex(setup.SetupError, "FFmpeg was not found"):
                    setup.save_cinematic(settings, str(iso), "")
            self.assertEqual(settings.read_text(encoding="utf-8"), original)

            decoder = folder / "tools with spaces" / "ffmpeg.exe"
            decoder.parent.mkdir()
            decoder.touch()
            setup.save_cinematic(settings, str(iso), str(decoder))
            self.assertEqual(setup.read_cinematic_settings(settings), [
                "# Settings", "promptStyle=PlayStation", f"attractIso={iso}", f"attractFfmpeg={decoder}"])

            setup.save_cinematic(settings, "", "")
            self.assertEqual(setup.read_cinematic_settings(settings), ["# Settings", "promptStyle=PlayStation"])


class Keys(unittest.TestCase):
    def test_raw_and_hex(self):
        raw = bytes(range(16))
        self.assertEqual(setup.parse_key(raw), raw)
        self.assertEqual(setup.parse_key(KEY_HEX), bytes.fromhex(KEY_HEX))
        self.assertEqual(setup.parse_key(KEY_HEX.upper() + "\r\n"), bytes.fromhex(KEY_HEX))
        self.assertEqual(setup.parse_key("0x" + KEY_HEX), bytes.fromhex(KEY_HEX))
        self.assertEqual(setup.parse_key(" ".join(KEY_HEX[i:i + 8] for i in range(0, 32, 8))), bytes.fromhex(KEY_HEX))
        self.assertEqual(setup.parse_key(KEY_HEX.encode()), bytes.fromhex(KEY_HEX))

    def test_malformed(self):
        for bad in ("", "1234", KEY_HEX[:-1], KEY_HEX + "0", "zz" * 16, b"\xff" * 15, b"\xff" * 17):
            self.assertIsNone(setup.parse_key(bad), bad)

    def test_key_file(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "k.key")
            with open(p, "wb") as f:
                f.write(bytes(range(16)))
            self.assertEqual(setup.read_key_file(p), bytes(range(16)))
            with open(p, "w") as f:
                f.write(KEY_HEX + "\n")
            self.assertEqual(setup.read_key_file(p), bytes.fromhex(KEY_HEX))
            with open(p, "wb") as f:
                f.write(b"x" * 5000)
            self.assertIsNone(setup.read_key_file(p))
            self.assertIsNone(setup.read_key_file(os.path.join(d, "missing")))

    def test_stdin_blob(self):
        k = setup.Keys()
        k.disc, k.common = bytes(16), bytes.fromhex(KEY_HEX)
        self.assertEqual(k.stdin_blob(), ("disc %s\ncommon %s\n" % ("00" * 16, KEY_HEX)).encode())


class Paths(unittest.TestCase):
    def test_clean_path(self):
        self.assertEqual(setup.clean_path('"/tmp/a b/c.wux"'), os.path.abspath("/tmp/a b/c.wux"))
        self.assertEqual(setup.clean_path("'/tmp/x'"), os.path.abspath("/tmp/x"))
        self.assertEqual(setup.clean_path("  "), "")
        if not setup.IS_WIN:
            self.assertEqual(setup.clean_path("/tmp/My\\ Game.wux "), "/tmp/My Game.wux")

    def test_game_folder(self):
        with tempfile.TemporaryDirectory() as d:
            self.assertFalse(setup.valid_game_folder(d))
            os.makedirs(os.path.join(d, "code"))
            os.makedirs(os.path.join(d, "content"))
            os.makedirs(os.path.join(d, "meta"))
            open(os.path.join(d, "code", "Zelda.rpx"), "wb").close()
            with open(os.path.join(d, "meta", "meta.xml"), "w") as f:
                f.write('<menu><title_id type="hexBinary" length="8">000500001019E500</title_id></menu>')
            self.assertTrue(setup.valid_game_folder(d))
            self.assertEqual(setup.game_folder_title(d), "000500001019e500")


class InstallLocation(unittest.TestCase):
    def test_refuses_occupied_or_current_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            current = Path(tmp) / "current"
            chosen = Path(tmp) / "new"
            current.mkdir()
            chosen.mkdir()
            self.assertEqual(setup.check_install_location(str(chosen), str(current)), os.path.realpath(chosen))
            with self.assertRaisesRegex(setup.SetupError, "current installation"):
                setup.check_install_location(str(current), str(current))
            (chosen / "existing.txt").touch()
            with self.assertRaisesRegex(setup.SetupError, "already contains files"):
                setup.check_install_location(str(chosen), str(current))

    def test_failed_install_keeps_previous_location_and_can_retry(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            original = root / "original"
            destination = root / "new installation"
            destination.mkdir()
            manifest = {"version": "test", "platform": "windows-x86_64", "exe": "test.exe", "toolchain": "test"}
            log = setup.Log()
            try:
                with mock.patch.multiple(setup, LOG=log, PKG=tmp, PORTABLE=True, IS_WIN=True, GUI=None), \
                        mock.patch.object(setup, "load_manifest", return_value=manifest), \
                        mock.patch.object(setup, "cemu_save", return_value=""):
                    setup.remember_location(str(original))
                    pointer = Path(setup.location_file())
                    before = pointer.read_bytes()
                    path = os.path.realpath(destination)
                    request = {"cmd": "install", "source": "folder", "path": "fixture", "data_dir": path}
                    requests = [{"cmd": "location", "path": path}, request, request]

                    def fake_install(ctx, *_):
                        self.assertEqual(ctx.data_dir, path)
                        self.assertEqual(pointer.read_bytes(), before)
                        if not (destination / "attempt").exists():
                            (destination / "attempt").touch()
                            raise setup.SetupError("synthetic failure")
                        return {"exe": ctx.exe}

                    stdin = io.StringIO("".join(json.dumps(req) + "\n" for req in requests))
                    stdout = io.StringIO()
                    with mock.patch("sys.stdin", stdin), mock.patch("sys.stdout", stdout), \
                            mock.patch.object(setup, "install", side_effect=fake_install):
                        self.assertEqual(setup.gui_main(Namespace(data_dir=None, app_dir=None)), 0)
                    replies = [ev for ev in map(json.loads, stdout.getvalue().splitlines()) if ev["event"] == "reply"]
                    self.assertEqual([r["ok"] for r in replies], [True, False, True])
                    self.assertEqual(replies[1]["message"], "synthetic failure")
                    self.assertEqual(os.path.normcase(setup.default_data_dir()), os.path.normcase(path))
            finally:
                if log.f:
                    log.f.close()


class PreviousInstallation(unittest.TestCase):
    """Updating with a newly extracted release: the earlier installation's saves are found, copied and never changed."""

    def make(self, root, release=True, version="v0.1.0-windows-setup.1"):
        data = root / "old release" / "data" if release else root / "Games" / "Zelda"
        for d in ("bin", "save/user", "save/common", "user/states", "user/shadercache", "game/code", "game/content", "game/meta"):
            (data / d).mkdir(parents=True)
        if release:
            (root / "old release" / "sdk").mkdir()
            (root / "old release" / "sdk" / "manifest.json").write_text("{}")
        (data / "save/user/ZTP00.dat").write_bytes(b"\x5a" * 3584)
        (data / "save/user/COMMON.dat").write_bytes(b"\x11" * 512)
        (data / "user/settings.ini").write_text("resScale=2\n")
        (data / "user/controls.json").write_text("{}")
        (data / "user/states/slot1.bin").write_bytes(b"state")
        (data / "game/code/Zelda.rpx").write_bytes(b"synthetic")
        (data / "game/content/a.bin").write_bytes(b"a")
        (data / "game/meta/meta.xml").write_text('<menu><title_id type="hexBinary" length="8">000500001019E500</title_id></menu>')
        (data / "bin/test.exe").write_bytes(b"old build")
        (data / "install.json").write_text(json.dumps({"version": version, "exe": "bin/test.exe", "game_dir": "game"}))
        return data

    @staticmethod
    def contents(top):
        return {str(p.relative_to(top)): p.read_bytes() for p in Path(top).rglob("*") if p.is_file()}

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(os.path.realpath(self.tmp.name))
        patch = mock.patch.object(setup, "PORTABLE", True)
        patch.start()
        self.addCleanup(patch.stop)

    def test_found_from_either_folder(self):
        data = self.make(self.root)
        for chosen in (data, data.parent, self.root):
            found = setup.find_previous(str(chosen), str(self.root / "new" / "data"))
            self.assertEqual(os.path.normcase(found["data_dir"]), os.path.normcase(str(data)))
            self.assertTrue(found["inside"])
            self.assertEqual(found["version"], "v0.1.0-windows-setup.1")

    def test_found_through_the_release_that_remembers_it(self):
        data = self.make(self.root, release=False)
        release = self.root / "old release"
        release.mkdir()
        (release / "setup-location.json").write_text(json.dumps({"data_dir": str(data)}))
        found = setup.find_previous(str(release), str(self.root / "new" / "data"))
        self.assertEqual(os.path.normcase(found["data_dir"]), os.path.normcase(str(data)))
        self.assertFalse(found["inside"])

    def test_refuses_what_is_not_one(self):
        with self.assertRaisesRegex(setup.SetupError, "No earlier installation"):
            setup.find_previous(str(self.root), str(self.root / "new"))
        data = self.make(self.root)
        with self.assertRaisesRegex(setup.SetupError, "No earlier installation"):
            setup.find_previous(str(data), str(data))  # this release's own
        self.make(self.root, release=False)
        os.remove(data / "game/code/Zelda.rpx")
        with self.assertRaisesRegex(setup.SetupError, "game files are not in"):
            setup.find_previous(str(data), str(self.root / "new"))

    def test_copy_leaves_the_earlier_one_alone(self):
        data, new = self.make(self.root), self.root / "new" / "data"
        (new / "user").mkdir(parents=True)
        before = self.contents(data)
        setup.copy_personal(str(data), str(new))
        self.assertEqual(self.contents(data), before)
        self.assertEqual(self.contents(new / "save"), self.contents(data / "save"))
        self.assertEqual(sorted(self.contents(new / "user")), ["controls.json", "settings.ini"])  # no states, no caches
        setup.copy_personal(str(data), str(new))  # a second attempt after a build that failed
        (new / "save/user/ZTP00.dat").write_bytes(b"\x77" * 3584)  # played since
        with self.assertRaisesRegex(setup.SetupError, "left as they are"):
            setup.copy_personal(str(data), str(new))
        self.assertEqual((new / "save/user/ZTP00.dat").read_bytes(), b"\x77" * 3584)

    def test_backup_before_an_update(self):
        data = self.make(self.root)
        one, two = Path(setup.backup_saves(str(data), "v0.1.0")), Path(setup.backup_saves(str(data), "v0.1.0"))
        self.assertNotEqual(one, two)
        for kept in (one, two):
            self.assertEqual(self.contents(kept / "user"), self.contents(data / "save/user"))
            self.assertEqual((kept / "settings.ini").read_text(), "resScale=2\n")
            self.assertTrue((kept / "controls.json").is_file())
        self.assertIsNone(setup.backup_saves(str(self.root / "nothing"), "v1"))

    def test_protocol_copies_or_adopts(self):
        manifest = {"version": "v1.0.0", "platform": "windows-x86_64", "exe": "test.exe", "toolchain": "test"}
        for release in (True, False):
            with self.subTest(inside_release=release):
                root = self.root / str(release)
                data, pkg = self.make(root, release), root / "new release"
                pkg.mkdir()
                log, seen = setup.Log(), []

                def fake_install(ctx, source, *_):
                    seen.append((os.path.normcase(ctx.data_dir), source[0], Path(setup.location_file()).exists()))
                    return {"exe": ctx.exe}

                requests = [{"cmd": "previous", "path": str(data)}, {"cmd": "install", "source": "previous" if release else "installed"}]
                stdout = io.StringIO()
                try:
                    with mock.patch.multiple(setup, LOG=log, PKG=str(pkg), IS_WIN=True, GUI=None), \
                            mock.patch.object(setup, "load_manifest", return_value=manifest), \
                            mock.patch.object(setup, "cemu_save", return_value=""), \
                            mock.patch("sys.stdin", io.StringIO("".join(json.dumps(r) + "\n" for r in requests))), \
                            mock.patch("sys.stdout", stdout), mock.patch.object(setup, "install", side_effect=fake_install):
                        setup.gui_main(Namespace(data_dir=None, app_dir=None))
                        remembered = os.path.normcase(setup.default_data_dir())
                finally:
                    if log.f:
                        log.f.close()
                events = [json.loads(line) for line in stdout.getvalue().splitlines()]
                replies = [e for e in events if e["event"] == "reply"]
                self.assertEqual([r["ok"] for r in replies], [True, True], replies)
                self.assertEqual(replies[0]["copy"], release)
                target = os.path.normcase(str(pkg / "data" if release else data))
                self.assertEqual(seen, [(target, "previous" if release else "installed", False)])
                self.assertEqual(remembered, target)  # only once the build worked
                if not release:
                    hello = [e for e in events if e["event"] == "hello"][-1]
                    self.assertEqual(hello["installed"]["version"], "v0.1.0-windows-setup.1")


class Titles(unittest.TestCase):
    def test_usa_ok(self):
        setup.check_title("000500001019e500")

    def test_other_titles(self):
        with self.assertRaisesRegex(setup.SetupError, "not Twilight Princess HD"):
            setup.check_title("0005000010143500")  # The Wind Waker HD
        with self.assertRaisesRegex(setup.SetupError, "not Twilight Princess HD"):
            setup.check_title("000500001010ec00")


def _title(tid, version, files=10, size=1000):
    return {"id": tid, "version": version, "folder": "%s_v%d" % (tid, version), "files": files, "bytes": size}


class ArchiveTitles(unittest.TestCase):
    """Which title of a Cemu archive (.wua) is used (info as wwhd-extract --title 000500001019e500 info prints it)."""

    BASE, UPDATE = _title("000500001019e500", 81), _title("0005000e1019e500", 16)

    def info(self, titles, selected=None):
        i = {"format": "wua", "titles": titles}
        if selected:
            i.update(selected=selected["folder"], title_id=selected["id"], version=str(selected["version"]),
                     files=str(selected["files"]), bytes=str(selected["bytes"]))
        return i

    def test_base_only(self):
        self.assertEqual(setup.archive_choice(self.info([self.BASE], self.BASE)), ("000500001019e500_v81", []))

    def test_update_not_used(self):
        folder, notes = setup.archive_choice(self.info([self.UPDATE, self.BASE, _title("0005000c1019e500", 3)], self.BASE))
        self.assertEqual(folder, "000500001019e500_v81")
        self.assertEqual(len(notes), 2)
        self.assertIn("the update for Twilight Princess HD (USA), version 16", notes[0])
        self.assertIn("version 81", notes[0])
        self.assertIn("downloadable content", notes[1])

    def test_update_without_game(self):
        with self.assertRaisesRegex(setup.SetupError, "only the update"):
            setup.archive_choice(self.info([self.UPDATE]))

    def test_other_game(self):
        with self.assertRaisesRegex(setup.SetupError, "does not contain Twilight Princess HD.*title 00050000-10143500"):
            setup.archive_choice(self.info([_title("0005000010143500", 0), _title("0005000e10143500", 16)]))
        with self.assertRaisesRegex(setup.SetupError, "does not contain Twilight Princess HD.*title 00050000-1010EC00"):
            setup.archive_choice(self.info([_title("000500001010ec00", 0)]))
        with self.assertRaisesRegex(setup.SetupError, "no Wii U titles"):
            setup.archive_choice(self.info([]))

    def test_other_version(self):
        v2 = _title("000500001019e500", 2)
        with self.assertRaisesRegex(setup.SetupError, "version 2.*built for version 81"):
            setup.archive_choice(self.info([v2], v2))

    def test_title_desc(self):
        self.assertEqual(setup.title_desc("000500001019e500", 81), "Twilight Princess HD (USA), version 81")
        self.assertEqual(setup.title_desc("0005000E1019E500"), "the update for Twilight Princess HD (USA)")

    def test_plan(self):
        self.assertEqual(setup.plan_steps("archive"), ["archive", "compiler", "extract", "translate", "compile", "app"])
        self.assertEqual(setup.EXTRACT_ERRORS[10], "wrong_title")


class GameVersion(unittest.TestCase):
    """code/Zelda.rpx must be the file the port is built for (USA v81); synthetic files, made-up bytes."""

    def make(self, d, rpx=b"made-up rpx", app_tid="000500001019E500", app_ver="0051"):
        os.makedirs(os.path.join(d, "code"), exist_ok=True)
        with open(os.path.join(d, "code", "Zelda.rpx"), "wb") as f:
            f.write(rpx)
        with open(os.path.join(d, "code", "app.xml"), "w") as f:
            f.write('<app><title_id type="hexBinary" length="8">%s</title_id>\n'
                    '<title_version type="hexBinary" length="2">%s</title_version></app>' % (app_tid, app_ver))

    def setUp(self):
        self.saved = setup.SUPPORTED_RPX_SHA256
        setup.SUPPORTED_RPX_SHA256 = hashlib.sha256(b"made-up rpx").hexdigest()

    def tearDown(self):
        setup.SUPPORTED_RPX_SHA256 = self.saved

    def test_expected_file(self):
        with tempfile.TemporaryDirectory() as d:
            self.make(d)
            setup.check_game_version(d)

    def test_update_merged_in(self):
        with tempfile.TemporaryDirectory() as d:
            self.make(d, rpx=b"other code", app_ver="0060")
            with self.assertRaisesRegex(setup.SetupError, "version 96 of the game.*update merged in.*"
                                                          "00050000-1019E500, version 81.*Use the game's own files"):
                setup.check_game_version(d)
            self.make(d, rpx=b"other code", app_tid="0005000E1019E500", app_ver="0000")
            with self.assertRaisesRegex(setup.SetupError, "from the update.*merged in"):
                setup.check_game_version(d)

    def test_unknown_build(self):
        with tempfile.TemporaryDirectory() as d:
            self.make(d, rpx=b"damaged")
            with self.assertRaisesRegex(setup.SetupError, "not the expected file \\(SHA-256 [0-9a-f]{16}\\.\\.\\.\\)"):
                setup.check_game_version(d)
            os.remove(os.path.join(d, "code", "app.xml"))
            with self.assertRaisesRegex(setup.SetupError, "not the expected file"):
                setup.check_game_version(d)

    def test_other_game(self):
        with tempfile.TemporaryDirectory() as d:
            self.make(d, rpx=b"ww", app_tid="0005000010143500")
            with self.assertRaisesRegex(setup.SetupError, "from title 00050000-10143500"):
                setup.check_game_version(d)

    def test_missing(self):
        with tempfile.TemporaryDirectory() as d:
            with self.assertRaisesRegex(setup.SetupError, "cannot read"):
                setup.check_game_version(d)

    @unittest.skipUnless(os.environ.get("WWHD_GAME_DIR"), "WWHD_GAME_DIR (your own extracted game) not set")
    def test_real_game(self):
        setup.SUPPORTED_RPX_SHA256 = self.saved
        setup.check_game_version(os.environ["WWHD_GAME_DIR"])  # read only


class Recipe(unittest.TestCase):
    def test_substitution(self):
        m = {"sdk": "/p/sdk", "gamecode": "/w/libgamecode.a", "out": "/d/bin/wwhd"}
        self.assertEqual(setup.sub("{sdk}/obj/a.o", m), "/p/sdk/obj/a.o")
        self.assertEqual(setup.sub("-I{sdk}/include", m), "-I/p/sdk/include")
        self.assertEqual(setup.sub("{gamecode}", m), "/w/libgamecode.a")
        self.assertEqual(setup.sub("-O3", m), "-O3")
        self.assertEqual(setup.fwd("C:\\a\\b"), "C:/a/b")

    def test_toolchains_pinned(self):
        tcs = setup.load_toolchains()
        for name, tc in tcs["toolchains"].items():
            if tc["kind"] != "xcode-clt":
                self.assertRegex(tc["sha256"], r"^[0-9a-f]{64}$", name)
                self.assertTrue(tc["url"].startswith("https://"), name)
        for name, py in tcs["python"].items():
            self.assertRegex(py["sha256"], r"^[0-9a-f]{64}$", name)

    def test_jobs(self):
        self.assertGreaterEqual(setup.default_jobs(), 1)

    def test_windows_jobs_reserves_available_memory(self):
        gib = 1 << 30
        for cpus, available, expected in ((8, 12*gib, 5), (8, 4*gib, 1),
                                          (8, 2*gib, 1), (8, None, 2), (2, 12*gib, 2)):
            with self.subTest(cpus=cpus, available=available):
                self.assertEqual(setup.windows_jobs(cpus, available), expected)


class DownloadCertificates(unittest.TestCase):
    """An expired certificate in the Windows stores must not get in the way of a valid server."""

    def certs(self, not_after, trust=True):
        probe = mock.Mock()
        probe.get_ca_certs.return_value = [{"notAfter": not_after}]
        stores = {"CA": [(b"der", "x509_asn", trust)], "ROOT": []}
        with mock.patch.object(setup.ssl, "enum_certificates", stores.get, create=True), \
                mock.patch.object(setup.ssl, "SSLContext", return_value=probe):
            return setup.windows_ca_certs()

    def test_expired_left_out(self):
        self.assertEqual(self.certs("Sep 15 16:00:00 2025 GMT"), [])

    def test_valid_kept(self):
        self.assertEqual(self.certs("Jan  1 00:00:00 2999 GMT"), [b"der"])

    def test_other_purpose_left_out(self):
        self.assertEqual(self.certs("Jan  1 00:00:00 2999 GMT", trust={"1.3.6.1.5.5.7.3.3"}), [])

    def test_server_still_verified(self):
        ctx = setup.https_context()
        self.assertEqual(ctx.verify_mode, ssl.CERT_REQUIRED)
        self.assertTrue(ctx.check_hostname)


class Arch(unittest.TestCase):
    def test_normalize(self):
        for a, want in (("x86_64", "x86_64"), ("AMD64", "x86_64"), ("aarch64", "aarch64"), ("arm64", "aarch64")):
            self.assertEqual(setup.normalize_arch(a), want)
        self.assertIn(setup.host_arch(), ("x86_64", "aarch64"))

    def test_linux_pins_per_arch(self):
        tcs = setup.load_toolchains()
        self.assertEqual(tcs["toolchains"]["zig-0.16.0"]["target"].split("-")[0], "x86_64")
        self.assertEqual(tcs["toolchains"]["zig-0.16.0-aarch64"]["target"].split("-")[0], "aarch64")
        self.assertIn("aarch64", tcs["toolchains"]["zig-0.16.0-aarch64"]["url"])
        self.assertIn("aarch64", tcs["python"]["linux-aarch64"]["url"])


class NoScriptHost(unittest.TestCase):
    """Antivirus heuristics read "unsigned program starts PowerShell" as a dropper (issue #58): the Windows setup
    uses the Windows API instead (the release ships Python, setup.py uses ctypes)."""

    def test_no_powershell(self):
        here = os.path.dirname(os.path.abspath(__file__))
        for name in ("setup.py", "install-windows.bat"):
            with open(os.path.join(here, name), encoding="utf-8") as f:
                self.assertNotIn("powershell", f.read().lower(), name)
        self.assertFalse(os.path.exists(os.path.join(here, "bootstrap-windows.ps1")))

    @unittest.skipUnless(setup.IS_WIN, "Windows only")
    def test_shortcut(self):
        self.assertTrue(os.path.isdir(setup.win_known_folder(0x02)))
        self.assertTrue(os.path.isdir(setup.win_known_folder(0x10)))
        with tempfile.TemporaryDirectory() as d:
            link = os.path.join(d, "Twilight Princess HD test.lnk")
            setup.win_shortcut(link, sys.executable, "--game game --save save", d, sys.executable)
            with open(link, "rb") as f:
                head = f.read(20)
            self.assertEqual(head[:4], b"\x4c\x00\x00\x00")  # a shell link header
            self.assertEqual(head[4:20], bytes.fromhex("0114020000000000c000000000000046"))  # its CLSID
            setup.win_shortcut(link, sys.executable, workdir=d)  # replaces it


class BundledPython(unittest.TestCase):
    """The Windows release ships the pinned embeddable Python in tools/python; guard.py allows exactly its files."""

    def setUp(self):
        sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "release"))
        import guard
        self.guard = guard
        with open(guard.PYTHON_FILES) as f:
            self.expected = json.load(f)

    def test_manifest_matches_pin(self):
        pin = setup.load_toolchains()["python"]["windows"]
        self.assertEqual(self.expected["sha256"], pin["sha256"])
        self.assertEqual(self.expected["url"], pin["url"])
        for name in ("python.exe", "pythonw.exe", "python3.dll", "LICENSE.txt"):
            self.assertIn(name, self.expected["files"])

    def test_guard_rejects_other_files(self):
        with tempfile.TemporaryDirectory() as d:
            py = os.path.join(d, "TwilightPrincessHD-x", "tools", "python")
            os.makedirs(py)
            with open(os.path.join(py, "python.exe"), "wb") as f:
                f.write(b"MZ not the real one")
            with open(os.path.join(py, "dropper.exe"), "wb") as f:
                f.write(b"MZ")
            problems, _ = self.guard.scan(d)
            text = "\n".join(problems)
            self.assertIn("python.exe: differs", text)
            self.assertIn("dropper.exe: not a file", text)
            self.assertIn("lacks files", text)

    def test_windows_finds_bundled_python(self):
        # what the GUI and --console-setup start (tools/installer/gui/console_setup_win.cpp)
        with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "gui", "console_setup_win.cpp")) as f:
            self.assertIn('"tools\\\\python\\\\python.exe"', f.read())


def _write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def _cemu_save(root, logs=("ZTP00.dat", "ZTP02.dat"), fill=b"\1"):
    """A SYNTHETIC save in Cemu's shape (made-up bytes): <root>/1019e500/user/80000001/ZTP0x.dat and COMMON.dat.
    Returns the title's save folder."""
    title = os.path.join(root, "1019e500")
    for n in logs:
        _write(os.path.join(title, "user", "80000001", n), fill * setup.QUEST_LOG_BYTES)
    _write(os.path.join(title, "user", "80000001", "COMMON.dat"), b"made-up common")
    return title


class WindowsPackageLayout(unittest.TestCase):
    def test_rejects_guest_binary_and_wrong_sdk_location(self):
        from importlib import util

        guard_path = Path(__file__).resolve().parents[1] / "release" / "guard.py"
        spec = util.spec_from_file_location("release_guard", guard_path)
        guard = util.module_from_spec(spec)
        spec.loader.exec_module(guard)
        good = guard.WINDOWS_REQUIRED | {"sdk/obj/runtime_src_core.cpp.obj", "sdk/obj/generated_build_info.cpp.obj", "sdk/lib/libimgui.a"}
        problems = []
        guard.check_windows_layout(good, problems)
        self.assertEqual(problems, [])

        guard.check_windows_layout(good | {"sdk/runtime/wwhd.exe", "sdk/obj/gamecode.obj"}, problems)
        self.assertEqual(len(problems), 2)
        self.assertTrue(any("wwhd.exe" in s for s in problems))
        self.assertTrue(any("gamecode.obj" in s for s in problems))


class SaveImport(unittest.TestCase):
    """setup --import-save on synthetic Cemu / Wii U save folders."""

    def test_folder_shapes(self):
        with tempfile.TemporaryDirectory() as d:
            title = _cemu_save(d)
            account = os.path.join(title, "user", "80000001")
            _write(os.path.join(title, "meta", "saveinfo.xml"), b"x")
            full = [(n, os.path.join(account, n)) for n in ("COMMON.dat", "ZTP00.dat", "ZTP02.dat")]
            for path in (title, os.path.join(title, "user"), account, account + os.sep):
                self.assertEqual(setup.save_files(path), full, path)
            # a folder with only the Quest Logs, or one of them; other files are left out
            flat = os.path.join(d, "copied")
            _write(os.path.join(flat, "ZTP01.dat"), bytes(setup.QUEST_LOG_BYTES))
            _write(os.path.join(flat, "notes.txt"), b"x")
            self.assertEqual([n for n, _ in setup.save_files(flat)], ["ZTP01.dat"])
            self.assertEqual([n for n, _ in setup.save_files(os.path.join(flat, "ZTP01.dat"))], ["ZTP01.dat"])

    def test_refused(self):
        with tempfile.TemporaryDirectory() as d:
            with self.assertRaisesRegex(setup.SetupError, "no Twilight Princess HD save in"):
                setup.save_files(d)
            with self.assertRaisesRegex(setup.SetupError, "no Twilight Princess HD save in"):
                setup.save_files(os.path.join(d, "missing"))
            title = _cemu_save(d)
            _write(os.path.join(title, "user", "80000002", "ZTP00.dat"), bytes(setup.QUEST_LOG_BYTES))
            with self.assertRaisesRegex(setup.SetupError, "several Wii U users \\(80000001, 80000002\\)"):
                setup.save_files(title)
            self.assertEqual(len(setup.save_files(os.path.join(title, "user", "80000002"))), 1)  # one of them
            _write(os.path.join(title, "user", "80000001", "ZTP02.dat"), b"short")
            with self.assertRaisesRegex(setup.SetupError, "ZTP02.dat is not a Twilight Princess HD Quest Log: it has 5 "
                                                          "bytes, a Quest Log has 3584"):
                setup.save_files(os.path.join(title, "user", "80000001"))

    def test_import_and_backup(self):
        with tempfile.TemporaryDirectory() as d:
            save = os.path.join(d, "data", "save")
            user = os.path.join(save, "user")
            msg = setup.import_save(_cemu_save(os.path.join(d, "a")), save)
            self.assertEqual(os.listdir(save), ["user"])  # no backup: there was no save
            self.assertEqual(sorted(os.listdir(user)), ["COMMON.dat", "ZTP00.dat", "ZTP02.dat"])
            self.assertEqual(msg, "Copied COMMON.dat, ZTP00.dat, ZTP02.dat to %s." % user)
            # a second save: the first one is moved to a dated backup folder next to it, not overwritten
            msg = setup.import_save(_cemu_save(os.path.join(d, "b"), logs=("ZTP01.dat",), fill=b"\2"), save)
            backup = [n for n in os.listdir(save) if n != "user"]
            self.assertRegex(backup[0], r"^user\.backup-\d{8}-\d{6}$")
            self.assertEqual(sorted(os.listdir(os.path.join(save, backup[0]))),
                             ["COMMON.dat", "ZTP00.dat", "ZTP02.dat"])
            self.assertEqual(sorted(os.listdir(user)), ["COMMON.dat", "ZTP01.dat"])
            with open(os.path.join(user, "ZTP01.dat"), "rb") as f:
                self.assertEqual(f.read(), b"\2" * setup.QUEST_LOG_BYTES)
            self.assertIn("The save that was there is in %s." % os.path.join(save, backup[0]), msg)
            # a refused save changes nothing
            with self.assertRaises(setup.SetupError):
                setup.import_save(os.path.join(d, "a"), save)
            self.assertEqual(sorted(os.listdir(save)), sorted(backup + ["user"]))

    def test_cemu_default_folder(self):
        saved = setup.CEMU_SAVE
        try:
            with tempfile.TemporaryDirectory() as d:
                setup.CEMU_SAVE = os.path.join(d, "1019e500")
                self.assertIsNone(setup.cemu_save())
                _cemu_save(d)
                self.assertEqual(setup.cemu_save(), setup.CEMU_SAVE)
        finally:
            setup.CEMU_SAVE = saved
        folder = "AppData/Roaming/Cemu" if setup.IS_WIN and not os.environ.get("APPDATA") else \
            os.environ["APPDATA"].replace(os.sep, "/") + "/Cemu" if setup.IS_WIN else "/Library/Application Support/Cemu"
        self.assertTrue(saved.replace(os.sep, "/").endswith(folder + "/mlc01/usr/save/00050000/1019e500"), saved)


class NonInteractive(unittest.TestCase):
    def test_ui_refuses_to_prompt(self):
        ui = setup.UI(False)
        with self.assertRaises(setup.SetupError):
            ui.ask("question")
        self.assertTrue(ui.yesno("q", True))
        self.assertFalse(ui.yesno("q", True, noninteractive=False))


if __name__ == "__main__":
    unittest.main(verbosity=2)
