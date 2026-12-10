# Tests for Infra/Setup/Gcp.ps1, dot-sourced by setup-tests.ps1 (its helpers, stub tools and fake broker).
# Gcp.ps1 runs in this process against stub gcloud/terraform/packer/dotnet; per-command answers come from a
# responses file (tool-stub.ps1), testIamPermissions and the IP lookup from the fake broker. The stubs run in this
# process too, except packer build; the setup and destroy tests with Invoke-Gcp -Process run the tools as
# processes, gcloud through cmd.exe on Windows. Test -Slow marks the setups a quick run skips.

$env:UBACLOUD_TEST_WEB_URL = $Broker.Url
$GcpUbtConfig = @"
<?xml version="1.0" encoding="utf-8" ?>
<Configuration xmlns="https://www.unrealengine.com/BuildConfiguration">
  <UnrealBuildAccelerator><bUseCrypto>true</bUseCrypto></UnrealBuildAccelerator>
  <Horde>
    <Server>$($Broker.Url)</Server>
    <Token>YOUR-DEVELOPER-TOKEN</Token>
    <Pool>ubacloud</Pool>
  </Horde>
</Configuration>
"@
$Secrets = 'test-admin-secret', 'user-token-secret', 'adc-token-secret'
$ShaderWarning = "Shader compiles: allowed WITHOUT encryption $([char]0x2014) shader sources and results cross the internet unprotected"

# A throwaway engine tree with the real Gcp.ps1 and Common.ps1 and stand-ins for the files it points tools at.
# Copied once per run like New-TestTree; every call returns it as new, without the install, configs and gcloud
# folder an earlier setup wrote below Engine.
function New-GcpTree {
	if (-not $script:GcpTree) {
		$root = New-TempDir
		$program = Join-Path $root 'Engine/Extras/UBACloud'
		foreach ($dir in 'Infra/Setup', 'Infra/Image', 'Infra/Packer', 'Infra/Terraform/modules/gcp', 'UBACloud') {
			New-Item -ItemType Directory -Path "$program/$dir" -Force | Out-Null
		}
		Copy-Item "$SetupDir/Common.ps1", "$SetupDir/Gcp.ps1" "$program/Infra/Setup"
		Set-Content -Path "$program/Infra/Image/bake.sh" -Value 'echo bake'
		Set-Content -Path "$program/Infra/Packer/helper.pkr.hcl" -Value '# template'
		Set-Content -Path "$program/UBACloud/UBACloud.csproj" -Value '<Project />'
		$engine = Join-Path $root 'Engine'
		$script:GcpTree = [pscustomobject]@{ EngineDir = $engine; Script = "$program/Infra/Setup/Gcp.ps1"; WorkDir = Join-Path $engine 'Saved/UBACloud/dev' }
	}
	Reset-Tree $script:GcpTree.EngineDir
	return $script:GcpTree
}

# A finished earlier setup's install.json, as setup writes it.
function New-GcpInstall($Tree) {
	New-Item -ItemType Directory -Path $Tree.WorkDir -Force | Out-Null
	Set-Content -Path "$($Tree.WorkDir)/install.json" -Value '{"cloud":"gcp","project":"my-project","region":"europe-west4","zone":"europe-west4-a"}'
}

# What the cloud answers on a first setup; $Extra rules come first and win.
function Set-GcpResponses([hashtable[]]$Extra = @()) {
	$rules = @($Extra) + @(
		@{ Match = '^gcloud config get account'; Output = 'alice@example.com'; Stderr = 'Your active configuration is: [default]' }
		@{ Match = '^gcloud auth application-default print-access-token'; Output = 'adc-token-secret' }
		@{ Match = '^gcloud auth print-access-token'; Output = 'user-token-secret' }
		@{ Match = '^gcloud projects list'; Output = "my-project`tMy Project`nother-project`tOther Project" }
		@{ Match = '^gcloud projects describe my-project '; Output = 'my-project' }
		@{ Match = '^gcloud projects describe '; Output = ''; Stderr = 'ERROR: (gcloud.projects.describe) NOT_FOUND'; Exit = 1 }
		@{ Match = '^gcloud services enable'; Stderr = 'Operation "operations/acf.p2-123" finished successfully.' }
		@{ Match = '^gcloud compute machine-types list'; Output = "europe-west4-b`neurope-west4-a" }
		@{ Match = '^gcloud compute regions describe'; Output = '{"quotas":[{"metric":"C2D_CPUS","limit":24.0,"usage":0.0},{"metric":"PREEMPTIBLE_CPUS","limit":0.0,"usage":0.0}],"zones":["https://www.googleapis.com/compute/v1/projects/my-project/zones/europe-west4-a","https://www.googleapis.com/compute/v1/projects/my-project/zones/europe-west4-b","https://www.googleapis.com/compute/v1/projects/my-project/zones/europe-west4-c"]}' }
		@{ Match = '^gcloud compute images list'; Output = ''; Times = 1 }
		@{ Match = '^gcloud compute images list'; Output = "ubacloud-helper-1`tREADY" }
		@{ Match = '^gcloud compute networks list'; Output = "default`t" }
		@{ Match = '^gcloud compute firewall-rules list .*ubacloud-dev-packer-ssh'; Output = 'ubacloud-dev-packer-ssh' }
		@{ Match = '^gcloud secrets versions access'; Output = 'test-admin-secret' }
		@{ Match = '^terraform \S+ init'; Output = 'Terraform has been successfully initialized! You should commit the lock file.' }
		@{ Match = '^terraform \S+ apply'; Output = "module.ubacloud.google_compute_network.helpers: Creation complete after 2s`nApply complete! Resources: 1 added`nOutputs:`nubt_config_block = YOUR-DEVELOPER-TOKEN" }
		@{ Match = '^packer build'; Output = '==> googlecompute.helper: Creating instance...' }
		@{ Match = 'output -raw broker_url'; Output = $Broker.Url }
		@{ Match = 'output -raw ubt_config_block'; Output = $GcpUbtConfig }
		@{ Match = 'show -json'; Output = '{"format_version":"1.0"}' }
	)
	$path = Join-Path $TestRoot 'responses.json'
	Set-Content -Path $path -Value (ConvertTo-Json -Depth 5 @{ rules = $rules })
	$env:UBACLOUD_STUB_RESPONSES = $path
}

# Runs Gcp.ps1 standalone in this process (tools from UBACLOUD_TEST_TOOLS); returns exit code and output.
# APPDATA points at a scratch folder, so a developer config "for all engine trees" stays in the test. The install is
# dev unless $Options names one (an empty one leaves the choice to the script).
# -Process runs it with the process tools (Use-ProcessTools): every gcloud call through cmd.exe on Windows.
function Invoke-Gcp($Tree, [string[]]$Words, [hashtable]$Options = @{}, [switch]$Process) {
	$saved = $env:APPDATA, $env:CLOUDSDK_CONFIG, $env:UBACLOUD_TEST_TOOLS
	$env:APPDATA = Join-Path $Tree.EngineDir 'AppData'
	$env:CLOUDSDK_CONFIG = Join-Path $Tree.EngineDir 'gcloud'
	if ($Process) { $env:UBACLOUD_TEST_TOOLS = $ProcessToolsDir }
	try {
		$arguments = @{ Install = 'dev' }
		foreach ($key in $Options.Keys) { $arguments[$key] = $Options[$key] }
		$output = Get-Output { & $Tree.Script @Words @arguments -EngineDir $Tree.EngineDir; $global:GcpExit = $LASTEXITCODE }
	} finally { $env:APPDATA, $env:CLOUDSDK_CONFIG, $env:UBACLOUD_TEST_TOOLS = $saved }
	return [pscustomobject]@{ Code = $global:GcpExit; Output = $output }
}

# The run log of the last command, e.g. logs/setup-20261105-233000.log.
function Get-RunLog($Tree, [string]$Command) {
	$log = Get-ChildItem -Path "$($Tree.WorkDir)/logs" -Filter "$Command-*.log" | Sort-Object Name | Select-Object -Last 1
	Assert-True $log "a $Command log in $($Tree.WorkDir)/logs"
	Assert-Match $log.Name "^$Command-\d{8}-\d{6}\.log$" 'log name'
	return Get-Content -Raw -Path $log.FullName
}

# Tool output and command echoes never reach the screen.
function Assert-CleanScreen([string]$Output) {
	foreach ($noise in '> gcloud', '> terraform', '> packer', '> dotnet', 'Outputs:', 'YOUR-DEVELOPER-TOKEN', 'successfully initialized', 'operations/acf', 'Your active configuration') {
		Assert-NotContains $Output $noise 'screen'
	}
}

function Get-LogLines { return @((Get-StubLog) -split "`r?`n" | Where-Object { $_ }) }

# Index of the first recorded call matching $Pattern at or after $From; -1 if none.
function Find-Call([string[]]$Lines, [string]$Pattern, [int]$From = 0) {
	for ($i = $From; $i -lt $Lines.Count; $i++) { if ($Lines[$i] -match $Pattern) { return $i } }
	return -1
}

