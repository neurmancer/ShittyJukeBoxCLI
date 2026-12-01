#!/usr/bin/env bash

set -euo pipefail
cd -- "$(dirname -- "$0")"

if (( $# > 1 )); then
    printf 'Expected at most one option.\n' >&2
    exit 2
fi
case "${1:-}" in
    --help|-h)
        printf 'Usage: %s [--system | --system-clean | --help]\n' "$0"
        printf 'Install missing Fedora build dependencies, then build rp.\n'
        printf '  --system: build and install rp and its data.\n'
        printf '  --system-clean: remove the system installation and user data.\n'
        exit 0 ;;
    --system-clean) exec ./build.sh --system-clean ;;
    ''|--system) ;;
    *) printf 'Unknown option: %s\n' "$1" >&2; exit 2 ;;
esac

if ! command -v dnf >/dev/null 2>&1; then
    printf 'Fedora dependency installation requires dnf.\n' >&2
    exit 1
fi

install_packages() {
    printf 'Installing missing Fedora dependencies: %s\n' "$*"
    if (( EUID == 0 )); then
        dnf install "$@"
    else
        sudo dnf install "$@"
    fi
}

packages=()
command -v cc >/dev/null 2>&1 || packages+=(gcc)
command -v make >/dev/null 2>&1 || packages+=(make)
command -v pkg-config >/dev/null 2>&1 || packages+=(pkgconf-pkg-config)
if [[ ${1:-} == --system ]] && ! command -v sqlite3 >/dev/null 2>&1; then
    packages+=(sqlite)
fi
if (( ${#packages[@]} )); then
    install_packages "${packages[@]}"
fi

modules=(sqlite3 libavformat libavcodec libavutil libswresample libswscale sdl2 gio-2.0 json-glib-1.0)
packages=()
for module in "${modules[@]}"; do
    if ! pkg-config --exists "$module"; then
        packages+=("pkgconfig($module)")
    fi
done

find_lua() {
    local candidate
    for candidate in ${LUA_PACKAGE:+"$LUA_PACKAGE"} lua5.4 lua-5.4 lua-5.5 lua; do
        if pkg-config --atleast-version=5.4 "$candidate"; then
            LUA_PACKAGE=$candidate
            return 0
        fi
    done
    return 1
}
if ! find_lua; then
    packages+=(lua-devel)
fi
if (( ${#packages[@]} )); then
    install_packages "${packages[@]}"
fi
if ! find_lua; then
    printf 'Lua 5.4 or newer development files were not found by pkg-config.\n' >&2
    exit 1
fi
export LUA_PACKAGE

exec ./build.sh "$@"
