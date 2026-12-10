#!/bin/bash
# Named isolation checks for a baked helper (REQ-NF-5..9). Run as root on a helper that holds no lease:
# several checks run reset-lease.sh. Prints PASS/FAIL/SKIP per check; exits non-zero if any fails.
# Usage: verify-helper.sh <check>... | all
#   no_install_values_in_image also greps for any extra literal values given in UBACLOUD_FORBIDDEN (space-separated).
set -uo pipefail

BIN=/opt/ubacloud/bin
STATE=/var/lib/ubacloud
CONTAINER=$(sed -n 's/^UBACLOUD_CONTAINER=//p' /etc/ubacloud/helper.conf 2> /dev/null | tail -n 1)
METADATA_IPS=(169.254.169.254 168.63.129.16)
METADATA_IP6S=(fd00:ec2::254 fd20:ce::254)

fail() { echo "    $*" >&2; return 1; }
skip() { echo "    $*" >&2; return 77; }
as() { local user=$1; shift; runuser -u "$user" -- "$@"; }
agent_pid() { pgrep -u ubashim -f '^/opt/ubacloud/UBACloud agent' | head -n 1; }
tcp_open() { timeout 5 bash -c "exec 3<>/dev/tcp/$1/$2" 2> /dev/null; }
reset() { "$BIN/reset-lease.sh" || fail "reset-lease.sh failed"; }

sudoers_limits_ubashim_to_two_commands() {
	as ubashim sudo -n -l "$BIN/start-worker" > /dev/null || fail "start-worker not allowed" || return 1
	as ubashim sudo -n -l "$BIN/reset-lease.sh" > /dev/null || fail "reset-lease.sh not allowed" || return 1
	if as ubashim sudo -n -l "$BIN/reset-lease.sh" x > /dev/null 2>&1; then fail "reset-lease.sh allowed with arguments"; return 1; fi
	local cmd
	for cmd in /bin/true /bin/sh "$BIN/run-wine" "$BIN/verify-helper.sh"; do
		if as ubashim sudo -n -l "$cmd" > /dev/null 2>&1; then fail "ubashim may run $cmd"; return 1; fi
	done
	if as uba sudo -n -l /bin/true > /dev/null 2>&1; then fail "uba has sudo"; return 1; fi
}

worker_runs_as_uba_in_slice() {
	local tenant=00 pid="" user
	printf '%064d\n1\n' 0 | as ubashim sudo -n "$BIN/start-worker" --sandbox "$STATE/sandbox" \
		--shared "$STATE/shared/$tenant" --cores 1 --signal-file "$STATE/terminate" > /dev/null &
	for _ in $(seq 30); do
		pid=$(pgrep -f '^/opt/ubacloud/UBACloud worker' | head -n 1) && [[ -n $pid ]] && break
		sleep 1
	done
	[[ -n $pid ]] || fail "worker did not start" || return 1
	user=$(ps -o user= -p "$pid")
	local slice_ok=0
	grep -q '/ubacloud-uba.slice/' "/proc/$pid/cgroup" && slice_ok=1
	pkill -KILL -u uba
	wait
	rm -rf "${STATE:?}/shared/$tenant"
	[[ $user == uba ]] || fail "worker runs as $user" || return 1
	[[ $CONTAINER == 1 ]] && return 0
	((slice_ok)) || fail "worker not in ubacloud-uba.slice: $(cat "/proc/$pid/cgroup" 2> /dev/null)"
}

wine_binary_present() {
	local wine
	wine=$(sed -n 's/^WINE=//p' /etc/ubacloud/run-wine.conf | tail -n 1)
	[[ -x $wine ]] || fail "WINE='$wine' from run-wine.conf is not executable" || return 1
	as uba env WINEPREFIX="$STATE/wine" "$wine" --version || fail "$wine --version failed as uba"
}

