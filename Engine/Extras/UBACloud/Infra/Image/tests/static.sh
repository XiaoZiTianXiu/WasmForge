#!/bin/bash
# Static checks for the helper image scripts. Needs no root, Wine, systemd or network:
# wine64, systemd-run, setpriv and pkill are stubs on PATH.
# Usage: static.sh [test-name...]
set -uo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
IMAGE=$(dirname "$HERE")
FILES=$IMAGE/files
AGENT=$(cd "$IMAGE/../.." && pwd)/UBACloud/Agent
SCRIPTS=(bake.sh files/start-worker files/run-wine files/reset-lease.sh files/verify-helper.sh tests/static.sh)

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

fail() { echo "    $*" >&2; return 1; }

csharp_const() { sed -n "s/.*const string $1 = \"\(.*\)\";.*/\1/p" "$2"; }

# Writes a logging stub for each named command into $TMP/bin.
stub() {
	mkdir -p "$TMP/bin"
	local name
	for name in "$@"; do
		# shellcheck disable=SC2016 # the stub expands these when it runs
		printf '#!/bin/bash\nprintf "%%s\\n" "WINEPREFIX=${WINEPREFIX:-}" "WINEDEBUG=${WINEDEBUG-unset}" "LANG=${LANG-unset}" "UE_HORDE_SHARED_DIR=${UE_HORDE_SHARED_DIR-unset}" "UE_HORDE_TERMINATION_SIGNAL_FILE=${UE_HORDE_TERMINATION_SIGNAL_FILE-unset}" "$(basename "$0") $*" >> "%s/calls.log"\n' "$TMP" > "$TMP/bin/$name"
		chmod +x "$TMP/bin/$name"
	done
	: > "$TMP/calls.log"
}

# Copies a script with its fixed config path pointed at a test file.
retarget() {
	sed "s#$2#$3#g" "$FILES/$1" > "$TMP/$1"
	chmod +x "$TMP/$1"
}

shellcheck_clean_and_no_option_a_paths() {
	local script hits
	for script in "${SCRIPTS[@]}"; do
		[[ -f $IMAGE/$script ]] || fail "missing $script" || return 1
	done
	if command -v shellcheck > /dev/null; then
		(cd "$IMAGE" && shellcheck -x "${SCRIPTS[@]}") || return 1
	else
		echo "    shellcheck not installed; bash -n only" >&2
		for script in "${SCRIPTS[@]}"; do
			bash -n "$IMAGE/$script" || return 1
		done
	fi
	if hits=$(grep -rnE '/opt/uba([^a-z]|$)|/var/lib/uba([^a-z]|$)|uba-cloud|start-agent\.sh' "$IMAGE/bake.sh" "$FILES"); then
		fail "option A names: $hits"
	fi
}

agent_default_commands_match_sudoers() {
	local worker reset rules expected
	worker=$(csharp_const DefaultWorkerCommand "$AGENT/AgentOptions.cs")
	reset=$(csharp_const DefaultResetScript "$AGENT/AgentOptions.cs")
	[[ $worker == "sudo -n "* && $reset == "sudo -n "* ]] || fail "agent defaults not sudo -n: '$worker' '$reset'" || return 1
	expected="ubashim ALL=(root) NOPASSWD: ${worker#sudo -n }, ${reset#sudo -n } \"\""
	rules=$(grep -vE '^[[:space:]]*(#|$)|^Defaults' "$FILES/ubacloud-sudoers")
	[[ $rules == "$expected" ]] || fail "sudoers rules '$rules' != '$expected'" || return 1
	if [[ -x /usr/sbin/visudo ]]; then
		/usr/sbin/visudo -c -q -f "$FILES/ubacloud-sudoers" || fail "visudo rejects ubacloud-sudoers" || return 1
	fi
	grep -qx 'ExecStart=/opt/ubacloud/UBACloud agent' "$FILES/ubacloud-agent.service" || fail "unit ExecStart" || return 1
	grep -qx 'User=ubashim' "$FILES/ubacloud-agent.service" || fail "unit User" || return 1
	[[ $(csharp_const DefaultWinePath "$AGENT/WorkerCommand.cs") == /opt/ubacloud/bin/run-wine ]] || fail "worker --wine default" || return 1
	local file
	for file in start-worker run-wine reset-lease.sh verify-helper.sh; do
		grep -q "files/$file /opt/ubacloud/bin/$file" "$IMAGE/bake.sh" || fail "bake.sh does not install $file" || return 1
	done
}

