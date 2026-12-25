#!/usr/bin/env bash
# Cross-compile Deskflow Peer and its lightweight local web control panel
# for Windows x86_64 from Linux.
# Reuses the installed MinGW Qt/OpenSSL toolchain and an existing Wine Qt shim.
# Only Qt build tools run under Wine; the packaged applications are not launched here.
#
#   JOBS=4 ./scripts/build-windows.sh
#   JOBS=4 BUILD_NSIS=1 ./scripts/build-windows.sh
#
# Defaults: build-peer-win/ and dist-peer/ (never build/ or build-win/).
# BUILD_DIR, DIST_ROOT, DESKFLOW_DIST and DESKFLOW_OUTFILE may be absolute or
# relative to the repository. No build directory or cache is deleted.
# Set CREATE_QT6_SHIM=1 only for the first-time creation of a missing Qt shim.
# Set QT_HOST_TOOLS_DIR to a host Qt prefix (for example /usr) when Wine Qt
# build tools are unavailable. A private host-tools shim is then created under
# BUILD_DIR; the target Qt installation and /opt are never modified.

set -euo pipefail

REPO_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
absolute_path() {
  case "$1" in
    /*) printf '%s\n' "$1" ;;
    *) printf '%s/%s\n' "$REPO_DIR" "$1" ;;
  esac
}

BUILD_DIR="$(absolute_path "${BUILD_DIR:-build-peer-win}")"
DIST_ROOT="$(absolute_path "${DIST_ROOT:-dist-peer}")"
DESKFLOW_DIST="$(absolute_path "${DESKFLOW_DIST:-$DIST_ROOT/windows}")"
DESKFLOW_OUTFILE="$(absolute_path "${DESKFLOW_OUTFILE:-$DIST_ROOT/DeskflowPeer-win64-setup.exe}")"
PORTABLE_ZIP="$DIST_ROOT/deskflow-peer-portable-win64.zip"
QT6_WIN_PREFIX="$(absolute_path "${QT6_WIN_PREFIX:-/opt/qt6-win64/6.7.2/mingw_64}")"
QT6_SHIM="$(absolute_path "${QT6_SHIM:-/opt/qt6-win64/6.7.2-shim/mingw_64}")"
OPENSSL_WIN_PREFIX="$(absolute_path "${OPENSSL_WIN_PREFIX:-/opt/openssl-win64}")"
QT_HOST_TOOLS_DIR="${QT_HOST_TOOLS_DIR:-}"
MINGW_BIN="$(absolute_path "${MINGW_BIN:-/usr/bin}")"
JOBS="${JOBS:-4}"

if [[ ! "$JOBS" =~ ^[1-9][0-9]*$ ]]; then
  printf 'ERROR: JOBS must be a positive integer (default: 4).\n' >&2
  exit 1
fi
for prefix in "$QT6_WIN_PREFIX" "$OPENSSL_WIN_PREFIX"; do
  if [[ ! -d "$prefix" ]]; then
    printf 'ERROR: Windows dependency prefix not found: %s\n' "$prefix" >&2
    exit 1
  fi
done

# Never replace an existing Qt installation or shim. Creation is opt-in.
if [[ ! -d "$QT6_SHIM" ]]; then
  if [[ "${CREATE_QT6_SHIM:-0}" != 1 ]]; then
    printf 'ERROR: Qt Wine shim not found: %s\nSet QT6_SHIM, or CREATE_QT6_SHIM=1 to create it once.\n' "$QT6_SHIM" >&2
    exit 1
  fi
  mkdir -p -- "$QT6_SHIM/bin"
  for f in "$QT6_WIN_PREFIX"/*; do
    base="${f##*/}"
    [[ "$base" == bin ]] && continue
    ln -s -- "$f" "$QT6_SHIM/$base"
  done
  for f in "$QT6_WIN_PREFIX/bin"/*; do
    base="${f##*/}"
    if [[ "$base" == *.exe ]]; then
      printf '#!/usr/bin/env bash\nexec wine %q "$@"\n' "$f" > "$QT6_SHIM/bin/$base"
      chmod +x -- "$QT6_SHIM/bin/$base"
    else
      ln -s -- "$f" "$QT6_SHIM/bin/$base"
    fi
  done
