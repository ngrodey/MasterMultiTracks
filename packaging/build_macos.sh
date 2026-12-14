#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build-macos"
DIST_DIR="${ROOT_DIR}/dist"
STAGE_DMG="${DIST_DIR}/dmg-root"

JUCE_ARGS=()
if [ -d "${ROOT_DIR}/build-ninja/_deps/juce-src" ]; then
  JUCE_ARGS+=("-DFETCHCONTENT_SOURCE_DIR_JUCE=${ROOT_DIR}/build-ninja/_deps/juce-src")
elif [ -d "${ROOT_DIR}/build/_deps/juce-src" ]; then
  JUCE_ARGS+=("-DFETCHCONTENT_SOURCE_DIR_JUCE=${ROOT_DIR}/build/_deps/juce-src")
fi

cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="13.3" \
  -DJUCE_MODULES_ONLY=ON \
  ${JUCE_ARGS[@]+"${JUCE_ARGS[@]}"}

cmake --build "${BUILD_DIR}" -j"$(sysctl -n hw.ncpu)"
if [ ! -f "${ROOT_DIR}/tests/engine/fixtures-ext/fix_flac_ref.flac" ]; then
  python3 "${ROOT_DIR}/tests/engine/gen_container_fixtures.py"
fi
ctest --test-dir "${BUILD_DIR}" -E "e2e" --output-on-failure

rm -rf "${DIST_DIR}/MasterMultiTracks.app" "${STAGE_DMG}"
mkdir -p "${DIST_DIR}" "${STAGE_DMG}"
cp -R "${BUILD_DIR}/src/app/mm-app.app" "${DIST_DIR}/MasterMultiTracks.app"
ditto -c -k --keepParent "${DIST_DIR}/MasterMultiTracks.app" "${DIST_DIR}/MasterMultiTracks-macOS-Universal.zip"

cp -R "${DIST_DIR}/MasterMultiTracks.app" "${STAGE_DMG}/MasterMultiTracks.app"
ln -s /Applications "${STAGE_DMG}/Applications"
for attempt in 1 2 3; do
  if hdiutil create -volname "MasterMultiTracks" -srcfolder "${STAGE_DMG}" -ov -format UDZO \
       "${DIST_DIR}/MasterMultiTracks-macOS-Universal.dmg"; then
    break
  fi
  [ "${attempt}" -eq 3 ] && exit 1
  sleep 2
done
rm -rf "${STAGE_DMG}"

echo "macOS universal bundle complete: ${DIST_DIR}/MasterMultiTracks.app"
echo "macOS ZIP created: ${DIST_DIR}/MasterMultiTracks-macOS-Universal.zip"
echo "macOS DMG created: ${DIST_DIR}/MasterMultiTracks-macOS-Universal.dmg"
