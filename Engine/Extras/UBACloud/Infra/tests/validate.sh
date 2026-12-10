#!/bin/bash
# Offline checks for the broker container image, the agent publish, the Terraform modules and the Packer
# template. Needs the bundled .NET SDK, terraform and jq (packer optional); no cloud account, no credentials, no Docker.
# Network: NuGet restore, the mcr.microsoft.com base image manifest, the Terraform registry, the Packer plugins.
# Usage: validate.sh [test-name...]
set -uo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
INFRA=$(dirname "$HERE")
ROOT=$(dirname "$INFRA")
ENGINE=$(cd "$ROOT/../.." && pwd)
DOTNET=${DOTNET:-$ENGINE/Binaries/ThirdParty/DotNet/10.0/linux-x64/dotnet}
PROJECT=$ROOT/UBACloud/UBACloud.csproj
GCP=$INFRA/Terraform/modules/gcp
AWS=$INFRA/Terraform/modules/aws
EXAMPLE_AWS=$INFRA/Terraform/examples/aws
AZURE=$INFRA/Terraform/modules/azure
EXAMPLE_AZURE=$INFRA/Terraform/examples/azure
PACKER=$INFRA/Packer/helper.pkr.hcl
GCP_SETUP=$INFRA/Setup/Gcp.ps1
AWS_SETUP=$INFRA/Setup/Aws.ps1

TMP=$(mktemp -d)
cleanup() {
	[[ -n ${SERVER_PID:-} ]] && kill "$SERVER_PID" 2> /dev/null
	rm -rf "$TMP"
}
trap cleanup EXIT

fail() { echo "    $*" >&2; return 1; }

csharp_const() { sed -n "s/.*const string $1 = \"\(.*\)\";.*/\1/p" "$2"; }

# The README command with a local archive instead of a registry.
publish_broker_image() {
	[[ -f $TMP/broker.tar ]] && return 0
	"$DOTNET" publish "$PROJECT" -t:PublishContainer -p:PublishProfile=BrokerContainer \
		-p:ContainerRepository=ubacloud-test/broker -p:ContainerImageTag=test \
		-p:ContainerArchiveOutputPath="$TMP/broker.tar" -o "$TMP/broker-publish" > "$TMP/broker-publish.log" 2>&1 \
		|| { tail -20 "$TMP/broker-publish.log" >&2; return 1; }
	mkdir -p "$TMP/image" && tar -xf "$TMP/broker.tar" -C "$TMP/image" || return 1
	local config
	config=$(jq -r '.[0].Config' "$TMP/image/manifest.json") || return 1
	cp "$TMP/image/$config" "$TMP/image-config.json"
}

image_config() { jq -c "$1" "$TMP/image-config.json"; }

# Unpacks every image layer into $TMP/rootfs (base layers included).
image_rootfs() {
	[[ -d $TMP/rootfs ]] && return 0
	mkdir -p "$TMP/rootfs"
	local layer
	for layer in $(jq -r '.[0].Layers[]' "$TMP/image/manifest.json"); do
		tar -xf "$TMP/image/$layer" -C "$TMP/rootfs" 2> /dev/null || tar -xzf "$TMP/image/$layer" -C "$TMP/rootfs" || return 1
	done
}

broker_container_image_config() {
	publish_broker_image || return 1
	local got
	got=$(image_config '.config.Entrypoint')
	[[ $got == '["dotnet","UBACloud.dll","serve"]' ]] || fail "entrypoint $got" || return 1
	got=$(image_config '.config.Cmd // []')
	[[ $got == '[]' ]] || fail "cmd $got" || return 1
	got=$(image_config '.config.WorkingDir')
	[[ $got == '"/app"' ]] || fail "workdir $got" || return 1
	image_config '.config.Env' | grep -qF '"ASPNETCORE_HTTP_PORTS=8080"' || fail "env lacks ASPNETCORE_HTTP_PORTS=8080: $(image_config '.config.Env')" || return 1
	got=$(image_config '.config.ExposedPorts | keys')
	[[ $got == '["8080/tcp"]' ]] || fail "exposed $got" || return 1
	got=$(image_config '.config.Labels["org.opencontainers.image.base.name"]')
	[[ $got == '"mcr.microsoft.com/dotnet/aspnet:10.0"' ]] || fail "base $got" || return 1
	got=$(image_config '.config.User')
	[[ $got != '"root"' && $got != '"0"' && $got != '""' && $got != null ]] || fail "runs as root: $got" || return 1
	got=$(image_config '.architecture')
	[[ $got == '"amd64"' ]] || fail "architecture $got" || return 1
}

broker_container_has_no_baked_settings() {
	publish_broker_image && image_rootfs || return 1
	local hits
	if image_config '.config.Env' | grep -qE 'UBACloud__|"PORT='; then
		fail "baked env: $(image_config '.config.Env')" || return 1
	fi
	if hits=$(find "$TMP/rootfs/app" -name 'appsettings*.json' -o -name '*.pubxml' | head -5) && [[ -n $hits ]]; then
		fail "settings files in /app: $hits" || return 1
	fi
	[[ -f $TMP/rootfs/app/UBACloud.dll ]] || fail "/app/UBACloud.dll missing" || return 1
}

# Runs the app from the image's /app on the host runtime, configured only through env like Cloud Run does.
broker_container_app_serves_health_on_http_port() {
	publish_broker_image && image_rootfs || return 1
	local port=18765 code=000 _
	ASPNETCORE_HTTP_PORTS=$port UBACloud__Cloud=fake UBACloud__Install=validate \
		"$DOTNET" "$TMP/rootfs/app/UBACloud.dll" serve > "$TMP/serve.log" 2>&1 &
	SERVER_PID=$!
	for _ in $(seq 1 60); do
		code=$(curl -s -o /dev/null -w '%{http_code}' "http://127.0.0.1:$port/health/ready") && [[ $code == 200 ]] && break
		sleep 0.5
	done
	kill "$SERVER_PID" 2> /dev/null
	wait "$SERVER_PID" 2> /dev/null
	SERVER_PID=
	[[ $code == 200 ]] || { tail -20 "$TMP/serve.log" >&2; fail "/health/ready on :$port gave $code"; }
}

