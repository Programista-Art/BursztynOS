#!/usr/bin/env bash
# Zachowana dawna nazwa launchera. Tryby BIOS i ISO z GRUB zostaly wycofane (docs/brb/bpr-grub-decommission.md);
# jedyny launcher Linux/macOS to rununix_virtio_latest.sh. Opcje i numery trybow przechodza bez zmian.
set -u
echo "rununix.sh: uruchamiam rununix_virtio_latest.sh (BPR, UEFI)." >&2
exec "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/rununix_virtio_latest.sh" "$@"