function Assert-InOrder([string[]]$Patterns) {
	$lines = Get-LogLines
	$at = 0
	foreach ($pattern in $Patterns) {
		$found = Find-Call $lines $pattern $at
		if ($found -lt 0) { throw "no call matching <$pattern> after line $at; calls:`n$($lines -join "`n")" }
		$at = $found + 1
	}
}

function Assert-NoCall([string]$Pattern) {
	$lines = Get-LogLines
	$found = Find-Call $lines $Pattern
	if ($found -ge 0) { throw "unexpected call <$($lines[$found])>" }
}

function Get-BrokerTag {
	$match = [regex]::Match((Get-StubLog), 'ContainerImageTag=([0-9a-f]+)')
	Assert-True $match.Success 'broker publish recorded'
	return $match.Groups[1].Value
}

Test 'gcp setup shows the intro, asks only the project, confirms once and runs the steps in order' {
	$tree = New-GcpTree
	Set-GcpResponses
	$Broker.Log.Clear()
	Add-Answer '1', '', ''
	$run = Invoke-Gcp $tree @('setup') -Process
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Equal 'Project (number or id)|Continue? [Y/n]|Choice [1]' ($script:Prompts -join '|') 'prompts'
	Assert-Match $run.Output '^\s*UBACloud setup on Google Cloud\r?\n  Sets up a small broker service and helper VMs that only run while you build\.\r?\n  Takes about 15 minutes\.\r?\n  You need a Google Cloud project with billing enabled\.' 'intro first'
	Assert-Match $run.Output '\[1\] my-project\s+My Project\s+\[2\] other-project\s+Other Project' 'project list'
	Assert-Contains $run.Output 'The project is your Google Cloud account container. Use a project of its own for UBACloud.' 'project explanation'
	Assert-Contains $run.Output '  Helper image:          new, built (about 8-12 min)' 'summary: first bake'
	Assert-Contains $run.Output '  Billing:               your Google Cloud project; helpers run only while you build' 'summary: billing'
	Assert-InOrder @(
		'^gcloud config get account'
		'^gcloud auth application-default print-access-token'
		'^gcloud projects list --format=value\(projectId,name\) --quiet --verbosity=error$'
		'^gcloud services enable serviceusage.googleapis.com cloudresourcemanager.googleapis.com compute.googleapis.com --project=my-project --quiet --verbosity=error$'
		'^gcloud auth application-default set-quota-project my-project'
		'^gcloud auth print-access-token'
		'^gcloud compute regions describe europe-west4 --format=json\(quotas,zones\) --project=my-project'
		'^gcloud compute machine-types list --zones=europe-west4-a,europe-west4-b,europe-west4-c --filter=name=c2d-highcpu-32 --format=value\(zone\) --project=my-project'
		'^terraform -chdir=\S+dev init -input=false -no-color$'
		'^dotnet publish \S+UBACloud.csproj -c Release -r linux-x64 --self-contained true -p:PublishSingleFile=false -p:PublishTrimmed=false -o \S+agent$'
		'^gcloud compute images list '
		'^gcloud compute firewall-rules create ubacloud-dev-packer-ssh --network=default --direction=INGRESS --allow=tcp:22 --source-ranges=203.0.113.7/32 '
		'^packer init \S+helper.pkr.hcl$'
		'^gcloud compute firewall-rules delete ubacloud-dev-packer-ssh --project=my-project --quiet --verbosity=error$'
		'^gcloud compute images list '
		'^terraform -chdir=\S+dev apply -input=false -auto-approve -no-color \[broker_image="".*\]$'
		'^gcloud artifacts docker images list europe-west4-docker.pkg.dev/my-project/ubacloud-dev/broker '
		'^dotnet publish \S+UBACloud.csproj -t:PublishContainer -p:PublishProfile=BrokerContainer -p:ContainerRegistry=europe-west4-docker.pkg.dev -p:ContainerRepository=my-project/ubacloud-dev/broker -p:ContainerImageTag=[0-9a-f]{20} --disable-build-servers \[push credentials for oauth2accesstoken\]$'
		'^terraform -chdir=\S+dev apply -input=false -auto-approve -no-color \[broker_image="europe-west4-docker.pkg.dev/my-project/ubacloud-dev/broker:[0-9a-f]{20}"\]$'
		'^terraform -chdir=\S+dev output -raw broker_url$'
		'^gcloud secrets versions access latest --secret=ubacloud-dev-admin --project=my-project'
		'^terraform -chdir=\S+dev output -raw ubt_config_block$'
	)
	# The bake runs in the background between opening and closing the SSH rule.
	$lines = Get-LogLines
	$open = Find-Call $lines 'firewall-rules create ubacloud-dev-packer-ssh'
	$bake = Find-Call $lines '^packer build -only=googlecompute.helper -var-file=\S+bake.pkrvars.hcl \S+helper.pkr.hcl$'
	$close = Find-Call $lines 'firewall-rules delete ubacloud-dev-packer-ssh'
	Assert-True ($open -lt $bake -and $bake -lt $close) "bake between the SSH rule's create and delete:`n$($lines -join "`n")"
	Assert-NoCall '-target'

	$tag = Get-BrokerTag
	$vars = Get-Content -Raw "$($tree.WorkDir)/bake.pkrvars.hcl"
	Assert-Contains $vars 'project      = "my-project"' 'Packer variables'
	Assert-Contains $vars 'zone         = "europe-west4-a"' 'Packer variables'
	Assert-Contains $vars "image_labels = { ""ubacloud-install"" = ""dev"", ""ubacloud-content"" = ""$tag"" }" 'Packer variables'
	Assert-Contains $vars 'builder_name = "ubacloud-dev-bake"' 'Packer variables'
	Assert-Contains $vars 'require_uba_crypto = true' 'Packer variables: strict by default'
	Assert-NotContains $run.Output 'Shader compiles' 'no shader warning by default'
	$tfvars = Get-Content -Raw "$($tree.WorkDir)/terraform.tfvars"
	Assert-Contains $tfvars 'zone         = "europe-west4-a"' 'tfvars'
	Assert-Contains $tfvars 'max_helpers  = 4' 'tfvars'
	Assert-Contains $tfvars 'warm_minutes = 5' 'tfvars'
	Assert-Contains $tfvars 'image        = "projects/my-project/global/images/ubacloud-helper-1"' 'tfvars'
	Assert-Contains $tfvars "broker_image = ""europe-west4-docker.pkg.dev/my-project/ubacloud-dev/broker:$tag""" 'tfvars'
	$main = Get-Content -Raw "$($tree.WorkDir)/main.tf"
	$source = [regex]::Match($main, 'module "ubacloud" \{\s*source\s*=\s*"([^"]+)"').Groups[1].Value
	Assert-True (Test-Path (Join-Path $tree.WorkDir "$source/../../../Packer/helper.pkr.hcl")) "module source <$source> points at Infra/Terraform/modules/gcp"
	# Every tfvars key setup writes, and the module's optional settings the README names, reach the module.
	foreach ($name in 'project', 'region', 'zone', 'install', 'max_helpers', 'warm_minutes', 'image', 'broker_image', 'machine_type', 'studio_cidrs', 'cas_partition', 'forwarded_for_from_end') {
		Assert-True ($main -match "variable ""$name""") "main.tf declares $name"
		Assert-True ($main -match "\n\s+$name\s+= var\.$name\r?\n") "main.tf passes $name to the module"
	}
	$install = Get-Content -Raw "$($tree.WorkDir)/install.json" | ConvertFrom-Json
	Assert-Equal 'cloud|project|region|zone|allowUnencryptedShaders' (@($install.PSObject.Properties.Name) -join '|') 'install.json keys'
	Assert-Equal 'gcp|my-project|europe-west4|europe-west4-a|False' "$($install.cloud)|$($install.project)|$($install.region)|$($install.zone)|$($install.allowUnencryptedShaders)" 'install.json'

	$xml = [xml](Get-Content -Raw "$($tree.EngineDir)/Saved/UnrealBuildTool/BuildConfiguration.xml")
	Assert-Equal 'dev-token-for-alice' $xml.Configuration.Horde.Token 'creator token'
	$requests = $Broker.Log -join "`n"
	Assert-Contains $requests 'POST /v1/projects/my-project:testIamPermissions auth=user' 'permission test'
	Assert-Contains $requests 'GET /v1/admin/whoami auth=ok' 'whoami'
	Assert-Contains $requests 'POST /v1/admin/tokens auth=ok body={"user":"alice"}' 'mint'
}

Test -Slow 'gcp setup shows numbered step lines and keeps every tool line in the run log' {
	$tree = New-GcpTree
	Set-GcpResponses
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	$steps = @(
		'Getting Terraform, Packer and the Google Cloud CLI \.\.\.\s*ok'
		'Signing in to Google Cloud \.\.\.\s*ok \(alice@example\.com\)'
		'Checking project my-project \.\.\.\s*ok'
		'Enabling the base APIs \.\.\.\s*ok'
		'Checking permissions \.\.\.\s*ok \(\d+ of \d+\)'
		'Removing leftovers of an interrupted run \.\.\.\s*ok \(first setup\)'
		'Checking capacity in europe-west4 \.\.\.\s*warning \(zone europe-west4-a\)\s+quota C2D_CPUS in europe-west4 leaves 24 vCPUs'
		'Preparing Terraform \.\.\.\s*ok'
		'Building the helper image \.\.\.[^\[]*ok \(ubacloud-helper-1'
		'Creating the cloud resources \.\.\.[^\[]*ok \(1 changed, \d+:\d\d\)'
		'Publishing the broker service \.\.\.[^\[]*ok'
		'Starting the broker \.\.\.[^\[]*ok'
		'Checking the broker \.\.\.\s*ok \(sees you as 203\.0\.113\.7\)'
		'Your developer token \.\.\.\s*ok \(user alice\)'
	)
	for ($i = 0; $i -lt $steps.Count; $i++) { Assert-Match $run.Output ("\[$($i + 1)/$($steps.Count)\] " + $steps[$i]) "step $($i + 1)" }
	Assert-CleanScreen $run.Output
	$log = Get-RunLog $tree 'setup'
	foreach ($part in '> gcloud services enable', '> terraform -chdir=', 'successfully initialized', 'operations/acf.p2-123', 'Apply complete!', '> dotnet publish', '[5/14] Checking permissions') {
		Assert-Contains $log $part 'run log'
	}
}

Test -Slow 'gcp setup summary lists exactly what will be applied and how to change it' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-Content -Path "$($tree.WorkDir)/terraform.tfvars" -Value "machine_type = ""c2d-highcpu-16""`nmax_helpers  = 6"
	Set-GcpResponses @(@{ Match = '^gcloud compute images list'; Output = "ubacloud-helper-1`tREADY" })
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	foreach ($line in "Ready to create UBACloud install 'dev' (resources named ubacloud-dev-...):",
		'  Google Cloud project:  my-project', '  Region/zone:           europe-west4 / europe-west4-a',
		'  Helpers:               up to 6 x c2d-highcpu-16, spot first, shut down after 5 min idle', '  Creates:               ', '  Helper image:          unchanged, reused',
		'  Billing:               your Google Cloud project; helpers run only while you build',
		'  Change with:           -Install, -MaxHelpers, -IdleMinutes (for example UBACloud.bat setup gcp -MaxHelpers 8)') {
		Assert-Contains $run.Output $line 'summary'
	}
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true; MaxHelpers = '2'; IdleMinutes = '30' }
	Assert-Contains $run.Output '  Helpers:               up to 2 x c2d-highcpu-16, spot first, shut down after 30 min idle' 'summary after -MaxHelpers -IdleMinutes'
	$tfvars = Get-Content -Raw "$($tree.WorkDir)/terraform.tfvars"
	Assert-Contains $tfvars 'max_helpers  = 2' 'tfvars after -MaxHelpers'
	Assert-Contains $tfvars 'warm_minutes = 30' 'tfvars after -IdleMinutes'
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true }
	Assert-Contains $run.Output 'shut down after 30 min idle' 'a re-run keeps the saved idle time'
}

