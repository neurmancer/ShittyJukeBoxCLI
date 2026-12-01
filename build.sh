#!/usr/bin/env bash

set -euo pipefail

cd -- "$(dirname -- "$0")"

usage() {
    printf 'Usage: %s [--system | --system-clean | --help]\n' "$0"
    printf '  No option: build the jukebox.\n'
    printf '  --system: install /usr/local/bin/rp and seed databases/config in $HOME/.rp.\n'
    printf '            Install the manual in /usr/local/share/man/man1.\n'
    printf '  --system-clean: remove the installed player, manual, and ALL user data in $HOME/.rp.\n'
    printf '                  Includes downloaded songs, catalogs, playlists, sessions, and config.\n'
}

if (( $# == 0 )); then
    exec make
fi
if (( $# != 1 )); then
    usage >&2
    exit 2
fi
case "$1" in
    --help|-h) usage; exit 0 ;;
    --system|--system-clean) ;;
    *) usage >&2; exit 2 ;;
esac

as_root() {
    if (( EUID == 0 )); then
        "$@"
    elif command -v sudo >/dev/null 2>&1; then
        sudo -- "$@"
    else
        printf 'Root privileges are required for this step; install sudo or run this action as root.\n' >&2
        exit 1
    fi
}

# Sudo gets the system files; the human who invoked it gets their own shit.
rp_home=${HOME:?HOME must identify the user receiving the installation}
rp_uid=$(id -u)
rp_gid=$(id -g)
if (( EUID == 0 )) && [[ -n "${SUDO_USER:-}" && "$SUDO_USER" != root ]]; then
    rp_account=$(getent passwd -- "$SUDO_USER")
    IFS=: read -r _ _ rp_uid rp_gid _ rp_home _ <<< "$rp_account"
fi
if [[ "$rp_home" != /* ]]; then
    printf 'Cannot manage user data: home directory must be absolute.\n' >&2
    exit 1
fi
rp_home=$(cd -- "$rp_home" && pwd -P)
if [[ "$rp_home" == / ]]; then
    printf 'Refusing to use the filesystem root as a user home.\n' >&2
    exit 1
fi
rp_data="$rp_home/.rp"

if [[ "$1" == --system-clean ]]; then
    printf 'Removing /usr/local/bin/rp and /usr/local/share/man/man1/rp.1\n'
    printf 'Removing ALL jukebox data in %s (including downloaded songs).\n' "$rp_data"
    as_root rm -f -- /usr/local/bin/rp /usr/local/share/man/man1/rp.1
    rm -rf -- "$rp_data"
    printf 'System installation and user data removed. Project files and shared dependencies kept.\n'
    exit 0
fi

# These are the dependencies of the player target, not the optional song importer.
lua_package=${LUA_PACKAGE:-lua5.4}
modules=(sqlite3 libavformat libavcodec libavutil libswresample libswscale sdl2 "$lua_package" gio-2.0 json-glib-1.0)
missing=()
check_dependencies() {
    missing=()
    local command_name module
    for command_name in cc make pkg-config install; do
        if ! command -v "$command_name" >/dev/null 2>&1; then
            missing+=("$command_name")
        fi
    done
    if ! command -v sqlite3 >/dev/null 2>&1; then
        missing+=(sqlite3-cli)
    fi
    for module in "${modules[@]}"; do
        if ! command -v pkg-config >/dev/null 2>&1 || ! pkg-config --exists "$module"; then
            missing+=("$module")
        fi
    done
}

check_dependencies
if (( ${#missing[@]} )); then
    printf 'Missing dependencies: %s\n' "${missing[*]}"
    ID=unknown
    ID_LIKE=
    if [[ -r /etc/os-release ]]; then
        . /etc/os-release
    fi
    case " $ID $ID_LIKE " in
        *' arch '*) manager=pacman ;;
        *' debian '*|*' ubuntu '*) manager=apt-get ;;
        *)
            printf 'Automatic dependency installation supports Arch and Debian/Ubuntu.\nInstall the missing dependencies above, then rerun --system.\n' >&2
            exit 1
            ;;
    esac
    packages=()
    for dependency in "${missing[@]}"; do
        case "$manager:$dependency" in
            pacman:cc) package=gcc ;;
            apt-get:cc) package=build-essential ;;
            *:make) package=make ;;
            pacman:pkg-config) package=pkgconf ;;
            apt-get:pkg-config) package=pkg-config ;;
            *:install) package=coreutils ;;
            pacman:sqlite3-cli) package=sqlite ;;
            apt-get:sqlite3-cli) package=sqlite3 ;;
            pacman:sqlite3) package=sqlite ;;
            apt-get:sqlite3) package=libsqlite3-dev ;;
            pacman:libav*|pacman:libsw*) package=ffmpeg ;;
            apt-get:libav*|apt-get:libsw*) package="$dependency-dev" ;;
            pacman:sdl2) package=sdl2-compat ;;
            apt-get:sdl2) package=libsdl2-dev ;;
            pacman:gio-2.0) package=glib2 ;;
            apt-get:gio-2.0) package=libglib2.0-dev ;;
            pacman:json-glib-1.0) package=json-glib ;;
            apt-get:json-glib-1.0) package=libjson-glib-dev ;;
            pacman:"$lua_package") package=lua54 ;;
            apt-get:"$lua_package") package=liblua5.4-dev ;;
        esac
        # Several FFmpeg modules share one Arch package.
        if [[ " ${packages[*]-} " != *" $package "* ]]; then
            packages+=("$package")
        fi
    done
    if [[ "$manager" == pacman ]]; then
        as_root pacman -S --needed "${packages[@]}"
    else
        as_root apt-get update
        as_root apt-get install "${packages[@]}"
    fi
    check_dependencies
    if (( ${#missing[@]} )); then
        printf 'Dependencies still unavailable after installation: %s\n' "${missing[*]}" >&2
        exit 1
    fi
fi

project_dir=$PWD
build_dir=$(mktemp -d)
trap 'rm -rf -- "$build_dir"' EXIT

printf 'Dependencies ready. Building rp...\n'
# A separate output prevents the system defaults from leaking into local builds.
make TARGET="$build_dir/rp" CPPFLAGS="${CPPFLAGS:-} -DRP_SYSTEM_INSTALL" "$build_dir/rp"
install -d -m700 -o "$rp_uid" -g "$rp_gid" -- "$rp_data" "$rp_data/config"
for database in jukebox.db playlists.db; do
    if [[ -e "$rp_data/$database" || -L "$rp_data/$database" ]]; then
        printf 'Keeping %s\n' "$rp_data/$database"
        continue
    fi
    if [[ -f "$project_dir/$database" ]]; then
        # SQLite backup includes committed WAL data even while the player is open.
        (cd -- "$build_dir"; sqlite3 "$project_dir/$database" '.timeout 5000' ".backup $database")
    else
        sqlite3 "$build_dir/$database" 'VACUUM;'
    fi
    install -m600 -o "$rp_uid" -g "$rp_gid" -- "$build_dir/$database" "$rp_data/$database"
done
# Copy every configuration file, preserving directory structure and user edits.
while IFS= read -r -d '' config_file; do
    relative=${config_file#config/}
    destination="$rp_data/config/$relative"
    if [[ ! -e "$destination" && ! -L "$destination" ]]; then
        install -d -m700 -o "$rp_uid" -g "$rp_gid" -- "${destination%/*}"
        install -m600 -o "$rp_uid" -g "$rp_gid" -- "$config_file" "$destination"
    fi
done < <(find config -type f -print0)
as_root install -Dm755 -- "$build_dir/rp" /usr/local/bin/rp
as_root install -Dm644 -- "$project_dir/man/rp.1" /usr/local/share/man/man1/rp.1
printf 'Installed /usr/local/bin/rp\n'
printf 'Installed /usr/local/share/man/man1/rp.1; read with man 1 rp\n'
printf 'User databases and config: %s\n' "$rp_data"
printf 'Run rp from any directory; --db and --config override these defaults.\n'