start_worker_runs_worker_as_uba_in_slice() {
	local args=(--sandbox /var/lib/ubacloud/sandbox --shared /var/lib/ubacloud/shared/ab12 --cores 32 --signal-file /var/lib/ubacloud/terminate)
	local worker="setpriv --reuid=uba --regid=uba --init-groups --reset-env /opt/ubacloud/UBACloud worker ${args[*]}"
	stub systemd-run setpriv
	retarget start-worker /etc/ubacloud/helper.conf "$TMP/helper.conf"

	PATH=$TMP/bin:$PATH "$TMP/start-worker" "${args[@]}" || fail "valid args refused" || return 1
	grep -qxF "systemd-run --scope --slice=ubacloud-uba.slice --quiet $worker" "$TMP/calls.log" || fail "slice command: $(cat "$TMP/calls.log")" || return 1

	: > "$TMP/calls.log"
	echo UBACLOUD_CONTAINER=1 > "$TMP/helper.conf"
	PATH=$TMP/bin:$PATH "$TMP/start-worker" "${args[@]}" || fail "container mode refused" || return 1
	grep -qxF "$worker" "$TMP/calls.log" || fail "container command: $(cat "$TMP/calls.log")" || return 1

	: > "$TMP/calls.log"
	if PATH=$TMP/bin:$PATH "$TMP/start-worker" "${args[@]}" --wine /bin/sh 2> /dev/null; then fail "extra --wine accepted"; return 1; fi
	if PATH=$TMP/bin:$PATH "$TMP/start-worker" --sandbox /tmp "${args[@]:2}" 2> /dev/null; then fail "foreign sandbox accepted"; return 1; fi
	if PATH=$TMP/bin:$PATH "$TMP/start-worker" "${args[@]:0:3}" /var/lib/ubacloud/shared/../x "${args[@]:4}" 2> /dev/null; then fail "shared traversal accepted"; return 1; fi
	[[ ! -s $TMP/calls.log ]] || fail "refused args still ran: $(cat "$TMP/calls.log")"
}

run_wine_refuses_non_ubaagent_and_missing_crypto() {
	local exe=/var/lib/ubacloud/sandbox/Engine/Binaries/Win64/UnrealBuildAccelerator/x64/UbaAgent.exe
	stub wine64
	retarget run-wine /etc/ubacloud/run-wine.conf "$TMP/run-wine.conf"
	printf 'WINE=%s\nREQUIRE_UBA_CRYPTO=true\n' "$TMP/bin/wine64" > "$TMP/run-wine.conf"
	local run=(env "PATH=$TMP/bin:$PATH" "$TMP/run-wine")

	if "${run[@]}" /var/lib/ubacloud/sandbox/cmd.exe /c whoami 2> /dev/null; then fail "cmd.exe accepted"; return 1; fi
	if "${run[@]}" /var/lib/ubacloud/sandbox/NotUbaAgent.exe -crypto=00ff 2> /dev/null; then fail "NotUbaAgent.exe accepted"; return 1; fi
	if "${run[@]}" "$exe" -host=1.2.3.4 2> /dev/null; then fail "missing -crypto= accepted"; return 1; fi
	if "${run[@]}" "$exe" -crypto= 2> /dev/null; then fail "empty -crypto= accepted"; return 1; fi
	[[ ! -s $TMP/calls.log ]] || fail "refused call reached wine: $(cat "$TMP/calls.log")" || return 1

	WINEPREFIX=/tmp/elsewhere "${run[@]}" "$exe" -host=1.2.3.4 -crypto=00ff11 || fail "valid call refused" || return 1
	grep -qxF "WINEPREFIX=/var/lib/ubacloud/wine" "$TMP/calls.log" || fail "prefix not forced: $(cat "$TMP/calls.log")" || return 1
	grep -qxF "wine64 $exe -host=1.2.3.4 -crypto=00ff11 -nocloud" "$TMP/calls.log" || fail "wine args: $(cat "$TMP/calls.log")" || return 1

	: > "$TMP/calls.log"
	printf 'WINE=%s\nREQUIRE_UBA_CRYPTO=false\n' "$TMP/bin/wine64" > "$TMP/run-wine.conf"
	"${run[@]}" "$exe" -host=1.2.3.4 || fail "REQUIRE_UBA_CRYPTO=false still refuses" || return 1
	if "${run[@]}" /var/lib/ubacloud/sandbox/cmd.exe 2> /dev/null; then fail "allowlist off with crypto off"; return 1; fi
}

