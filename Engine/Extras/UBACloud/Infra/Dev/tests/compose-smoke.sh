#!/bin/bash
# Smoke test for the Docker dev stack. A static check that compose.yaml publishes on loopback only
# always runs. The stack test brings up broker and helper, checks that the broker is ready, that the
# helper registered and is idle, and runs two isolation checks inside the helper; it stops the stack
# on exit and prints SKIP when docker is absent. It needs jq and the host ports 7345 and 7000-7002 free.
# Usage: compose-smoke.sh [test-name...]
set -uo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
COMPOSE_FILE=$(dirname "$HERE")/compose.yaml
BROKER=${UBACLOUD_SMOKE_BROKER:-http://localhost:7345}
ADMIN=dev-admin
SKIP=77

fail() { echo "    $*" >&2; return 1; }
compose() { docker compose -f "$COMPOSE_FILE" "$@"; }
# The admin header goes through stdin so the secret stays off the command line.
admin_get() { echo "Authorization: Bearer $ADMIN" | curl -fsS -m 5 -H @- "$BROKER$1"; }

# Polls a command for up to $1 seconds.
wait_for() {
	local seconds=$1
	shift
	for _ in $(seq "$seconds"); do
		"$@" && return 0
		sleep 1
	done
	return 1
}

broker_ready() { [[ $(curl -s -o /dev/null -m 5 -w '%{http_code}' "$BROKER/health/ready") == 200 ]]; }

one_idle_helper() {
	admin_get /v1/admin/status \
		| jq -e '[.helpers[] | select(.instanceId == "dev-helper-1" and (.state | ascii_downcase) == "idle")] | length == 1' > /dev/null
}

# The fake cloud trusts every registration and the admin secret is fixed, so nothing may be
# published beyond loopback. Long-form and inline port lists fail the check rather than escape it.
dev_compose_publishes_loopback_only() {
	[[ -f $COMPOSE_FILE ]] || fail "$COMPOSE_FILE missing" || return 1
	local report
	report=$(awk '/(^|[[:space:]])ports:[[:space:]]*[^[:space:]#]/ {print "inline ports list: " $0; next}
		/^[[:space:]]*ports:[[:space:]]*$/ {inside = 1; next}
		inside && /^[[:space:]]*-/ {
			entries++
			if ($0 !~ /^[[:space:]]*- "127\.0\.0\.1:[0-9-]+:[0-9-]+"[[:space:]]*$/) print "published beyond loopback: " $0
			next
		}
		inside && NF {inside = 0}
		END {if (!entries) print "no ports entries"}' "$COMPOSE_FILE") || fail "awk failed" || return 1
	[[ -z $report ]] || fail "$report"
}

broker_ready_and_helper_idle() {
	if ! command -v docker > /dev/null 2>&1; then
		echo "    docker not found" >&2
		return $SKIP
	fi
	command -v jq > /dev/null || fail "jq is required" || return 1
	[[ -f $COMPOSE_FILE ]] || fail "$COMPOSE_FILE missing" || return 1
	compose up -d --build || fail "docker compose up failed" || return 1
	wait_for 120 broker_ready || fail "$BROKER/health/ready is not 200" || return 1
	wait_for 60 one_idle_helper || fail "status lists no idle dev-helper-1: $(admin_get /v1/admin/status)" || return 1
	compose exec -T -u root helper /opt/ubacloud/bin/verify-helper.sh \
		sudoers_limits_ubashim_to_two_commands worker_runs_as_uba_in_slice \
		|| fail "verify-helper.sh failed inside the helper container"
}

trap 'command -v docker > /dev/null 2>&1 && compose down --remove-orphans > /dev/null 2>&1' EXIT

TESTS=(dev_compose_publishes_loopback_only broker_ready_and_helper_idle)
(($# > 0)) && TESTS=("$@")

failed=0
skipped=0
for test in "${TESTS[@]}"; do
	"$test"
	case $? in
		0) echo "PASS $test" ;;
		"$SKIP") echo "SKIP $test"; skipped=$((skipped + 1)) ;;
		*) echo "FAIL $test"; failed=$((failed + 1)) ;;
	esac
done
echo "$((${#TESTS[@]} - failed - skipped))/${#TESTS[@]} passed, $skipped skipped"
((failed == 0))