# Dev-only end-to-end check of the image; the creator path never needs Docker.
docker_image_serves_health() {
	if ! command -v docker > /dev/null || ! docker info > /dev/null 2>&1; then
		echo "    SKIP: docker not available" >&2
		return 0
	fi
	publish_broker_image || return 1
	local name=ubacloud-validate-$$ code=000 _
	docker load -i "$TMP/broker.tar" > /dev/null || return 1
	docker run -d --rm --name "$name" -p 127.0.0.1:18766:8080 -e UBACloud__Cloud=fake -e UBACloud__Install=validate \
		ubacloud-test/broker:test > /dev/null || return 1
	for _ in $(seq 1 60); do
		code=$(curl -s -o /dev/null -w '%{http_code}' http://127.0.0.1:18766/health/ready) && [[ $code == 200 ]] && break
		sleep 0.5
	done
	docker logs "$name" > "$TMP/docker.log" 2>&1
	docker rm -f "$name" > /dev/null 2>&1
	docker image rm ubacloud-test/broker:test > /dev/null 2>&1
	[[ $code == 200 ]] || { tail -20 "$TMP/docker.log" >&2; fail "/health/ready gave $code"; }
}

agent_publish_self_contained_not_single_file() {
	local out=$TMP/agent
	"$INFRA/Image/build-agent.sh" "$out" > "$TMP/agent.log" 2>&1 || { tail -20 "$TMP/agent.log" >&2; return 1; }
	[[ -x $out/UBACloud ]] || fail "no executable apphost (bake.sh needs \$publish/UBACloud)" || return 1
	[[ -f $out/UBACloud.dll ]] || fail "UBACloud.dll missing: single-file?" || return 1
	[[ -f $out/libhostfxr.so && -f $out/libcoreclr.so ]] || fail "not self-contained" || return 1
	# Trimming would drop assemblies the app never references.
	[[ -f $out/Microsoft.VisualBasic.dll ]] || fail "trimmed publish" || return 1
	file "$out/UBACloud" | grep -q 'ELF 64-bit.*x86-64' || fail "apphost is not linux-x64" || return 1
	[[ -z $(find "$out" -name 'appsettings*.json' -o -name '*.pubxml') ]] || fail "settings files in publish" || return 1
	# Usage exit (2) proves the runtime starts without an installed dotnet.
	env -u DOTNET_ROOT PATH=/usr/bin:/bin "$out/UBACloud" > /dev/null 2>&1
	local rc=$?
	(( rc == 2 )) || fail "apphost exited $rc, expected usage (2)" || return 1
}

# terraform init + validate + test of modules/<cloud>, once, on a copy so no .terraform or lock file lands
# in the tree. Extra arguments go to terraform test.
terraform_module() {
	local cloud=$1
	shift
	[[ -f $TMP/tf-$cloud.log ]] && return 0
	if [[ ! -d $INFRA/Terraform/modules/$cloud ]]; then
		echo "modules/$cloud missing" > "$TMP/tf-$cloud.log"
		echo 1 > "$TMP/tf-$cloud.rc"
		return 0
	fi
	cp -r "$INFRA/Terraform/modules/$cloud" "$TMP/tf-$cloud"
	(
		cd "$TMP/tf-$cloud" || exit 1
		terraform init -backend=false -input=false > "$TMP/tf-$cloud-init.log" 2>&1 || { cat "$TMP/tf-$cloud-init.log"; exit 1; }
		terraform validate -no-color || exit 1
		terraform test -no-color "$@"
	) > "$TMP/tf-$cloud.log" 2>&1
	echo $? > "$TMP/tf-$cloud.rc"
}

terraform_gcp() { terraform_module gcp; }

# The aws module's broker_dir precondition reads the disk: a publish folder with a bootstrap file.
terraform_aws() {
	mkdir -p "$TMP/aws-broker" && printf '#!/bin/sh\n' > "$TMP/aws-broker/bootstrap"
	terraform_module aws -var "broker_dir=$TMP/aws-broker"
}

terraform_azure() { terraform_module azure; }

# Passes when the named run block of modules/<cloud>/tests/<cloud>.tftest.hcl passed (cloud default gcp).
tftest_run() {
	local cloud=${2:-gcp}
	"terraform_$cloud"
	grep -qE "run \"$1\"\.\.\. pass" "$TMP/tf-$cloud.log" || { grep -A8 "run \"$1\"" "$TMP/tf-$cloud.log" >&2; fail "$cloud run $1 did not pass"; }
}

# terraform init + validate of examples/<cloud> against the in-tree modules.
example_validate() {
	local cloud=$1
	[[ -f $INFRA/Terraform/examples/$cloud/main.tf ]] || fail "examples/$cloud/main.tf missing" || return 1
	rm -rf "$TMP/tf-example-$cloud"
	cp -r "$INFRA/Terraform" "$TMP/tf-example-$cloud"
	find "$TMP/tf-example-$cloud" \( -name .terraform -o -name '.terraform.lock.hcl' \) -prune -exec rm -rf {} +
	(
		cd "$TMP/tf-example-$cloud/examples/$cloud" || exit 1
		terraform init -backend=false -input=false > "$TMP/tf-example-$cloud-init.log" 2>&1 || { cat "$TMP/tf-example-$cloud-init.log"; exit 1; }
		terraform validate -no-color
	) > "$TMP/tf-example-$cloud.log" 2>&1 || { cat "$TMP/tf-example-$cloud.log" >&2; fail "examples/$cloud does not validate"; }
}

# examples/<cloud>/main.tf declares variable $2 (settable in terraform.tfvars) and hands it to the module.
example_passes() {
	local main=$INFRA/Terraform/examples/$1/main.tf
	grep -qE "^variable \"$2\"" "$main" || fail "examples/$1 has no variable $2" || return 1
	grep -qE "^[[:space:]]*$2[[:space:]]*=[[:space:]]*var\.$2[[:space:]]*$" "$main" || fail "examples/$1 does not pass $2 to the module"
}

gcp_module_terraform_validate() {
	terraform_gcp
	grep -q 'Success! The configuration is valid' "$TMP/tf-gcp.log" || { cat "$TMP/tf-gcp.log" >&2; return 1; }
	[[ $(cat "$TMP/tf-gcp.rc") == 0 ]] || { tail -30 "$TMP/tf-gcp.log" >&2; fail "terraform test failed"; }
}

gcp_registry_present() { tftest_run gcp_registry_present; }

helpers_get_public_ipv4() {
	tftest_run helpers_get_public_ipv4 && tftest_run helpers_get_public_ipv4 aws && tftest_run helpers_get_public_ipv4 azure
}

helpers_template_matches_agent_and_broker() {
	local key
	tftest_run helpers_template_identity_and_metadata || return 1
	tftest_run spot_machine_type_override_only_hits_spot || return 1
	tftest_run migs_start_at_zero || return 1
	tftest_run cores_per_helper_follows_machine_type || return 1
	tftest_run install_name_validated || return 1
	for key in BrokerUrlKey InstallKey; do
		key=$(csharp_const "$key" "$ROOT/UBACloud/Agent/InstanceMetadata.cs")
		grep -qF "\"$key\"" "$GCP/helpers.tf" || fail "helpers.tf lacks metadata key $key" || return 1
	done
	# Zero-role service account: nothing in the module grants the helper account a role.
	if grep -nE 'google_(project|service_account)_iam_[a-z]+' "$GCP"/*.tf | grep -q 'helper'; then
		fail "helper service account has a role binding" || return 1
	fi
}

# The broker's runtime firewall rules are deleted by UBACloud.ps1 destroy, never by a provisioner in the module.
gcp_module_has_no_local_exec() {
	local hits
	hits=$(grep -rnE 'local-exec|null_resource|hashicorp/null' "$INFRA/Terraform/modules" --include='*.tf' || true)
	[[ -z $hits ]] || fail "modules run local commands: $hits" || return 1
	tftest_run gcp_baseline_rules_do_not_match_broker_pattern
}

gcp_egress_default_deny_with_named_allows() {
	tftest_run gcp_egress_default_deny_with_named_allows || return 1
	tftest_run gcp_ingress_baseline || return 1
	tftest_run no_studio_rule_without_cidrs
}

# Body of a top-level HCL block, e.g. hcl_block 'output "x"' file.
hcl_block() { awk -v head="$1" 'index($0, head " {") == 1 {f=1} f; f && /^}/ {exit}' "$2"; }

gcp_main_tf_validate_and_single_instance() {
	tftest_run broker_single_instance_and_env || return 1
	tftest_run broker_env_follows_variables || return 1
	tftest_run warm_minutes_validated || return 1
	tftest_run broker_forwarded_for_from_end_variable || return 1
	tftest_run forwarded_for_from_end_validated || return 1
	grep -qE '^[[:space:]]*max_instance_count[[:space:]]*=[[:space:]]*1[[:space:]]*$' "$GCP/broker.tf" || fail "broker.tf lacks max_instance_count = 1" || return 1
	# State lives in broker memory and the secret store; a database would be a second source of truth.
	if grep -nE 'google_sql|firestore' "$GCP"/*.tf "$GCP_SETUP" >&2; then
		fail "database resource in the GCP module or setup's main.tf" || return 1
	fi
	gcp_main_tf_validate
}

# The main.tf Gcp.ps1 writes into Engine/Saved/UBACloud/<install>: terraform init + validate against the in-tree
# module, reached by the same relative path as in a real tree.
gcp_main_tf_validate() {
	local tree=$TMP/tf-main-gcp
	rm -rf "$tree"
	mkdir -p "$tree/Engine/Extras/UBACloud/Infra" "$tree/Engine/Saved/UBACloud/dev"
	cp -r "$INFRA/Terraform" "$tree/Engine/Extras/UBACloud/Infra/Terraform"
	find "$tree" \( -name .terraform -o -name '.terraform.lock.hcl' \) -prune -exec rm -rf {} +
	gcp_main_tf > "$tree/Engine/Saved/UBACloud/dev/main.tf"
	grep -q 'module "ubacloud"' "$tree/Engine/Saved/UBACloud/dev/main.tf" || fail "no main.tf found in $GCP_SETUP" || return 1
	(
		cd "$tree/Engine/Saved/UBACloud/dev" || exit 1
		terraform init -backend=false -input=false > "$TMP/tf-main-gcp-init.log" 2>&1 || { cat "$TMP/tf-main-gcp-init.log"; exit 1; }
		terraform validate -no-color
	) > "$TMP/tf-main-gcp.log" 2>&1 || { cat "$TMP/tf-main-gcp.log" >&2; fail "setup's GCP main.tf does not validate"; }
}

# The main.tf Aws.ps1 writes into Engine/Saved/UBACloud/<install>: terraform init + validate against the in-tree
# module, reached by the same relative path as in a real tree, and its certificate path reaches a shipped file.
aws_main_tf_validate() {
	local tree=$TMP/tf-main-aws dir cert
	dir=$tree/Engine/Saved/UBACloud/dev
	rm -rf "$tree"
	mkdir -p "$tree/Engine/Extras/UBACloud/Infra" "$dir"
	cp -r "$INFRA/Terraform" "$tree/Engine/Extras/UBACloud/Infra/Terraform"
	find "$tree" \( -name .terraform -o -name '.terraform.lock.hcl' \) -prune -exec rm -rf {} +
	awk '/Join-Path \$WorkDir .main\.tf.\) @.$/ {f=1; next} f && /^.@$/ {exit} f' "$AWS_SETUP" > "$dir/main.tf"
	grep -q 'module "ubacloud"' "$dir/main.tf" || fail "no main.tf found in $AWS_SETUP" || return 1
	aws_main_tf_tests "$dir"
	(
		cd "$dir" || exit 1
		terraform init -backend=false -input=false > "$TMP/tf-main-aws-init.log" 2>&1 || { cat "$TMP/tf-main-aws-init.log"; exit 1; }
		terraform validate -no-color || exit 1
		# Setup's first apply: no ami and no broker package yet, the subnet for the bake comes out.
		terraform test -no-color -filter=tests/network.tftest.hcl || exit 1
		mkdir -p broker && printf '#!/bin/sh\n' > broker/bootstrap
		terraform test -no-color -filter=tests/complete.tftest.hcl
	) > "$TMP/tf-main-aws.log" 2>&1 || { cat "$TMP/tf-main-aws.log" >&2; fail "setup's AWS main.tf does not validate or apply in both phases"; } || return 1
	cert=$(sed -n 's/^ *identity_cert_pem *= *file("\(.*\)")$/\1/p' "$dir/main.tf")
	[[ -n $cert ]] || fail "setup's AWS main.tf reads no identity certificate file" || return 1
	# shellcheck disable=SC2016 # literal HCL interpolation
	cert=${cert//'${path.module}'/$dir}
	# shellcheck disable=SC2016 # literal HCL interpolation
	cert=${cert//'${var.region}'/eu-west-1}
	[[ -f $cert ]] || fail "setup's AWS main.tf reads $cert, which does not exist"
}

# Mock-provider tests of setup's AWS main.tf in <dir>/tests: the module test's mocks, its function URL, and the
# tfvars setup writes before (network.tftest.hcl) and after (complete.tftest.hcl) the bake.
aws_main_tf_tests() {
	local tests=$1/tests vars
	mkdir -p "$tests"
	vars='variables {
  profile           = ""
  region            = "eu-west-1"
  availability_zone = "eu-west-1a"
  install           = "dev"
  max_helpers       = 4
  warm_minutes      = 5'
	{
		sed -n '/^mock_provider "aws"/,/^}/p; /^mock_provider "archive"/,/^}/p' "$AWS/tests/aws.tftest.hcl"
		printf 'override_resource {\n  target = module.ubacloud.aws_lambda_function_url.broker\n  values = { function_url = "https://abc.lambda-url.eu-west-1.on.aws/" }\n}\n'
	} > "$tests/mocks"
	{
		cat "$tests/mocks"
		printf '%s\n  ami               = ""\n}\n' "$vars"
		printf 'run "network" {\n  assert {\n    condition     = output.subnet_id != null && output.broker_url == null\n    error_message = "first apply: subnet only"\n  }\n}\n'
	} > "$tests/network.tftest.hcl"
	{
		cat "$tests/mocks"
		printf '%s\n  ami               = "ami-0123456789abcdef0"\n}\n' "$vars"
		printf 'run "complete" {\n  assert {\n    condition     = output.subnet_id != null && output.broker_url == "https://abc.lambda-url.eu-west-1.on.aws"\n    error_message = "second apply: everything"\n  }\n}\n'
	} > "$tests/complete.tftest.hcl"
	rm "$tests/mocks"
}

gcp_config_block_has_xml_snippet_and_no_admin_secret() {
	tftest_run gcp_config_block_has_xml_snippet_and_no_admin_secret || return 1
	tftest_run gcp_outputs || return 1
	admin_token_command_output gcp
}

# The here-string Write-MainTf in Gcp.ps1 writes as main.tf.
gcp_main_tf() { awk '/Join-Path \$WorkDir .main\.tf.\) @.$/ {f=1; next} f && /^.@$/ {exit} f' "$GCP_SETUP"; }

# Terraform holds no secret, so the module and example print the command that reads the admin token instead
# of the token: a plain output, and no admin_token output left behind.
admin_token_command_output() {
	local cloud=$1 module=$INFRA/Terraform/modules/$1/outputs.tf example=$INFRA/Terraform/examples/$1/main.tf block
	# GCP has no example; setup writes its main.tf.
	[[ $cloud == gcp ]] && example=$TMP/gcp-main.tf && gcp_main_tf > "$example"
	tftest_run admin_token_command_names_admin_secret "$cloud" || return 1
	! grep -nE '^output "admin_token"' "$module" "$example" >&2 || fail "$cloud still has an admin_token output" || return 1
	block=$(hcl_block 'output "admin_token_command"' "$module")
	[[ -n $block ]] || fail "modules/$cloud has no admin_token_command output" || return 1
	! grep -qE 'sensitive[[:space:]]*=' <<< "$block" || fail "modules/$cloud admin_token_command is marked sensitive" || return 1
	block=$(hcl_block 'output "admin_token_command"' "$example")
	grep -qE '^[[:space:]]*value[[:space:]]*=[[:space:]]*module\.ubacloud\.admin_token_command[[:space:]]*$' <<< "$block" \
		|| fail "examples/$cloud does not output module.ubacloud.admin_token_command" || return 1
	! grep -qE 'sensitive[[:space:]]*=' <<< "$block" || fail "examples/$cloud admin_token_command is marked sensitive" || return 1
}

# The broker creates the signing key and admin on first start and users on each change (secret containers stay
# Terraform-owned on GCP and AWS); the sweep route needs no secret. Nothing Terraform writes is a secret value.
no_secret_values_in_state() {
	local cloud
	for cloud in gcp aws azure; do
		tftest_run no_secret_values_in_state "$cloud" || return 1
	done
	if grep -nE '^resource "(random_[a-z_]+|google_secret_manager_secret_version|aws_secretsmanager_secret_version|azurerm_key_vault_secret)"' \
		"$GCP"/*.tf "$AWS"/*.tf "$AZURE"/*.tf >&2; then
		fail "a module writes a secret value or generates one" || return 1
	fi
	if grep -nE 'hashicorp/random|random_(bytes|password|string|id)\.' "$GCP"/*.tf "$AWS"/*.tf "$AZURE"/*.tf \
		"$GCP_SETUP" "$EXAMPLE_AWS"/*.tf "$EXAMPLE_AZURE"/*.tf >&2; then
		fail "the random provider is still required or referenced" || return 1
	fi
	! grep -rnE 'sweep' --include='*.tf' "$INFRA/Terraform" | grep -vE '^[^:]+:[0-9]+:[[:space:]]*#' | grep -iE 'secret|bearer|authorization' >&2 \
		|| fail "a sweep secret or bearer is left" || return 1
}

# One on-demand group name on every cloud (spot and ondemand), and the broker options that name it match.
helper_groups_named_spot_and_ondemand() {
	local cloud
	for cloud in gcp aws azure; do
		tftest_run helper_groups_named_spot_and_ondemand "$cloud" || return 1
	done
	grep -qE 'UBACloud__Gcp__OnDemandMig' "$GCP/broker.tf" || fail "GCP module does not set UBACloud__Gcp__OnDemandMig" || return 1
	grep -qE 'public string OnDemandMig \{' "$ROOT/UBACloud/Providers/Gcp/GcpOptions.cs" || fail "GcpOptions has no OnDemandMig" || return 1
	grep -qE 'public string OnDemandScaleSet \{' "$ROOT/UBACloud/Providers/Azure/AzureOptions.cs" || fail "AzureOptions has no OnDemandScaleSet" || return 1
	! grep -rnE '\["(standard|regular)"\]|^[[:space:]]*(standard|regular)[[:space:]]*=|-(standard|regular)\b|StandardMig|RegularScaleSet' \
		--include='*.tf' --include='*.hcl' "$INFRA/Terraform" >&2 || fail "an old group name is left in Terraform" || return 1
}

gcp_secrets_role_and_sweep_present() {
	local run
	for run in gcp_secrets_present gcp_broker_role_least_privilege sweep_job_carries_no_bearer; do
		tftest_run "$run" || return 1
	done
	grep -qF 'endpoints.MapPost("/v1/admin/sweep"' "$ROOT/UBACloud/Api/AdminEndpoints.cs" || fail "broker no longer maps POST /v1/admin/sweep" || return 1
	grep -qF '/v1/admin/sweep' "$GCP/broker.tf" || fail "broker.tf does not call /v1/admin/sweep" || return 1
}

# Setup runs two plain applies, never -target: the first (broker_image empty) creates everything the image push
# needs, the second adds the broker. Installs from before move to the indexed addresses without a replace.
gcp_two_plain_applies_without_target() {
	local address
	tftest_run first_apply_without_broker_image_creates_no_broker || return 1
	tftest_run second_apply_creates_broker_and_sweep || return 1
	! grep -nE 'condition[[:space:]]*=.*var\.broker_image' "$GCP"/*.tf >&2 || fail "the GCP module still demands broker_image" || return 1
	for address in google_cloud_run_v2_service.broker google_cloud_run_v2_service_iam_member.public google_cloud_scheduler_job.sweep; do
		grep -qE "^[[:space:]]*from[[:space:]]*=[[:space:]]*${address//./\\.}[[:space:]]*$" "$GCP"/*.tf \
			&& grep -qE "^[[:space:]]*to[[:space:]]*=[[:space:]]*${address//./\\.}\\[0\\][[:space:]]*$" "$GCP"/*.tf \
			|| fail "no moved block from $address to ${address}[0]" || return 1
	done
}

aws_module_validate_and_reserved_concurrency_1() {
	terraform_aws
	grep -q 'Success! The configuration is valid' "$TMP/tf-aws.log" || { cat "$TMP/tf-aws.log" >&2; return 1; }
	[[ $(cat "$TMP/tf-aws.rc") == 0 ]] || { tail -40 "$TMP/tf-aws.log" >&2; fail "terraform test failed"; } || return 1
	local run
	for run in aws_broker_lambda_zip_single_instance_and_env aws_broker_env_follows_variables aws_function_url_public_auth_none \
		aws_broker_dir_needs_bootstrap aws_install_name_validated aws_warm_minutes_validated; do
		tftest_run "$run" aws || return 1
	done
	grep -qE '^[[:space:]]*reserved_concurrent_executions[[:space:]]*=[[:space:]]*1[[:space:]]*$' "$AWS/broker.tf" \
		|| fail "broker.tf lacks reserved_concurrent_executions = 1" || return 1
	# No container on the creator path: the broker is a Lambda zip.
	if grep -nE 'aws_ecr|package_type[[:space:]]*=[[:space:]]*"Image"|image_uri' "$AWS"/*.tf "$EXAMPLE_AWS"/*.tf >&2; then
		fail "container image resources in the AWS module or example" || return 1
	fi
	# State lives in broker memory and the secret store.
	if grep -nE 'aws_dynamodb|aws_db_|aws_rds' "$AWS"/*.tf "$EXAMPLE_AWS"/*.tf >&2; then
		fail "database resource in the AWS module or example" || return 1
	fi
	example_passes aws cas_partition || return 1
	example_validate aws
}

# Provider 6.x adds the function URL's public-access statements itself when it creates the URL; own
# aws_lambda_permission resources for them race it ("concurrent update"). removed keeps a live install's statements.
aws_function_url_permissions_left_to_provider() {
	! grep -nE '^resource "aws_lambda_permission"' "$AWS"/*.tf >&2 || fail "the AWS module still manages function URL permissions" || return 1
	local name block
	for name in url url_invoke; do
		block=$(awk -v from="aws_lambda_permission.$name" '/^removed \{/ {b=""; f=1} f {b = b $0 "\n"} f && /^}/ {f=0; if (b ~ ("from[[:space:]]*=[[:space:]]*" from "[[:space:]]*\n")) print b}' "$AWS"/*.tf)
		[[ -n $block ]] || fail "no removed block from aws_lambda_permission.$name" || return 1
		grep -qE 'destroy[[:space:]]*=[[:space:]]*false' <<< "$block" || fail "removed aws_lambda_permission.$name would delete the live statement" || return 1
	done
}

aws_egress_default_deny_with_named_allows() {
	local run
	for run in aws_egress_default_deny_with_named_allows aws_ingress_baseline aws_no_studio_rule_without_cidrs aws_studio_cidrs_must_be_ipv4; do
		tftest_run "$run" aws || return 1
	done
	# Inline rules would make Terraform own the whole rule list and revoke the broker's per-client rules.
	local block
	block=$(hcl_block 'resource "aws_security_group" "helpers"' "$AWS/network.tf")
	[[ -n $block ]] || fail "network.tf has no aws_security_group.helpers" || return 1
	if grep -nE '^[[:space:]]*(ingress|egress)[[:space:]]*(=|\{)' <<< "$block" >&2; then
		fail "inline rules in aws_security_group.helpers" || return 1
	fi
	# The tftest checks baseline descriptions against this prefix; keep both in step with the broker.
	local prefix
	prefix=$(csharp_const DescriptionPrefix "$ROOT/UBACloud/Providers/FirewallRule.cs")
	[[ $prefix == 'ubacloud until=' ]] || fail "FirewallRule description prefix changed to '$prefix'; update aws.tftest.hcl" || return 1
}

aws_sweep_posts_over_https() {
	tftest_run sweep_job_carries_no_bearer aws || return 1
	grep -qF 'endpoints.MapPost("/v1/admin/sweep"' "$ROOT/UBACloud/Api/AdminEndpoints.cs" || fail "broker no longer maps POST /v1/admin/sweep" || return 1
	grep -qF '/v1/admin/sweep' "$AWS/broker.tf" || fail "broker.tf does not call /v1/admin/sweep" || return 1
}

aws_helpers_and_broker_match_code() {
	local run key
	for run in aws_launch_template_imdsv2_tags_no_profile aws_asgs_start_at_zero_mixed_instances aws_secrets_present \
		aws_broker_role_least_privilege aws_explicit_ami_is_used; do
		tftest_run "$run" aws || return 1
	done
	for key in BrokerUrlKey InstallKey; do
		key=$(csharp_const "$key" "$ROOT/UBACloud/Agent/InstanceMetadata.cs")
		grep -qF "\"$key\"" "$AWS/helpers.tf" || fail "helpers.tf lacks tag $key" || return 1
	done
	# Every UBACloud__Aws__<X> the module sets must bind to a property of AwsOptions.
	while read -r key; do
		grep -qE "public [A-Za-z<>]+ ${key#UBACloud__Aws__} \{" "$ROOT/UBACloud/Providers/Aws/AwsOptions.cs" \
			|| fail "$key does not bind to AwsOptions" || return 1
	done < <(grep -oE 'UBACloud__Aws__[A-Za-z]+' "$AWS/broker.tf" | sort -u)
	! grep -nE 'iam_instance_profile[[:space:]]*\{' "$AWS/helpers.tf" >&2 || fail "helper launch template has an instance profile" || return 1
}

aws_config_block_has_xml_snippet_and_no_admin_secret() {
	tftest_run aws_config_block_has_xml_snippet_and_no_admin_secret aws || return 1
	tftest_run aws_outputs aws || return 1
	admin_token_command_output aws
}

# Setup runs two plain applies, never -target: the first (ami empty) creates only the network the image is baked
# in, the second everything else. Every resource and data source outside network.tf is gated on the ami (the first
# tftest run lists them all), and installs from before move to the indexed addresses without a replace.
aws_two_plain_applies_without_target() {
	local file header kind type name gate address
	tftest_run first_apply_without_ami_creates_only_the_network aws || return 1
	tftest_run second_apply_with_ami_creates_helpers_and_broker aws || return 1
	for file in "$AWS/helpers.tf" "$AWS/broker.tf"; do
		while read -r header; do
			read -r kind type name <<< "$(sed -E 's/^(resource|data) "([a-z0-9_]+)" "([a-z0-9_]+)" \{$/\1 \2 \3/' <<< "$header")"
			gate=$(awk -v head="$header" '$0 == head {f=1; next} f && !/^[[:space:]]*(#|$)/ {print; exit}' "$file")
			[[ $gate =~ ^[[:space:]]+(count|for_each)[[:space:]]+=[[:space:]]+local\.with_image[[:space:]]\? ]] \
				|| fail "$kind $type.$name in ${file##*/} is not gated on local.with_image (first line: $gate)" || return 1
			[[ $kind == resource && ${BASH_REMATCH[1]} == count ]] || continue
			address="$type\\.$name"
			grep -qE "^[[:space:]]*from[[:space:]]*=[[:space:]]*${address}[[:space:]]*$" "$AWS"/*.tf \
				&& grep -qE "^[[:space:]]*to[[:space:]]*=[[:space:]]*$address\\[0\\][[:space:]]*$" "$AWS"/*.tf \
				|| fail "no moved block from $type.$name to $type.${name}[0]" || return 1
		done < <(grep -E '^(resource|data) "[a-z0-9_]+" "[a-z0-9_]+" \{$' "$file")
	done
	grep -qE '^output "subnet_id"' "$AWS/outputs.tf" || fail "the module does not output subnet_id for the bake"
}

# packer fmt + init + validate -only=<source> of helper.pkr.hcl; the caller blanks that cloud's credentials.
# Usage: packer_validate <source> [-var name=value...]; passes with a SKIP line when packer is not installed.
packer_validate() {
	local source=$1
	shift
	[[ -f $PACKER ]] || fail "missing $PACKER" || return 1
	command -v packer > /dev/null || { echo "    SKIP packer validate $source: packer not installed" >&2; return 0; }
	packer fmt -check -diff "$PACKER" >&2 || fail "packer fmt" || return 1
	mkdir -p "$TMP/agent-stub"
	{
		PACKER_PLUGIN_PATH=$TMP/packer-plugins packer init "$PACKER" \
			&& PACKER_PLUGIN_PATH=$TMP/packer-plugins packer validate -only="$source" -var "agent_dir=$TMP/agent-stub" "$@" "$PACKER"
	} > "$TMP/packer-$source.log" 2>&1 || { cat "$TMP/packer-$source.log" >&2; fail "packer validate -only=$source"; }
}

# packer init + validate with every AWS credential source blanked: validation never calls AWS.
aws_packer_template_valid() {
	(
		unset AWS_PROFILE AWS_ACCESS_KEY_ID AWS_SECRET_ACCESS_KEY AWS_SESSION_TOKEN
		export AWS_CONFIG_FILE=/dev/null AWS_SHARED_CREDENTIALS_FILE=/dev/null AWS_EC2_METADATA_DISABLED=true
		packer_validate amazon-ebs.helper -var region=eu-west-1 -var subnet_id=subnet-0123456789abcdef0
	) || return 1
	local want block
	block=$(hcl_block 'source "amazon-ebs" "helper"' "$PACKER")
	[[ -n $block ]] || fail "helper.pkr.hcl has no amazon-ebs source" || return 1
	# shellcheck disable=SC2016 # literal HCL interpolation
	for want in '"099720109477"' 'ubuntu-noble-24.04-amd64-server-*' 'ubacloud-helper-${' 'http_tokens' \
		'temporary_security_group_source_public_ip = true' 'aws_polling' 'max_attempts  = 80'; do
		grep -qF -- "$want" <<< "$block" || fail "amazon-ebs source lacks: $want" || return 1
	done
	for want in 'variable "region"' 'variable "subnet_id"' 'variable "agent_dir"'; do
		grep -qF -- "$want" "$PACKER" || fail "helper.pkr.hcl lacks: $want" || return 1
	done
	# The builder runs in the install's own public subnet (accounts may have no default VPC), reachable over SSH
	# from this machine's address only.
	grep -qE '^  subnet_id += var\.subnet_id$' <<< "$block" || fail "amazon-ebs source does not build in var.subnet_id" || return 1
	grep -qE '^  associate_public_ip_address += true$' <<< "$block" || fail "amazon-ebs builder gets no public IPv4" || return 1
	! grep -nE '0\.0\.0\.0/0|temporary_security_group_source_cidrs' <<< "$block" >&2 || fail "amazon-ebs opens SSH beyond this machine's address"
}

azure_module_validate_and_max_replicas_1() {
	terraform_azure
	grep -q 'Success! The configuration is valid' "$TMP/tf-azure.log" || { cat "$TMP/tf-azure.log" >&2; return 1; }
	[[ $(cat "$TMP/tf-azure.rc") == 0 ]] || { tail -40 "$TMP/tf-azure.log" >&2; fail "terraform test failed"; } || return 1
	local run
	for run in azure_broker_container_app_single_replica_and_env azure_broker_env_follows_variables azure_broker_identity_pems_reach_env_when_set \
		azure_broker_image_required azure_registry_present azure_vm_size_must_encode_vcpus azure_install_name_validated \
		azure_broker_forwarded_for_from_end_variable azure_forwarded_for_from_end_validated; do
		tftest_run "$run" azure || return 1
	done
	example_passes azure forwarded_for_from_end || return 1
	example_passes azure warm_minutes || return 1
	grep -qE '^[[:space:]]*max_replicas[[:space:]]*=[[:space:]]*1[[:space:]]*$' "$AZURE/broker.tf" || fail "broker.tf lacks max_replicas = 1" || return 1
	# Destroy and apply need no script or extra tool on the creator's machine.
	if grep -nE 'local-exec|null_resource|terraform_data' "$AZURE"/*.tf "$EXAMPLE_AZURE"/*.tf >&2; then
		fail "provisioner in the Azure module or example" || return 1
	fi
	# State lives in broker memory and the secret store.
	if grep -nE 'azurerm_(cosmosdb|mssql|mysql|postgresql|redis|storage_table)' "$AZURE"/*.tf "$EXAMPLE_AZURE"/*.tf >&2; then
		fail "database resource in the Azure module or example" || return 1
	fi
	example_validate azure
}

azure_egress_default_deny_with_named_allows() {
	local run
	for run in azure_egress_default_deny_with_named_allows azure_ingress_baseline azure_no_studio_rule_without_cidrs azure_studio_cidrs_must_be_ipv4; do
		tftest_run "$run" azure || return 1
	done
	# Inline rules would make Terraform own the whole rule list and delete the broker's per-client rules.
	local block
	block=$(hcl_block 'resource "azurerm_network_security_group" "helpers"' "$AZURE/network.tf")
	[[ -n $block ]] || fail "network.tf has no azurerm_network_security_group.helpers" || return 1
	if grep -nE '^[[:space:]]*security_rule[[:space:]]*(=|\{)' <<< "$block" >&2; then
		fail "inline rules in azurerm_network_security_group.helpers" || return 1
	fi
	# The tftest keeps baseline rules apart from the broker's by prefix, priority range and name; keep them in step.
	local provider=$ROOT/UBACloud/Providers/Azure/AzureProvider.cs rules=$ROOT/UBACloud/Providers/FirewallRule.cs prefix
	prefix=$(csharp_const DescriptionPrefix "$rules")
	[[ $prefix == 'ubacloud until=' ]] || fail "FirewallRule description prefix changed to '$prefix'; update azure.tftest.hcl" || return 1
	grep -qE 'const int MinRulePriority = 1000;' "$provider" && grep -qE 'const int MaxRulePriority = 3999;' "$provider" \
		|| fail "AzureProvider rule priorities changed from 1000-3999; update azure.tftest.hcl" || return 1
	grep -qF 'NamePattern(string install) => $"ubacloud-{Regex.Escape(install)}-[0-9a-f]{{10}}";' "$rules" \
		|| fail "FirewallRule name pattern changed; update azure.tftest.hcl" || return 1
}

azure_sweep_job_has_image_and_command() {
	tftest_run sweep_job_carries_no_bearer azure || return 1
	grep -qF 'endpoints.MapPost("/v1/admin/sweep"' "$ROOT/UBACloud/Api/AdminEndpoints.cs" || fail "broker no longer maps POST /v1/admin/sweep" || return 1
	grep -qF '/v1/admin/sweep' "$AZURE/broker.tf" || fail "broker.tf does not call /v1/admin/sweep" || return 1
	# Key Vault access policies cover the whole vault, which holds the signing key: only the creator and the
	# broker get one, and the sweep job has no identity that could ask for a vault token.
	local policies
	policies=$(grep -ohE '^resource "azurerm_key_vault_access_policy" "[a-z_]+"' "$AZURE"/*.tf | sed 's/.* "//; s/"$//' | sort | xargs)
	[[ $policies == "broker creator" ]] || fail "Key Vault access policies: '$policies', want 'broker creator'" || return 1
	! grep -nE '^resource "azurerm_user_assigned_identity" "sweep"' "$AZURE"/*.tf >&2 || fail "the sweep job still has an identity" || return 1
	! grep -nE '"[^"]*curlimages/' "$AZURE"/*.tf >&2 || fail "Docker Hub image in the Azure module" || return 1
}

azure_helpers_and_broker_match_code() {
	local run key
	for run in azure_scale_sets_spot_and_ondemand_at_zero azure_helpers_tags_no_identity_no_custom_data azure_secrets_present \
		azure_key_vault_access azure_broker_role_least_privilege; do
		tftest_run "$run" azure || return 1
	done
	for key in BrokerUrlKey InstallKey; do
		key=$(csharp_const "$key" "$ROOT/UBACloud/Agent/InstanceMetadata.cs")
		grep -qF "\"$key\"" "$AZURE/helpers.tf" "$AZURE/network.tf" || fail "module lacks tag $key" || return 1
	done
	# Every UBACloud__Azure__<X> the module sets must bind to a property of AzureOptions.
	while read -r key; do
		grep -qE "public [A-Za-z<>]+ ${key#UBACloud__Azure__} \{" "$ROOT/UBACloud/Providers/Azure/AzureOptions.cs" \
			|| fail "$key does not bind to AzureOptions" || return 1
	done < <(grep -oE 'UBACloud__Azure__[A-Za-z]+' "$AZURE/broker.tf" | sort -u)
	# The users secret has no Terraform owner; the broker must read a missing secret as "no users".
	grep -qF 'when (ex.Status == 404)' "$ROOT/UBACloud/Providers/Azure/AzureSecretStore.cs" || fail "AzureSecretStore no longer maps 404 to null" || return 1
	! grep -nE '^[[:space:]]*identity[[:space:]]*\{' "$AZURE/helpers.tf" >&2 || fail "helper scale sets have a managed identity" || return 1
	# An autoscale profile could hold the sets at its default capacity and undo every broker scale-out.
	! grep -nE 'azurerm_monitor_autoscale_setting' "$AZURE"/*.tf >&2 || fail "autoscale setting on the helper scale sets" || return 1
}

azure_config_block_has_xml_snippet_and_no_admin_secret() {
	tftest_run azure_config_block_has_xml_snippet_and_no_admin_secret azure || return 1
	tftest_run azure_outputs azure || return 1
	admin_token_command_output azure
}

# packer init + validate with every Azure credential source blanked: validation never calls Azure.
# The builder runs in a temporary resource group named per install, outside the install's group the broker lists,
# so Azure.md's leftover check finds only its own install's.
azure_packer_template_valid() {
	(
		unset ARM_CLIENT_ID ARM_CLIENT_SECRET ARM_SUBSCRIPTION_ID ARM_TENANT_ID AZURE_CLIENT_ID AZURE_CLIENT_SECRET AZURE_TENANT_ID
		mkdir -p "$TMP/azure-config"
		export AZURE_CONFIG_DIR=$TMP/azure-config
		packer_validate azure-arm.helper -var subscription_id=00000000-0000-0000-0000-000000000001 \
			-var location=westeurope -var resource_group=ubacloud-t1
	) || return 1
	local want block eq='[[:space:]]*=[[:space:]]*'
	block=$(hcl_block 'source "azure-arm" "helper"' "$PACKER")
	[[ -n $block ]] || fail "helper.pkr.hcl has no azure-arm source" || return 1
	for want in "use_azure_cli_auth${eq}true" "image_publisher${eq}\"Canonical\"" "image_offer${eq}\"ubuntu-24_04-lts\"" \
		"image_sku${eq}\"server\"" "managed_image_name${eq}\"ubacloud-helper\"" \
		"temp_resource_group_name${eq}\"[$][{]var[.]builder_name[}]-[$][{]local[.]timestamp[}]\""; do
		grep -qE -- "$want" <<< "$block" || fail "azure-arm source lacks: $want" || return 1
	done
	for want in 'variable "resource_group"' 'variable "agent_dir"'; do
		grep -qF -- "$want" "$PACKER" || fail "helper.pkr.hcl lacks: $want" || return 1
	done
}

# packer init + validate with every Google credential source blanked: validation never calls GCP.
# The builder VM runs in the project's default network without the helpers' network tag.
gcp_packer_template_valid() {
	(
		unset GOOGLE_APPLICATION_CREDENTIALS GOOGLE_CREDENTIALS GOOGLE_CLOUD_KEYFILE_JSON GCLOUD_KEYFILE_JSON GOOGLE_OAUTH_ACCESS_TOKEN
		mkdir -p "$TMP/gcloud-config"
		export CLOUDSDK_CONFIG=$TMP/gcloud-config
		packer_validate googlecompute.helper -var project=p -var zone=z || return 1
		# Each cloud's variables are optional in the shared template, so the source itself must reject a missing one.
		if command -v packer > /dev/null && PACKER_PLUGIN_PATH=$TMP/packer-plugins packer validate -only=googlecompute.helper \
			-var zone=z -var "agent_dir=$TMP/agent-stub" "$PACKER" > /dev/null 2>&1; then
			fail "googlecompute.helper validates without project"
		fi
	) || return 1
	local want block eq='[[:space:]]*=[[:space:]]*'
	block=$(hcl_block 'source "googlecompute" "helper"' "$PACKER")
	[[ -n $block ]] || fail "helper.pkr.hcl has no googlecompute source" || return 1
	for want in "project_id${eq}var\.project" "zone${eq}var\.zone" "source_image_family${eq}\"ubuntu-2404-lts-amd64\"" \
		"image_family${eq}\"ubacloud-helper\"" "image_name${eq}"'"ubacloud-helper-[$][{]local[.]timestamp[}]"' "network${eq}\"default\""; do
		grep -qE -- "$want" <<< "$block" || fail "googlecompute source lacks: $want" || return 1
	done
	! grep -nE '^[[:space:]]*tags[[:space:]]*=' <<< "$block" >&2 || fail "googlecompute builder VM carries network tags" || return 1
	# The default 5-minute wait fails the build while the image is still registering.
	grep -qE -- "state_timeout${eq}\"20m\"" <<< "$block" || fail "googlecompute source lacks state_timeout = \"20m\"" || return 1
	for want in 'variable "project"' 'variable "zone"' 'variable "agent_dir"'; do
		grep -qF -- "$want" "$PACKER" || fail "helper.pkr.hcl lacks: $want" || return 1
	done
}

# The setup script labels the image it bakes (install name), so the destroy can find it; labels default to none.
packer_googlecompute_takes_image_labels() {
	local block eq='[[:space:]]*=[[:space:]]*'
	block=$(hcl_block 'source "googlecompute" "helper"' "$PACKER")
	grep -qE -- "image_labels${eq}merge\(var\.image_labels, local\.crypto_labels\)" <<< "$block" \
		|| fail "googlecompute source lacks image_labels = merge(var.image_labels, local.crypto_labels)" || return 1
	hcl_block 'variable "image_labels"' "$PACKER" | grep -qE -- "type${eq}map\(string\)" || fail "image_labels is not a map(string) variable" || return 1
	hcl_block 'variable "image_labels"' "$PACKER" | grep -qE -- "default${eq}\{\}" || fail "image_labels does not default to {}" || return 1
}

# require_uba_crypto (bool, default true) reaches bake.sh as REQUIRE_UBA_CRYPTO on every source; an image baked
# with false carries ubacloud-crypto=optional (GCP label, AWS and Azure tag), a strict one no crypto label.
packer_require_uba_crypto_variable_and_label() {
	local eq='[[:space:]]*=[[:space:]]*' build source labels
	hcl_block 'variable "require_uba_crypto"' "$PACKER" | grep -qE -- "type${eq}bool" || fail "require_uba_crypto is not a bool variable" || return 1
	hcl_block 'variable "require_uba_crypto"' "$PACKER" | grep -qE -- "default${eq}true" || fail "require_uba_crypto does not default to true" || return 1
	build=$(hcl_block build "$PACKER")
	# shellcheck disable=SC2016 # literal HCL interpolation
	grep -qF 'sudo env REQUIRE_UBA_CRYPTO=${var.require_uba_crypto} bash /tmp/Image/bake.sh /tmp/ubacloud-agent' <<< "$build" \
		|| fail "the bake step does not pass require_uba_crypto to bake.sh" || return 1
	grep -qE -- "image_labels${eq}merge\(var\.image_labels, local\.crypto_labels\)" <<< "$(hcl_block 'source "googlecompute" "helper"' "$PACKER")" \
		|| fail "GCP image does not carry local.crypto_labels" || return 1
	grep -qE -- "^  tags${eq}merge\(\{ Name = \"ubacloud-helper-[$][{]local[.]timestamp[}]\" \}, var\.image_labels, local\.crypto_labels\)" <<< "$(hcl_block 'source "amazon-ebs" "helper"' "$PACKER")" \
		|| fail "AWS AMI does not carry local.crypto_labels" || return 1
	grep -qE -- "azure_tags${eq}local\.crypto_labels" <<< "$(hcl_block 'source "azure-arm" "helper"' "$PACKER")" \
		|| fail "Azure image does not carry local.crypto_labels" || return 1
	command -v packer > /dev/null || { echo "    SKIP packer console: packer not installed" >&2; return 0; }
	for source in default false true; do
		local vars=(-var "agent_dir=$TMP")
		[[ $source == default ]] || vars+=(-var "require_uba_crypto=$source")
		labels=$(echo 'jsonencode(local.crypto_labels)' | packer console "${vars[@]}" "$PACKER" 2>&1) || fail "packer console: $labels" || return 1
		if [[ $source == false ]]; then
			[[ $labels == '{"ubacloud-crypto":"optional"}' ]] || fail "require_uba_crypto=false labels: $labels" || return 1
		else
			[[ $labels == '{}' ]] || fail "require_uba_crypto=$source labels: $labels" || return 1
		fi
	done
}

# The builder VM and its disk carry the install's name prefix, so the setup script's leftover cleanup deletes only
# its own install's builder; the prefix defaults to packer-bake for a manual build. The builder carries the image
# labels with ubacloud-install renamed to ubacloud-bake: the running broker treats every VM labelled
# ubacloud-install=<install> as one of its helpers and deletes the builder it does not know mid-bake.
packer_googlecompute_builder_named_per_install() {
	local block eq='[[:space:]]*=[[:space:]]*' labels
	block=$(hcl_block 'source "googlecompute" "helper"' "$PACKER")
	grep -qE -- 'instance_name'"$eq"'"[$][{]var[.]builder_name[}]-[$][{]local[.]timestamp[}]"' <<< "$block" \
		|| fail "googlecompute source lacks instance_name = \"\${var.builder_name}-\${local.timestamp}\"" || return 1
	grep -qE -- "^  labels${eq}local\.builder_labels$" <<< "$block" || fail "googlecompute builder VM lacks labels = local.builder_labels" || return 1
	hcl_block 'variable "builder_name"' "$PACKER" | grep -qE -- "default${eq}\"packer-bake\"" || fail 'builder_name does not default to "packer-bake"' || return 1
	command -v packer > /dev/null || { echo "    SKIP packer console: packer not installed" >&2; return 0; }
	labels=$(echo 'jsonencode(local.builder_labels)' | packer console -var "agent_dir=$TMP" \
		-var 'image_labels={"ubacloud-install"="dev","ubacloud-content"="abc"}' "$PACKER" 2>&1) || fail "packer console: $labels" || return 1
	[[ $labels == '{"ubacloud-bake":"dev","ubacloud-content":"abc"}' ]] || fail "builder labels: $labels" || return 1
	labels=$(echo 'jsonencode(local.builder_labels)' | packer console -var "agent_dir=$TMP" "$PACKER" 2>&1) || fail "packer console: $labels" || return 1
	[[ $labels == '{}' ]] || fail "builder labels without image labels: $labels" || return 1
}

# The AMI and its snapshot carry the setup's tags (install and content), so setup finds the AMI and destroy deletes
# both. The builder instance and Packer's temporary key pair and security group (run_tags) carry the install as
# ubacloud-bake, never ubacloud-install: the running broker terminates every instance tagged ubacloud-install=<install>
# it does not know. The key pair is named per install like the builder.
packer_amazon_builder_tagged_per_install() {
	local block eq='[[:space:]]*=[[:space:]]*'
	block=$(hcl_block 'source "amazon-ebs" "helper"' "$PACKER")
	grep -qE -- "^  tags${eq}merge\(\{ Name = \"ubacloud-helper-[$][{]local[.]timestamp[}]\" \}, var\.image_labels, local\.crypto_labels\)$" <<< "$block" \
		|| fail "amazon-ebs AMI lacks tags = merge({ Name = ... }, var.image_labels, local.crypto_labels)" || return 1
	grep -qE -- "^  snapshot_tags${eq}merge\(var\.image_labels, local\.crypto_labels\)$" <<< "$block" \
		|| fail "amazon-ebs snapshot lacks snapshot_tags = merge(var.image_labels, local.crypto_labels)" || return 1
	grep -qE -- "^  run_tags${eq}merge\(\{ Name = \"[$][{]var[.]builder_name[}]-[$][{]local[.]timestamp[}]\" \}, local\.builder_labels\)$" <<< "$block" \
		|| fail "amazon-ebs builder lacks run_tags = merge({ Name = \"\${var.builder_name}-\${local.timestamp}\" }, local.builder_labels)" || return 1
	grep -qE -- "^  temporary_key_pair_name${eq}\"[$][{]var[.]builder_name[}]-[$][{]local[.]timestamp[}]\"$" <<< "$block" \
		|| fail "amazon-ebs lacks temporary_key_pair_name = \"\${var.builder_name}-\${local.timestamp}\"" || return 1
}

# One template for every cloud: one build runs the bake steps once per source; only Azure generalizes.
packer_single_template() {
	local templates=("$INFRA"/Packer/*.pkr.hcl)
	[[ ${templates[*]} == "$PACKER" ]] || fail "Infra/Packer holds ${templates[*]##*/}, want helper.pkr.hcl only" || return 1
	! grep -rnoE '[A-Za-z0-9_-]+\.pkr\.hcl' "$INFRA/Terraform" --include='*.tf' | grep -v ':helper\.pkr\.hcl$' >&2 \
		|| fail "Terraform names a Packer template other than helper.pkr.hcl" || return 1
	local build source
	build=$(hcl_block build "$PACKER")
	for source in googlecompute.helper amazon-ebs.helper azure-arm.helper; do
		grep -qF "\"source.$source\"" <<< "$build" || fail "build lacks source.$source" || return 1
	done
	[[ $(grep -v '^[[:space:]]*#' <<< "$build" | grep -c 'bake\.sh') == 1 ]] || fail "build runs bake.sh other than once" || return 1
	local deprovision
	deprovision=$(awk '/^  provisioner /{b=""} {b = b $0 "\n"} /^  }$/ && b ~ /waagent -force -deprovision\+user/ {printf "%s", b}' <<< "$build")
	[[ -n $deprovision ]] || fail "build lacks the waagent deprovision step" || return 1
	grep -qE 'only[[:space:]]*=[[:space:]]*\["azure-arm\.helper"\]' <<< "$deprovision" || fail "waagent deprovision is not limited to azure-arm.helper" || return 1
}

