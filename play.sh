#!/usr/bin/env bash
# Terminal Retro Arcade v1.5.1 - Linux / macOS One-Line Bootstrap Launcher
# Usage:
#   curl -fsSL https://raw.githubusercontent.com/Equinox-HHan/Game_demo/main/play.sh | bash
#   ./play.sh [dino|snake|tetris|mario|shop|rank|sync|font|help]

set -euo pipefail

TARGET_VERSION="v1.5.1"
INSTALL_DIR="${HOME}/.local/bin"
INSTALLED_BIN="${INSTALL_DIR}/retro"
VERSION_FILE="${INSTALL_DIR}/.retro.version"
INSTALLED_VERSION="$(cat "${VERSION_FILE}" 2>/dev/null | tr -d '[:space:]' || true)"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" 2>/dev/null && pwd || pwd)"

OS_NAME="$(uname -s | tr '[:upper:]' '[:lower:]')"
ARCH_NAME="$(uname -m)"
case "${ARCH_NAME}" in
    x86_64|amd64) ARCH_TAG="x64" ;;
    arm64|aarch64) ARCH_TAG="arm64" ;;
    *) ARCH_TAG="${ARCH_NAME}" ;;
esac

DEFAULT_RELEASE_URL="https://github.com/Equinox-HHan/Game_demo/releases/download/${TARGET_VERSION}/retro-${OS_NAME}-${ARCH_TAG}"
RELEASE_URL="${RETRO_RELEASE_URL:-${DEFAULT_RELEASE_URL}}"

echo ""
echo "========================================================"
echo "   T E R M I N A L   R E T R O   A R C A D E   ${TARGET_VERSION}"
echo "========================================================"

mkdir -p "${INSTALL_DIR}"

validate_binary() {
    local bin_path="$1"
    local size_bytes
    size_bytes="$(wc -c < "${bin_path}" 2>/dev/null | tr -d '[:space:]' || echo 0)"
    if [ "${size_bytes:-0}" -lt 100000 ]; then
        return 1
    fi
    local magic
    magic="$(od -An -tx1 -N4 "${bin_path}" 2>/dev/null | tr -d '[:space:]' || true)"
    case "${magic}" in
        7f454c46|cffaedfe|cefaedfe|feedfacf|feedface|cafebabe|bebafeca)
            return 0
            ;;
        *)
            return 1
            ;;
    esac
}

build_from_source() {
    local src_root="$1"
    local cxx=""
    if command -v g++ >/dev/null 2>&1; then
        cxx="g++"
    elif command -v clang++ >/dev/null 2>&1; then
        cxx="clang++"
    else
        return 1
    fi

    echo "[BUILD] Compiling retro from local C++17 source using ${cxx}..."
    mkdir -p "${src_root}/build"
    if [ ! -f "${src_root}/build/sqlite3.o" ]; then
        cc -O2 -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION=1 \
            -c "${src_root}/src/db/sqlite3.c" -o "${src_root}/build/sqlite3.o"
    fi

    local extra_defs=()
    if [ -n "${RETRO_DEFAULT_CLOUD_URL:-}" ]; then
        extra_defs+=("-DRETRO_DEFAULT_CLOUD_URL=\"${RETRO_DEFAULT_CLOUD_URL}\"")
    fi

    local tmp_out
    tmp_out="$(mktemp "${INSTALL_DIR}/.retro.build.XXXXXX")"
    if ! "${cxx}" -std=c++17 -O2 ${extra_defs[@]+"${extra_defs[@]}"} \
        -I"${src_root}/src" -I"${src_root}/src/engine" -I"${src_root}/src/db" \
        -I"${src_root}/src/lobby" -I"${src_root}/src/games" \
        "${src_root}/src/main.cpp" \
        "${src_root}/src/engine/TerminalDriver.cpp" \
        "${src_root}/src/engine/TerminalCanvas.cpp" \
        "${src_root}/src/engine/UiTheme.cpp" \
        "${src_root}/src/engine/TerminalFont.cpp" \
        "${src_root}/src/engine/I18n.cpp" \
        "${src_root}/src/engine/RetroAudio.cpp" \
        "${src_root}/src/engine/KeyBindings.cpp" \
        "${src_root}/src/engine/GhostReplay.cpp" \
        "${src_root}/src/engine/GameplayConfig.cpp" \
        "${src_root}/src/engine/ShopSystem.cpp" \
        "${src_root}/src/ui/UiKit.cpp" \
        "${src_root}/src/ui/FontCheckOverlay.cpp" \
        "${src_root}/src/ui/SettingsOverlay.cpp" \
        "${src_root}/src/ui/ShopOverlay.cpp" \
        "${src_root}/src/ui/LeaderboardCenter.cpp" \
        "${src_root}/src/ui/ManualOverlay.cpp" \
        "${src_root}/src/ui/BossScreen.cpp" \
        "${src_root}/src/db/LocalDatabase.cpp" \
        "${src_root}/src/db/CloudSyncWorker.cpp" \
        "${src_root}/src/lobby/AsciiLobby.cpp" \
        "${src_root}/src/games/dino/DinoGame.cpp" \
        "${src_root}/src/games/snake/SnakeGame.cpp" \
        "${src_root}/src/games/tetris/TetrisGame.cpp" \
        "${src_root}/src/games/mario/LevelMap.cpp" \
        "${src_root}/src/games/mario/MarioGame.cpp" \
        "${src_root}/build/sqlite3.o" \
        -lpthread -ldl -o "${tmp_out}"; then
        rm -f "${tmp_out}"
        return 1
    fi
    chmod +x "${tmp_out}"
    mv -f "${tmp_out}" "${INSTALLED_BIN}"
    echo "[OK] Built and installed to ${INSTALLED_BIN}"
    return 0
}

