#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
mkdir -p .local build-win
editor=${UNITY_EDITOR:-/mnt/Main/Unity/6000.0.85f2/Editor/Unity}
"$editor" -batchmode -nographics -quit -projectPath "$PWD/Bridge/Unity" -buildTarget Win64 -executeMethod AC1Build.Windows -logFile "$PWD/.local/windows.log"
test -f build-win/UnityPlayer.dll
test -f build-win/AC1Unity_Data/Managed/Assembly-CSharp.dll