# bake.sh's crypto lines, run with REQUIRE_UBA_CRYPTO unset or set to each value: only an exact "false" may reach
# run-wine.conf, anything else is strict.
bake_writes_crypto_optional_only_when_asked() {
	local choose write input got
	choose=$(grep -E '^\[\[ \$\{REQUIRE_UBA_CRYPTO' "$IMAGE/bake.sh")
	write=$(grep -F '> /etc/ubacloud/run-wine.conf' "$IMAGE/bake.sh")
	[[ -n $choose && -n $write ]] || fail "crypto choice '$choose' or run-wine.conf write '$write' not found in bake.sh" || return 1
	write=${write//\/etc\/ubacloud\/run-wine.conf/$TMP/run-wine.conf}
	for input in unset '' true false False FALSE no 0 ' false'; do
		if [[ $input == unset ]]; then
			env -u REQUIRE_UBA_CRYPTO WINE=/w bash -c "set -euo pipefail; $choose; $write" || fail "bake lines failed with REQUIRE_UBA_CRYPTO unset" || return 1
		else
			env "REQUIRE_UBA_CRYPTO=$input" WINE=/w bash -c "set -euo pipefail; $choose; $write" || fail "bake lines failed with '$input'" || return 1
		fi
		got=$(grep '^REQUIRE_UBA_CRYPTO=' "$TMP/run-wine.conf")
		if [[ $input == false ]]; then
			[[ $got == REQUIRE_UBA_CRYPTO=false ]] || fail "'$input' wrote '$got'" || return 1
		else
			[[ $got == REQUIRE_UBA_CRYPTO=true ]] || fail "'$input' wrote '$got', want true" || return 1
		fi
		grep -qx 'WINE=/w' "$TMP/run-wine.conf" || fail "WINE line lost: $(cat "$TMP/run-wine.conf")" || return 1
	done
}

# start-worker's setpriv --reset-env drops LANG; the worker sets the UE_HORDE_* paths as Linux paths.
run_wine_sets_horde_wine_env() {
	local exe=/var/lib/ubacloud/sandbox/UbaAgent.exe want
	stub wine64
	retarget run-wine /etc/ubacloud/run-wine.conf "$TMP/run-wine.conf"
	printf 'WINE=%s\nREQUIRE_UBA_CRYPTO=true\n' "$TMP/bin/wine64" > "$TMP/run-wine.conf"

	env -u LANG WINEDEBUG=+all "PATH=$TMP/bin:$PATH" UE_HORDE_SHARED_DIR=/var/lib/ubacloud/shared/ab12 \
		UE_HORDE_TERMINATION_SIGNAL_FILE=/var/lib/ubacloud/terminate "$TMP/run-wine" "$exe" -crypto=00ff || fail "valid call refused" || return 1
	for want in 'WINEDEBUG=-all' 'LANG=C.UTF-8' 'UE_HORDE_SHARED_DIR=Z:\var\lib\ubacloud\shared\ab12' \
		'UE_HORDE_TERMINATION_SIGNAL_FILE=Z:\var\lib\ubacloud\terminate'; do
		grep -qxF -- "$want" "$TMP/calls.log" || fail "child env lacks $want: $(cat "$TMP/calls.log")" || return 1
	done

	: > "$TMP/calls.log"
	env -u UE_HORDE_SHARED_DIR -u UE_HORDE_TERMINATION_SIGNAL_FILE "PATH=$TMP/bin:$PATH" "$TMP/run-wine" "$exe" -crypto=00ff \
		|| fail "call without UE_HORDE_* refused" || return 1
	for want in UE_HORDE_SHARED_DIR=unset UE_HORDE_TERMINATION_SIGNAL_FILE=unset; do
		grep -qxF -- "$want" "$TMP/calls.log" || fail "unset variable invented: $(cat "$TMP/calls.log")" || return 1
	done
}

# Runs the template's CR strip on a CRLF copy and checks it sits between the Image upload and bake.sh.
packer_strips_crlf() {
	local packer=$IMAGE/../Packer/helper.pkr.hcl upload strip bake cmd
	# shellcheck disable=SC2016 # a literal HCL interpolation
	upload=$(grep -nF 'source      = "${path.root}/../Image"' "$packer" | cut -d: -f1)
	strip=$(grep -nF 'find /tmp/Image' "$packer" | cut -d: -f1)
	bake=$(grep -nF 'bake.sh /tmp/ubacloud-agent' "$packer" | cut -d: -f1)
	[[ -n $upload && -n $strip && -n $bake ]] || fail "upload '$upload', strip '$strip', bake '$bake' not all found" || return 1
	((upload < strip && strip < bake)) || fail "strip (line $strip) not between upload ($upload) and bake.sh ($bake)" || return 1

	cmd=$(sed -n "${strip}p" "$packer" | sed -E 's/^[[:space:]]*"//; s/",?[[:space:]]*$//; s/\\\\/\\/g')
	mkdir -p "$TMP/Image/files"
	printf 'set -euo pipefail\r\necho ok\r\n' > "$TMP/Image/bake.sh"
	printf '#!/bin/bash -p\r\nexit 0\r\n' > "$TMP/Image/files/run-wine"
	bash -c "${cmd//\/tmp\/Image/$TMP/Image}" || fail "strip command failed: $cmd" || return 1
	if grep -rlq $'\r' "$TMP/Image"; then fail "CR left after: $cmd"; return 1; fi
	[[ $(bash "$TMP/Image/bake.sh") == ok ]] || fail "stripped bake.sh does not run"
}

reset_lease_takes_no_arguments_and_paths_match_agent() {
	local script=$FILES/reset-lease.sh path
	stub pkill rsync find rm
	if PATH=$TMP/bin:$PATH bash "$script" /etc 2> /dev/null; then fail "argument accepted"; return 1; fi
	[[ ! -s $TMP/calls.log ]] || fail "acted despite argument: $(cat "$TMP/calls.log")" || return 1
	for path in "$(csharp_const DefaultSandboxDir "$AGENT/ComputeListener.cs")" \
		"$(csharp_const TerminationSignalFile "$AGENT/AgentCommand.cs")" \
		/var/lib/ubacloud/wine-baseline/ /var/lib/ubacloud/wine/ /tmp/uba_shm_locks /dev/shm; do
		[[ -n $path ]] || fail "agent constant not found" || return 1
		grep -qF "$path" "$script" || fail "reset-lease.sh does not handle $path" || return 1
	done
	grep -qE 'pkill -KILL -u uba' "$script" || fail "no pkill -KILL -u uba" || return 1
	grep -qE 'rsync -a --delete' "$script" || fail "no rsync -a --delete" || return 1
}

# The other world-writable (1777) directories survive into the next lease unless reset cleans
# them. They may be absent (container mode), so an absent one must not fail the reset.
reset_lease_wipes_all_world_writable_dirs() {
	local dir present
	stub pkill rsync rm install find
	printf '#!/bin/bash\nexit 1\n' > "$TMP/bin/pgrep"
	chmod +x "$TMP/bin/pgrep"
	sed -e "s#/dev/mqueue#$TMP/mqueue#g" -e "s#/run/lock#$TMP/lock#g" -e "s#/var/crash#$TMP/crash#g" \
		"$FILES/reset-lease.sh" > "$TMP/reset-lease.sh"
	mkdir -p "$TMP/mqueue" "$TMP/lock"
	finds_uba_files_in() {
		grep '^find ' "$TMP/calls.log" | grep -F -- '-mindepth 1 -user uba -prune -exec rm -rf {} +' | grep -qF " $1 "
	}
	for present in "mqueue lock" "mqueue lock crash"; do
		[[ $present == *crash* ]] && mkdir -p "$TMP/crash"
		: > "$TMP/calls.log"
		PATH=$TMP/bin:$PATH bash "$TMP/reset-lease.sh" || fail "reset failed with only $present present" || return 1
		for dir in $present; do
			finds_uba_files_in "$TMP/$dir" || fail "uba files in $dir not removed: $(grep '^find ' "$TMP/calls.log")" || return 1
		done
		if [[ $present != *crash* ]] && grep -qF "$TMP/crash" "$TMP/calls.log"; then
			fail "absent crash dir passed on: $(grep -F "$TMP/crash" "$TMP/calls.log")"
			return 1
		fi
	done
}

# verify-helper.sh's tmp_shm_clean must plant a leftover in every directory reset-lease.sh cleans.
verify_helper_plants_leftovers_in_every_dir_reset_cleans() {
	local check dirs dir
	check=$(sed -n '/^tmp_shm_clean() {$/,/^}$/p' "$FILES/verify-helper.sh")
	[[ -n $check ]] || fail "tmp_shm_clean not found in verify-helper.sh" || return 1
	dirs=$(sed -n 's/^for dir in \(.*\); do$/\1/p' "$FILES/reset-lease.sh")
	[[ -n $dirs ]] || fail "world-writable dir list not found in reset-lease.sh" || return 1
	for dir in /tmp /var/tmp /dev/shm $dirs; do
		grep -qF "$dir/" <<< "$check" || fail "tmp_shm_clean plants nothing in $dir" || return 1
	done
}

# The agent (ubashim) records its first lease's tenant next to the shared root for the VM's life: bake must let it
# write there, and reset must never remove the record.
tenant_file_writable_by_agent_and_kept_by_reset() {
	local shared name dir
	shared=$(csharp_const DefaultSharedRoot "$AGENT/ComputeListener.cs")
	name=$(csharp_const TenantFileName "$AGENT/ComputeListener.cs")
	[[ -n $shared && -n $name ]] || fail "agent constants not found" || return 1
	dir=$(dirname "$shared")
	grep -qxF "install -d -o root -g ubashim -m 0775 $dir" "$IMAGE/bake.sh" || fail "bake.sh does not make $dir writable by ubashim" || return 1
	if grep -nE "$dir/$name|$dir/?([[:space:]]|\*|$)" "$FILES/reset-lease.sh"; then fail "reset-lease.sh may remove $dir/$name"; return 1; fi
}

ip6tables_blocks_gcp_and_aws_metadata() {
	local unit=$FILES/ubacloud-iptables.service rule
	for rule in "iptables 169.254.169.254" "iptables 168.63.129.16" "ip6tables fd00:ec2::254" "ip6tables fd20:ce::254"; do
		grep -qE "^ExecStart=/usr/sbin/${rule% *} -w -I OUTPUT -m owner --uid-owner uba -d ${rule#* } -j REJECT$" "$unit" \
			|| fail "missing $rule rule" || return 1
	done
}

TESTS=(
	shellcheck_clean_and_no_option_a_paths
	agent_default_commands_match_sudoers
	start_worker_runs_worker_as_uba_in_slice
	run_wine_refuses_non_ubaagent_and_missing_crypto
	bake_writes_crypto_optional_only_when_asked
	run_wine_sets_horde_wine_env
	packer_strips_crlf
	reset_lease_takes_no_arguments_and_paths_match_agent
	reset_lease_wipes_all_world_writable_dirs
	verify_helper_plants_leftovers_in_every_dir_reset_cleans
	tenant_file_writable_by_agent_and_kept_by_reset
	ip6tables_blocks_gcp_and_aws_metadata
)
(( $# > 0 )) && TESTS=("$@")

failed=0
for test in "${TESTS[@]}"; do
	if "$test"; then echo "PASS $test"; else echo "FAIL $test"; failed=$((failed + 1)); fi
done
echo "$(( ${#TESTS[@]} - failed ))/${#TESTS[@]} passed"
(( failed == 0 ))
