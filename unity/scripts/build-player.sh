#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
mkdir -p .local build
editor=${UNITY_EDITOR:-/mnt/Main/Unity/6000.0.85f2/Editor/Unity}
"$editor" -batchmode -nographics -quit -projectPath "$PWD/Bridge/Unity" -executeMethod AC1Build.Linux -logFile "$PWD/.local/build.log"
test -x build/AC1Unity.x86_64