# The content label names what the image holds; the broker tag names only the published agent and broker.
function Get-BakedContent($Tree) {
	return [regex]::Match((Get-Content -Raw "$($Tree.WorkDir)/bake.pkrvars.hcl"), '"ubacloud-content" = "([0-9a-f]{20})"').Groups[1].Value
}

function Get-ShaderWarnings { return @($script:YellowLines | Where-Object { $_ -like '*Shader compiles*' }) }

Test 'gcp setup -AllowUnencryptedShaders warns in yellow, bakes its own image and keeps the choice until it is turned off' {
	$tree = New-GcpTree
	Set-GcpResponses
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-Equal 0 $run.Code "strict exit code; output:`n$($run.Output)"
	Assert-Equal 0 (Get-ShaderWarnings).Count 'no shader warning on a strict install'
	$strict = Get-BakedContent $tree
	$brokerTag = Get-BrokerTag

	Set-GcpResponses
	Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true; AllowUnencryptedShaders = $true }
	Assert-Equal 0 $run.Code "opt-in exit code; output:`n$($run.Output)"
	Assert-Equal "  $ShaderWarning|  $ShaderWarning" ((Get-ShaderWarnings) -join '|') 'yellow warning in the summary and once on the success screen'
	Assert-Match $run.Output ("Change with: [^\n]*\n\s*" + [regex]::Escape($ShaderWarning)) 'warning right after the summary'
	Assert-Contains $run.Output.Substring($run.Output.IndexOf('UBACloud is ready.')) $ShaderWarning 'success screen'
	Assert-Contains (Get-Content -Raw "$($tree.WorkDir)/bake.pkrvars.hcl") 'require_uba_crypto = false' 'Packer variables'
	$optional = Get-BakedContent $tree
	Assert-True ($optional -and $optional -ne $strict) "optional image content <$optional> differs from strict <$strict>"
	Assert-InOrder @("^gcloud compute images list .*labels.ubacloud-content=$optional ")
	Assert-NoCall 'PublishContainer'
	Assert-Contains (Get-Content -Raw "$($tree.WorkDir)/terraform.tfvars") "broker:$brokerTag" 'the broker image does not depend on the choice'
	Assert-Equal 'True' (Get-Content -Raw "$($tree.WorkDir)/install.json" | ConvertFrom-Json).allowUnencryptedShaders 'saved'

	Set-GcpResponses
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true }
	Assert-Equal 2 (Get-ShaderWarnings).Count 'a re-run keeps the choice'
	Assert-Equal $optional (Get-BakedContent $tree) 'a re-run bakes the same optional content'

	Set-GcpResponses
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true; AllowUnencryptedShaders = $false }
	Assert-Equal 0 $run.Code "opt-out exit code; output:`n$($run.Output)"
	Assert-Equal 0 (Get-ShaderWarnings).Count 'no warning once turned off'
	Assert-Equal $strict (Get-BakedContent $tree) 'back to the strict content'
	Assert-Contains (Get-Content -Raw "$($tree.WorkDir)/bake.pkrvars.hcl") 'require_uba_crypto = true' 'Packer variables'
	Assert-Equal 'False' (Get-Content -Raw "$($tree.WorkDir)/install.json" | ConvertFrom-Json).allowUnencryptedShaders 'saved off'
}

Test -Slow 'gcp setup proposes the only project and validates a typed id at once' {
	$tree = New-GcpTree
	Set-GcpResponses @(@{ Match = '^gcloud projects list'; Output = "my-project`tmy-project" })
	Add-Answer '', '', ''
	$run = Invoke-Gcp $tree @('setup')
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Equal 'Project (number or id) [1]' $script:Prompts[0] 'prompt with the only project as default'
	Assert-Match $run.Output '\[1\] my-project *\r?\n' 'name shown only when it differs from the id'
	Assert-Contains (Get-StubLog) '--project=my-project' 'project used'

	$tree = New-GcpTree
	Set-GcpResponses
	Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
	Add-Answer 'typo-project'
	$run = Invoke-Gcp $tree @('setup')
	Assert-True ($run.Code -ne 0) 'non-zero exit code'
	Assert-Contains $run.Output "Project 'typo-project' does not exist or alice@example.com has no access to it" 'error'
	Assert-NoCall '^gcloud services enable'
}

Test 'gcp setup declined at Continue removes the new install folder and keeps an existing one' {
	$tree = New-GcpTree
	Set-GcpResponses
	Add-Answer '1', 'n'
	$run = Invoke-Gcp $tree @('setup')
	Assert-True ($run.Code -ne 0) 'non-zero exit code'
	Assert-True (-not (Test-Path $tree.WorkDir)) "new install folder removed; output:`n$($run.Output)"
	Assert-Contains $run.Output "Nothing was created; removed $($tree.WorkDir)" 'output'
	Assert-NotContains $run.Output 'Full log:' 'no log path to a removed log'

	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-GcpResponses
	Add-Answer 'n'
	$run = Invoke-Gcp $tree @('setup')
	Assert-True ($run.Code -ne 0) 'non-zero exit code'
	Assert-True (Test-Path "$($tree.WorkDir)/install.json") 'existing install kept'
}

Test -Slow 'gcp setup sets the ADC quota project only when it differs and never shows the ADC file' {
	$tree = New-GcpTree
	New-Item -ItemType Directory -Path "$($tree.EngineDir)/gcloud" -Force | Out-Null
	Set-Content -Path "$($tree.EngineDir)/gcloud/application_default_credentials.json" -Value '{"refresh_token":"adc-refresh-secret","quota_project_id":"my-project","type":"authorized_user"}'
	Set-GcpResponses
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-NoCall 'set-quota-project'
	Assert-NotContains ($run.Output + (Get-RunLog $tree 'setup')) 'adc-refresh-secret' 'screen and log'
	Set-Content -Path "$($tree.EngineDir)/gcloud/application_default_credentials.json" -Value '{"quota_project_id":"other-project"}'
	Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
	Invoke-Gcp $tree @('setup') @{ Yes = $true } | Out-Null
	Assert-InOrder @('^gcloud auth application-default set-quota-project my-project')
}