if [ "${RETRO_FORCE_DOWNLOAD:-0}" != "1" ] && [ -x "${SCRIPT_DIR}/retro" ]; then
    echo "[LOCAL] Using local binary: ${SCRIPT_DIR}/retro"
    if [ ! "${SCRIPT_DIR}/retro" -ef "${INSTALLED_BIN}" ]; then
        tmp_cp="$(mktemp "${INSTALL_DIR}/.retro.cp.XXXXXX")"
        if ! cp -f "${SCRIPT_DIR}/retro" "${tmp_cp}" || ! chmod +x "${tmp_cp}" || ! mv -f "${tmp_cp}" "${INSTALLED_BIN}"; then
            rm -f "${tmp_cp}"
            exit 1
        fi
    fi
    printf '%s\n' "${TARGET_VERSION}" > "${VERSION_FILE}"
elif [ "${RETRO_FORCE_DOWNLOAD:-0}" != "1" ] && [ -f "${SCRIPT_DIR}/src/main.cpp" ] && build_from_source "${SCRIPT_DIR}"; then
    printf '%s\n' "${TARGET_VERSION}" > "${VERSION_FILE}"
elif [ ! -x "${INSTALLED_BIN}" ] || [ "${INSTALLED_VERSION}" != "${TARGET_VERSION}" ] || [ "${RETRO_FORCE_DOWNLOAD:-0}" = "1" ]; then
    if [ -x "${INSTALLED_BIN}" ] && [ "${RETRO_FORCE_DOWNLOAD:-0}" != "1" ]; then
        OLD_LABEL="${INSTALLED_VERSION:-legacy}"
        echo "[UPDATE] Upgrading retro (${OLD_LABEL} -> ${TARGET_VERSION})..."
    else
        echo "[FETCH] Downloading prebuilt binary (${OS_NAME}/${ARCH_TAG}, ${TARGET_VERSION})..."
    fi
    echo "        ${RELEASE_URL}"
    TMP_BIN="$(mktemp "${INSTALL_DIR}/.retro.dl.XXXXXX")"
    if ! curl -fsSL --connect-timeout 15 --max-time 60 "${RELEASE_URL}" -o "${TMP_BIN}" || ! validate_binary "${TMP_BIN}"; then
        rm -f "${TMP_BIN}"
        echo "[WARN] Failed to download a valid prebuilt binary."
        echo "       Tip: Clone the repo and run './play.sh' to compile from source, or set RETRO_RELEASE_URL."
        exit 1
    fi
    chmod +x "${TMP_BIN}"
    mv -f "${TMP_BIN}" "${INSTALLED_BIN}"
    printf '%s\n' "${TARGET_VERSION}" > "${VERSION_FILE}"
    echo "[OK] Installed ${TARGET_VERSION} to ${INSTALLED_BIN}"
else
    echo "[CACHE] Using installed binary (${INSTALLED_VERSION}): ${INSTALLED_BIN}"
fi

export PATH="${INSTALL_DIR}:${PATH}"

if [ "${RETRO_INSTALL_ONLY:-0}" = "1" ]; then
    echo "[READY] Installed! Run 'retro' to open the ASCII Art Lobby."
    exit 0
fi

echo "[TIP] Run 'retro font check' or 'retro font guide' for crisp font & lineHeight=1.0 tips."
echo "[LAUNCH] Starting Terminal Retro Arcade..."
exec "${INSTALLED_BIN}" "$@"
