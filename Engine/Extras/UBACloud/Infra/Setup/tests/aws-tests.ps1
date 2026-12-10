# Tests for Infra/Setup/Aws.ps1, dot-sourced by setup-tests.ps1 (its helpers, stub tools and fake broker).
# Aws.ps1 runs in this process against stub aws/terraform/packer/dotnet; per-command answers come from a responses
# file (tool-stub.ps1), the IP lookup and the admin API from the fake broker. Test -Slow marks the setups a quick run
# skips.

$AwsUbtConfig = $GcpUbtConfig
$AwsAccount = '123456789012'
$AwsArn = "arn:aws:sts::${AwsAccount}:assumed-role/AWSReservedSSO_AdministratorAccess_0123abcd/alice@example.com"
$AwsSuffix = '--profile ubacloud --region eu-west-1 --no-cli-pager$'
$AwsCertDir = Join-Path $ProgramDir 'Infra/Terraform/modules/aws/identity-certs'

# A throwaway engine tree with the real Aws.ps1, Common.ps1 and the shipped identity certificates, and stand-ins for
# the files it points tools at. Copied once per run; every call returns it as new.
function New-AwsTree {
	if (-not $script:AwsTree) {
		$root = New-TempDir
		$program = Join-Path $root 'Engine/Extras/UBACloud'
		foreach ($dir in 'Infra/Setup', 'Infra/Image', 'Infra/Packer', 'Infra/Terraform/modules/aws', 'UBACloud') {
			New-Item -ItemType Directory -Path "$program/$dir" -Force | Out-Null
		}
		Copy-Item "$SetupDir/Common.ps1", "$SetupDir/Aws.ps1" "$program/Infra/Setup"
		Copy-Item -Recurse $AwsCertDir "$program/Infra/Terraform/modules/aws/identity-certs"
		Set-Content -Path "$program/Infra/Image/bake.sh" -Value 'echo bake'
		Set-Content -Path "$program/Infra/Packer/helper.pkr.hcl" -Value '# template'
		Set-Content -Path "$program/UBACloud/UBACloud.csproj" -Value '<Project />'
		$engine = Join-Path $root 'Engine'
		$script:AwsTree = [pscustomobject]@{ EngineDir = $engine; Script = "$program/Infra/Setup/Aws.ps1"; WorkDir = Join-Path $engine 'Saved/UBACloud/dev' }
	}
	Reset-Tree $script:AwsTree.EngineDir
	return $script:AwsTree
}

# A finished earlier setup's install.json, as setup writes it.
function New-AwsInstall($Tree, [string]$Json = "{""cloud"":""aws"",""profile"":""ubacloud"",""region"":""eu-west-1"",""availabilityZone"":""eu-west-1a"",""account"":""$AwsAccount""}") {
	New-Item -ItemType Directory -Path $Tree.WorkDir -Force | Out-Null
	Set-Content -Path "$($Tree.WorkDir)/install.json" -Value $Json
}

# What AWS answers on a first setup; $Extra rules come first and win.
function Set-AwsResponses([hashtable[]]$Extra = @()) {
	$rules = @($Extra) + @(
		@{ Match = '^aws configure list-profiles'; Output = "ubacloud`nother" }
		@{ Match = '^aws configure get sso_'; Exit = 1 }
		@{ Match = '^aws sts get-caller-identity'; Output = "{""UserId"":""AROAEXAMPLE:alice@example.com"",""Account"":""$AwsAccount"",""Arn"":""$AwsArn""}" }
		@{ Match = '^aws iam get-role --role-name AWSReservedSSO_AdministratorAccess_0123abcd'; Output = "{""Role"":{""Arn"":""arn:aws:iam::${AwsAccount}:role/aws-reserved/sso.amazonaws.com/eu-west-1/AWSReservedSSO_AdministratorAccess_0123abcd""}}" }
		@{ Match = '^aws iam simulate-principal-policy'; Output = '{"EvaluationResults":[{"EvalActionName":"ec2:RunInstances","EvalDecision":"allowed"}]}' }
		@{ Match = '^aws ec2 describe-instance-type-offerings'; Output = '{"InstanceTypeOfferings":[{"InstanceType":"c6a.8xlarge","Location":"eu-west-1b"},{"InstanceType":"c6a.8xlarge","Location":"eu-west-1a"},{"InstanceType":"c7i.8xlarge","Location":"eu-west-1a"}]}' }
		@{ Match = '^aws service-quotas get-service-quota .*L-34B43A08'; Output = '{"Quota":{"QuotaCode":"L-34B43A08","Value":64.0}}' }
		@{ Match = '^aws service-quotas get-service-quota'; Output = '{"Quota":{"Value":640.0}}' }
		@{ Match = '^aws lambda get-account-settings'; Output = '{"AccountLimit":{"ConcurrentExecutions":1000,"UnreservedConcurrentExecutions":1000}}' }
		@{ Match = '^aws ec2 describe-images'; Output = '{"Images":[]}'; Times = 1 }
		@{ Match = '^aws ec2 describe-images'; Output = '{"Images":[{"ImageId":"ami-0123456789abcdef0","State":"available","BlockDeviceMappings":[{"Ebs":{"SnapshotId":"snap-0123"}}]}]}' }
		@{ Match = '^aws ec2 describe-instances'; Output = '{"Reservations":[]}' }
		@{ Match = '^aws ec2 describe-security-groups'; Output = '{"SecurityGroups":[]}' }
		@{ Match = '^aws ec2 describe-key-pairs'; Output = '{"KeyPairs":[]}' }
		@{ Match = '^aws secretsmanager get-secret-value'; Output = 'test-admin-secret' }
		@{ Match = '^terraform \S+ init'; Output = 'Terraform has been successfully initialized! You should commit the lock file.' }
		@{ Match = '^terraform \S+ apply'; Output = "module.ubacloud.aws_vpc.helpers: Creation complete after 2s`nApply complete! Resources: 1 added`nOutputs:`nubt_config_block = YOUR-DEVELOPER-TOKEN" }
		@{ Match = '^packer build'; Output = '==> amazon-ebs.helper: Launching a source AWS instance...' }
		@{ Match = 'output -raw subnet_id'; Output = 'subnet-0123456789abcdef0' }
		@{ Match = 'output -raw broker_url'; Output = $Broker.Url }
		@{ Match = 'output -raw ubt_config_block'; Output = $AwsUbtConfig }
	)
	$path = Join-Path $TestRoot 'responses.json'
	Set-Content -Path $path -Value (ConvertTo-Json -Depth 5 @{ rules = $rules })
	$env:UBACLOUD_STUB_RESPONSES = $path
}