fi

# Reuse case-mismatch header shims; the toolchain also adds this directory to
# CMAKE_FIND_ROOT_PATH. BUILD_DIR is already absolute, including custom paths.
SHIM_INC="$BUILD_DIR/win-include"
mkdir -p -- "$SHIM_INC"
for h in Windows:windows WinSock2:winsock2 Psapi:psapi Shellapi:shellapi \
         Shlobj:shlobj Tlhelp32:tlhelp32 UserEnv:userenv Wtsapi32:wtsapi32; do
  up="${h%%:*}"; low="${h##*:}"
  if [[ ! -e "$SHIM_INC/$up.h" ]]; then
    printf '%s\n' "// Cross-compile shim: mingw ships only lowercase <$low.h>." \
      "#ifndef _${up}_H_SHIM_" "#define _${up}_H_SHIM_" "#include <$low.h>" '#endif' \
      > "$SHIM_INC/$up.h"
  fi
done
if [[ ! -e "$SHIM_INC/verrsrc.h" ]]; then
  printf '%s\n' '// Cross-compile shim: constants live in winver.h on mingw.' \
    '#ifndef _VERRSRC_H_SHIM_' '#define _VERRSRC_H_SHIM_' '#include <winver.h>' '#endif' \
    > "$SHIM_INC/verrsrc.h"
fi
export DESKFLOW_WINDOWS_SHIM="$SHIM_INC"