# "source version" per entry of every required_providers / required_plugins block on stdin.
required_versions() {
	awk '/required_(providers|plugins)[[:space:]]*\{/ {f=1; d=0}
		f {
			d += gsub(/\{/, "{") - gsub(/\}/, "}")
			if (match($0, /source[[:space:]]*=[[:space:]]*"[^"]*"/)) { s = substr($0, RSTART, RLENGTH); sub(/[^"]*"/, "", s); sub(/"$/, "", s) }
			if (match($0, /version[[:space:]]*=[[:space:]]*"[^"]*"/)) { v = substr($0, RSTART, RLENGTH); sub(/[^"]*"/, "", v); sub(/"$/, "", v); print s " " v }
			if (d == 0) f = 0
		}'
}

# Legal approved the providers and plugins per major version: every constraint has an upper bound, either "<"
# or a two-part "~>" (which pins the major), and google stays on 7.x.
provider_and_plugin_versions_bounded() {
	gcp_main_tf > "$TMP/gcp-main-versions.tf"
	local versions source version google packer
	versions=$(cat "$INFRA"/Terraform/modules/*/*.tf "$INFRA"/Terraform/examples/*/*.tf "$TMP/gcp-main-versions.tf" "$PACKER" | required_versions)
	while read -r source version; do
		[[ $version == *'<'* || $version =~ ^'~>'\ *[0-9]+\.[0-9]+$ ]] || fail "$source \"$version\" has no upper bound" || return 1
	done <<< "$versions"
	google=$(grep -c '^hashicorp/google ' <<< "$versions")
	(( google == 2 )) || fail "hashicorp/google found $google times, want 2 (modules/gcp and setup's main.tf)" || return 1
	! grep '^hashicorp/google ' <<< "$versions" | grep -vxF 'hashicorp/google >= 7.0, < 8.0' >&2 \
		|| fail "hashicorp/google must be \">= 7.0, < 8.0\"" || return 1
	packer=$(required_versions < "$PACKER")
	[[ $packer == $'github.com/hashicorp/googlecompute >= 1.1.0, < 2.0.0\ngithub.com/hashicorp/amazon >= 1.3.0, < 2.0.0\ngithub.com/hashicorp/azure >= 2.0.0, < 3.0.0' ]] \
		|| fail "Packer plugins: $packer" || return 1
}

