#!/usr/bin/env python3
"""Create a private app-only image without putting the SDK token in build files."""
import argparse
import hashlib
import getpass
import os
from pathlib import Path
import re
import struct
import sys
import warnings

MARKER = b"MUSE_POCKET_TOKEN_SLOT_V1"
SLOT_SIZE = 128
SLOT = MARKER + bytes(SLOT_SIZE - len(MARKER))
TOKEN = re.compile(r"mgst_[A-Za-z0-9_-]{42}[AEIMQUYcgkosw048]")
TOKEN_NAME = "MUSE_SDK_TOKEN" # its name in a --token-file


def image_layout(data):
    """Validate the S3 app checksum and digest before any mutation."""
    if len(data) < 24 or data[0] != 0xE9:
        raise ValueError("Not an ESP application image")
    if struct.unpack_from("<H", data, 12)[0] != 9:
        raise ValueError("This image is not for ESP32-S3")
    if not 1 <= data[1] <= 16 or data[23] != 1:
        raise ValueError("Unsupported segment count or missing application digest")
    cursor, checksum, segments = 24, 0xEF, []
    for _ in range(data[1]):
        if cursor + 8 > len(data):
            raise ValueError("Truncated segment header")
        size = struct.unpack_from("<I", data, cursor + 4)[0]
        cursor += 8
        end = cursor + size
        if end > len(data):
            raise ValueError("Truncated segment")
        segments.append((cursor, end))
        for value in data[cursor:end]:
            checksum ^= value
        cursor = end
    checksum_offset = cursor + (15 - cursor % 16)
    digest_offset = checksum_offset + 1
    if digest_offset + 32 != len(data):
        raise ValueError("Unexpected trailing data; only an unsigned app image is accepted")
    if data[checksum_offset] != checksum:
        raise ValueError("Application checksum is invalid")
    if hashlib.sha256(data[:digest_offset]).digest() != data[digest_offset:]:
        raise ValueError("Application digest is invalid")
    return segments, checksum_offset, digest_offset


def package(data, token):
    """Patch one reserved field, preserving the app geometry and every header."""
    if not TOKEN.fullmatch(token):
        raise ValueError("Not a canonical Muse SDK token")
    segments, checksum_offset, digest_offset = image_layout(data)
    if data.count(SLOT) != 1:
        raise ValueError("Expected exactly one unmodified Muse Pocket token slot")
    offset = data.index(SLOT)
    if not any(start <= offset and offset + SLOT_SIZE <= end for start, end in segments):
        raise ValueError("Token slot is outside application data")
    out = bytearray(data)
    encoded = token.encode("ascii")
    out[offset:offset + SLOT_SIZE] = encoded + bytes(SLOT_SIZE - len(encoded))
    checksum = 0xEF
    for start, end in segments:
        for value in out[start:end]:
            checksum ^= value
    out[checksum_offset] = checksum
    out[digest_offset:] = hashlib.sha256(out[:digest_offset]).digest()
    image_layout(out)
    return bytes(out)


def ask_token():
    """Ask at a hidden prompt until the answer looks like a token."""
    try:
        with warnings.catch_warnings():
            warnings.simplefilter("error", getpass.GetPassWarning)
            while True:
                token = getpass.getpass("Paste your Muse SDK token (hidden): ").strip()
                if TOKEN.fullmatch(token):
                    return token
                print("That is not a whole Muse SDK token: mgst_ and 43 more characters. "
                      "Try again, or press Ctrl-C to stop.")
    except (getpass.GetPassWarning, EOFError):
        raise SystemExit("A private terminal is required; for a pipe use --token-stdin") from None


def saved_token(path):
    """The token in a file of NAME=value lines, or None if it has none."""
    if not path.exists():
        return None
    for line in path.read_text().splitlines():
        name, _, value = line.partition("=")
        if name.strip() == TOKEN_NAME and value.strip():
            return value.strip().strip("'\"")
    return None


def offer_to_save(path, token):
    try:
        answer = input(f"Remember it in {path}, unencrypted, so you are not asked again? [y/N] ")
    except EOFError:
        answer = ""
    if answer.strip().lower() not in ("y", "yes"):
        return
    # Keep whatever else is in the file, and let only this user read it.
    fd = os.open(path, os.O_RDWR | os.O_CREAT, 0o600)
    with os.fdopen(fd, "r+") as file:
        os.fchmod(file.fileno(), 0o600)
        before = file.read()
        file.write(("\n" if before and not before.endswith("\n") else "")
                   + f"{TOKEN_NAME}={token}\n")
    print(f"Saved. To use another token, edit or delete {path}.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    source = parser.add_mutually_exclusive_group()
    source.add_argument("--token-stdin", action="store_true",
                        help="Read the SDK token from standard input instead of a hidden prompt")
    source.add_argument("--token-file", type=Path, metavar="FILE",
                        help=f"Use the {TOKEN_NAME}=... line in FILE. If there is none, ask, "
                             "and offer to save the answer there")
    args = parser.parse_args()
    # Never put the token in command arguments, environment variables or build config.
    if args.token_stdin:
        token = sys.stdin.read().strip()
    elif args.token_file and (token := saved_token(args.token_file)):
        print(f"Using the Muse SDK token saved in {args.token_file}.")
        if not TOKEN.fullmatch(token):
            raise SystemExit(f"{TOKEN_NAME} in {args.token_file} is not a whole Muse SDK token. "
                             "Correct it, or delete that line to be asked again.")
    else:
        token = ask_token()
        if args.token_file:
            offer_to_save(args.token_file, token)
    try:
        private = package(args.input.read_bytes(), token)
    except ValueError as error:
        raise SystemExit(str(error)) from None
    args.output.parent.mkdir(parents=True, exist_ok=True)
    # Exclusive create prevents replacing an existing private build by accident.
    fd = os.open(args.output, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "wb") as output:
        output.write(private)
    print(f"Private app image: {args.output}")
    print(f"Size: {len(private)} bytes; SHA256: {hashlib.sha256(private).hexdigest()}")


if __name__ == "__main__":
    main()
