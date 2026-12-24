#!/bin/sh
# CI entry: runs all Bazel tests (unit tests, Runtime 1 link checks, dlopen +
# retro_get_system_info probe, zero duplicate library assertions, QEMU
# Cortex-A35 120-frame HLE BIOS smoke test, custom BIOS directory isolation,
# PipeWire + UID 20001 NoNewPrivs namespace E2E), builds dist/*.gzl +
# NOTICE.md + -source.tar, and runs host root + non-root GZL verification on
# ARM64 Linux.
set -eu

project=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
cd "$project"

export BAZEL=${BAZEL:-bazel}

if [ "$(cat /proc/sys/kernel/apparmor_restrict_unprivileged_userns 2>/dev/null || echo 0)" != 0 ]; then
    sudo sysctl -q -w kernel.apparmor_restrict_unprivileged_userns=0
fi

./scripts/dev.sh test
./scripts/dev.sh package
./scripts/dev.sh smoke