scripts_shellcheck_clean() {
	command -v shellcheck > /dev/null || { echo "    SKIP: shellcheck not installed" >&2; return 0; }
	shellcheck -x "$HERE/validate.sh" "$INFRA/Image/build-agent.sh"
}

TESTS=(
	scripts_shellcheck_clean
	broker_container_image_config
	broker_container_has_no_baked_settings
	broker_container_app_serves_health_on_http_port
	docker_image_serves_health
	agent_publish_self_contained_not_single_file
	gcp_module_terraform_validate
	gcp_registry_present
	helpers_get_public_ipv4
	helpers_template_matches_agent_and_broker
	gcp_module_has_no_local_exec
	gcp_egress_default_deny_with_named_allows
	gcp_main_tf_validate_and_single_instance
	gcp_config_block_has_xml_snippet_and_no_admin_secret
	gcp_secrets_role_and_sweep_present
	gcp_two_plain_applies_without_target
	aws_module_validate_and_reserved_concurrency_1
	aws_function_url_permissions_left_to_provider
	aws_egress_default_deny_with_named_allows
	aws_sweep_posts_over_https
	aws_helpers_and_broker_match_code
	aws_config_block_has_xml_snippet_and_no_admin_secret
	aws_two_plain_applies_without_target
	aws_packer_template_valid
	aws_main_tf_validate
	azure_module_validate_and_max_replicas_1
	azure_egress_default_deny_with_named_allows
	azure_sweep_job_has_image_and_command
	azure_helpers_and_broker_match_code
	azure_config_block_has_xml_snippet_and_no_admin_secret
	azure_packer_template_valid
	gcp_packer_template_valid
	packer_googlecompute_takes_image_labels
	packer_require_uba_crypto_variable_and_label
	packer_googlecompute_builder_named_per_install
	packer_amazon_builder_tagged_per_install
	packer_single_template
	no_secret_values_in_state
	helper_groups_named_spot_and_ondemand
	provider_and_plugin_versions_bounded
)
(( $# > 0 )) && TESTS=("$@")

failed=0
for test in "${TESTS[@]}"; do
	if "$test"; then echo "PASS $test"; else echo "FAIL $test"; failed=$((failed + 1)); fi
done
echo "$(( ${#TESTS[@]} - failed ))/${#TESTS[@]} passed"
(( failed == 0 ))