Test 'gcp setup refuses while another run holds the install' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	$me = [Diagnostics.Process]::GetCurrentProcess()
	Set-Content -Path "$($tree.WorkDir)/lock" -Value "$($me.Id) $($me.StartTime.ToString('o'))"
	Set-GcpResponses
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true }
	Assert-True ($run.Code -ne 0) 'non-zero exit code'
	Assert-Contains $run.Output 'Another UBACloud run' 'output'
	Assert-NoCall '^gcloud'
	Remove-Item "$($tree.WorkDir)/lock"
	$run = Invoke-Gcp $tree @('destroy') @{ Yes = $true }
	Assert-Equal 0 $run.Code "destroy exit code; output:`n$($run.Output)"
	Assert-True (-not (Test-Path "$($tree.WorkDir)/lock")) 'lock released after destroy'
}

Test -Slow 'gcp setup survives its install folder being deleted during the bake and still deletes the SSH rule' {
	$tree = New-GcpTree
	Set-GcpResponses @(@{ Match = '^packer build'; Output = '==> googlecompute.helper: Creating image...'; Delete = $tree.WorkDir })
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Match $run.Output 'Building the helper image \.\.\.[^\[]*ok \(ubacloud-helper-1' 'bake ok'
	Assert-InOrder @('^packer build', '^gcloud compute firewall-rules delete ubacloud-dev-packer-ssh ')
}

# The install.json of an AWS install named dev.
function New-AwsDevInstall($Tree) {
	New-Item -ItemType Directory -Path $Tree.WorkDir -Force | Out-Null
	Set-Content -Path "$($Tree.WorkDir)/install.json" -Value '{"cloud":"aws","profile":"ubacloud","region":"eu-west-1","availabilityZone":"eu-west-1a","account":"123456789012","allowUnencryptedShaders":false}'
	return Get-Content -Raw "$($Tree.WorkDir)/install.json"
}

Test 'gcp setup without -Install uses dev for every cloud and refuses dev when it is an AWS install' {
	$tree = New-GcpTree
	$before = New-AwsDevInstall $tree
	Set-GcpResponses
	$run = Invoke-Gcp $tree @('setup') @{ Install = ''; Project = 'my-project'; Yes = $true }
	Assert-Equal 1 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output "Install 'dev' is an AWS install. Use -Install <other name> for Google Cloud, for example -Install gcp." 'message'
	Assert-NoCall '^(gcloud|terraform|packer|dotnet) '
	Assert-Equal $before (Get-Content -Raw "$($tree.WorkDir)/install.json") 'dev install.json unchanged'
	Assert-True (-not (Test-Path "$($tree.EngineDir)/Saved/UBACloud/gcp")) 'no install gcp'
}

Test 'gcp setup, token, status and destroy refuse an AWS install before anything else' {
	$tree = New-GcpTree
	$before = New-AwsDevInstall $tree
	Set-GcpResponses
	foreach ($words in @(@('setup'), @('token', 'add', 'bob'), @('token', 'revoke', 'bob'), @('status'), @('destroy'))) {
		Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
		$run = Invoke-Gcp $tree $words @{ Project = 'my-project'; Yes = $true }
		Assert-Equal 1 $run.Code "exit code of $($words -join ' '); output:`n$($run.Output)"
		Assert-Contains $run.Output "Install 'dev' is an AWS install. Use -Install <other name> for Google Cloud, for example -Install gcp." "message of $($words -join ' ')"
		Assert-NoCall '^(gcloud|terraform|packer|dotnet) '
		Assert-Equal $before (Get-Content -Raw "$($tree.WorkDir)/install.json") 'install.json unchanged'
		Assert-Equal 'install.json' ((Get-ChildItem -Name -Path $tree.WorkDir) -join '|') "nothing written by $($words -join ' ')"
	}
}

Test 'gcp setup rejects inputs outside the GCP formats before any tool runs' {
	$cases = @(
		@{ Options = @{ Project = 'p&calc' }; Message = "Project 'p&calc'" }
		@{ Options = @{ Project = 'my-project'; Region = 'europe west4' }; Message = "Region 'europe west4'" }
		@{ Options = @{ Project = 'my-project'; MaxHelpers = 'abc' }; Message = "MaxHelpers 'abc'" }
		@{ Options = @{ Project = 'my-project'; MaxHelpers = '0' }; Message = "MaxHelpers '0'" }
		@{ Options = @{ Project = 'my-project'; MaxHelpers = '1001' }; Message = "MaxHelpers '1001'" }
		@{ Options = @{ Project = 'my-project'; IdleMinutes = '0' }; Message = "IdleMinutes '0'" }
		@{ Options = @{ Project = 'my-project'; IdleMinutes = '1441' }; Message = "IdleMinutes '1441'" }
	)
	foreach ($case in $cases) {
		$tree = New-GcpTree
		Set-GcpResponses
		Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
		$options = $case.Options
		$options.Yes = $true
		$run = Invoke-Gcp $tree @('setup') $options
		Assert-True ($run.Code -ne 0) "non-zero exit code for $($case.Message)"
		Assert-Contains $run.Output $case.Message 'message'
		Assert-NoCall '^gcloud'
	}
}

Test 'gcp commands reject a tampered install.json and bad token options before any tool runs' {
	$tree = New-GcpTree
	New-Item -ItemType Directory -Path $tree.WorkDir -Force | Out-Null
	Set-Content -Path "$($tree.WorkDir)/install.json" -Value '{"cloud":"gcp","project":"p&x","region":"europe-west4","zone":"europe-west4-a"}'
	Set-GcpResponses
	$run = Invoke-Gcp $tree @('status')
	Assert-True ($run.Code -ne 0) 'status exit code'
	Assert-Contains $run.Output "Project 'p&x'" 'status message'
	$tree = New-GcpTree
	New-GcpInstall $tree
	foreach ($case in @(@{ Words = @('token', 'add', 'bad user!'); Message = "User 'bad user!'" },
		@{ Words = @('token', 'add', 'bob'); Options = @{ TtlHours = 'soon' }; Message = "TtlHours 'soon'" },
		@{ Words = @('token', 'add', 'bob'); Options = @{ TtlHours = '90000' }; Message = "TtlHours '90000'" })) {
		Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
		$options = $case.Options
		if (-not $options) { $options = @{} }
		$run = Invoke-Gcp $tree $case.Words $options
		Assert-True ($run.Code -ne 0) "exit code for $($case.Message)"
		Assert-Contains $run.Output $case.Message 'message'
		Assert-NoCall '^gcloud'
	}
	$Broker.Log.Clear()
	Set-GcpResponses
	$run = Invoke-Gcp $tree @('token', 'add', 'bob') @{ TtlHours = '1.5' }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Contains ($Broker.Log -join "`n") '"ttlHours":1.5' 'fractional hours reach the broker'
}

Test 'gcp setup re-run declined at Continue keeps the saved install.json and tfvars' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-Content -Path "$($tree.WorkDir)/terraform.tfvars" -Value 'max_helpers  = 6'
	$before = Get-Content -Raw "$($tree.WorkDir)/install.json"
	Set-GcpResponses
	Add-Answer 'n'
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; MaxHelpers = '9'; AllowUnencryptedShaders = $true }
	Assert-True ($run.Code -ne 0) 'non-zero exit code'
	Assert-Equal $before (Get-Content -Raw "$($tree.WorkDir)/install.json") 'install.json unchanged'
	Assert-Equal "  $ShaderWarning" ((Get-ShaderWarnings) -join '|') 'summary warns about the declined change'
	Assert-Equal "max_helpers  = 6" (Get-Content -Raw "$($tree.WorkDir)/terraform.tfvars").Trim() 'tfvars unchanged'
	Assert-Contains $run.Output 'up to 9 x' 'summary shows the values in memory'
}

# Its state and resources stay in the old project and region; a re-run there would strand or break them.
Test 'gcp setup refuses another project or region for an existing install before it enables or writes anything' {
	foreach ($options in @(@{ Project = 'my-project'; Region = 'us-central1' }, @{ Project = 'other-project' })) {
		$tree = New-GcpTree
		New-GcpInstall $tree
		$before = Get-Content -Raw "$($tree.WorkDir)/install.json"
		Set-GcpResponses @(@{ Match = '^gcloud projects describe other-project '; Output = 'other-project' })
		Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
		$options.Yes = $true
		$run = Invoke-Gcp $tree @('setup') $options
		Assert-True ($run.Code -ne 0) "non-zero exit code; output:`n$($run.Output)"
		Assert-Contains $run.Output "Install 'dev' is in my-project/europe-west4." 'message'
		Assert-NoCall '^gcloud services enable'
		Assert-NoCall '^terraform'
		Assert-Equal $before (Get-Content -Raw "$($tree.WorkDir)/install.json") 'install.json unchanged'
		Assert-True (-not (Test-Path "$($tree.WorkDir)/terraform.tfvars")) 'no tfvars written'
	}
}

Test 'gcp setup removes only its own install''s builder leftovers' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-GcpResponses @(
		@{ Match = '^gcloud compute instances list --filter=name~ubacloud-dev-bake-'; Output = "ubacloud-dev-bake-1`teurope-west4-a`npacker-other`teurope-west4-a`nubacloud-dev-2-bake-1`teurope-west4-a" }
		@{ Match = '^gcloud compute images list'; Output = "ubacloud-helper-1`tREADY" }
	)
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-InOrder @('^gcloud compute instances delete ubacloud-dev-bake-1 ')
	Assert-NoCall 'delete packer-other'
	Assert-NoCall 'delete ubacloud-dev-2-bake-1'
	Assert-InOrder @('^gcloud compute firewall-rules list --filter=name=ubacloud-dev-packer-ssh ')
}

