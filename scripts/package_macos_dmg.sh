#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
QT_PREFIX="${QT_PREFIX:-/Users/lv/Qt/6.8.3/macos}"
BUILD_DIR="${ROOT_DIR}/build/Qt_Macos_Release"
DIST_DIR="${ROOT_DIR}/dist"
DMG_ROOT="${DIST_DIR}/dmg_root"
APP_NAME="TraceBay.app"
APP_BUNDLE="${DMG_ROOT}/${APP_NAME}"
ARCH="$(uname -m)"
VERSION="1.1"
DMG_OUT="${DIST_DIR}/TraceBay-${VERSION}-macOS-${ARCH}.dmg"

echo "==> [1/5] Configuring & building Release (${ARCH})..."
cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="${QT_PREFIX}"
cmake --build "${BUILD_DIR}" --target appTraceBay --parallel "$(sysctl -n hw.ncpu)"

echo "==> [2/5] Staging ${APP_NAME} & bundling templates..."
rm -rf "${DMG_ROOT}" "${DMG_OUT}"
mkdir -p "${DMG_ROOT}"
cp -R "${BUILD_DIR}/appTraceBay.app" "${APP_BUNDLE}"

# Ensure clean display name in Info.plist
/usr/libexec/PlistBuddy -c "Set :CFBundleName TraceBay" "${APP_BUNDLE}/Contents/Info.plist" 2>/dev/null \
    || /usr/libexec/PlistBuddy -c "Add :CFBundleName string TraceBay" "${APP_BUNDLE}/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleDisplayName TraceBay" "${APP_BUNDLE}/Contents/Info.plist" 2>/dev/null \
    || /usr/libexec/PlistBuddy -c "Add :CFBundleDisplayName string TraceBay" "${APP_BUNDLE}/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set :NSHighResolutionCapable true" "${APP_BUNDLE}/Contents/Info.plist" 2>/dev/null \
    || /usr/libexec/PlistBuddy -c "Add :NSHighResolutionCapable bool true" "${APP_BUNDLE}/Contents/Info.plist"

# Bundle built-in STM32 project templates inside Contents/Resources/templates
if [ -d "${ROOT_DIR}/templates" ]; then
    mkdir -p "${APP_BUNDLE}/Contents/Resources/templates"
    cp -R "${ROOT_DIR}/templates/"* "${APP_BUNDLE}/Contents/Resources/templates/"
    find "${APP_BUNDLE}/Contents/Resources/templates" -name ".DS_Store" -delete
fi

echo "==> [3/5] Running macdeployqt..."
QML_SCAN_DIR="${DIST_DIR}/qml_scan"
rm -rf "${QML_SCAN_DIR}" "${APP_BUNDLE}/Contents/PlugIns/sqldrivers"
mkdir -p "${QML_SCAN_DIR}"
cp "${ROOT_DIR}"/*.qml "${QML_SCAN_DIR}/"
"${QT_PREFIX}/bin/macdeployqt" "${APP_BUNDLE}" \
    -qmldir="${QML_SCAN_DIR}" \
    -always-overwrite
rm -rf "${QML_SCAN_DIR}" "${APP_BUNDLE}/Contents/PlugIns/sqldrivers"

echo "==> [4/5] Ad-hoc signing ${APP_NAME}..."
codesign --force --deep --sign - "${APP_BUNDLE}"
codesign --verify --deep --strict "${APP_BUNDLE}"

echo "==> [5/5] Creating drag-to-Applications DMG..."
ln -s /Applications "${DMG_ROOT}/Applications"

hdiutil create \
    -volname "TraceBay" \
    -srcfolder "${DMG_ROOT}" \
    -ov \
    -format UDZO \
    -imagekey zlib-level=9 \
    "${DMG_OUT}"

hdiutil verify "${DMG_OUT}"
rm -rf "${DMG_ROOT}"
echo "==> Done! DMG created at: ${DMG_OUT}"
ls -lh "${DMG_OUT}"