QT_HOST_TOOL_FLAGS=()
if [[ -n "$QT_HOST_TOOLS_DIR" ]]; then
  QT_HOST_TOOLS_DIR="$(absolute_path "$QT_HOST_TOOLS_DIR")"
  if [[ ! -d "$QT_HOST_TOOLS_DIR" ]]; then
    printf 'ERROR: QT_HOST_TOOLS_DIR not found: %s\n' "$QT_HOST_TOOLS_DIR" >&2
    exit 1
  fi

  HOST_CMAKE_ROOT="$QT_HOST_TOOLS_DIR/lib/cmake"
  if [[ ! -d "$HOST_CMAKE_ROOT/Qt6CoreTools" ]]; then
    HOST_CMAKE_ROOT=""
    while IFS= read -r candidate; do
      HOST_CMAKE_ROOT="${candidate%/Qt6CoreTools}"
      break
    done < <(find "$QT_HOST_TOOLS_DIR/lib" -mindepth 2 -maxdepth 4 -type d \
      -path '*/cmake/Qt6CoreTools' -print -quit)
  fi
  if [[ -z "$HOST_CMAKE_ROOT" || ! -d "$HOST_CMAKE_ROOT/Qt6GuiTools" ||
        ! -d "$HOST_CMAKE_ROOT/Qt6WidgetsTools" || ! -d "$HOST_CMAKE_ROOT/Qt6LinguistTools" ]]; then
    printf 'ERROR: QT_HOST_TOOLS_DIR must contain Qt6CoreTools, Qt6GuiTools, Qt6WidgetsTools and Qt6LinguistTools CMake packages.\n' >&2
    exit 1
  fi
  if [[ ! -d "$QT_HOST_TOOLS_DIR/lib/qt6" || ! -d "$QT_HOST_TOOLS_DIR/include" ||
        ! -d "$QT_HOST_TOOLS_DIR/bin" ]]; then
    printf 'ERROR: QT_HOST_TOOLS_DIR must contain bin, lib/qt6 and include.\n' >&2
    exit 1
  fi

  HOST_CMAKE_REL="$(realpath --relative-to="$QT_HOST_TOOLS_DIR/lib" "$HOST_CMAKE_ROOT")"
  if [[ "$HOST_CMAKE_REL" == ../* || "$HOST_CMAKE_REL" == ".." ]]; then
    printf 'ERROR: Qt host CMake packages must be below %s/lib.\n' "$QT_HOST_TOOLS_DIR" >&2
    exit 1
  fi
  QT_HOST_TOOLS_SHIM="$BUILD_DIR/qt-host-tools"
  QT_HOST_TOOLS_CMAKE="$QT_HOST_TOOLS_SHIM/lib/$HOST_CMAKE_REL"
  mkdir -p -- "$QT_HOST_TOOLS_CMAKE"
  ln -sfn -- "$QT_HOST_TOOLS_DIR/lib/qt6" "$QT_HOST_TOOLS_SHIM/lib/qt6"
  ln -sfn -- "$QT_HOST_TOOLS_DIR/include" "$QT_HOST_TOOLS_SHIM/include"
  ln -sfn -- "$QT_HOST_TOOLS_DIR/bin" "$QT_HOST_TOOLS_SHIM/bin"
  for package in Qt6CoreTools Qt6GuiTools Qt6WidgetsTools Qt6LinguistTools; do
    if [[ -e "$QT_HOST_TOOLS_CMAKE/$package" || -L "$QT_HOST_TOOLS_CMAKE/$package" ]]; then
      rm -r -- "$QT_HOST_TOOLS_CMAKE/$package"
    fi
    cp -a -- "$HOST_CMAKE_ROOT/$package" "$QT_HOST_TOOLS_CMAKE/$package"
  done
  QT_HOST_TOOL_FLAGS=(
    -DQT_NO_FIND_HOST_TOOLS_PATH_MANIPULATION=ON
    -DQT_NO_PACKAGE_VERSION_CHECK=TRUE
    -DQT_NO_PACKAGE_VERSION_INCOMPATIBLE_WARNING=TRUE
    -DQt6CoreTools_DIR="$QT_HOST_TOOLS_CMAKE/Qt6CoreTools"
    -DQt6GuiTools_DIR="$QT_HOST_TOOLS_CMAKE/Qt6GuiTools"
    -DQt6WidgetsTools_DIR="$QT_HOST_TOOLS_CMAKE/Qt6WidgetsTools"
    -DQt6LinguistTools_DIR="$QT_HOST_TOOLS_CMAKE/Qt6LinguistTools"
  )
  printf 'Using host Qt build tools from %s (private shim: %s)\n' \
    "$QT_HOST_TOOLS_DIR" "$QT_HOST_TOOLS_SHIM"
fi

cmake -S "$REPO_DIR" -B "$BUILD_DIR" \
  -G Ninja \
  -DCMAKE_MAKE_PROGRAM=ninja \
  -DCMAKE_TOOLCHAIN_FILE="$REPO_DIR/cmake/toolchains/mingw-w64-x86_64.cmake" \
  -DMINGW_BIN="$MINGW_BIN" \
  -DCMAKE_PREFIX_PATH="$QT6_SHIM;$OPENSSL_WIN_PREFIX" \
  -DQt6_DIR="$QT6_SHIM/lib/cmake/Qt6" \
  -DOPENSSL_ROOT_DIR="$OPENSSL_WIN_PREFIX" \
  -DBUILD_PEER_ONLY=ON \
  -DBUILD_TESTS=OFF \
  -DBUILD_INSTALLER=OFF \
  -DBUILD_X11_SUPPORT=OFF \
  -DCMAKE_BUILD_TYPE=Release \
  "${QT_HOST_TOOL_FLAGS[@]}"

cmake --build "$BUILD_DIR" --target deskflow-core deskflow-peer-ui app_translations --parallel "$JOBS"

# Explicit bundle/ZIP inputs, not a recursive copy of a build or runtime
# directory: private peer profiles, certificates and settings are never packed.
mkdir -p -- "$DESKFLOW_DIST/platforms" "$DESKFLOW_DIST/tls" \
  "$DESKFLOW_DIST/translations" "$DIST_ROOT"
BUNDLE_FILES=()
copy_bundle_file() {
  local source="$1" name="${2:-${1##*/}}"
  cp -L -- "$source" "$DESKFLOW_DIST/$name"
  BUNDLE_FILES+=("$name")
}

