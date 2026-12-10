#!/bin/bash
# Bakes a UBACloud helper on Ubuntu 24.04 (noble). Run as root on the image builder, never on a live helper.
# Usage: bake.sh [publish-dir]
#   publish-dir  self-contained linux-x64 publish of UBACloud (build-agent.sh); default: already in /opt/ubacloud
# Environment:
#   WINE_VERSION        WineHQ stable package version (default 10.0.0.0~noble-1)
#   UBACLOUD_CONTAINER  1 = dev container: skip systemd units, fstab and iptables
#   REQUIRE_UBA_CRYPTO  false = run-wine also starts UbaAgent.exe without -crypto= (unencrypted shader compiles);
#                       anything else, or unset, keeps it strict (Packer variable require_uba_crypto)
# The image holds no install-specific value; the agent reads broker URL and install from instance metadata.
set -euo pipefail

WINE_VERSION=${WINE_VERSION:-10.0.0.0~noble-1}
UBACLOUD_CONTAINER=${UBACLOUD_CONTAINER:-0}
[[ ${REQUIRE_UBA_CRYPTO:-} == false ]] || REQUIRE_UBA_CRYPTO=true
PUBLISH_DIR=${1:-/opt/ubacloud}
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

die() { echo "bake.sh: $*" >&2; exit 1; }

[[ $EUID -eq 0 ]] || die "run as root"
# shellcheck source=/dev/null
. /etc/os-release
[[ $VERSION_CODENAME == noble ]] || die "Ubuntu 24.04 (noble) required, found $PRETTY_NAME"
[[ -x $PUBLISH_DIR/UBACloud ]] || die "$PUBLISH_DIR/UBACloud missing; pass the build-agent.sh publish output"

export DEBIAN_FRONTEND=noninteractive

# --- packages: WineHQ stable pinned, xvfb for wineboot, sudo for the two-command rule ---
dpkg --add-architecture i386
apt-get update
apt-get install -y --no-install-recommends ca-certificates curl gnupg sudo xvfb xauth rsync iptables procps util-linux
install -d -m 0755 /etc/apt/keyrings
curl -fsSL https://dl.winehq.org/wine-builds/winehq.key -o /etc/apt/keyrings/winehq-archive.key
curl -fsSL "https://dl.winehq.org/wine-builds/ubuntu/dists/$VERSION_CODENAME/winehq-$VERSION_CODENAME.sources" \
	-o "/etc/apt/sources.list.d/winehq-$VERSION_CODENAME.sources"
apt-get update
apt-get install -y --install-recommends \
	"winehq-stable=$WINE_VERSION" "wine-stable=$WINE_VERSION" \
	"wine-stable-amd64=$WINE_VERSION" "wine-stable-i386:i386=$WINE_VERSION"
apt-mark hold winehq-stable wine-stable wine-stable-amd64 wine-stable-i386:i386

WINE=$(command -v wine64 || command -v wine) || die "neither wine64 nor wine on PATH after installing WineHQ $WINE_VERSION"
WINESERVER=$(dirname "$(readlink -f "$WINE")")/wineserver
[[ -x $WINESERVER ]] || WINESERVER=$(command -v wineserver) || die "wineserver not found"

# --- users: ubashim runs the agent, uba runs lease code ---
for user in ubashim uba; do
	id -u "$user" > /dev/null 2>&1 || useradd --system --user-group --home-dir /nonexistent --no-create-home --shell /usr/sbin/nologin "$user"
done
# Lease code must not persist through cron or at.
for deny in /etc/cron.deny /etc/at.deny; do
	grep -qx uba "$deny" 2> /dev/null || echo uba >> "$deny"
done

# --- /opt/ubacloud: agent publish and helper scripts, root-owned ---
if [[ $(readlink -f "$PUBLISH_DIR") != /opt/ubacloud ]]; then
	install -d -o root -g root -m 0755 /opt/ubacloud
	rsync -a --delete --chown=root:root --exclude=/bin "$PUBLISH_DIR"/ /opt/ubacloud/
fi
chown -R root:root /opt/ubacloud
chmod -R go-w /opt/ubacloud
install -d -o root -g root -m 0755 /opt/ubacloud/bin
install -o root -g root -m 0755 "$HERE"/files/start-worker /opt/ubacloud/bin/start-worker
install -o root -g root -m 0755 "$HERE"/files/run-wine /opt/ubacloud/bin/run-wine
install -o root -g root -m 0755 "$HERE"/files/reset-lease.sh /opt/ubacloud/bin/reset-lease.sh
install -o root -g root -m 0755 "$HERE"/files/verify-helper.sh /opt/ubacloud/bin/verify-helper.sh

# --- /etc/ubacloud: root-owned config read by start-worker and run-wine ---
install -d -o root -g root -m 0755 /etc/ubacloud
printf 'WINE=%s\nREQUIRE_UBA_CRYPTO=%s\n' "$WINE" "$REQUIRE_UBA_CRYPTO" > /etc/ubacloud/run-wine.conf
printf 'UBACLOUD_CONTAINER=%s\n' "$UBACLOUD_CONTAINER" > /etc/ubacloud/helper.conf
chmod 0644 /etc/ubacloud/run-wine.conf /etc/ubacloud/helper.conf

install -o root -g root -m 0440 "$HERE"/files/ubacloud-sudoers /etc/sudoers.d/ubacloud
visudo -c -q -f /etc/sudoers.d/ubacloud || die "sudoers rule rejected by visudo"

# --- /var/lib/ubacloud: ubashim writes the signal file, uba owns sandbox, shared CAS and prefix ---
install -d -o root -g ubashim -m 0775 /var/lib/ubacloud
install -d -o uba -g uba -m 0700 /var/lib/ubacloud/sandbox /var/lib/ubacloud/shared /var/lib/ubacloud/wine

# Bake the prefix at its live path (Wine records it), then keep a root-owned copy as the baseline
# so lease code cannot alter what reset-lease.sh restores.
runuser -u uba -- env WINEPREFIX=/var/lib/ubacloud/wine WINEDEBUG=-all WINEDLLOVERRIDES=mscoree,mshtml= \
	xvfb-run -a "$WINE" wineboot --init
runuser -u uba -- env WINEPREFIX=/var/lib/ubacloud/wine "$WINESERVER" -w
rsync -a --delete --chown=root:root /var/lib/ubacloud/wine/ /var/lib/ubacloud/wine-baseline/
chmod 0700 /var/lib/ubacloud/wine-baseline

if [[ $UBACLOUD_CONTAINER != 1 ]]; then
	install -o root -g root -m 0644 "$HERE"/files/ubacloud-agent.service /etc/systemd/system/ubacloud-agent.service
	install -o root -g root -m 0644 "$HERE"/files/ubacloud-uba.slice /etc/systemd/system/ubacloud-uba.slice
	install -o root -g root -m 0644 "$HERE"/files/ubacloud-iptables.service /etc/systemd/system/ubacloud-iptables.service
	systemctl daemon-reload
	systemctl enable ubacloud-iptables.service ubacloud-agent.service
	# uba must not see ubashim's processes or command lines.
	grep -qE '^proc[[:space:]]+/proc[[:space:]]' /etc/fstab \
		|| echo 'proc /proc proc defaults,hidepid=2,gid=ubashim 0 0' >> /etc/fstab
fi

/opt/ubacloud/bin/reset-lease.sh
echo "bake.sh: helper baked (Wine $WINE_VERSION at $WINE)"