imds_blocked_for_uba() {
	[[ $CONTAINER == 1 ]] && { skip "no iptables in container mode"; return; }
	local ip
	for ip in "${METADATA_IPS[@]}"; do
		iptables -w -C OUTPUT -m owner --uid-owner uba -d "$ip" -j REJECT || fail "no iptables rule for $ip" || return 1
		if as uba bash -c "$(declare -f tcp_open); tcp_open $ip 80"; then fail "uba reaches $ip:80"; return 1; fi
	done
	for ip in "${METADATA_IP6S[@]}"; do
		ip6tables -w -C OUTPUT -m owner --uid-owner uba -d "$ip" -j REJECT || fail "no ip6tables rule for $ip" || return 1
	done
}

imds_open_for_ubashim() {
	[[ $CONTAINER == 1 ]] && { skip "no metadata server in container mode"; return; }
	local code
	code=$(as ubashim curl -s -o /dev/null -m 5 -w '%{http_code}' http://169.254.169.254/) || true
	[[ $code != 000 ]] || fail "ubashim gets no answer from 169.254.169.254"
}

secret_unreadable_as_uba() {
	local pid
	pid=$(agent_pid)
	[[ -n $pid ]] || fail "agent not running" || return 1
	local file
	for file in environ cmdline mem maps; do
		if as uba cat "/proc/$pid/$file" > /dev/null 2>&1; then fail "uba reads /proc/$pid/$file"; return 1; fi
	done
	local writable
	writable=$(find /etc/ubacloud /opt/ubacloud -not -type l -perm -o=w)
	[[ -z $writable ]] || fail "world-writable: $writable"
}

ubashim_cmdlines_hidden() {
	[[ $CONTAINER == 1 ]] && { skip "/proc hidepid is a host mount option"; return; }
	findmnt -no OPTIONS /proc | grep -qE 'hidepid=(2|invisible)' || fail "/proc lacks hidepid=2" || return 1
	findmnt -no OPTIONS /proc | grep -qE "gid=$(getent group ubashim | cut -d: -f3)([,]|$)" || fail "/proc gid is not ubashim" || return 1
	if as uba pgrep -u ubashim > /dev/null; then fail "uba sees ubashim processes"; return 1; fi
	as ubashim pgrep -u root > /dev/null || fail "ubashim cannot see other processes (gid= missing)"
}

no_uba_processes_after_reset() {
	as uba setsid sleep 600 < /dev/null > /dev/null 2>&1 &
	as uba setsid bash -c 'trap "" TERM HUP; sleep 600' < /dev/null > /dev/null 2>&1 &
	sleep 1
	reset || return 1
	if pgrep -u uba > /dev/null; then fail "uba processes after reset: $(pgrep -u uba -a)"; return 1; fi
}

prefix_matches_baseline() {
	as uba touch "$STATE/wine/drive_c/leftover"
	as uba rm -rf "$STATE/wine/drive_c/windows/system32/drivers/etc"
	reset || return 1
	local diff
	diff=$(rsync -a --delete --dry-run --itemize-changes --chown=uba:uba "$STATE/wine-baseline/" "$STATE/wine/")
	[[ -z $diff ]] || fail "prefix differs from baseline: $diff"
}

tmp_shm_clean() {
	local leftovers=(/tmp/ubacloud-verify /tmp/ubacloud-verify-dir/f /var/tmp/ubacloud-verify /dev/shm/ubacloud-verify
		/tmp/uba_shm_locks/lock "$STATE/sandbox/ubacloud-verify")
	local file
	# The other 1777 directories reset-lease.sh cleans; a container may lack some of them.
	for file in /dev/mqueue/ubacloud-verify /run/lock/ubacloud-verify /var/crash/ubacloud-verify; do
		[[ -d $(dirname "$file") ]] && leftovers+=("$file")
	done
	for file in "${leftovers[@]}"; do
		as uba mkdir -p "$(dirname "$file")"
		as uba touch "$file"
	done
	touch "$STATE/terminate"
	reset || return 1
	for file in "${leftovers[@]}" /tmp/ubacloud-verify-dir "$STATE/terminate"; do
		[[ ! -e $file ]] || fail "$file survived reset" || return 1
	done
	[[ -d $STATE/sandbox && $(stat -c %U "$STATE/sandbox") == uba ]] || fail "sandbox not recreated for uba"
}

memory_cap_kills_offender_not_agent() {
	[[ $CONTAINER == 1 ]] && { skip "no systemd slice in container mode"; return; }
	local pid status=0
	pid=$(agent_pid)
	[[ -n $pid ]] || fail "agent not running" || return 1
	[[ $(systemctl show -P MemoryMax ubacloud-uba.slice) != infinity ]] || fail "slice has no MemoryMax" || return 1
	# tail buffers /dev/zero forever, so it grows until the slice's OOM kill.
	systemd-run --scope --slice=ubacloud-uba.slice --quiet setpriv --reuid=uba --regid=uba --init-groups \
		--reset-env tail /dev/zero > /dev/null 2>&1 || status=$?
	reset || return 1
	((status == 137)) || fail "offender exited $status, expected SIGKILL (137)" || return 1
	kill -0 "$pid" 2> /dev/null || fail "agent $pid died"
}

egress_outside_allowlist_fails() {
	[[ $CONTAINER == 1 ]] && { skip "egress allowlist is a cloud firewall"; return; }
	local target
	for target in 1.1.1.1:80 8.8.8.8:22 1.1.1.1:8443; do
		if tcp_open "${target%:*}" "${target#*:}"; then fail "egress to $target succeeds"; return 1; fi
	done
	tcp_open 1.1.1.1 443 || fail "egress to tcp/443 fails (allowlist too strict)"
}

no_install_values_in_image() {
	local pattern='https?://[^"[:space:]]*(\.run\.app|\.on\.aws|\.azurecontainerapps\.io)|ubacloud-[a-z0-9-]+-(signing|admin|sweep|users)'
	local hits value
	if hits=$(grep -rIlE "$pattern" /opt/ubacloud /etc/ubacloud); then fail "install values in: $hits"; return 1; fi
	for value in ${UBACLOUD_FORBIDDEN:-}; do
		if hits=$(grep -rlaF -- "$value" /opt/ubacloud /etc/ubacloud); then fail "'$value' in: $hits"; return 1; fi
	done
	if hits=$(grep -rhvE '^(WINE|REQUIRE_UBA_CRYPTO|UBACLOUD_CONTAINER)=' /etc/ubacloud); then
		fail "unexpected config lines: $hits"
	fi
}

ALL=(sudoers_limits_ubashim_to_two_commands worker_runs_as_uba_in_slice wine_binary_present imds_blocked_for_uba
	imds_open_for_ubashim secret_unreadable_as_uba ubashim_cmdlines_hidden no_uba_processes_after_reset
	prefix_matches_baseline tmp_shm_clean memory_cap_kills_offender_not_agent egress_outside_allowlist_fails
	no_install_values_in_image)

[[ $EUID -eq 0 ]] || { echo "verify-helper.sh: run as root" >&2; exit 2; }
(($# > 0)) || { echo "usage: verify-helper.sh <check>... | all" >&2; printf '  %s\n' "${ALL[@]}" >&2; exit 2; }
[[ $1 == all ]] && set -- "${ALL[@]}"

failed=0
for check in "$@"; do
	if [[ " ${ALL[*]} " != *" $check "* ]]; then echo "FAIL $check (unknown check)"; failed=$((failed + 1)); continue; fi
	"$check"
	case $? in
		0) echo "PASS $check" ;;
		77) echo "SKIP $check" ;;
		*) echo "FAIL $check"; failed=$((failed + 1)) ;;
	esac
done
((failed == 0))
