#!/usr/bin/env bash
set -eu

target="${1:-build}"
if [ "$#" -gt 0 ]; then
    shift
fi

case "$target" in
    build|release|debug|static|test|clean)
        ;;
    *)
        echo "Usage: $0 [build|release|debug|static|test|clean] [make arguments...]" >&2
        exit 2
        ;;
esac

if [ "$target" = "release" ]; then
    target="build"
fi

exec make "$target" "$@"
