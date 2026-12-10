#!/bin/bash
# Publishes the helper binary for bake.sh: self-contained linux-x64 so the helper needs no .NET install;
# not single-file (bake.sh copies a directory) and not trimmed (DI, configuration binding and JSON use reflection).
# Usage: build-agent.sh <output-dir>   (new or empty; bake.sh bakes everything in it)
# Environment:
#   DOTNET  dotnet host (default: the engine's bundled SDK)
set -euo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
ENGINE=$(cd "$ROOT/../.." && pwd)
DOTNET=${DOTNET:-$ENGINE/Binaries/ThirdParty/DotNet/10.0/linux-x64/dotnet}

[[ $# -eq 1 ]] || { echo "usage: build-agent.sh <output-dir>" >&2; exit 2; }
OUT=$1

[[ ! -e $OUT || -z $(ls -A "$OUT") ]] || { echo "build-agent.sh: $OUT is not empty" >&2; exit 2; }
"$DOTNET" publish "$ROOT/UBACloud/UBACloud.csproj" -c Release -r linux-x64 --self-contained true \
	-p:PublishSingleFile=false -p:PublishTrimmed=false -o "$OUT"
