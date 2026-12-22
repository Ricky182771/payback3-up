#!/usr/bin/env bash
# check-clean.sh — fails if git holds something that must not be published: a binary file, a forbidden extension or a file over 1 MB.
# It looks at the staged content (the index), not at the working tree. Run it before every commit.
#   scripts/check-clean.sh --self-test    # checks the rules themselves in a temporary repository
set -euo pipefail
if [ "${1:-}" = --self-test ]; then
  me=$(realpath "$0"); T=$(mktemp -d); trap 'rm -rf "${T:?}"' EXIT; cd "$T"; git init -q
  try() { git add -f . && "$me" >/dev/null 2>&1 && r=0 || r=1; [ "$r" = "$1" ] || { echo "self-test FAILED: $2"; exit 1; }; git rm -rqf --cached . ; find . -mindepth 1 -maxdepth 1 ! -name .git -exec rm -r {} +; }
  echo 'int main() {}' > ok.c;              try 0 "a text file must pass"
  printf 'a\0b' > notes.txt;                try 1 "binary content with a text extension"
  printf '\377\376x' > latin.txt;           try 1 "content that is not UTF-8"
  echo text > game.APK;                     try 1 "forbidden extension, any case"
  echo text > 'lib game.so.1';              try 1 "versioned .so, name with a space"
  head -c 1048577 /dev/zero | tr '\0' a > big.txt; try 1 "over 1 MB"
  mkdir -p tools/bc7/gpu; printf '\0' > tools/bc7/gpu/bc7_encode.spv; try 1 "an allowed path with other content"
  echo "self-test: ok"; exit 0
fi
cd "$(git rev-parse --show-toplevel)"
exec python3 -I - <<'EOF'
import hashlib, re, subprocess, sys
MAX = 1 << 20
# Allowed binaries, by path and sha256: compute shaders built from open-source code (THIRD_PARTY.md, tools/bc7/gpu/generar.py).
ALLOWED = {
    "tools/bc7/gpu/astc_decode.spv": "93fbbe3c656bac6597d0e33d59e09c676a73201577cf0da099407998121ad3a6",
    "tools/bc7/gpu/bc7_encode.spv": "bac51eec3721e585a883788e7cb4e933e48bc3d1677e7972f7723aa9de757da9",
}
FORBIDDEN = re.compile(r"\.(apk|apks|apkm|xapk|obb|aab|dex|odex|vdex|so(\.[\d.]+)?|o|a|lo|dll|exe|dylib|class|jar|bc|ll|rpm|deb|zip|7z|rar|gz|xz|zst|tar|tgz"
                       r"|amct|ama|dat|pack|bin|ktx2?|astc|dds|bc7|png|jpe?g|webp|gif|bmp|ico|ogg|opus|mp3|wav|flac|m4a|mp4|webm|ttf|otf|woff2?"
                       r"|fbx|obj|gltf|glb|spv|sav|save|log|trace|gpr|rep|gzf|gar|i64|idb|hop|sqlite|db|pem|key|p12|jks|keystore)$", re.I)
git = lambda *a: subprocess.run(["git", *a], check=True, capture_output=True).stdout
bad = n = 0
for entry in git("ls-files", "-s", "-z").split(b"\0")[:-1]:
    meta, path = entry.split(b"\t", 1)
    mode, blob, _ = meta.decode().split()
    path, n, why = path.decode("utf-8", "replace"), n + 1, []
    if mode == "160000":
        why.append("submodule")
    else:
        data = git("cat-file", "blob", blob)
        if ALLOWED.get(path) == hashlib.sha256(data).hexdigest():
            continue
        if FORBIDDEN.search(path):
            why.append("forbidden extension")
        if len(data) > MAX:
            why.append(f"{len(data)} bytes, over 1 MB")
        try:
            binary = "\0" in data.decode("utf-8")
        except UnicodeDecodeError:
            binary = True
        if binary:
            why.append("binary content")
    if why:
        bad += 1
        print(f"NOT CLEAN {path}: {', '.join(why)}")
print(f"check-clean: {n} files in git, {bad} not allowed")
sys.exit(bad > 0)
EOF
