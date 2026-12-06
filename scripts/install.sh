#!/usr/bin/env sh

#
# This script will install the latest pre-built yabi release from GitHub.
# Depends on curl, shasum, tar, cp, cut, mktemp.
#
# ARG1:   Directory in which to store the yabi binary; must be an absolute path.
#         Fallback: /usr/local/bin
#
# ARG2:   Directory in which to store the yabi man-page; must be an absolute path.
#         Fallback: /usr/local/share/man/man1
#
# Author: Åsmund Vikane
#   Date: 2024-02-13
#

set -eu

BIN_DIR="${1:-/usr/local/bin}"
MAN_DIR="${2:-/usr/local/share/man/man1}"

validate_dir() {
    label="$1"
    dir="$2"

    case "$dir" in
        /*) ;;
        *)
            echo "Error: ${label} target directory '${dir}' is not an absolute path." >&2
            exit 1
            ;;
    esac

    if [ ! -d "$dir" ]; then
        echo "Error: ${label} target directory '${dir}' does not exist." >&2
        exit 1
    fi

    if [ ! -w "$dir" ]; then
        echo "Error: User does not have write permission for ${label} target directory '${dir}'." >&2
        exit 1
    fi
}

validate_dir "Binary" "$BIN_DIR"
validate_dir "Man-page" "$MAN_DIR"

AUTHOR="ctrl0477"
NAME="yabi"
VERSION="10.0.2"
EXPECTED_HASH="120765215ca29003dfab43f334cd5f910fafd36cd9d133a267556e3b30b83547"

TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/${AUTHOR}-${NAME}-v${VERSION}-installer.XXXXXX")"
trap 'rm -rf "$TMP_DIR"' EXIT INT TERM

TARBALL="${TMP_DIR}/${NAME}-v${VERSION}.tar.gz"
curl --fail --location --output "$TARBALL" "https://github.com/${AUTHOR}/yabi/releases/download/v${VERSION}/${NAME}-v${VERSION}.tar.gz"
FILE_HASH="$(shasum -a 256 "$TARBALL" | cut -d " " -f 1)"

if [ "$FILE_HASH" = "$EXPECTED_HASH" ]; then
    echo "Hash verified. Preparing files.."
    tar -xzvf "$TARBALL" -C "$TMP_DIR"
    rm -f "${BIN_DIR}/${NAME}" "${MAN_DIR}/${NAME}.1"
    cp -v "${TMP_DIR}/archive/bin/${NAME}" "${BIN_DIR}/${NAME}"
    cp -v "${TMP_DIR}/archive/doc/${NAME}.1" "${MAN_DIR}/${NAME}.1"
    echo "Finished copying files.."
    echo ""
    echo "If you want yabi to be managed by launchd (start automatically upon login):"
    echo "  yabi --start-service"
    echo ""
    echo "When running as a launchd service logs will be found in:"
    echo "  /tmp/yabi_<user>.[out|err].log"
else
    echo "Hash does not match the expected value.. abort." >&2
    echo "Expected hash: $EXPECTED_HASH" >&2
    echo "  Actual hash: $FILE_HASH" >&2
    exit 1
fi
