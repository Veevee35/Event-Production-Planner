"""Exercise the USB install guardrails without touching a phone or a real ADB server."""
import runpy
import sys
from pathlib import Path
from unittest.mock import patch
from types import SimpleNamespace
import unittest

module = runpy.run_path(str(Path(__file__).resolve().parents[1] / "Practice/Install-S24.py"))


class InstallerTest(unittest.TestCase):
    def setUp(self):
        self.rows = ["phone device model:SM_S928U transport_id:9"]
        self.model = "SM-S928U"
        self.calls = []
        self.forward = ""

    def emulate(self, cmd, **kw):
        args = cmd[3:]
        self.calls.append(args)
        if args[0] == "devices":
            value = "List of devices attached\n" + "\n".join(self.rows)
        elif args == ["-d", "get-serialno"]:
            value = "phone"
        else:
            self.assertEqual(args[:2], ["-t", "9"])
            op = args[2:]
            if op[:2] == ["shell", "getprop"]:
                value = self.model if op[-1].endswith(".model") else "samsung"
            elif op[0] == "install":
                self.assertEqual(op[1], "-r")
                self.assertEqual(len(op), 3)
                value = "Performing Streamed Install\nSuccess\n"
            elif op[0] == "reverse":
                if op[1] == "--no-rebind":
                    self.assertFalse(self.forward)
                    self.forward = "UsbFfs tcp:8793 tcp:8793"
                elif op[1] == "--remove":
                    self.forward = ""
                value = self.forward
            elif op[1] == "dumpsys":
                value = "versionCode=3 minSdk=28\nversionName=0.3.0"
            elif op[1] == "am":
                value = "Status: ok"
            elif op[1] == "pidof":
                value = "123"
            else:
                self.fail("Unexpected command")
        return SimpleNamespace(returncode=0, stdout=value)

    def attach(self):
        with patch("subprocess.run", self.emulate):
            return module["attach"]("adb")

    def test_wrong_phone(self):
        self.model = "SM-S921U"
        with self.assertRaises(RuntimeError):
            self.attach()

    def test_multiple(self):
        self.rows.append("second device transport_id:8")
        with self.assertRaises(RuntimeError):
            self.attach()
        self.assertEqual(len(self.calls), 1)

    def test_unauthorized(self):
        self.rows = ["phone unauthorized transport_id:9"]
        with patch("time.monotonic", side_effect=[0, 100]), self.assertRaises(RuntimeError):
            self.attach()
        self.assertEqual(len(self.calls), 1)

    def test_existing_port(self):
        self.forward = "UsbFfs tcp:8793 tcp:8000"
        with patch("subprocess.run", self.emulate), self.assertRaises(RuntimeError):
            module["tunnel"](self.attach())
        self.assertEqual(self.forward, "UsbFfs tcp:8793 tcp:8000")

    def setup_command(self, *args, practice=None):
        main = module["main"]
        with patch.object(sys, "argv", ["Install-S24.py", *args]), \
                patch.dict(sys.modules, Practice=practice), \
                patch.dict(main.__globals__, verify=lambda: None, find_adb=lambda: "simulated"), \
                patch("subprocess.run", self.emulate), patch("time.sleep"):
            main()

    def test_windows_host_default_keeps_tunnel_and_reuses_it(self):
        self.setup_command()
        self.assertEqual(self.forward, "UsbFfs tcp:8793 tcp:8793")
        self.setup_command()
        changes = [c[3:] for c in self.calls if c[2:3] == ["reverse"] and c[3] != "--list"]
        self.assertEqual(changes, [["--no-rebind", "tcp:8793", "tcp:8793"]])

    def test_standalone_owns_only_its_own_forward(self):
        windows = []
        def gui(usb):
            self.assertTrue(usb)
            windows.append(self.forward)
        host = SimpleNamespace(gui=gui)
        self.setup_command("--practice", practice=host)
        self.assertFalse(self.forward)
        self.forward = "UsbFfs tcp:8793 tcp:8793"
        self.setup_command("--practice", practice=host)
        self.assertEqual(self.forward, "UsbFfs tcp:8793 tcp:8793")
        self.assertEqual(windows, [self.forward, self.forward])

    def test_bad_option_never_attaches(self):
        with self.assertRaises(RuntimeError):
            self.setup_command("--typo")
        self.assertEqual(self.calls, [])

    def test_verified_launch_and_cleanup(self):
        device = self.attach()
        with patch("subprocess.run", self.emulate), patch("time.sleep"):
            module["install"](device)
            def window(usb):
                self.assertTrue(usb and self.forward)
                raise InterruptedError()
            with self.assertRaises(InterruptedError):
                module["tunnel"](device, window)
        self.assertFalse(self.forward)


if __name__ == "__main__":
    unittest.main()