Test 'gcp destroy reports no leftovers of another install with a common prefix' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-GcpResponses @(
		@{ Match = '^gcloud compute firewall-rules list --format'; Output = "ubacloud-dev-2-egress-https`tubacloud-dev-2" }
		@{ Match = '^gcloud compute instances list --format'; Output = "ubacloud-dev-2-spot-x`tdev-2" }
	)
	$run = Invoke-Gcp $tree @('destroy') @{ Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-NotContains $run.Output 'Left over' 'leftovers'
	Assert-NoCall 'delete ubacloud-dev-2'
}

# The builder VM carries ubacloud-bake=<install>, not ubacloud-install: a running broker deletes any VM of its
# install it does not know.
Test 'gcp destroy deletes a leftover builder by its name and reports one it could not delete by its bake label' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-GcpResponses @(
		@{ Match = '^gcloud compute instances list --filter=name~ubacloud-dev-bake-'; Output = "ubacloud-dev-bake-1`teurope-west4-a" }
		@{ Match = '^gcloud compute instances list --format=value\(name,labels\.ubacloud-install,labels\.ubacloud-bake\)'
			Output = "ubacloud-dev-bake-2`t`tdev`nubacloud-dev-2-bake-1`t`tdev-2" }
	)
	$run = Invoke-Gcp $tree @('destroy') @{ Yes = $true }
	Assert-InOrder @('^gcloud compute instances delete ubacloud-dev-bake-1 --zone=europe-west4-a ', '^terraform -chdir=\S+dev destroy ')
	Assert-Contains $run.Output 'Left over: ubacloud-dev-bake-2' 'leftover builder'
	Assert-NotContains $run.Output 'ubacloud-dev-2-bake-1' 'builder of another install'
}

# What gcloud prints when a saved login no longer works and it may not ask (the live message).
$ReauthError = 'ERROR: (gcloud.auth.print-access-token) There was a problem refreshing your current auth tokens: Reauthentication failed. cannot prompt during non-interactive execution.'

# An application-default credentials file, as an earlier sign-in leaves it.
function New-AdcFile($Tree) {
	New-Item -ItemType Directory -Path "$($Tree.EngineDir)/gcloud" -Force | Out-Null
	Set-Content -Path "$($Tree.EngineDir)/gcloud/application_default_credentials.json" -Value '{"quota_project_id":"my-project","type":"authorized_user"}'
}

function Get-LoginMessage([string]$Gcloud) {
	return "Your Google Cloud login has expired. Run: $Gcloud auth login (and $Gcloud auth application-default login), then run the setup again."
}

Test 'gcp setup with -Yes stops on an expired login with the commands to run, before the project check' {
	$tree = New-GcpTree
	Set-GcpResponses @(@{ Match = '^gcloud auth print-access-token'; Stderr = $ReauthError; Exit = 1 })
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-Equal 1 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output (Get-LoginMessage (Get-TestTool 'gcloud')) 'error'
	Assert-NotContains $run.Output 'does not exist' 'error'
	Assert-NoCall '^gcloud auth login'
	Assert-NoCall '^gcloud projects describe'
	Assert-NotContains ($run.Output + (Get-RunLog $tree 'setup')) 'user-token-secret' 'screen and log'
}

Test 'gcp setup with -Yes stops the same way on an expired application-default login' {
	$tree = New-GcpTree
	New-AdcFile $tree
	Set-GcpResponses @(@{ Match = '^gcloud auth application-default print-access-token'; Stderr = $ReauthError; Exit = 1 })
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-Equal 1 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output (Get-LoginMessage (Get-TestTool 'gcloud')) 'error'
	Assert-NoCall '^gcloud auth application-default login'
	Assert-NoCall '^gcloud projects describe'
}

Test 'gcp setup signs in again on an expired login and application-default login when interactive, then goes on' {
	$tree = New-GcpTree
	New-AdcFile $tree
	Set-GcpResponses @(
		@{ Match = '^gcloud auth print-access-token'; Stderr = $ReauthError; Exit = 1; Times = 1 }
		@{ Match = '^gcloud auth application-default print-access-token'; Stderr = $ReauthError; Exit = 1; Times = 1 }
	)
	# A project that does not exist ends the run at the project check.
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'gone-project' }
	Assert-Contains $run.Output "Project 'gone-project' does not exist" 'reached the project check'
	Assert-NotContains $run.Output 'then run the setup again' 'error'
	Assert-InOrder @(
		'^gcloud auth print-access-token'
		'^gcloud auth login'
		'^gcloud auth print-access-token'
		'^gcloud auth application-default print-access-token'
		'^gcloud auth application-default login'
		'^gcloud auth application-default print-access-token'
		'^gcloud projects describe gone-project'
	)
}

Test 'gcp setup maps an authentication error in the project check to the login message' {
	$tree = New-GcpTree
	Set-GcpResponses @(@{ Match = '^gcloud projects describe'; Stderr = $ReauthError.Replace('auth.print-access-token', 'projects.describe'); Exit = 1 })
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-Equal 1 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output (Get-LoginMessage (Get-TestTool 'gcloud')) 'error'
	Assert-NotContains $run.Output 'does not exist' 'error'
}

Test 'gcp setup with the creator''s own tools says so in step 1 and names plain gcloud in the login message' {
	$tree = New-GcpTree
	Set-GcpResponses (Get-ProbeRules @(@{ Match = '^gcloud auth print-access-token'; Stderr = $ReauthError; Exit = 1 }))
	$run = Use-PathTools { Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true } }
	Assert-Equal 1 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Match $run.Output '\[1/14\] Getting Terraform, Packer and the Google Cloud CLI \.\.\.\s*ok \(your Terraform 1\.12\.2, your Packer 1\.16\.2, your gcloud\)' 'step 1'
	Assert-Contains $run.Output (Get-LoginMessage 'gcloud') 'error'
}

Test 'gcp setup with -Yes and no project fails and names -Project' {
	$tree = New-GcpTree
	Set-GcpResponses
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true }
	Assert-True ($run.Code -ne 0) 'non-zero exit code'
	Assert-Contains $run.Output '-Project' 'error'
}

Test -Slow 'gcp setup failure shows the end of the tool output and the log path' {
	$tree = New-GcpTree
	Set-GcpResponses @(@{ Match = '^terraform \S+ apply'; Output = "Plan: 30 to add`nError: creating service: permission denied"; Exit = 1 })
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-True ($run.Code -ne 0) 'non-zero exit code'
	Assert-Match $run.Output 'Creating the cloud resources \.\.\.[^\[]*failed' 'failed step'
	Assert-Contains $run.Output 'Error: creating service: permission denied' 'tool output tail'
	Assert-Match $run.Output 'Full log: \S+[\\/]logs[\\/]setup-\d{8}-\d{6}\.log' 'log path'
}

Test -Slow 'gcp setup shows the bake phase from packer.log while it waits' {
	$tree = New-GcpTree
	Set-GcpResponses @(@{ Match = '^packer build'; Output = "==> googlecompute.helper: Creating instance...`n==> googlecompute.helper: Creating image..."; Sleep = 3 })
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Match $run.Output 'creating image \(slowest\) \(\d+:\d\d elapsed, usually 8-12 min\)' 'bake phase'
}

Test -Slow 'gcp setup re-run with new helper content says the summary rebuilds the image' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-Content -Path "$($tree.WorkDir)/terraform.tfvars" -Value 'image        = "projects/my-project/global/images/ubacloud-helper-0"'
	Set-GcpResponses
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output '  Helper image:          changed, rebuilt (about 8-12 min)' 'summary'
}

Test -Slow 'gcp setup writes the developer config where the creator chooses' {
	$tree = New-GcpTree
	Set-GcpResponses
	Add-Answer '', '2'
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project' }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	$user = [IO.Path]::Combine($tree.EngineDir, 'AppData', 'Unreal Engine', 'UnrealBuildTool', 'BuildConfiguration.xml')
	Assert-Equal 'dev-token-for-alice' ([xml](Get-Content -Raw $user)).Configuration.Horde.Token 'per-user config'
	Assert-True (-not (Test-Path "$($tree.EngineDir)/Saved/UnrealBuildTool/BuildConfiguration.xml")) 'no tree config'
	Assert-Contains $run.Output "Your config:  $user (token for alice)" 'success screen'

	$tree = New-GcpTree
	Set-GcpResponses
	Add-Answer '', '3'
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project' }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-True (-not (Test-Path "$($tree.EngineDir)/Saved/UnrealBuildTool/BuildConfiguration.xml")) 'nothing written'
	Assert-Contains $run.Output '<Token>dev-token-for-alice</Token>' 'config shown'
	Assert-Contains $run.Output 'Your config:  not written, shown above (token for alice)' 'success screen'
}

