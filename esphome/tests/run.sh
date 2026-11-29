#!/bin/sh
set -eu
test_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
test_build=$(mktemp -d "${TMPDIR:-/tmp}/haier-appliance-tests.XXXXXX")
trap 'rm -rf "$test_build"' EXIT HUP INT TERM
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -pedantic \
  -fsanitize=address,undefined -g \
  -I"$test_dir/stubs" -I"$test_dir/../components/haier_appliance" \
  "$test_dir/runtime_test.cpp" "$test_dir/../components/haier_appliance/haier_appliance.cpp" \
  -o "$test_build/runtime_test"
"$test_build/runtime_test"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -pedantic \
  -fsanitize=address,undefined -g -DUSE_LIBRETINY \
  -I"$test_dir/uart_guard_stubs" -I"$test_dir/stubs" -I"$test_dir/../components/haier_appliance" \
  "$test_dir/uart_guard_test.cpp" -o "$test_build/uart_guard_test"
"$test_build/uart_guard_test"
