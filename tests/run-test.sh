#!/usr/bin/env bash
# Runs a single test function in a fresh repository.
# Usage: run-test.sh <path to git-list-fixes> <test file> <test function>
#
# Any failing command, including those that prepare the repository, fails the test.

set -euo pipefail

tool=$1
test_file=$2
test_function=$3

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
source "$test_file"

isolate_git
new_repo repo
"$test_function"