Test -Slow 'gcp setup ends with a clean success screen' {
	$tree = New-GcpTree
	Set-GcpResponses
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	$config = Get-TreeConfigPath $tree.EngineDir
	$end = $run.Output.Substring($run.Output.IndexOf('UBACloud is ready.'))
	foreach ($line in "  Broker:       $($Broker.Url)", "  Your config:  $config (token for alice)",
		'Next: build as usual. To see the cloud at work: Build.bat <target> Win64 Development -UBAForceRemote',
		'  Add a teammate:  UBACloud.bat token add <name>', '  Status:          UBACloud.bat status', '  Remove it all:   UBACloud.bat destroy') {
		Assert-Contains $end $line 'success screen'
	}
	Assert-CleanScreen $run.Output
	Assert-NotContains $run.Output 'Client IP check' 'IP explained only when it looks wrong'
}

Test 'gcp setup explains the IP check only when the broker sees another address' {
	$tree = New-GcpTree
	Set-GcpResponses @(@{ Match = '^gcloud compute images list'; Output = "ubacloud-helper-1`tREADY" })
	$env:UBACLOUD_TEST_CHECKIP = '198.51.100.9'
	try { $run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true } } finally { $env:UBACLOUD_TEST_CHECKIP = $null }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Match $run.Output 'Checking the broker \.\.\.\s*warning \(sees you as 203\.0\.113\.7\)' 'warning'
	Assert-Contains $run.Output 'Client IP check' 'explanation'
}

Test -Slow 'gcp setup asks for every permission the module and the script use' {
	$tree = New-GcpTree
	Set-GcpResponses
	$Broker.Log.Clear()
	Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true } | Out-Null
	$request = $Broker.Log | Where-Object { $_ -like '*testIamPermissions*' } | Select-Object -First 1
	foreach ($permission in 'iam.roles.create', 'iam.roles.undelete', 'run.services.setIamPolicy', 'secretmanager.secrets.setIamPolicy',
		'secretmanager.versions.access', 'resourcemanager.projects.setIamPolicy', 'iam.serviceAccounts.actAs', 'compute.firewalls.delete',
		'compute.images.create', 'compute.instances.create', 'artifactregistry.repositories.uploadArtifacts', 'cloudscheduler.jobs.create',
		'serviceusage.services.use') {
		Assert-Contains $request """$permission""" 'tested permissions'
	}
}

Test 'gcp setup stops on a permission gap with the grant lines and creates nothing' {
	$tree = New-GcpTree
	Set-GcpResponses
	$env:UBACLOUD_STUB_MISSING_PERMISSIONS = 'iam.roles.create,run.services.setIamPolicy,secretmanager.versions.access'
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-True ($run.Code -ne 0) 'non-zero exit code'
	foreach ($part in 'iam.roles.create', 'run.services.setIamPolicy', 'secretmanager.versions.access',
		'gcloud projects add-iam-policy-binding my-project --member=user:alice@example.com --role=roles/iam.roleAdmin',
		'gcloud projects add-iam-policy-binding my-project --member=user:alice@example.com --role=roles/run.admin',
		'gcloud projects add-iam-policy-binding my-project --member=user:alice@example.com --role=roles/secretmanager.admin',
		'https://console.cloud.google.com/iam-admin/troubleshooter') {
		Assert-Contains $run.Output $part 'output'
	}
	Assert-NotContains $run.Output 'roles/compute.admin' 'output (only roles for missing permissions)'
	Assert-Match $run.Output 'Full log: \S+setup-\d{8}-\d{6}\.log' 'a failed check keeps the new install folder and its log'
	Assert-NoCall '^terraform'
	Assert-NoCall '^dotnet'
}

Test -Slow 'gcp setup re-run with the same content applies once and keeps the broker' {
	$tree = New-GcpTree
	Set-GcpResponses
	Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true } | Out-Null
	$tag = Get-BrokerTag
	Set-GcpResponses @(
		@{ Match = '^gcloud compute images list'; Output = "ubacloud-helper-1`tREADY" }
		@{ Match = '^gcloud artifacts docker images list'; Output = "latest,$tag" }
		@{ Match = '^gcloud compute firewall-rules list'; Output = '' }
		@{ Match = '^gcloud compute networks list'; Output = "default`t" }
	)
	Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Equal 0 $script:Prompts.Count 'prompts'
	Assert-NoCall '^packer build'
	Assert-NoCall 'PublishContainer'
	Assert-NoCall 'firewall-rules create'
	Assert-NoCall ' delete '
	Assert-NoCall 'broker_image=""'
	Assert-InOrder @('^gcloud compute instances list --filter=name~ubacloud-dev-bake-', "^terraform -chdir=\S+ apply -input=false -auto-approve -no-color \[broker_image=""\S+broker:$tag""\]$")
	Assert-Equal 1 @(Get-LogLines | Where-Object { $_ -match '^terraform \S+ apply' }).Count 'one apply'
	Assert-Match $run.Output 'Building the helper image \.\.\.[^\[]*ok \(reused ubacloud-helper-1\)' 'reused image'
	Assert-Match $run.Output 'Publishing the broker service \.\.\.\s*ok \(unchanged\)' 'broker unchanged'
	Assert-Contains (Get-Content -Raw "$($tree.WorkDir)/terraform.tfvars") "broker:$tag""" 'tfvars keep the broker image'
}

Test -Slow 'gcp setup re-run with new content keeps the running broker in the first apply' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-Content -Path "$($tree.WorkDir)/terraform.tfvars" -Value 'broker_image = "europe-west4-docker.pkg.dev/my-project/ubacloud-dev/broker:0ld0ld0ld0ld0ld0ld00"'
	Set-GcpResponses
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-NoCall 'broker_image=""'
	Assert-InOrder @(
		'^terraform \S+ apply .*\[broker_image="\S+broker:0ld0ld0ld0ld0ld0ld00"\]$'
		'PublishContainer'
		'^terraform \S+ apply .*\[broker_image="\S+broker:[0-9a-f]{20}"\]$'
	)
	Assert-NoCall '-target'
}

Test 'gcp setup re-run updates only its own tfvars keys and keeps the creator''s' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-Content -Path "$($tree.WorkDir)/terraform.tfvars" -Value @'
# my settings
machine_type = "c2d-highcpu-16"
max_helpers  = 8
studio_cidrs = [
  "203.0.113.0/24",
]
image        = "projects/my-project/global/images/old"
'@
	Set-GcpResponses @(@{ Match = '^gcloud compute images list'; Output = "ubacloud-helper-1`tREADY" })
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	$lines = @(Get-Content "$($tree.WorkDir)/terraform.tfvars")
	Assert-Equal '# my settings' $lines[0] 'comment kept first'
	Assert-Equal 'machine_type = "c2d-highcpu-16"' $lines[1] 'creator key kept in place'
	Assert-Equal 'max_helpers  = 8' $lines[2] 'saved max_helpers is the default'
	Assert-Equal '  "203.0.113.0/24",' $lines[4] 'multi-line creator value kept'
	Assert-Equal 'image        = "projects/my-project/global/images/ubacloud-helper-1"' $lines[6] 'owned key updated in place'
	$text = $lines -join "`n"
	Assert-Contains $text 'project      = "my-project"' 'owned key added'
	Assert-Contains $text 'broker_image = "europe-west4-docker.pkg.dev/my-project/ubacloud-dev/broker:' 'owned key added'
	Assert-Equal 1 @($lines | Where-Object { $_ -like 'image *' }).Count 'image once'
}

Test 'gcp setup removes the leftovers of an interrupted run before anything else' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-GcpResponses @(
		@{ Match = '^gcloud compute instances list --filter=name~ubacloud-dev-bake-'; Output = "ubacloud-dev-bake-1`teurope-west4-a" }
		@{ Match = '^gcloud compute disks list --filter=name~ubacloud-dev-bake-'; Output = "ubacloud-dev-bake-1`teurope-west4-a" }
		@{ Match = '^gcloud compute networks list'; Output = "default`tubacloud-temporary-build-network" }
		@{ Match = '^gcloud compute images list'; Output = "ubacloud-helper-1`tREADY" }
	)
	$run = Invoke-Gcp $tree @('setup') @{ Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-InOrder @(
		'^gcloud compute instances delete ubacloud-dev-bake-1 --zone=europe-west4-a --project=my-project'
		'^gcloud compute disks delete ubacloud-dev-bake-1 --zone=europe-west4-a --project=my-project'
		'^gcloud compute firewall-rules delete ubacloud-dev-packer-ssh '
		'^gcloud compute networks delete default '
		'^terraform -chdir=\S+ init'
	)
}

Test -Slow 'gcp setup deletes the SSH rule when Packer fails and stops before the full apply' {
	$tree = New-GcpTree
	Set-GcpResponses @(@{ Match = '^packer build'; Output = 'Build errored: boom'; Exit = 1 })
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-True ($run.Code -ne 0) 'non-zero exit code'
	Assert-InOrder @('firewall-rules create ubacloud-dev-packer-ssh', '^packer build', 'firewall-rules delete ubacloud-dev-packer-ssh')
	Assert-NoCall ' apply '
	Assert-Contains $run.Output 'packer.log' 'output names the Packer log'
	Assert-Contains $run.Output 'boom' 'output shows the end of the Packer log'
}

