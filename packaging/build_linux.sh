#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build-linux"
DIST_DIR="${ROOT_DIR}/dist"
STAGE_DIR="${DIST_DIR}/MasterMultitracks"

JUCE_ARGS=()
if [ -d "${ROOT_DIR}/build-ninja/_deps/juce-src" ]; then
  JUCE_ARGS+=("-DFETCHCONTENT_SOURCE_DIR_JUCE=${ROOT_DIR}/build-ninja/_deps/juce-src")
elif [ -d "${ROOT_DIR}/build/_deps/juce-src" ]; then
  JUCE_ARGS+=("-DFETCHCONTENT_SOURCE_DIR_JUCE=${ROOT_DIR}/build/_deps/juce-src")
fi

cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DJUCE_MODULES_ONLY=ON \
  ${JUCE_ARGS[@]+"${JUCE_ARGS[@]}"}

cmake --build "${BUILD_DIR}" -j"$(nproc)"
if [ ! -f "${ROOT_DIR}/tests/engine/fixtures-ext/fix_flac_ref.flac" ]; then
  python3 "${ROOT_DIR}/tests/engine/gen_container_fixtures.py"
fi
ctest --test-dir "${BUILD_DIR}" -E "e2e" --output-on-failure

rm -rf "${STAGE_DIR}"
mkdir -p "${STAGE_DIR}" "${DIST_DIR}"
cp "${BUILD_DIR}/src/app/mm-app" "${STAGE_DIR}/mm-app"
chmod +x "${STAGE_DIR}/mm-app"
cp "${ROOT_DIR}/packaging/MasterMultitracks.desktop" "${STAGE_DIR}/MasterMultitracks.desktop"
cat > "${STAGE_DIR}/README-Linux.txt" <<'EOF'
MasterMultitracks (Linux x86_64)
================================

Run:
  ./mm-app

Runtime shared library requirements (Ubuntu / Debian):
  sudo apt-get install -y libasound2t64 libfreetype6 libfontconfig1 libx11-6 libxext6 libxinerama1 libxrandr2 libxcursor1 libxcomposite1 libxi6 libxrender1

Desktop integration (optional):
  Copy mm-app to ~/.local/bin/mm-app and MasterMultitracks.desktop to ~/.local/share/applications/
EOF

tar -C "${DIST_DIR}" -czf "${DIST_DIR}/MasterMultitracks-Linux-x64.tar.gz" MasterMultitracks
echo "Linux build complete: ${BUILD_DIR}/src/app/mm-app"
echo "Linux package created: ${DIST_DIR}/MasterMultitracks-Linux-x64.tar.gz"
