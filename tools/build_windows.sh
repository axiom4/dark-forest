#!/bin/sh
# Windows build from any host with Docker: mingw-w64 cross-compile, output in dist/windows/ (exe, SDL3.dll, zlib1.dll, assets).
set -e
cd "$(dirname "$0")/.."
SDL=3.4.22                                     # the same SDL as the Mac and Android builds
SHA=ae41d22d9ce52214e9d691415caaa1205d9e3eedd0a903a87b0202dba73975c0   # SDL3-devel-$SDL-mingw.tar.gz: change both together
mkdir -p dist/windows
docker run --rm -v "$PWD":/src -v "$PWD/dist/windows":/out debian:trixie sh -c "
set -e; export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null && apt-get install -y -qq make gcc-mingw-w64-x86-64 libz-mingw-w64-dev curl ca-certificates >/dev/null
cd /tmp && curl -sSLO https://github.com/libsdl-org/SDL/releases/download/release-$SDL/SDL3-devel-$SDL-mingw.tar.gz \
  && echo \"$SHA  SDL3-devel-$SDL-mingw.tar.gz\" | sha256sum -c - && tar xf SDL3-devel-$SDL-mingw.tar.gz
D=/tmp/SDL3-$SDL/x86_64-w64-mingw32
cd /src && make CC=x86_64-w64-mingw32-gcc CFLAGS=\"-O2 -Wall -Wextra -Iinclude -I\$D/include\" LDFLAGS=\"-L\$D/lib\"
cp dark-forest.exe \$D/bin/SDL3.dll /out/
find /usr -name zlib1.dll -exec cp {} /out/ \; -quit
rm -rf /out/assets && cp -R assets /out/"
echo "ready: dist/windows/dark-forest.exe"