Test -Slow 'gcp setup without a default network bakes in a temporary one and deletes it' {
	$tree = New-GcpTree
	Set-GcpResponses @(
		@{ Match = '^gcloud compute networks list'; Output = ''; Times = 1 }
		@{ Match = '^gcloud compute networks list'; Output = "default`tubacloud-temporary-build-network" }
	)
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-InOrder @(
		'^gcloud compute networks create default --subnet-mode=auto --description=ubacloud-temporary-build-network '
		'^gcloud compute firewall-rules create ubacloud-dev-packer-ssh --network=default '
		'^packer init'
		'^gcloud compute firewall-rules delete ubacloud-dev-packer-ssh '
		'^gcloud compute networks delete default '
		' apply '
	)
}

Test 'gcp setup keeps every secret out of the screen, the run log, recorded command lines and the parent environment' {
	$tree = New-GcpTree
	Set-GcpResponses
	$Broker.Log.Clear()
	$run = Invoke-Gcp $tree @('setup') @{ Project = 'my-project'; Yes = $true }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	$recorded = (Get-StubLog) + ($Broker.Log -join "`n") + (Get-Content -Raw "$($tree.WorkDir)/packer.log") + (Get-RunLog $tree 'setup')
	foreach ($secret in $Secrets) {
		Assert-NotContains $run.Output $secret 'output'
		Assert-NotContains $recorded $secret 'recorded calls'
	}
	Assert-True (-not $env:DOTNET_CONTAINER_PUSH_REGISTRY_PWORD) 'push password removed from the environment'
}

Test 'gcp destroy asks with default No and deletes nothing on Enter' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-GcpResponses
	Add-Answer ''
	$run = Invoke-Gcp $tree @('destroy')
	Assert-True ($run.Code -ne 0) 'non-zero exit code'
	Assert-Equal 'Continue? [y/N]' $script:Prompts[0] 'prompt'
	Assert-NoCall 'destroy'
	Assert-NoCall ' delete '
}

Test 'gcp destroy deletes the broker''s rules before terraform destroy, then the images and the developer config' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Write-BuildConfiguration -Path (Get-TreeConfigPath $tree.EngineDir) -Xml ($GcpUbtConfig.Replace('YOUR-DEVELOPER-TOKEN', 'dev-token'))
	$userConfig = Join-Path $tree.EngineDir 'AppData/Unreal Engine/UnrealBuildTool/BuildConfiguration.xml'
	Write-BuildConfiguration -Path $userConfig -Xml ($GcpUbtConfig.Replace('YOUR-DEVELOPER-TOKEN', 'dev-token'))
	$state = '{"values":{"root_module":{"child_modules":[{"resources":[{"type":"google_compute_firewall","values":{"name":"ubacloud-dev-ingress-proxy"}},{"type":"google_compute_network","values":{"name":"ubacloud-dev"}}]}]}}}'
	Set-GcpResponses @(
		@{ Match = '^gcloud compute firewall-rules list --format=value\(name,network.basename\(\)\)'; Times = 1
			Output = "ubacloud-dev-0123456789`tubacloud-dev`nubacloud-dev-ingress-proxy`tubacloud-dev`nforeign-rule`tdefault" }
		@{ Match = 'show -json'; Output = $state }
		@{ Match = '^gcloud compute images list'; Output = 'ubacloud-helper-1' }
		@{ Match = '^gcloud compute networks list'; Output = "default`t" }
	)
	Add-Answer 'y'
	$run = Invoke-Gcp $tree @('destroy') -Process
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-InOrder @(
		'^gcloud compute firewall-rules delete ubacloud-dev-0123456789 --project=my-project --quiet --verbosity=error$'
		'^terraform -chdir=\S+dev destroy -input=false -auto-approve -no-color$'
		'^gcloud compute images list --no-standard-images --filter=family=ubacloud-helper AND labels.ubacloud-install=dev --format=value\(name\) --project=my-project --quiet --verbosity=error$'
		'^gcloud compute images delete ubacloud-helper-1 --project=my-project --quiet --verbosity=error$'
		'^gcloud compute instances list '
		'^terraform -chdir=\S+dev state list$'
	)
	Assert-NoCall 'delete ubacloud-dev-ingress-proxy'
	Assert-NoCall 'delete foreign-rule'
	Assert-NotContains (Get-Content -Raw "$($tree.EngineDir)/Saved/UnrealBuildTool/BuildConfiguration.xml") 'dev-token' 'developer config'
	Assert-NotContains (Get-Content -Raw $userConfig) 'dev-token' 'per-user developer config'
	Assert-True (Test-Path "$($tree.WorkDir)/install.json") 'install.json kept'
	$steps = @(
		'Getting Terraform and the Google Cloud CLI \.\.\.\s*ok'
		'Removing leftovers of an interrupted run \.\.\.\s*ok'
		'Preparing Terraform \.\.\.\s*ok'
		"Deleting the broker's client firewall rules \.\.\.\s*ok \(1\)"
		'Destroying the cloud resources \.\.\.[^\[]*ok'
		'Deleting the helper images \.\.\.\s*ok \(1\)'
		'Checking for leftovers \.\.\.\s*ok \(none\)'
		'Removing your developer config \.\.\.\s*ok'
	)
	for ($i = 0; $i -lt $steps.Count; $i++) { Assert-Match $run.Output ("\[$($i + 1)/$($steps.Count)\] " + $steps[$i]) "step $($i + 1)" }
	Assert-Contains $run.Output "UBACloud install 'dev' is removed." 'end'
	Assert-CleanScreen $run.Output
	Assert-Contains (Get-RunLog $tree 'destroy') '> terraform -chdir=' 'destroy log'
}

Test 'gcp token add prints the user''s complete BuildConfiguration.xml' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-GcpResponses
	$Broker.Log.Clear()
	$run = Invoke-Gcp $tree @('token', 'add', 'bob') @{ MaxHelpers = '2' }
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	$text = [regex]::Match($run.Output, '(?s)<\?xml.*</Configuration>').Value
	$xml = [xml]$text
	Assert-Equal 'dev-token-for-bob' $xml.Configuration.Horde.Token 'token'
	Assert-Equal $Broker.Url $xml.Configuration.Horde.Server 'server'
	$mint = $Broker.Log | Where-Object { $_ -like 'POST /v1/admin/tokens *' } | Select-Object -First 1
	Assert-Contains $mint '"user":"bob"' 'mint request'
	Assert-Contains $mint '"maxHelpers":2' 'mint request'
	Assert-NotContains $run.Output 'test-admin-secret' 'output'
	Assert-NoCall 'test-admin-secret'
	Assert-Match $run.Output '\[2/2\] Creating a token for bob \.\.\.\s*ok' 'step line'
	Assert-Equal 0 $script:Prompts.Count 'no config question for someone else'
	Assert-CleanScreen $run.Output
	Assert-NotContains (Get-RunLog $tree 'token') 'test-admin-secret' 'token log'
}

Test 'gcp token add prints the editor shader instructions only when the install allows unencrypted shaders' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-GcpResponses
	$run = Invoke-Gcp $tree @('token', 'add', 'bob')
	Assert-Equal 0 $run.Code "strict exit code; output:`n$($run.Output)"
	foreach ($part in 'UE_HORDE_URL', 'UE_HORDE_TOKEN', 'Uba.Provider.Horde', 'Shader compiles') { Assert-NotContains $run.Output $part 'strict install output' }

	Set-Content -Path "$($tree.WorkDir)/install.json" -Value '{"cloud":"gcp","project":"my-project","region":"europe-west4","zone":"europe-west4-a","allowUnencryptedShaders":true}'
	foreach ($user in 'bob', 'alice') {
		Set-GcpResponses
		Add-Answer ''
		$run = Invoke-Gcp $tree @('token', 'add', $user)
		Assert-Equal 0 $run.Code "opt-in exit code for $user; output:`n$($run.Output)"
		Assert-Match $run.Output ('(?m)^Shader compiles: this install allows them WITHOUT encryption ' + [regex]::Escape("$([char]0x2014)")) "warning for $user"
		Assert-Equal 1 @($script:YellowLines | Where-Object { $_ -like 'Shader compiles:*' }).Count "the warning is yellow for $user"
		Assert-Match $run.Output ('(?m)^\s+setx UE_HORDE_URL ' + [regex]::Escape($Broker.Url) + '\s*$') "URL for $user"
		Assert-Match $run.Output '(?m)^\s+setx UE_HORDE_TOKEN <the Token value of the BuildConfiguration\.xml>\s*$' "token for $user"
		Assert-Match $run.Output '%LOCALAPPDATA%\\Unreal Engine\\Engine\\Config\\UserEngine\.ini:\s*\r?\n\s+\[Uba\.Provider\.Horde\]\s*\r?\n\s+Enabled=True\s*\r?\n\s+Pool=ubacloud\s*\r?\n' "ini for $user"
		foreach ($secret in $Secrets) { Assert-NotContains $run.Output $secret 'output' }
	}
	Assert-NotContains $run.Output 'dev-token-for-alice' 'the creator''s token stays in their config file'
}

