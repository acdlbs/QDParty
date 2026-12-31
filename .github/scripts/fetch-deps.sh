#!/usr/bin/env bash
# Fetches the public headers the mod is built with, each at a fixed commit. Usage: fetch-deps.sh <folder>
# Not included: RE-UE4SS/deps/first/Unreal (UEPseudo), which is only for GitHub accounts linked to Epic Games.
set -euo pipefail
mkdir -p "$1"
cd "$1"
get() { # <folder> <repository> <commit>
  git init -q "$1"
  git -C "$1" fetch -q --depth 1 "https://github.com/$2.git" "$3"
  git -C "$1" -c advice.detachedHead=false checkout -q FETCH_HEAD
}
pids=()
get RE-UE4SS UE4SS-RE/RE-UE4SS 30afe5fff94a94c2313e220b2002059a080da9a0 & pids+=($!) # v4.0.0
get probe/fmt fmtlib/fmt 40626af88bd7df9a5fb80be7b25ac85b122d6c21 & pids+=($!) # 11.2.0
get probe/imgui ocornut/imgui 5d4126876bc10396d4c6511853ff10964414c776 & pids+=($!) # v1.92.1
get probe/ImGuiColorTextEdit UE4SS-RE/ImGuiColorTextEdit 6d943aba9f7cef05da80b86dbb0253b63818f95c & pids+=($!) # v1.2.0
get probe/IconFontCppHeaders juliettef/IconFontCppHeaders 210b5a399a64270674560d633638952d1e8d804d & pids+=($!)
get probe/glaze stephenberry/glaze 3a850807501d98d23bab4bdc5af64d8d4e83e6bc & pids+=($!) # v6.4.0
get probe/PolyHook_2_0 stevemk14ebr/PolyHook_2_0 298d56210b9d9e66cde8f96481d6053925c6ae15 & pids+=($!)
{ get probe/zydis zyantific/zydis a2278f1d254e492f6a6b39f6cb5d1f5d515659dc # v4.1.1
  get probe/zydis/dependencies/zycore zyantific/zycore-c 0b2432ced0884fd152b471d97ecf0258ff4d859f; } & pids+=($!)
for p in "${pids[@]}"; do wait "$p"; done
