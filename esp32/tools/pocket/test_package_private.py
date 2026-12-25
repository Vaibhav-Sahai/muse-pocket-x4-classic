"""Focused checks for the private firmware's token and image integrity."""
import hashlib
import os
from pathlib import Path
import pty
import stat
import struct
import subprocess
import sys
import tempfile
import unittest
from package_private import SLOT, image_layout, package


def image(chip=9, payload=SLOT):
    header = bytearray(24)
    header[0:2] = bytes([0xE9, 1])
    struct.pack_into("<H", header, 12, chip)
    header[23] = 1
    data = header + struct.pack("<II", 0x3C020000, len(payload)) + payload
    checksum = 0xEF
    for value in payload:
        checksum ^= value
    data += bytes(15 - len(data) % 16) + bytes([checksum])
    data += hashlib.sha256(data).digest()
    return data


def type_answers(command, answers):
    """Run a command in a terminal, answering each prompt in turn. Returns what it showed."""
    pid, terminal = pty.fork()
    if pid == 0:
        os.execv(command[0], command)
    shown, seen = b"", 0
    while True:
        try:
            data = os.read(terminal, 1024)
        except OSError: # how Linux says that the command has ended
            data = b""
        if not data:
            break
        shown += data
        if answers and answers[0][0].encode() in shown[seen:]:
            seen = len(shown)
            os.write(terminal, answers.pop(0)[1].encode() + b"\n")
    os.close(terminal)
    return os.waitstatus_to_exitcode(os.waitpid(pid, 0)[1]), shown.decode()


class PrivateFirmware(unittest.TestCase):
    def package_with_file(self, folder, name, answers):
        source, output = Path(folder) / "input.bin", Path(folder) / name
        source.write_bytes(image())
        script = Path(__file__).with_name("package_private.py")
        code, shown = type_answers([sys.executable, str(script), "--token-file",
                                    str(Path(folder) / ".env"), str(source), str(output)], answers)
        self.assertNotIn("mgst_" + "A" * 43, shown)
        return code, shown, output

    def test_prompt_retries_a_typo_then_remembers_the_token_if_asked(self):
        token = "mgst_" + "A" * 43
        with tempfile.TemporaryDirectory() as tmp:
            saved = Path(tmp) / ".env"
            saved.write_text("OTHER=1") # no newline at the end
            code, shown, output = self.package_with_file(tmp, "first.bin", [
                ("(hidden)", token[:-1]), ("(hidden)", token), ("[y/N]", "y")])
            self.assertEqual(code, 0, shown)
            self.assertIn("not a whole Muse SDK token", shown)
            self.assertIn(token.encode(), output.read_bytes())
            self.assertEqual(saved.read_text(), f"OTHER=1\nMUSE_SDK_TOKEN={token}\n")
            self.assertEqual(stat.S_IMODE(saved.stat().st_mode), 0o600)
            code, shown, output = self.package_with_file(tmp, "second.bin", [])
            self.assertEqual(code, 0, shown)
            self.assertNotIn("(hidden)", shown)
            self.assertIn(token.encode(), output.read_bytes())

    def test_token_is_not_saved_unless_asked(self):
        with tempfile.TemporaryDirectory() as tmp:
            code, shown, _ = self.package_with_file(tmp, "first.bin", [
                ("(hidden)", "mgst_" + "A" * 43), ("[y/N]", "")])
            self.assertEqual(code, 0, shown)
            self.assertFalse((Path(tmp) / ".env").exists())

    def test_rejects_a_bad_saved_token_without_printing_it(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / ".env").write_text("MUSE_SDK_TOKEN=mgst_" + "B" * 43)
            code, shown, output = self.package_with_file(tmp, "first.bin", [])
            self.assertNotEqual(code, 0)
            self.assertNotIn("B" * 43, shown)
            self.assertFalse(output.exists())

    def test_cli_stdin_is_private_and_does_not_replace_an_output(self):
        token = "mgst_" + "A" * 43
        script = Path(__file__).with_name("package_private.py")
        with tempfile.TemporaryDirectory() as tmp:
            source, output = Path(tmp) / "input.bin", Path(tmp) / "private.bin"
            source.write_bytes(image())
            args = [sys.executable, str(script), str(source), str(output), "--token-stdin"]
            result = subprocess.run(args, input=token, text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertNotIn(token, result.stdout + result.stderr)
            self.assertEqual(stat.S_IMODE(output.stat().st_mode), 0o600)
            self.assertEqual(source.read_bytes(), image())
            original = output.read_bytes()
            again = subprocess.run(args, input=token, text=True, capture_output=True)
            self.assertNotEqual(again.returncode, 0)
            self.assertNotIn(token, again.stdout + again.stderr)
            self.assertEqual(output.read_bytes(), original)

    def test_cli_rejects_a_bad_token_without_printing_it(self):
        token = "mgst_" + "B" * 43
        script = Path(__file__).with_name("package_private.py")
        with tempfile.TemporaryDirectory() as tmp:
            source, output = Path(tmp) / "input.bin", Path(tmp) / "private.bin"
            source.write_bytes(image())
            result = subprocess.run(
                [sys.executable, str(script), str(source), str(output), "--token-stdin"],
                input=token, text=True, capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertNotIn(token, result.stdout + result.stderr)
            self.assertFalse(output.exists())

    def test_token_patch_preserves_layout_and_validates_integrity(self):
        source = image()
        token = "mgst_" + "A" * 43
        result = package(source, token)
        self.assertEqual(len(source), len(result))
        self.assertEqual(source[:32], result[:32])
        self.assertEqual(result[32:80], token.encode())
        self.assertEqual(image_layout(source), image_layout(result))
        self.assertNotIn(SLOT, result)

    def test_rejects_wrong_chip_corruption_and_repackaging(self):
        token = "mgst_" + "A" * 43
        with self.assertRaisesRegex(ValueError, "ESP32-S3"):
            package(image(chip=13), token)
        corrupt = image()
        corrupt[40] ^= 1
        with self.assertRaisesRegex(ValueError, "checksum"):
            package(corrupt, token)
        with self.assertRaisesRegex(ValueError, "unmodified"):
            package(package(image(), token), token)

    def test_rejects_ambiguous_slot_and_noncanonical_token(self):
        with self.assertRaisesRegex(ValueError, "exactly one"):
            package(image(payload=SLOT * 2), "mgst_" + "A" * 43)
        with self.assertRaisesRegex(ValueError, "canonical"):
            package(image(), "mgst_" + "A" * 42 + "B")


if __name__ == "__main__":
    unittest.main()