copy_bundle_file "$BUILD_DIR/bin/deskflow-peer.exe"
copy_bundle_file "$BUILD_DIR/bin/deskflow-peer-ui.exe"
for dll in Qt6Core.dll Qt6Network.dll Qt6Gui.dll Qt6Widgets.dll \
           libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll; do
  copy_bundle_file "$QT6_WIN_PREFIX/bin/$dll"
done
# These -x64 names occur in the PE imports and must not be omitted from NSIS.
for dll in libssl-3-x64.dll libcrypto-3-x64.dll; do
  copy_bundle_file "$OPENSSL_WIN_PREFIX/bin/$dll"
done
for dll in libssl-3.dll libcrypto-3.dll; do
  if [[ -f "$OPENSSL_WIN_PREFIX/bin/$dll" ]]; then
    copy_bundle_file "$OPENSSL_WIN_PREFIX/bin/$dll"
  fi
done

# The web panel opens in the system browser, and the core still uses
# QApplication. Qt's TLS backends are needed for QSslCertificate parsing too.
copy_bundle_file "$QT6_WIN_PREFIX/plugins/platforms/qwindows.dll" platforms/qwindows.dll
for plugin in qopensslbackend.dll qcertonlybackend.dll; do
  copy_bundle_file "$QT6_WIN_PREFIX/plugins/tls/$plugin" "tls/$plugin"
done
printf '[Paths]\nPlugins=.\nTranslations=translations\n' > "$DESKFLOW_DIST/qt.conf"
BUNDLE_FILES+=(qt.conf)

shopt -s nullglob
app_translations=("$BUILD_DIR"/translations/*.qm)
if (( ${#app_translations[@]} == 0 )); then
  printf 'ERROR: No built application translations in %s/translations\n' "$BUILD_DIR" >&2
  exit 1
fi
qt_translations=("$QT6_WIN_PREFIX"/translations/*.qm)
for f in "${app_translations[@]}" "${qt_translations[@]}"; do
  copy_bundle_file "$f" "translations/${f##*/}"
done
shopt -u nullglob
copy_bundle_file "$REPO_DIR/LICENSE"
copy_bundle_file "$REPO_DIR/LICENSES/LicenseRef-OpenSSL-Exception.txt" LICENSE_EXCEPTION
copy_bundle_file "$REPO_DIR/PEER_MODE.md"
copy_bundle_file "$REPO_DIR/ACKNOWLEDGEMENTS.md"
mkdir -p -- "$DESKFLOW_DIST/LICENSES"
for notice in "$REPO_DIR"/LICENSES/*.txt; do
  copy_bundle_file "$notice" "LICENSES/${notice##*/}"
done

# cmake recreates the archive from this allowlist; stale ZIP entries and any
# unrelated files in a reused bundle directory cannot leak into the package.
(
  cd -- "$DESKFLOW_DIST"
  cmake -E tar cf "$PORTABLE_ZIP" --format=zip -- "${BUNDLE_FILES[@]}"
)

if [[ "${BUILD_NSIS:-0}" == 1 ]]; then
  mkdir -p -- "$(dirname -- "$DESKFLOW_OUTFILE")"
  export DESKFLOW_REPO="$REPO_DIR" DESKFLOW_DIST DESKFLOW_OUTFILE
  version="$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$BUILD_DIR/CMakeCache.txt")"
  makensis "-DPEER_VERSION=$version" "$REPO_DIR/scripts/deskflow.nsi"
fi

printf '\nWindows peer build complete (nothing was installed or started):\n'
printf '  executable: %s/deskflow-peer.exe\n  bundle:     %s/\n  ZIP:        %s\n' \
  "$DESKFLOW_DIST" "$DESKFLOW_DIST" "$PORTABLE_ZIP"
if [[ "${BUILD_NSIS:-0}" == 1 ]]; then
  printf '  installer:  %s\n' "$DESKFLOW_OUTFILE"
else
  printf '  Optional installer: rerun with BUILD_NSIS=1, or run makensis with\n'
  printf '    DESKFLOW_DIST=%q DESKFLOW_REPO=%q DESKFLOW_OUTFILE=%q\n' \
    "$DESKFLOW_DIST" "$REPO_DIR" "$DESKFLOW_OUTFILE"
fi
