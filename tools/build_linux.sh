#!/bin/sh
# Linux build from any host with Docker (Debian trixie, SDL3 3.2 from the distro). Output: dist/linux/ (binary + assets).
# PLATFORM=linux/amd64 make linux builds for x86_64 (slow under emulation); default = the host arch.
# The binary needs libsdl3-0, libgl1 and zlib on the machine that runs it.
set -e
cd "$(dirname "$0")/.."
mkdir -p dist/linux
docker run --rm ${PLATFORM:+--platform $PLATFORM} -v "$PWD":/src -v "$PWD/dist/linux":/out debian:trixie sh -c '
set -e; export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null && apt-get install -y -qq build-essential libsdl3-dev libgl-dev zlib1g-dev >/dev/null
rm -rf /tmp/w && mkdir /tmp/w && cd /src && tar cf - --exclude=./build --exclude=./dist --exclude=./deps --exclude=./.git --exclude=./android --exclude=./DarkForest.app --exclude=./dark-forest --exclude=./dark-forest.exe . | tar xf - -C /tmp/w && cd /tmp/w
make -j4 && cp dark-forest /out/ && rm -rf /out/assets && cp -R assets /out/'
echo "ready: dist/linux/dark-forest (runs on Linux x86_64 or arm64, same arch as the Docker host)"