# Runs Aws.ps1 standalone in this process (tools from UBACLOUD_TEST_TOOLS); returns exit code and output.
# APPDATA points at a scratch folder, so a developer config "for all engine trees" stays in the test. The install is
# dev unless $Options names one (an empty one leaves the choice to the script).
function Invoke-AwsScript($Tree, [string[]]$Words, [hashtable]$Options = @{}, [switch]$Process) {
	$saved = $env:APPDATA, $env:UBACLOUD_TEST_TOOLS
	$env:APPDATA = Join-Path $Tree.EngineDir 'AppData'
	if ($Process) { $env:UBACLOUD_TEST_TOOLS = $ProcessToolsDir }
	try {
		$arguments = @{ Install = 'dev' }
		foreach ($key in $Options.Keys) { $arguments[$key] = $Options[$key] }
		$output = Get-Output { & $Tree.Script @Words @arguments -EngineDir $Tree.EngineDir; $global:AwsExit = $LASTEXITCODE }
	} finally { $env:APPDATA, $env:UBACLOUD_TEST_TOOLS = $saved }
	return [pscustomobject]@{ Code = $global:AwsExit; Output = $output }
}

Test 'aws setup -Yes runs the steps in order: network, bake in its subnet, broker package, second apply, config' {
	$tree = New-AwsTree
	Set-AwsResponses
	$Broker.Log.Clear()
	$profileBefore = $env:AWS_PROFILE
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud'; Yes = $true } -Process
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Equal 0 $script:Prompts.Count 'prompts'
	Assert-Match $run.Output '^\s*UBACloud setup on AWS\r?\n  Sets up a small broker service and helper VMs that only run while you build\.\r?\n  Takes about 25 minutes\.\r?\n' 'intro first'
	Assert-InOrder @(
		"^aws sts get-caller-identity --output json $AwsSuffix"
		"^aws iam get-role --role-name AWSReservedSSO_AdministratorAccess_0123abcd --output json $AwsSuffix"
		"^aws iam simulate-principal-policy --policy-source-arn arn:aws:iam::${AwsAccount}:role/aws-reserved/sso.amazonaws.com/eu-west-1/AWSReservedSSO_AdministratorAccess_0123abcd --action-names .*ec2:RunInstances.* --output json $AwsSuffix"
		"^aws ec2 describe-instance-type-offerings --location-type availability-zone --filters Name=instance-type,Values=c6a.8xlarge,c7i.8xlarge,c7a.8xlarge --output json $AwsSuffix"
		'^terraform -chdir=\S+dev init -input=false -no-color$'
		'^dotnet publish \S+UBACloud.csproj -c Release -r linux-x64 --self-contained true -p:PublishSingleFile=false -p:PublishTrimmed=false -o \S+agent$'
		"^aws ec2 describe-images --owners self --filters Name=tag:ubacloud-install,Values=dev Name=tag:ubacloud-content,Values=[0-9a-f]{20} Name=state,Values=available --output json $AwsSuffix"
		'^terraform -chdir=\S+dev apply -input=false -auto-approve -no-color .*\[ami=""\]$'
		'^terraform -chdir=\S+dev output -raw subnet_id$'
		'^packer init \S+helper.pkr.hcl'
		'^packer build -only=amazon-ebs.helper -var-file=\S+bake.pkrvars.hcl \S+helper.pkr.hcl \[AWS_PROFILE=ubacloud\]$'
		'^aws ec2 describe-images '
		'^terraform -chdir=\S+dev apply -input=false -auto-approve -no-color .*\[ami="ami-0123456789abcdef0"\]$'
		'^terraform -chdir=\S+dev output -raw broker_url$'
		"^aws secretsmanager get-secret-value --secret-id ubacloud-dev-admin --query SecretString --output text $AwsSuffix"
		'^terraform -chdir=\S+dev output -raw ubt_config_block$'
	)
	Assert-Equal 2 @(Get-LogLines | Where-Object { $_ -match '^terraform \S+ apply' }).Count 'two applies'
	Assert-NoCall '-target'
	Assert-NoCall 'describe-vpcs|create-default-vpc'
	Assert-NoCall '^aws sso login'
	Assert-Equal "$profileBefore" "$env:AWS_PROFILE" 'AWS_PROFILE of this process unchanged'

	$vars = Get-Content -Raw "$($tree.WorkDir)/bake.pkrvars.hcl"
	foreach ($part in 'region       = "eu-west-1"', 'subnet_id    = "subnet-0123456789abcdef0"', 'image_labels = { "ubacloud-install" = "dev", "ubacloud-content" = "', 'builder_name = "ubacloud-dev-bake"', 'require_uba_crypto = true') {
		Assert-Contains $vars $part 'Packer variables'
	}
	$bootstrap = Join-Path $tree.WorkDir 'broker/bootstrap'
	Assert-True (Test-Path $bootstrap) 'broker package has a bootstrap'
	Assert-Equal "#!/bin/sh`nexec /var/task/UBACloud serve`n" ([IO.File]::ReadAllText($bootstrap)) 'bootstrap (LF only)'
	$tfvars = Get-Content -Raw "$($tree.WorkDir)/terraform.tfvars"
	foreach ($part in 'profile      = "ubacloud"', 'region       = "eu-west-1"', 'availability_zone = "eu-west-1a"', 'install      = "dev"', 'max_helpers  = 4', 'warm_minutes = 5', 'ami          = "ami-0123456789abcdef0"') {
		Assert-Contains $tfvars $part 'tfvars'
	}
	$main = Get-Content -Raw "$($tree.WorkDir)/main.tf"
	$source = [regex]::Match($main, 'module "ubacloud" \{\s*source\s*=\s*"([^"]+)"').Groups[1].Value
	Assert-True (Test-Path (Join-Path $tree.WorkDir "$source/identity-certs/eu-west-1.pem")) "module source <$source> points at Infra/Terraform/modules/aws"
	foreach ($name in 'install', 'availability_zone', 'ami', 'instance_types', 'max_helpers', 'warm_minutes', 'studio_cidrs', 'cas_partition') {
		Assert-True ($main -match "variable ""$name""") "main.tf declares $name"
		Assert-True ($main -match "\n\s+$name\s+= var\.$name\r?\n") "main.tf passes $name to the module"
	}
	Assert-Match $main 'broker_dir\s+= "\$\{path\.module\}/broker"' 'main.tf passes the broker package'
	Assert-Match $main 'profile\s+= var\.profile == "" \? null : var\.profile' 'provider uses the profile'
	$install = Get-Content -Raw "$($tree.WorkDir)/install.json" | ConvertFrom-Json
	Assert-Equal 'cloud|profile|region|availabilityZone|account|allowUnencryptedShaders' (@($install.PSObject.Properties.Name) -join '|') 'install.json keys'
	Assert-Equal "aws|ubacloud|eu-west-1|eu-west-1a|$AwsAccount|False" "$($install.cloud)|$($install.profile)|$($install.region)|$($install.availabilityZone)|$($install.account)|$($install.allowUnencryptedShaders)" 'install.json'

	$xml = [xml](Get-Content -Raw "$($tree.EngineDir)/Saved/UnrealBuildTool/BuildConfiguration.xml")
	Assert-Equal 'dev-token-for-alice' $xml.Configuration.Horde.Token 'creator token'
	Assert-Contains ($Broker.Log -join "`n") 'POST /v1/admin/tokens auth=ok body={"user":"alice"}' 'mint'
}

