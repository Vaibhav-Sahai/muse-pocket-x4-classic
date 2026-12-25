# Contributing

Keep changes focused on the X4 Classic companion. Describe what the
user should see, why it changed and what you actually verified. Ask about an
uncertain hardware variant before changing its pins or recovery layout.

## Local checks

With Docker running, or ESP-IDF 6.0.1 activated:

```sh
./build.sh --no-token
python3 -m unittest discover -s esp32/tools/pocket -p 'test_*.py' -v
python3 -m unittest discover -s esp32/tools/simulator -p 'test_*.py' -v
python3 tools/check_public_tree.py
git diff --check
```

The focused tests verify private packaging integrity, rejection of wrong-chip or
corrupted images, and the recovery digest. They do not verify a physical panel,
the Muse service or a real recovery round trip.

The [simulator](docs/simulator.md) runs the screen code without a reader or
ESP-IDF. A result from it is not evidence about a physical panel; say which one
you used.

For shared SDK changes, run the relevant tests in `esp32/tests` too. The full
suite compiles host C/C++ harnesses; it needs `cc`, `c++`, `cmake`, `pkg-config`, a
host PSA Crypto/mbedTLS library, Python's `cryptography` package, `IDF_PATH` or
`MBEDTLS_SOURCE_DIR` set, and managed components fetched by an IDF build:

```sh
cd esp32
python3 -m unittest discover -s tests -p 'test_*.py' -v
```

The Pocket CI workflow builds the X4 Classic and runs the focused,
simulator and SDK host tests without an SDK token. If they pass, it uploads that firmware,
[without a token](docs/build.md#or-download-the-build). Do not put user credentials into CI or
upload packaged private firmware as an Actions artifact. Changes that need hardware should say which panel was
tested and whether the evidence is a log, a photo or a user's confirmation.

## Before opening an issue or pull request

Review every staged file. Keep private images, generated `sdkconfig`, account
tokens, Wi-Fi details and device logs out of commits and attachments. If a log
is needed as evidence, paste only the lines that matter into the issue or pull
request text, after checking them for credentials and network details. Do not
share a whole log anywhere else either.

The public tree checker also scans reachable Git history: deleting a credential
in a later commit does not remove its earlier exposure. If a credential is exposed, revoke
it and arrange a proper history cleanup; do not quote it in the issue.

Use your own Muse and token for testing. A contributor's build should not change
another user's account, pairing, computer settings or device without authorization.

## Upstream and licenses

The firmware contains a modified snapshot of the Muse Gadget SDK and a pinned
MIT subset of FreeInk. Preserve the licenses and notices in [NOTICE](NOTICE).
Mark changes to inherited files. Keep proprietary avatar art and users' generated
characters out of the source tree.
