"""Guard the two allowed encodings of Wayland plus X11 fallback."""
import json
import unittest

from build import APP, ROOT, RUNTIME, check_metadata


def fixture(sockets, extra=""):
    return (f"[Application]\nname={APP}\nruntime={RUNTIME}\ncommand=nkmonitor\n"
            f"[Context]\nshared=ipc;\nsockets={sockets}\ndevices=dri;\n{extra}").encode()


class Permissions(unittest.TestCase):
    def test_manifest_requests_only_fallback(self):
        manifest = json.loads((ROOT / f"packaging/flatpak/{APP}.json").read_text())
        sockets = {s for s in manifest["finish-args"] if s.startswith("--socket=")}
        self.assertEqual(sockets, {"--socket=wayland", "--socket=fallback-x11"})

    def test_expected_metadata(self):
        for sockets in ("wayland;fallback-x11;", "x11;wayland;fallback-x11;"):
            with self.subTest(sockets=sockets):
                check_metadata(fixture(sockets, "filesystems=xdg-config/kdeglobals:ro;\n"))

    def test_reject_unconditional_x11_or_extra_access(self):
        for sockets in ("", "x11;", "wayland;x11;", "x11;fallback-x11;", "fallback-x11;",
                        "wayland;fallback-x11;x11;session-bus;", "wayland;fallback-x11;ssh-auth;"):
            with self.subTest(sockets=sockets), self.assertRaises(ValueError):
                check_metadata(fixture(sockets))
        for extra in ("filesystems=host;", "filesystems=home;", "filesystems=host-root:ro;",
                      "[Session Bus Policy]\norg.freedesktop.Flatpak=talk"):
            with self.subTest(extra=extra), self.assertRaises(ValueError):
                check_metadata(fixture("x11;wayland;fallback-x11;", extra + "\n"))
        with self.assertRaises(ValueError):
            check_metadata(fixture("wayland;fallback-x11;").replace(b"ipc;", b"ipc;network;"))


if __name__ == "__main__":
    unittest.main()
