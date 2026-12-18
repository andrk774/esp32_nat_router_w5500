#!/bin/sh
set -eu
cd "$(dirname "$0")"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
${CC:-cc} -std=c11 -Wall -Wextra -Werror -Icommon tests/rules.c common/rules.c -o "$work/rules"
"$work/rules"
python3 -B -m unittest discover -s tests
