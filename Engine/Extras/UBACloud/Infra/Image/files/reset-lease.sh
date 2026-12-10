#!/bin/bash
# Returns the helper to its baked state between leases (REQ-NF-7). Runs as root through sudo
# and takes no arguments. A non-zero exit makes the agent retire the helper.
set -euo pipefail

if (($# != 0)); then
	echo "usage: reset-lease.sh (no arguments)" >&2
	exit 2
fi

# Kill first so no uba process can race the deletions below (symlink swaps); repeat because
# wineserver and its children can respawn or linger for a moment.
for _ in 1 2 3 4 5; do
	pkill -KILL -u uba || true
	pgrep -u uba > /dev/null || break
	sleep 1
done
if pgrep -u uba > /dev/null; then
	echo "reset-lease.sh: uba processes survived SIGKILL" >&2
	exit 1
fi

rsync -a --delete --chown=uba:uba /var/lib/ubacloud/wine-baseline/ /var/lib/ubacloud/wine/

rm -rf /var/lib/ubacloud/sandbox
install -d -o uba -g uba -m 0700 /var/lib/ubacloud/sandbox

find /tmp /var/tmp -mindepth 1 -user uba -prune -exec rm -rf {} +
# The other 1777 directories on Ubuntu 24.04; a container may lack some of them.
for dir in /dev/mqueue /run/lock /var/crash; do
	if [[ -d $dir ]]; then
		find "$dir" -mindepth 1 -user uba -prune -exec rm -rf {} +
	fi
done
rm -rf /tmp/uba_shm_locks
find /dev/shm -mindepth 1 -maxdepth 1 -exec rm -rf {} +
rm -f /var/lib/ubacloud/terminate