Test -Slow 'aws setup shows numbered step lines, the summary and a clean success screen' {
	$tree = New-AwsTree
	Set-AwsResponses
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud'; Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	$steps = @(
		'Getting Terraform, Packer and the AWS CLI \.\.\.\s*ok'
		'Checking profile ubacloud \.\.\.\s*ok'
		"Signing in to AWS \.\.\.\s*ok \(alice@example\.com in account $AwsAccount\)"
		'Checking permissions \.\.\.\s*ok \(\d+ of \d+\)'
		'Removing leftovers of an interrupted run \.\.\.\s*ok \(first setup\)'
		'Checking capacity in eu-west-1 \.\.\.\s*warning \(zone eu-west-1a\)\s+spot vCPU quota in eu-west-1 is 64; 4 helpers of 32 vCPUs need 128\.'
		'Preparing Terraform \.\.\.\s*ok'
		'Creating the helper network \.\.\.[^\[]*ok \(1 changed, \d+:\d\d\)'
		'Building the helper image \.\.\.[^\[]*ok \(ami-0123456789abcdef0'
		'Packaging the broker \.\.\.\s*ok'
		'Creating the cloud resources \.\.\.[^\[]*ok \(1 changed, \d+:\d\d\)'
		'Checking the broker \.\.\.\s*ok \(sees you as 203\.0\.113\.7\)'
		'Your developer token \.\.\.\s*ok \(user alice\)'
	)
	for ($i = 0; $i -lt $steps.Count; $i++) { Assert-Match $run.Output ("\[$($i + 1)/$($steps.Count)\] " + $steps[$i]) "step $($i + 1)" }
	Assert-Contains $run.Output 'https://eu-west-1.console.aws.amazon.com/servicequotas/home/services/ec2/quotas/L-34B43A08' 'quota link'
	foreach ($line in "Ready to create UBACloud install 'dev' (resources named ubacloud-dev-...):",
		"  AWS account:           $AwsAccount   (profile ubacloud)", '  Region/zone:           eu-west-1 / eu-west-1a',
		'  Helpers:               up to 4 x 32 vCPUs (c6a.8xlarge, c7i.8xlarge, c7a.8xlarge), spot first, shut down after 5 min idle',
		'  Creates:               ', '  Helper image:          new, built (about 15-20 min)',
		'  Billing:               your AWS account; helpers run only while you build',
		'  Change with:           -Install, -MaxHelpers, -IdleMinutes (for example UBACloud.bat setup aws -MaxHelpers 8)') {
		Assert-Contains $run.Output $line 'summary'
	}
	$end = $run.Output.Substring($run.Output.IndexOf('UBACloud is ready.'))
	foreach ($line in "  Broker:       $($Broker.Url)", "  Your config:  $(Get-TreeConfigPath $tree.EngineDir) (token for alice)", '  Remove it all:   UBACloud.bat destroy') {
		Assert-Contains $end $line 'success screen'
	}
	Assert-CleanScreen $run.Output
	Assert-NotContains $run.Output '> aws' 'screen'
	Assert-Contains (Get-RunLog $tree 'setup') '> aws sts get-caller-identity' 'run log'
}