Test 'gcp token add for the creator offers the developer config choice' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-GcpResponses
	Add-Answer ''
	$run = Invoke-Gcp $tree @('token', 'add', 'alice')
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Equal 'Choice [1]' ($script:Prompts -join '|') 'prompts'
	Assert-Equal 'dev-token-for-alice' ([xml](Get-Content -Raw "$($tree.EngineDir)/Saved/UnrealBuildTool/BuildConfiguration.xml")).Configuration.Horde.Token 'tree config'
	Assert-NotContains $run.Output 'replaced' 'nothing replaced in a new config'
}

# --- The creator's developer config on setup: written once, never switched silently ---------------------------

# A creator's tree BuildConfiguration.xml with a setting of their own and, when given, $Server as the Horde server;
# returns its path.
function Set-CreatorConfig($Tree, [string]$Server) {
	$path = Get-TreeConfigPath $Tree.EngineDir
	$horde = ''
	if ($Server) { $horde = "<Horde><Server>$Server</Server><Token>their-token</Token><Pool>their-pool</Pool></Horde>" }
	New-Item -ItemType Directory -Path (Split-Path -Parent $path) -Force | Out-Null
	Set-Content -Path $path -Value "<?xml version=""1.0"" encoding=""utf-8"" ?>`n<Configuration xmlns=""https://www.unrealengine.com/BuildConfiguration""><BuildConfiguration><MaxParallelActions>12</MaxParallelActions></BuildConfiguration>$horde</Configuration>"
	return $path
}

# A setup re-run of the install; $Answers answer its questions (-Yes when none are given). Calls, requests and
# prompts are those of this run only.
function Invoke-SetupRun($Tree, [string[]]$Answers) {
	Set-GcpResponses
	Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
	$Broker.Log.Clear()
	$script:Prompts.Clear()
	$options = @{ Project = 'my-project' }
	if ($Answers) { Add-Answer $Answers } else { $options.Yes = $true }
	$run = Invoke-Gcp $Tree @('setup') $options
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	return $run
}

function Get-MintCount { return @($Broker.Log | Where-Object { $_ -like 'POST /v1/admin/tokens *' }).Count }

function Assert-WrittenConfig([string]$Path) {
	$xml = [xml](Get-Content -Raw $Path)
	Assert-Equal $Broker.Url $xml.Configuration.Horde.Server 'server'
	Assert-Equal 'dev-token-for-alice' $xml.Configuration.Horde.Token 'token'
	Assert-Equal 'ubacloud' $xml.Configuration.Horde.Pool 'pool'
	Assert-Equal '12' $xml.Configuration.BuildConfiguration.MaxParallelActions 'the creator''s own setting'
}

Test 'gcp token add for the creator switches their config and names the server it replaced' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	$path = Set-CreatorConfig $tree 'https://horde.example.com/'
	Set-GcpResponses
	Add-Answer ''
	$run = Invoke-Gcp $tree @('token', 'add', 'alice')
	Assert-Equal 0 $run.Code "exit code; output:`n$($run.Output)"
	Assert-Equal 'Choice [1]' ($script:Prompts -join '|') 'prompts'
	Assert-Contains $run.Output "Your config: $path (token for alice, replaced https://horde.example.com)" 'the server it replaced'
	Assert-WrittenConfig $path
}

Test -Slow 'gcp setup -Yes writes a config without a Horde server, keeps one of this install and never switches another' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	$path = Set-CreatorConfig $tree
	$run = Invoke-SetupRun $tree
	Assert-WrittenConfig $path
	Assert-Equal 1 (Get-MintCount) 'tokens minted for a config without a server'

	# This install, written with a trailing slash: left alone, no new token.
	$path = Set-CreatorConfig $tree "$($Broker.Url)/"
	$before = Get-Content -Raw $path
	$run = Invoke-SetupRun $tree
	Assert-Equal $before (Get-Content -Raw $path) 'config of this install'
	Assert-Equal 0 (Get-MintCount) 'tokens minted when the config already uses this install'
	Assert-NoCall 'output -raw ubt_config_block'
	Assert-Match $run.Output '\[14/14\] Your developer token \.\.\.\s*ok \(already set up\)' 'step line'
	Assert-Match $run.Output ('Your config:\s+' + [regex]::Escape($path) + ' \(already uses this install\)') 'summary'

	# Another server: left alone, no new token, and how to switch.
	$path = Set-CreatorConfig $tree 'https://horde.example.com/'
	$before = Get-Content -Raw $path
	$run = Invoke-SetupRun $tree
	Assert-Equal $before (Get-Content -Raw $path) 'config of another server'
	Assert-Equal 0 (Get-MintCount) 'tokens minted when the config uses another server'
	Assert-Match $run.Output '\[14/14\] Your developer token \.\.\.\s*ok \(kept your config\)' 'step line'
	Assert-Contains $run.Output 'Your config still uses https://horde.example.com. To switch: UBACloud.bat token add alice -Install dev' 'hint'
}

Test -Slow 'gcp setup asks before it switches a config of another server and keeps one of this install without asking' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	$path = Set-CreatorConfig $tree 'https://horde.example.com'
	$before = Get-Content -Raw $path
	$run = Invoke-SetupRun $tree @('', '', '')
	Assert-Equal "Continue? [Y/n]|Choice [1]|Your config $path uses https://horde.example.com. Switch it to this install? [y/N]" ($script:Prompts -join '|') 'prompts'
	Assert-Equal $before (Get-Content -Raw $path) 'config after Enter'
	Assert-Equal 0 (Get-MintCount) 'tokens minted after Enter'
	Assert-Contains $run.Output 'Your config still uses https://horde.example.com. To switch: UBACloud.bat token add alice -Install dev' 'hint'

	$run = Invoke-SetupRun $tree @('', '', 'y')
	Assert-WrittenConfig $path
	Assert-Equal 1 (Get-MintCount) 'tokens minted after y'
	Assert-Match $run.Output '\[14/14\] Your developer token \.\.\.\s*ok \(user alice\)' 'step line'

	$before = Get-Content -Raw $path
	$run = Invoke-SetupRun $tree @('', '')
	Assert-Equal 'Continue? [Y/n]|Choice [1]' ($script:Prompts -join '|') 'no question for a config of this install'
	Assert-Equal $before (Get-Content -Raw $path) 'config of this install'
	Assert-Equal 0 (Get-MintCount) 'tokens minted for a config of this install'

	# Show only: a token for the screen, the file stays.
	Set-CreatorConfig $tree 'https://horde.example.com' | Out-Null
	$before = Get-Content -Raw $path
	$run = Invoke-SetupRun $tree @('', '3')
	Assert-Equal 'Continue? [Y/n]|Choice [1]' ($script:Prompts -join '|') 'no switch question when only shown'
	Assert-Equal $before (Get-Content -Raw $path) 'config when only shown'
	Assert-Equal 1 (Get-MintCount) 'tokens minted to show'
	Assert-Contains $run.Output '<Token>dev-token-for-alice</Token>' 'shown config'
}

Test 'gcp token revoke and status call the broker' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-GcpResponses
	$Broker.Log.Clear()
	$run = Invoke-Gcp $tree @('token', 'revoke', 'bob')
	Assert-Equal 0 $run.Code "revoke exit code; output:`n$($run.Output)"
	Assert-Contains ($Broker.Log -join "`n") 'POST /v1/admin/tokens/bob/revoke auth=ok' 'revoke request'
	$run = Invoke-Gcp $tree @('status')
	Assert-Equal 0 $run.Code "status exit code; output:`n$($run.Output)"
	Assert-Contains $run.Output $Broker.Url 'broker URL'
	Assert-Contains $run.Output 'h1' 'helper'
	Assert-Contains $run.Output 'Idle' 'state'
	Assert-NotContains $run.Output 'test-admin-secret' 'output'
	Assert-Match $run.Output '\[2/2\] Asking the broker \.\.\.\s*ok' 'step line'
	Assert-NotContains $run.Output 'Leases:' 'no lease line without a summary'
	Assert-CleanScreen $run.Output
	Get-RunLog $tree 'status' | Out-Null
}

Test 'gcp status shows current leases per user in one line' {
	$tree = New-GcpTree
	New-GcpInstall $tree
	Set-GcpResponses
	$env:UBACLOUD_TEST_STATUS = '{"helpers":[{"name":"h1","state":"Leased"},{"name":"h2","state":"Leased"},{"name":"h3","state":"Leased"},{"name":"h4","state":"Idle"}],"leasesByUser":{"bob":1,"alice":2},"states":{"Leased":3,"Idle":1}}'
	try { $run = Invoke-Gcp $tree @('status') } finally { $env:UBACLOUD_TEST_STATUS = $null }
	Assert-Equal 0 $run.Code "status exit code; output:`n$($run.Output)"
	Assert-Match $run.Output '(?m)^Leases: alice 2, bob 1\s*$' 'lease line'
	Assert-Contains $run.Output 'h4' 'helpers table'
	$env:UBACLOUD_TEST_STATUS = '{"helpers":[{"name":"h1","state":"Idle"}],"leasesByUser":{},"states":{"Idle":1}}'
	try { $run = Invoke-Gcp $tree @('status') } finally { $env:UBACLOUD_TEST_STATUS = $null }
	Assert-NotContains $run.Output 'Leases:' 'no lease line without leases'
}
