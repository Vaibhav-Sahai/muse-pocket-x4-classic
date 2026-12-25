#!/usr/bin/env bash
# Build Muse Pocket, add your Muse SDK token, and write a file ready for the reader.
#
#   ./build.sh              build, ask for the token, write artifacts/muse-pocket-DATE.bin
#   ./build.sh --no-token   only build, for example to check that a change compiles
#
# Uses ESP-IDF 6.0.1 if it is active in this terminal, otherwise Docker.
# It never touches the reader. See docs/build.md.
set -euo pipefail
cd -- "$(dirname -- "$0")"

add_token=yes
case "${1:-}" in
    "") ;;
    --no-token) add_token=no ;;
    -h | --help) sed -n '2,8s/^# \{0,1\}//p' build.sh; exit ;;
    *) echo "Unknown option: $1. Try ./build.sh --help" >&2; exit 2 ;;
esac

if command -v idf.py >/dev/null 2>&1 && [[ "$(idf.py --version 2>/dev/null)" == *"v6.0.1"* ]]; then
    esp32/tools/pocket/build-classic.sh
elif ! command -v docker >/dev/null 2>&1; then
    echo "Install Docker (https://docs.docker.com/get-started/get-docker/) and run this again," >&2
    echo "or activate ESP-IDF 6.0.1 in this terminal. See docs/build.md." >&2
    exit 1
elif ! docker info >/dev/null 2>&1; then
    echo "Docker is installed but not answering. Start it, then run this again." >&2
    exit 1
else
    echo "Building with Docker. The first time downloads several GB."
    terminal=""
    if [[ -t 0 && -t 1 ]]; then terminal="-it"; fi
    # As you, not root, so that the files it makes are yours.
    docker run --rm $terminal --user "$(id -u):$(id -g)" -e HOME=/tmp \
        -v "$PWD:/project" -w /project espressif/idf:v6.0.1 esp32/tools/pocket/build-classic.sh
fi

built=esp32/build-xteink-classic-s3/muse-gadget.bin
echo
if [[ "$add_token" == no ]]; then
    echo "Built $built. It has no token, so it cannot pair."
    exit
fi
python3 esp32/tools/pocket/package_private.py --token-file .env \
    "$built" "artifacts/muse-pocket-$(date +%Y%m%d-%H%M%S).bin"
echo
echo "This file contains your token: do not share it."
echo "Next, put it on the reader with CrossPoint's SD updater: docs/install.md"
echo "Never use 'idf.py flash', even if the build output above suggests it."