Test 'aws setup lists the profiles, asks which one and proposes the only or saved one' {
	$tree = New-AwsTree
	Set-AwsResponses
	Add-Answer '1', '', ''
	$run = Invoke-AwsScript $tree @('setup')
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Equal 'Profile (number or name)|Continue? [Y/n]|Choice [1]' ($script:Prompts -join '|') 'prompts'
	Assert-Match $run.Output '\[1\] ubacloud\s*\r?\n\s*\[2\] other' 'profile list'
	Assert-Contains $run.Output 'Which AWS profile should UBACloud use?' 'question'
	Assert-Contains (Get-StubLog) 'aws sts get-caller-identity --output json --profile ubacloud ' 'profile used'

	Set-AwsResponses
	$script:Prompts.Clear()
	Add-Answer '', '', ''
	$run = Invoke-AwsScript $tree @('setup')
	Assert-Equal 0 $run.Code "re-run exit code; output:`n$($run.Output)"
	Assert-Equal 'Profile (number or name) [1]|Continue? [Y/n]|Choice [1]' ($script:Prompts -join '|') 'saved profile proposed'

	$tree = New-AwsTree
	Set-AwsResponses @(@{ Match = '^aws configure list-profiles'; Output = 'okta-1234-prod_team-ucs' })
	Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
	Add-Answer 'typo', ''
	$run = Invoke-AwsScript $tree @('setup')
	Assert-True ($run.Code -ne 0) 'non-zero exit code for an unknown profile'
	Assert-Equal 'Profile (number or name) [1]' $script:Prompts[0] 'only profile proposed'
	Assert-Contains $run.Output "Profile 'typo' is not set up in the AWS CLI; profiles: okta-1234-prod_team-ucs." 'error'
	Assert-NoCall '^aws sts'
}

Test 'aws setup without profiles stops with the aws configure sso command; with -Yes and several profiles it names -Profile' {
	$tree = New-AwsTree
	Set-AwsResponses @(@{ Match = '^aws configure list-profiles'; Output = '' })
	$run = Invoke-AwsScript $tree @('setup')
	Assert-Equal 1 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output "UBACloud found no AWS CLI profile. Create one with: $(Get-TestTool 'aws') configure sso" 'error'
	Assert-Equal 0 $script:Prompts.Count 'prompts'
	Assert-NoCall '^aws sts'

	$tree = New-AwsTree
	Set-AwsResponses
	Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
	$run = Invoke-AwsScript $tree @('setup') @{ Yes = $true }
	Assert-True ($run.Code -ne 0) 'non-zero exit code'
	Assert-Contains $run.Output 'pass -Profile <name> (profiles: ubacloud, other)' 'error'
	Assert-NoCall '^aws sts'
}

$SsoExpired = 'Error when retrieving token from sso: Token has expired and refresh failed'
$KeysExpired = 'An error occurred (ExpiredToken) when calling the GetCallerIdentity operation: The security token included in the request is expired'

Test 'aws setup with -Yes stops on an expired SSO sign-in with the command to run' {
	$tree = New-AwsTree
	Set-AwsResponses @(
		@{ Match = '^aws configure get sso_session --profile ubacloud'; Output = 'my-sso' }
		@{ Match = '^aws sts get-caller-identity'; Stderr = $SsoExpired; Exit = 255 }
	)
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud'; Yes = $true }
	Assert-Equal 1 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output "Your AWS sign-in for profile ubacloud has expired. Run: $(Get-TestTool 'aws') sso login --profile ubacloud, then run the setup again." 'error'
	Assert-NoCall '^aws sso login'
}

Test 'aws setup signs in again with aws sso login on an expired SSO sign-in when interactive, then goes on' {
	$tree = New-AwsTree
	Set-AwsResponses @(
		@{ Match = '^aws configure get sso_start_url --profile ubacloud'; Output = 'https://example.awsapps.com/start' }
		@{ Match = '^aws sts get-caller-identity'; Stderr = $SsoExpired; Exit = 255; Times = 1 }
	)
	Add-Answer 'n'
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud' }
	Assert-Contains $run.Output 'Stopped at your request' 'reached the summary'
	Assert-InOrder @('^aws sts get-caller-identity', '^aws sso login --profile ubacloud ', '^aws sts get-caller-identity', '^aws iam simulate-principal-policy')
}

Test 'aws setup on expired credentials of a profile without SSO points at the organization''s sign-in' {
	$tree = New-AwsTree
	Set-AwsResponses @(@{ Match = '^aws sts get-caller-identity'; Stderr = $KeysExpired; Exit = 254 })
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud' }
	Assert-Equal 1 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output 'Your AWS sign-in for profile ubacloud has expired or is missing; sign in again the way your organization provides, then run the setup again.' 'error'
	Assert-NoCall '^aws sso login'
	Assert-NoCall 'credentials'
}

Test 'aws setup refuses the root user and an install''s profile that signs in to another account' {
	$tree = New-AwsTree
	Set-AwsResponses @(@{ Match = '^aws sts get-caller-identity'; Output = "{""UserId"":""$AwsAccount"",""Account"":""$AwsAccount"",""Arn"":""arn:aws:iam::${AwsAccount}:root""}" })
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud'; Yes = $true }
	Assert-Equal 1 $run.Code "root exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output 'root user' 'root error'
	Assert-NoCall '^aws iam'

	$tree = New-AwsTree
	New-AwsInstall $tree '{"cloud":"aws","profile":"ubacloud","region":"eu-west-1","availabilityZone":"eu-west-1a","account":"999999999999"}'
	Set-AwsResponses
	Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
	$run = Invoke-AwsScript $tree @('setup') @{ Yes = $true }
	Assert-Equal 1 $run.Code "other account exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output "Install 'dev' lives in AWS account 999999999999, but profile ubacloud signs in to $AwsAccount" 'account error'
	Assert-NoCall '^terraform'
}

# The install.json of a Google Cloud install named dev.
function New-GcpDevInstall($Tree) {
	New-AwsInstall $Tree '{"cloud":"gcp","project":"my-project","region":"europe-west4","zone":"europe-west4-a","allowUnencryptedShaders":false}'
	return Get-Content -Raw "$($Tree.WorkDir)/install.json"
}

Test 'aws setup without -Install uses dev for every cloud and refuses dev when it is a Google Cloud install' {
	$tree = New-AwsTree
	$before = New-GcpDevInstall $tree
	Set-AwsResponses
	$run = Invoke-AwsScript $tree @('setup') @{ Install = ''; Profile = 'ubacloud'; Yes = $true }
	Assert-Equal 1 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output "Install 'dev' is a Google Cloud install. Use -Install <other name> for AWS, for example -Install aws." 'message'
	Assert-NoCall '^(aws|terraform|packer|dotnet) '
	Assert-Equal $before (Get-Content -Raw "$($tree.WorkDir)/install.json") 'dev install.json unchanged'
	Assert-True (-not (Test-Path "$($tree.EngineDir)/Saved/UBACloud/aws")) 'no install aws'
}

Test 'aws setup, token, status and destroy refuse a Google Cloud install before anything else' {
	$tree = New-AwsTree
	$before = New-GcpDevInstall $tree
	Set-AwsResponses
	foreach ($words in @(@('setup'), @('token', 'add', 'bob'), @('token', 'revoke', 'bob'), @('status'), @('destroy'))) {
		Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
		$run = Invoke-AwsScript $tree $words @{ Profile = 'ubacloud'; Yes = $true }
		Assert-Equal 1 $run.Code "exit code of $($words -join ' '); output:`n$($run.Output)"
		Assert-Contains $run.Output "Install 'dev' is a Google Cloud install. Use -Install <other name> for AWS, for example -Install aws." "message of $($words -join ' ')"
		Assert-NoCall '^(aws|terraform|packer|dotnet) '
		Assert-Equal $before (Get-Content -Raw "$($tree.WorkDir)/install.json") 'install.json unchanged'
		Assert-Equal 'install.json' ((Get-ChildItem -Name -Path $tree.WorkDir) -join '|') "nothing written by $($words -join ' ')"
	}
}

Test 'aws setup rejects inputs outside the AWS formats and regions without a shipped certificate before any tool runs' {
	$cases = @(
		@{ Options = @{ Profile = 'p&calc' }; Message = "Profile 'p&calc'" }
		@{ Options = @{ Profile = 'ubacloud'; Region = 'eu west 1' }; Message = "Region 'eu west 1'" }
		@{ Options = @{ Profile = 'ubacloud'; Region = 'xx-nowhere-9' }; Message = "Region 'xx-nowhere-9'" }
		@{ Options = @{ Profile = 'ubacloud'; MaxHelpers = '0' }; Message = "MaxHelpers '0'" }
		@{ Options = @{ Profile = 'ubacloud'; IdleMinutes = '1441' }; Message = "IdleMinutes '1441'" }
	)
	foreach ($case in $cases) {
		$tree = New-AwsTree
		Set-AwsResponses
		Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
		$options = $case.Options
		$options.Yes = $true
		$run = Invoke-AwsScript $tree @('setup') $options
		Assert-True ($run.Code -ne 0) "non-zero exit code for $($case.Message)"
		Assert-Contains $run.Output $case.Message 'message'
		Assert-NoCall '^aws'
	}
}

Test 'every shipped identity certificate is an RSA-2048 PEM named for its region' {
	$files = @(Get-ChildItem -Path $AwsCertDir -Filter '*.pem')
	Assert-True ($files.Count -ge 30) "certificates shipped: $($files.Count)"
	Assert-True (Test-Path "$AwsCertDir/eu-west-1.pem") 'the default region has one'
	foreach ($file in $files) {
		Assert-Match $file.BaseName '^[a-z]{2}-[a-z]+-\d$' 'file name'
		$text = Get-Content -Raw $file.FullName
		Assert-Match $text '^-----BEGIN CERTIFICATE-----\n[A-Za-z0-9+/=\n]+-----END CERTIFICATE-----\n$' "$($file.Name) PEM"
		$base64 = ($text -replace '-----[A-Z ]+-----', '') -replace '\s', ''
		$certificate = New-Object Security.Cryptography.X509Certificates.X509Certificate2 (, [Convert]::FromBase64String($base64))
		$key = [Security.Cryptography.X509Certificates.RSACertificateExtensions]::GetRSAPublicKey($certificate)
		Assert-Equal 2048 ($key.ExportParameters($false).Modulus.Length * 8) "$($file.Name) key size"
	}
}

Test 'aws setup removes only its own install''s bake leftovers, found by their ubacloud-bake tag' {
	$tree = New-AwsTree
	New-AwsInstall $tree
	Set-AwsResponses @(
		@{ Match = '^aws ec2 describe-instances --filters Name=tag:ubacloud-bake,Values=dev '; Output = '{"Reservations":[{"Instances":[{"InstanceId":"i-0bake"}]}]}' }
		@{ Match = '^aws ec2 describe-security-groups --filters Name=tag:ubacloud-bake,Values=dev '; Output = '{"SecurityGroups":[{"GroupId":"sg-0bake"}]}' }
		@{ Match = '^aws ec2 describe-key-pairs --filters Name=tag:ubacloud-bake,Values=dev '; Output = '{"KeyPairs":[{"KeyName":"ubacloud-dev-bake-20261106"}]}' }
		@{ Match = '^aws ec2 describe-images'; Output = '{"Images":[{"ImageId":"ami-0123456789abcdef0","State":"available"}]}' }
	)
	$run = Invoke-AwsScript $tree @('setup') @{ Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-InOrder @(
		'^aws ec2 describe-instances --filters Name=tag:ubacloud-bake,Values=dev Name=instance-state-name,Values=pending,running,stopping,stopped --output json '
		'^aws ec2 terminate-instances --instance-ids i-0bake '
		'^aws ec2 wait instance-terminated --instance-ids i-0bake '
		'^aws ec2 delete-security-group --group-id sg-0bake '
		'^aws ec2 delete-key-pair --key-name ubacloud-dev-bake-20261106 '
		'^terraform -chdir=\S+ init'
	)
	Assert-NoCall '^packer build'
	Assert-Match $run.Output 'Building the helper image \.\.\.[^\[]*ok \(reused ami-0123456789abcdef0\)' 'reused image'
}

Test -Slow 'aws setup -AllowUnencryptedShaders warns, bakes its own image and keeps the choice' {
	$tree = New-AwsTree
	Set-AwsResponses
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud'; Yes = $true; AllowUnencryptedShaders = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Equal "  $ShaderWarning|  $ShaderWarning" ((Get-ShaderWarnings) -join '|') 'yellow warning in the summary and on the success screen'
	Assert-Contains (Get-Content -Raw "$($tree.WorkDir)/bake.pkrvars.hcl") 'require_uba_crypto = false' 'Packer variables'
	Assert-Equal 'True' (Get-Content -Raw "$($tree.WorkDir)/install.json" | ConvertFrom-Json).allowUnencryptedShaders 'saved'
	Set-AwsResponses
	$run = Invoke-AwsScript $tree @('setup') @{ Yes = $true }
	Assert-Equal 2 (Get-ShaderWarnings).Count 'a re-run keeps the choice'
}

Test 'aws setup warns when it cannot check permissions or finds gaps, and never stops for them' {
	$tree = New-AwsTree
	Set-AwsResponses @(@{ Match = '^aws iam get-role'; Stderr = 'An error occurred (AccessDenied) when calling the GetRole operation'; Exit = 254 })
	Add-Answer 'n'
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud' }
	Assert-Match $run.Output 'Checking permissions \.\.\.\s*warning \(skipped\)' 'skipped'
	Assert-Contains $run.Output 'Could not check your permissions' 'hint'
	Assert-Contains $run.Output 'Stopped at your request' 'went on to the summary'

	Set-AwsResponses @(@{ Match = '^aws iam simulate-principal-policy'; Output = '{"EvaluationResults":[{"EvalActionName":"iam:CreateRole","EvalDecision":"implicitDeny"},{"EvalActionName":"lambda:CreateFunction","EvalDecision":"explicitDeny"},{"EvalActionName":"ec2:RunInstances","EvalDecision":"allowed"}]}' })
	Add-Answer 'n'
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud' }
	Assert-Match $run.Output 'Checking permissions \.\.\.\s*warning' 'warning'
	Assert-Contains $run.Output 'iam:CreateRole, lambda:CreateFunction' 'missing actions'
	Assert-Contains $run.Output 'Stopped at your request' 'went on to the summary'
}

# Organizations often remove every default VPC; the bake runs in the subnet of the install's own network.
Test 'aws setup needs no default VPC and creates none' {
	$tree = New-AwsTree
	Set-AwsResponses @(@{ Match = '^aws ec2 describe-vpcs'; Output = '{"Vpcs":[]}' })
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud'; Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-NoCall 'describe-vpcs|create-default-vpc'
	Assert-NotContains $run.Output 'default VPC' 'output'
}

Test 'aws setup re-run with an image of the same content keeps its ami in both applies and bakes nothing' {
	$tree = New-AwsTree
	New-AwsInstall $tree
	Set-Content -Path "$($tree.WorkDir)/terraform.tfvars" -Value 'ami          = "ami-0123456789abcdef0"'
	Set-AwsResponses @(@{ Match = '^aws ec2 describe-images'; Output = '{"Images":[{"ImageId":"ami-0123456789abcdef0","State":"available"}]}' })
	$run = Invoke-AwsScript $tree @('setup') @{ Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	$applies = @(Get-LogLines | Where-Object { $_ -match '^terraform \S+ apply' })
	Assert-Equal 2 $applies.Count 'two applies'
	foreach ($apply in $applies) { Assert-Match $apply '\[ami="ami-0123456789abcdef0"\]$' 'apply keeps the running ami' }
	Assert-NoCall '^packer'
	Assert-NoCall 'output -raw subnet_id'
	Assert-Match $run.Output 'Building the helper image \.\.\.[^\[]*ok \(reused ami-0123456789abcdef0\)' 'reused image'
}

Test 'aws setup warns when the Lambda concurrency leaves no room for the broker' {
	$tree = New-AwsTree
	Set-AwsResponses @(@{ Match = '^aws lambda get-account-settings'; Output = '{"AccountLimit":{"ConcurrentExecutions":10,"UnreservedConcurrentExecutions":10}}' })
	Add-Answer 'n'
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud' }
	Assert-Contains $run.Output 'Lambda allows 10 concurrent executions in eu-west-1' 'warning'
	Assert-Contains $run.Output 'https://eu-west-1.console.aws.amazon.com/servicequotas/home/services/lambda/quotas/L-B99A9384' 'link'
}

Test -Slow 'aws setup -Yes keeps a creator config of another server and says how to switch' {
	$tree = New-AwsTree
	New-AwsInstall $tree
	$path = Set-CreatorConfig $tree 'https://horde.example.com/'
	$before = Get-Content -Raw $path
	Set-AwsResponses
	$Broker.Log.Clear()
	$run = Invoke-AwsScript $tree @('setup') @{ Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Equal $before (Get-Content -Raw $path) 'config of another server'
	Assert-Equal 0 (Get-MintCount) 'tokens minted'
	Assert-Contains $run.Output 'Your config still uses https://horde.example.com. To switch: UBACloud.bat token add alice -Install dev' 'hint'
}

Test 'aws setup keeps every secret out of the screen, the run log and recorded command lines' {
	$tree = New-AwsTree
	Set-AwsResponses
	$Broker.Log.Clear()
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud'; Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	$recorded = (Get-StubLog) + ($Broker.Log -join "`n") + (Get-RunLog $tree 'setup')
	Assert-NotContains $run.Output 'test-admin-secret' 'output'
	Assert-NotContains $recorded 'test-admin-secret' 'recorded calls'
}

Test -Slow 'aws setup shows the AWS bake estimate while it waits' {
	$tree = New-AwsTree
	Set-AwsResponses @(@{ Match = '^packer build'; Output = '==> amazon-ebs.helper: Launching a source AWS instance...'; Sleep = 3 })
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud'; Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Match $run.Output '\d+:\d\d elapsed, usually 15-20 min\)' 'bake estimate'
}

# The AWS provider follows the region; a re-run in another one would leave the old install running there.
Test 'aws setup refuses another region for an existing install before any tool runs' {
	$tree = New-AwsTree
	New-AwsInstall $tree
	$before = Get-Content -Raw "$($tree.WorkDir)/install.json"
	Set-AwsResponses
	Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud'; Region = 'us-east-1'; Yes = $true }
	Assert-True ($run.Code -ne 0) "non-zero exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output "Install 'dev' is in eu-west-1." 'message'
	Assert-NoCall '^(aws|terraform|packer)'
	Assert-Equal $before (Get-Content -Raw "$($tree.WorkDir)/install.json") 'install.json unchanged'
	Assert-True (-not (Test-Path "$($tree.WorkDir)/terraform.tfvars")) 'no tfvars written'
}

Test 'aws setup declined at Continue removes the new install folder' {
	$tree = New-AwsTree
	Set-AwsResponses
	Add-Answer 'n'
	$run = Invoke-AwsScript $tree @('setup') @{ Profile = 'ubacloud' }
	Assert-True ($run.Code -ne 0) 'non-zero exit code'
	Assert-True (-not (Test-Path $tree.WorkDir)) "new install folder removed; output:`n$($run.Output)"
}

Test 'aws token add, revoke and status sign in, then call the broker with the admin token from Secrets Manager' {
	$tree = New-AwsTree
	New-AwsInstall $tree
	Set-AwsResponses
	$Broker.Log.Clear()
	$run = Invoke-AwsScript $tree @('token', 'add', 'bob') @{ MaxHelpers = '2' }
	Assert-Equal 0 $run.Code "add exit code; output:`n$($run.Output)"
	Assert-Equal 'dev-token-for-bob' ([xml][regex]::Match($run.Output, '(?s)<\?xml.*</Configuration>').Value).Configuration.Horde.Token 'token'
	Assert-Match $run.Output '\[2/3\] Signing in to AWS \.\.\.\s*ok' 'sign-in step'
	Assert-Match $run.Output '\[3/3\] Creating a token for bob \.\.\.\s*ok' 'step line'
	Assert-Contains ($Broker.Log -join "`n") '"maxHelpers":2' 'mint request'
	Assert-InOrder @("^aws secretsmanager get-secret-value --secret-id ubacloud-dev-admin --query SecretString --output text $AwsSuffix")
	Assert-NotContains $run.Output 'test-admin-secret' 'output'
	Assert-Equal 0 $script:Prompts.Count 'no config question for someone else'

	$Broker.Log.Clear()
	$run = Invoke-AwsScript $tree @('token', 'revoke', 'bob')
	Assert-Equal 0 $run.Code "revoke exit code; output:`n$($run.Output)"
	Assert-Contains ($Broker.Log -join "`n") 'POST /v1/admin/tokens/bob/revoke auth=ok' 'revoke request'

	$run = Invoke-AwsScript $tree @('status')
	Assert-Equal 0 $run.Code "status exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output $Broker.Url 'broker URL'
	Assert-Contains $run.Output 'h1' 'helper'
	Assert-CleanScreen $run.Output
}

Test 'aws token add for the creator offers the developer config choice' {
	$tree = New-AwsTree
	New-AwsInstall $tree
	Set-AwsResponses
	Add-Answer ''
	$run = Invoke-AwsScript $tree @('token', 'add', 'alice')
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Equal 'Choice [1]' ($script:Prompts -join '|') 'prompts'
	Assert-Equal 'dev-token-for-alice' ([xml](Get-Content -Raw "$($tree.EngineDir)/Saved/UnrealBuildTool/BuildConfiguration.xml")).Configuration.Horde.Token 'tree config'
}

Test 'aws status takes -Profile, checks its account and remembers it' {
	$tree = New-AwsTree
	New-AwsInstall $tree
	Set-AwsResponses
	$run = Invoke-AwsScript $tree @('status') @{ Profile = 'okta-1234-prod_team-ucs' }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-InOrder @('^aws sts get-caller-identity --output json --profile okta-1234-prod_team-ucs --region eu-west-1 ')
	Assert-Equal 'okta-1234-prod_team-ucs' (Get-Content -Raw "$($tree.WorkDir)/install.json" | ConvertFrom-Json).profile 'remembered'
	Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
	$run = Invoke-AwsScript $tree @('status')
	Assert-InOrder @('^aws secretsmanager get-secret-value .*--profile okta-1234-prod_team-ucs ')
}

Test 'aws destroy asks with default No, then destroys, deletes the images with their snapshots and the developer config' {
	$tree = New-AwsTree
	New-AwsInstall $tree
	Write-BuildConfiguration -Path (Get-TreeConfigPath $tree.EngineDir) -Xml ($AwsUbtConfig.Replace('YOUR-DEVELOPER-TOKEN', 'dev-token'))
	Set-AwsResponses
	Add-Answer ''
	$run = Invoke-AwsScript $tree @('destroy')
	Assert-True ($run.Code -ne 0) 'Enter deletes nothing'
	Assert-NoCall 'destroy'

	Set-AwsResponses @(
		@{ Match = '^aws ec2 describe-images'; Output = '{"Images":[{"ImageId":"ami-0aaa","BlockDeviceMappings":[{"DeviceName":"/dev/sda1","Ebs":{"SnapshotId":"snap-0aaa"}}]}]}' }
		@{ Match = '^aws ec2 describe-instances --filters Name=instance-state-name'; Output = '{"Reservations":[{"Instances":[{"InstanceId":"i-0other","Tags":[{"Key":"ubacloud-install","Value":"dev-2"}]},{"InstanceId":"i-0left","Tags":[{"Key":"ubacloud-bake","Value":"dev"}]}]}]}' }
		@{ Match = '^aws ec2 describe-security-groups --filters Name=tag:ubacloud-bake,Values=dev '; Output = '{"SecurityGroups":[{"GroupId":"sg-0bake"}]}' }
		@{ Match = '^aws ec2 describe-key-pairs --filters Name=tag:ubacloud-bake,Values=dev '; Output = '{"KeyPairs":[{"KeyName":"ubacloud-dev-bake-20261106"}]}' }
	)
	Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
	Add-Answer 'y'
	$run = Invoke-AwsScript $tree @('destroy') -Process
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	# An interrupted bake's security group sits in the install's VPC and would keep Terraform from deleting it.
	Assert-InOrder @(
		'^aws sts get-caller-identity'
		'^aws ec2 describe-instances --filters Name=tag:ubacloud-bake,Values=dev '
		'^aws ec2 delete-security-group --group-id sg-0bake '
		'^aws ec2 delete-key-pair --key-name ubacloud-dev-bake-20261106 '
		'^terraform -chdir=\S+dev init -input=false -no-color$'
		'^terraform -chdir=\S+dev destroy -input=false -auto-approve -no-color$'
		"^aws ec2 describe-images --owners self --filters Name=tag:ubacloud-install,Values=dev --output json $AwsSuffix"
		'^aws ec2 deregister-image --image-id ami-0aaa '
		'^aws ec2 delete-snapshot --snapshot-id snap-0aaa '
		'^aws ec2 describe-instances --filters Name=instance-state-name,Values=pending,running,stopping,stopped --output json '
		'^terraform -chdir=\S+dev state list$'
	)
	Assert-True (Test-Path "$($tree.WorkDir)/broker/bootstrap") 'a broker package for Terraform to read, even when the folder was gone'
	$steps = @(
		'Getting Terraform and the AWS CLI \.\.\.\s*ok'
		'Signing in to AWS \.\.\.\s*ok'
		'Removing leftovers of an interrupted run \.\.\.\s*ok'
		'Preparing Terraform \.\.\.\s*ok'
		'Destroying the cloud resources \.\.\.[^\[]*ok'
		'Deleting the helper images \.\.\.\s*ok \(1\)'
		'Checking for leftovers \.\.\.\s*warning'
		'Removing your developer config \.\.\.\s*ok'
	)
	for ($i = 0; $i -lt $steps.Count; $i++) { Assert-Match $run.Output ("\[$($i + 1)/$($steps.Count)\] " + $steps[$i]) "step $($i + 1)" }
	Assert-Contains $run.Output 'Left over: i-0left' 'leftover of this install'
	Assert-NotContains $run.Output 'i-0other' 'instance of another install'
	Assert-NotContains (Get-Content -Raw (Get-TreeConfigPath $tree.EngineDir)) 'dev-token' 'developer config'
	Assert-Contains $run.Output "UBACloud install 'dev' is removed." 'end'
}

Test 'aws destroy refuses a profile that signs in to another account' {
	$tree = New-AwsTree
	New-AwsInstall $tree '{"cloud":"aws","profile":"ubacloud","region":"eu-west-1","availabilityZone":"eu-west-1a","account":"999999999999"}'
	Set-AwsResponses
	$run = Invoke-AwsScript $tree @('destroy') @{ Yes = $true }
	Assert-Equal 1 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output "lives in AWS account 999999999999" 'error'
	Assert-NoCall '^terraform'
}
