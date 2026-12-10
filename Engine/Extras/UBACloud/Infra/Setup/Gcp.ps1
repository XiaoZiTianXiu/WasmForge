<#
Gcp.ps1: the complete UBACloud recipe for Google Cloud, top to bottom. UBACloud.ps1 runs it; it also runs alone:

  Gcp.ps1 setup [-Project p] [-Region r] [-MaxHelpers n] [-IdleMinutes n] [-Install i] [-AllowUnencryptedShaders[:$false]] [-Yes] [-Verbose]
  Gcp.ps1 token add <user> [-MaxHelpers n] [-TtlHours h]   prints the user's BuildConfiguration.xml
  Gcp.ps1 token revoke <user>
  Gcp.ps1 status                                            helpers, states, broker URL
  Gcp.ps1 destroy [-Yes]

UBACloud.ps1 also passes -EngineDir and -Install; alone, the script finds the engine and uses the install "dev".
An install belongs to one cloud: the commands refuse another cloud's.
setup asks one question, the project (picked from a list after signing in); install, region, max helpers and
idle minutes have defaults the summary shows. -AllowUnencryptedShaders lets helpers take editor shader compiles, which come
without encryption; a re-run keeps the choice until -AllowUnencryptedShaders:$false. -Yes asks nothing. The
screen shows one line per step; every command and everything the tools print go to the run log
logs/<command>-<time>.log (-Verbose shows them too). No secret is
ever printed, logged or put on a command line: the admin token goes from gcloud into a request header, the
registry push token into the environment of the one publish that needs it.

Working files live in Engine/Saved/UBACloud/<install>/: install.json (the cloud, project, region, zone, so token,
status and destroy ask nothing), main.tf (generated; it only calls the plain module Infra/Terraform/modules/gcp),
terraform.tfvars (every value setup decides; a creator may add settings such as machine_type, and a plain
"terraform apply" there works), the Terraform state (it holds no secret), the agent publish, packer.log and logs.
#>
[CmdletBinding()]
param(
	[Parameter(Position = 0)][string]$Command,
	[Parameter(Position = 1)][string]$Action,
	[Parameter(Position = 2)][string]$User,
	[string]$Project,
	[string]$Region,
	[string]$MaxHelpers,
	[string]$IdleMinutes,
	[string]$TtlHours,
	[string]$EngineDir,
	[string]$Install,
	[switch]$AllowUnencryptedShaders,
	[switch]$Yes
)

. (Join-Path $PSScriptRoot 'Common.ps1')
# Without the switch, setup keeps the install's saved choice.
$ShaderChoiceGiven = $PSBoundParameters.ContainsKey('AllowUnencryptedShaders')

# The cloud of this script, as install.json records it.
$CloudName = 'gcp'
$DefaultRegion = 'europe-west4'
$DefaultMaxHelpers = '4'
# The module's default helper type; terraform.tfvars may name another. Its vCPU count sizes the quota hint.
$MachineType = 'c2d-highcpu-32'
# Description of the temporary network "default" this script creates when a project has none.
$BuildNetworkMarker = 'ubacloud-temporary-build-network'

# Google Cloud CLI for Windows (bundled Python), pinned like Terraform and Packer in Common.ps1; SHA-256 from
# Google's versioned-archives page. Any version on PATH will do.
$GcloudTool = @{
	Name = 'gcloud'; Title = 'the Google Cloud CLI'; Short = 'gcloud'; Version = '592.0.0'; Exe = 'google-cloud-sdk/bin/gcloud.cmd'; SizeMb = 101
	Probe = @('version', '--format=json'); VersionPattern = '"Google Cloud SDK":\s*"(\d+\.\d+\.\d+)'
	# About 34,000 files: a minute or two even on a fast disk.
	Unpack = 'about 2 minutes'
	Url = 'https://dl.google.com/dl/cloudsdk/channels/rapid/downloads/google-cloud-sdk-592.0.0-windows-x86_64-bundled-python.zip'
	Sha256 = '65002e0d679fc2ade00163b97637f45656d6fd5250d6f5962e4a1a555f2628ea'
}
$SetupTools = @($TerraformTool, $PackerTool, $GcloudTool)
$InstallTools = @($TerraformTool, $GcloudTool)
# How long a bake usually takes, for the summary and the bake step.
$BakeMinutes = '8-12'

# Milestones in packer.log, in the order they appear, and the bake phase each one starts.
$BakePhases = [ordered]@{
	'Creating instance' = 'creating builder VM'
	'Waiting for SSH' = 'connecting'
	'Connected to SSH' = 'installing packages'
	'Setting up winehq' = 'configuring helper'
	'Creating image' = 'creating image (slowest)'
	'Deleting disk' = 'cleaning up'
}

# The permission check's endpoint. UBACLOUD_TEST_WEB_URL is for setup-tests.ps1 only: a local fake answers it. It
# is taken only when it is a local address, because the permission check sends the creator's access token.
$ResourceManagerUrl = 'https://cloudresourcemanager.googleapis.com'
if (Test-LocalUrl $env:UBACLOUD_TEST_WEB_URL) { $ResourceManagerUrl = $env:UBACLOUD_TEST_WEB_URL }

# Every permission setup and destroy use, tested up front because a gap otherwise shows up halfway through an
# apply. Derived from the module's resources (create, read, update and delete each) and
# from this script's own commands (Packer bake, registry push, admin token, cleanup).
$RequiredPermissions = @(
	# Project, APIs, application-default quota project
	'resourcemanager.projects.get', 'resourcemanager.projects.getIamPolicy', 'resourcemanager.projects.setIamPolicy',
	'serviceusage.services.enable', 'serviceusage.services.get', 'serviceusage.services.list', 'serviceusage.services.use',
	# Broker registry and image push
	'artifactregistry.repositories.create', 'artifactregistry.repositories.get', 'artifactregistry.repositories.update',
	'artifactregistry.repositories.delete', 'artifactregistry.repositories.uploadArtifacts',
	'artifactregistry.repositories.downloadArtifacts', 'artifactregistry.dockerimages.list',
	# Service accounts and the broker's custom role (a destroyed role is soft-deleted and undeleted on re-create)
	'iam.serviceAccounts.create', 'iam.serviceAccounts.get', 'iam.serviceAccounts.update', 'iam.serviceAccounts.delete',
	'iam.serviceAccounts.actAs',
	'iam.roles.create', 'iam.roles.get', 'iam.roles.update', 'iam.roles.delete', 'iam.roles.undelete',
	# Broker secrets; versions.access reads the admin token
	'secretmanager.secrets.create', 'secretmanager.secrets.get', 'secretmanager.secrets.update', 'secretmanager.secrets.delete',
	'secretmanager.secrets.getIamPolicy', 'secretmanager.secrets.setIamPolicy', 'secretmanager.versions.access',
	# Broker on Cloud Run, public invoker binding, sweep job
	'run.services.create', 'run.services.get', 'run.services.update', 'run.services.delete',
	'run.services.getIamPolicy', 'run.services.setIamPolicy', 'run.operations.get',
	'cloudscheduler.jobs.create', 'cloudscheduler.jobs.get', 'cloudscheduler.jobs.update', 'cloudscheduler.jobs.delete',
	# Network, firewall rules (install, broker's per-client rules, Packer's SSH rule), zone and quota lookups
	'compute.projects.get', 'compute.regions.get', 'compute.zones.list', 'compute.machineTypes.list',
	'compute.networks.create', 'compute.networks.get', 'compute.networks.list', 'compute.networks.delete',
	'compute.networks.updatePolicy', 'compute.networks.use', 'compute.networks.useExternalIp',
	'compute.subnetworks.create', 'compute.subnetworks.get', 'compute.subnetworks.delete',
	'compute.subnetworks.use', 'compute.subnetworks.useExternalIp',
	'compute.firewalls.create', 'compute.firewalls.get', 'compute.firewalls.update', 'compute.firewalls.list', 'compute.firewalls.delete',
	'compute.globalOperations.get', 'compute.regionOperations.get', 'compute.zoneOperations.get',
	# Helper groups and templates; instances and disks also for Packer's builder VM and the leftover cleanup
	'compute.instanceTemplates.create', 'compute.instanceTemplates.get', 'compute.instanceTemplates.delete',
	'compute.instanceTemplates.useReadOnly',
	'compute.instanceGroupManagers.create', 'compute.instanceGroupManagers.get', 'compute.instanceGroupManagers.update',
	'compute.instanceGroupManagers.delete', 'compute.instanceGroups.create', 'compute.instanceGroups.delete',
	'compute.instances.create', 'compute.instances.get', 'compute.instances.list', 'compute.instances.delete',
	'compute.instances.setMetadata', 'compute.instances.setServiceAccount', 'compute.instances.setLabels',
	'compute.disks.create', 'compute.disks.get', 'compute.disks.list', 'compute.disks.delete', 'compute.disks.useReadOnly',
	# Helper image: bake, lookup by label, delete on destroy
	'compute.images.create', 'compute.images.get', 'compute.images.getFromFamily', 'compute.images.list',
	'compute.images.delete', 'compute.images.useReadOnly'
)

# The predefined role to ask for per missing permission; the first matching prefix wins.
$PermissionRoles = [ordered]@{
	'resourcemanager.projects.getIamPolicy' = 'roles/resourcemanager.projectIamAdmin'
	'resourcemanager.projects.setIamPolicy' = 'roles/resourcemanager.projectIamAdmin'
	'resourcemanager.' = 'roles/browser'
	'serviceusage.' = 'roles/serviceusage.serviceUsageAdmin'
	'artifactregistry.' = 'roles/artifactregistry.admin'
	'iam.serviceAccounts.actAs' = 'roles/iam.serviceAccountUser'
	'iam.serviceAccounts.' = 'roles/iam.serviceAccountAdmin'
	'iam.roles.' = 'roles/iam.roleAdmin'
	'secretmanager.' = 'roles/secretmanager.admin'
	'run.' = 'roles/run.admin'
	'cloudscheduler.' = 'roles/cloudscheduler.admin'
	'compute.' = 'roles/compute.admin'
}

# The admin token, read from Secret Manager whenever a broker admin call needs it. Common's helpers put it only
# into the request header: it is never printed, stored in a file or passed to another process.
$AdminToken = { Invoke-Gcloud @('secrets', 'versions', 'access', 'latest', "--secret=ubacloud-$Install-admin") -Capture }

# --- Tools ------------------------------------------------------------------------------------------------

# gcloud with --project once the project is known; never a prompt (its output goes to the log, where nobody
# would answer it) and no notices.
function Invoke-Gcloud([string[]]$Arguments, [switch]$Capture) {
	if ($Project) { $Arguments += "--project=$Project" }
	$Arguments += '--quiet', '--verbosity=error'
	return Invoke-Tool $Tools.gcloud $Arguments -Capture:$Capture
}

# The non-empty lines of a gcloud list. Lists use --format=value(...) and mostly filter here rather than with
# --filter: no "filter keys were not present" noise on empty results, less quoting through cmd.exe.
function Get-GcloudLines([string[]]$Arguments) {
	return @((Invoke-Gcloud $Arguments -Capture) -split "`n" | ForEach-Object { $_.Trim() } | Where-Object { $_ })
}

# The values of an install, checked before any tool sees them: from the command line, install.json or tfvars.
function Assert-Settings {
	if ($Project) { Assert-Format 'Project' $Project '^[a-z][a-z0-9-]{4,28}[a-z0-9]$' 'a Google Cloud project id: 6-30 lowercase letters, digits or hyphens' }
	if ($Region) { Assert-Format 'Region' $Region '^[a-z]+-[a-z]+[0-9]+$' 'a Google Cloud region such as europe-west4' }
	if ($Zone) { Assert-Format 'Zone' $Zone '^[a-z]+-[a-z]+[0-9]+-[a-z]$' 'a Google Cloud zone such as europe-west4-a' }
	if ($MaxHelpers) { Assert-Number 'MaxHelpers' $MaxHelpers 1000 }
	if ($IdleMinutes) { Assert-Number 'IdleMinutes' $IdleMinutes 1440 }
}

# --- Work folder --------------------------------------------------------------------------------------------

function Save-InstallFile {
	Write-TextFile (Join-Path $WorkDir 'install.json') ([ordered]@{
		cloud = $CloudName; project = $Project; region = $Region; zone = $Zone; allowUnencryptedShaders = [bool]$AllowUnencryptedShaders
	} | ConvertTo-Json)
}

# main.tf calls the module by a relative path, so Terraform uses it in place: a module given by an absolute
# path is copied into Terraform's cache once and would go stale when the engine tree updates. The optional
# settings repeat the module's defaults, because a null would not fall back to them.
function Write-MainTf {
	Write-TextFile (Join-Path $WorkDir 'main.tf') @'
# Generated by Gcp.ps1 on every setup; the values are in terraform.tfvars, where you may also set the optional
# ones (machine_type, studio_cidrs, cas_partition, forwarded_for_from_end).
terraform {
  required_providers {
    google = {
      source  = "hashicorp/google"
      version = ">= 7.0, < 8.0"
    }
  }
}

variable "project" { type = string }
variable "region" { type = string }
variable "zone" { type = string }
variable "install" { type = string }
variable "max_helpers" { type = number }
variable "warm_minutes" { type = number }
variable "image" { type = string }
variable "broker_image" { type = string }

variable "machine_type" {
  type    = string
  default = "c2d-highcpu-32"
}

variable "studio_cidrs" {
  type    = list(string)
  default = []
}

variable "cas_partition" {
  type    = string
  default = "Shared"
}

variable "forwarded_for_from_end" {
  type    = number
  default = 1
}

provider "google" {
  project = var.project
  region  = var.region
}

module "ubacloud" {
  source = "../../../Extras/UBACloud/Infra/Terraform/modules/gcp"

  project                = var.project
  region                 = var.region
  zone                   = var.zone
  install                = var.install
  max_helpers            = var.max_helpers
  warm_minutes           = var.warm_minutes
  image                  = var.image
  broker_image           = var.broker_image
  machine_type           = var.machine_type
  studio_cidrs           = var.studio_cidrs
  cas_partition          = var.cas_partition
  forwarded_for_from_end = var.forwarded_for_from_end
}

output "broker_url" {
  value = module.ubacloud.broker_url
}

output "admin_token_command" {
  value = module.ubacloud.admin_token_command
}

output "ubt_config_block" {
  value = module.ubacloud.ubt_config_block
}
'@
}

function Write-Tfvars {
	Write-TfvarsValues ([ordered]@{
		project = """$Project"""; region = """$Region"""; zone = """$Zone"""; install = """$Install"""
		max_helpers = $MaxHelpers; warm_minutes = $IdleMinutes; image = """$Image"""; broker_image = """$BrokerImage"""
	})
}

# token, status and destroy work on an existing install and take everything from its work folder.
function Open-Install([string]$Command) {
	$script:Install = Select-Install -EngineDir $EngineDir -Install $Install -Cloud $CloudName -Yes:$Yes
	$script:WorkDir = Get-InstallDir $EngineDir $Install
	$saved = Read-InstallFile
	if (-not $saved) { throw "Install '$Install' has no install.json in $WorkDir; run setup first." }
	$script:Project = $saved.project
	$script:Region = $saved.region
	$script:Zone = $saved.zone
	$script:AllowUnencryptedShaders = $saved.allowUnencryptedShaders -eq $true
	Assert-Settings
	Start-Log $WorkDir $Command
}

# The first steps of token, status and destroy.
$InstallSteps = 1
function Get-InstallTools {
	Confirm-ToolDownload $InstallTools $EngineDir -Yes:$Yes
	Invoke-Step 'Getting Terraform and the Google Cloud CLI' { $script:Tools = Get-Tools $InstallTools $EngineDir; $ToolNote }
}

# The token user of the signed-in account, so token add for the creator offers their own config.
function Get-AccountUser {
	return ConvertTo-UserName (Invoke-Gcloud @('config', 'get', 'account') -Capture)
}

# --- Setup steps ----------------------------------------------------------------------------------------------

# A browser login when gcloud has no account or no application-default credentials (Terraform and Packer use the
# latter). A saved login is no proof: an expired one fails only at the first real call, so both are tried. An
# expired one is renewed in the browser as well; with -Yes nobody is there to sign in, so setup stops and says how.
function Connect-Gcloud {
	$account = Invoke-Gcloud @('config', 'get', 'account') -Capture
	if (-not $account) {
		Update-Step 'a browser window opens: sign in there ...'
		Invoke-Gcloud @('auth', 'login')
		$account = Invoke-Gcloud @('config', 'get', 'account') -Capture
	}
	if (-not (Test-GcloudLogin @('auth', 'print-access-token'))) {
		Assert-CanSignIn
		Update-Step 'your login has expired: a browser window opens, sign in there ...'
		Invoke-Gcloud @('auth', 'login')
		if (-not (Test-GcloudLogin @('auth', 'print-access-token'))) { throw (Get-LoginMessage) }
	}
	if (-not (Test-GcloudLogin @('auth', 'application-default', 'print-access-token'))) {
		# Without the credentials file this is the first sign-in for Terraform and Packer, not an expired one.
		if (Test-Path (Get-AdcPath)) { Assert-CanSignIn }
		Update-Step 'a browser window opens: allow Terraform and Packer access there ...'
		Invoke-Gcloud @('auth', 'application-default', 'login')
		if (-not (Test-GcloudLogin @('auth', 'application-default', 'print-access-token'))) { throw (Get-LoginMessage) }
	}
	return $account
}

# Whether a token command works; only success matters, the token is dropped.
function Test-GcloudLogin([string[]]$Arguments) {
	try { Invoke-Gcloud $Arguments -Capture | Out-Null } catch { return $false }
	return $true
}

function Get-LoginMessage {
	$gcloud = $ToolCommands.gcloud
	return "Your Google Cloud login has expired. Run: $gcloud auth login (and $gcloud auth application-default login), then run the setup again."
}

# The one question of setup. Lists the projects the account can use (gcloud projects list, "id<TAB>name"),
# proposes the saved or only one and takes a number or an id; a typed id is checked at once.
function Read-Project([string[]]$Lines, [string]$Saved) {
	$ids = @($Lines | ForEach-Object { ($_ -split "`t")[0] })
	Write-Host ''
	Write-Host 'Which Google Cloud project should UBACloud use?'
	Write-Host 'The project is your Google Cloud account container. Use a project of its own for UBACloud.'
	$shown = [Math]::Min($Lines.Count, 20)
	for ($i = 0; $i -lt $shown; $i++) {
		$id, $name = $Lines[$i] -split "`t", 2
		# Projects created without a name show their id as the name.
		if ($name -eq $id) { $name = '' }
		Write-Host ('  [{0}] {1,-30} {2}' -f ($i + 1), $id, $name).TrimEnd()
	}
	if ($Lines.Count -gt $shown) { Write-Host "  ... and $($Lines.Count - $shown) more: type the id." }
	$default = ''
	if ($Saved -and $ids -contains $Saved) { $default = [Array]::IndexOf($ids, $Saved) + 1 }
	elseif ($Saved) { $default = $Saved }
	elseif ($ids.Count -eq 1) { $default = '1' }
	$prompt = 'Project (number or id)'
	if ($default) { $prompt += " [$default]" }
	$answer = "$(Read-Host $prompt)".Trim()
	if (-not $answer) { $answer = "$default" }
	if (-not $answer) { throw 'No project chosen; pick one or pass -Project <id>.' }
	if ($answer -match '^\d+$' -and [int]$answer -ge 1 -and [int]$answer -le $ids.Count) { return $ids[[int]$answer - 1] }
	Assert-Format 'Project' $answer '^[a-z][a-z0-9-]{4,28}[a-z0-9]$' 'a Google Cloud project id: 6-30 lowercase letters, digits or hyphens'
	if ($ids -notcontains $answer) { Test-Project $answer }
	return $answer
}

function Test-Project([string]$Id) {
	$found = ''
	try { $found = Invoke-Gcloud @('projects', 'describe', $Id, '--format=value(projectId)') -Capture } catch {
		# A login that broke since step 2 says so in gcloud's error; it is no sign of a missing project.
		if ($_.Exception.Message -match 'Reauthentication|refreshing your current auth tokens|gcloud auth login|invalid_grant') { throw (Get-LoginMessage) }
	}
	if ($found -ne $Id) { throw "Project '$Id' does not exist or $Account has no access to it." }
}

function Enable-BaseApis {
	# Terraform enables the other APIs itself but needs these to do so; compute also serves the zone lookup.
	Invoke-Gcloud @('services', 'enable', 'serviceusage.googleapis.com', 'cloudresourcemanager.googleapis.com', 'compute.googleapis.com')
	# Application-default credentials without a quota project draw warnings and refusals from some APIs.
	if ((Get-AdcQuotaProject) -ne $Project) { Invoke-Gcloud @('auth', 'application-default', 'set-quota-project', $Project) }
}

# gcloud's application-default credentials file.
function Get-AdcPath {
	$dir = $env:CLOUDSDK_CONFIG
	if (-not $dir -and (Test-WindowsHost)) { $dir = Join-Path $env:APPDATA 'gcloud' }
	if (-not $dir) { $dir = Join-Path $HOME '.config/gcloud' }
	return Join-Path $dir 'application_default_credentials.json'
}

# The quota project in gcloud's application-default credentials file. Only that field is read: the file also
# holds the refresh token.
function Get-AdcQuotaProject {
	$file = Get-AdcPath
	if (-not (Test-Path $file)) { return '' }
	return "$((Get-Content -Raw -Path $file | ConvertFrom-Json).quota_project_id)"
}

# Owner or Editor is no proof: a missing role or a deny policy only shows halfway through an apply. Asks Google
# which of the needed permissions the account has and stops with the exact grants on any gap.
function Test-Permissions {
	$token = Invoke-Gcloud @('auth', 'print-access-token') -Capture
	$url = "$ResourceManagerUrl/v1/projects/${Project}:testIamPermissions"
	Write-Log "> POST $url ($($RequiredPermissions.Count) permissions)"
	$request = @{
		Uri = $url; Method = 'Post'; UseBasicParsing = $true; TimeoutSec = 60
		Headers = @{ Authorization = "Bearer $token" }
		Body = @{ permissions = $RequiredPermissions } | ConvertTo-Json -Compress
		ContentType = 'application/json'
	}
	$granted = @((Invoke-RestMethod @request).permissions)
	$missing = @($RequiredPermissions | Where-Object { $granted -notcontains $_ })
	if ($missing.Count -eq 0) { return "$($granted.Count) of $($RequiredPermissions.Count)" }

	$member = "user:$Account"
	if ($Account -like '*.gserviceaccount.com') { $member = "serviceAccount:$Account" }
	$roles = @($missing | ForEach-Object {
		$permission = $_
		$PermissionRoles[@($PermissionRoles.Keys | Where-Object { $permission.StartsWith($_) })[0]]
	} | Select-Object -Unique)
	throw (@(
		"$Account lacks $($missing.Count) permissions UBACloud needs in project ${Project}:"
		$missing | ForEach-Object { "  $_" }
		'A project owner can grant them with:'
		$roles | ForEach-Object { "  gcloud projects add-iam-policy-binding $Project --member=$member --role=$_" }
		'If you already have these roles, an organization policy or deny policy blocks them; the Policy Troubleshooter shows which:'
		"  https://console.cloud.google.com/iam-admin/troubleshooter?project=$Project"
		'Missing permissions; nothing was created.'
	) -join "`n")
}

# Packer's builder VM runs in the network "default" (helper.pkr.hcl) and needs SSH from this machine.
# Without "default" (org policy compute.skipDefaultNetworkCreation) a temporary one takes its name; it has
# GCP's implied allow-all egress, which the bake needs for apt on port 80 (the install network allows 443 only).
function Open-BuildNetwork {
	$networks = @(Get-GcloudLines @('compute', 'networks', 'list', '--format=value(name,description)') | ForEach-Object { (-split $_)[0] })
	if ($networks -notcontains 'default') {
		Invoke-Gcloud @('compute', 'networks', 'create', 'default', '--subnet-mode=auto', "--description=$BuildNetworkMarker")
	}
	Invoke-Gcloud @('compute', 'firewall-rules', 'create', (Get-SshRuleName), '--network=default', '--direction=INGRESS',
		'--allow=tcp:22', "--source-ranges=$(Get-PublicIp)/32", '--description=UBACloud helper image bake (temporary)')
}

# Per install, like the builder VM: one project can hold several installs, and their bakes must not collide.
function Get-SshRuleName { return "ubacloud-$Install-packer-ssh" }

# Undoes Open-BuildNetwork; also run on start, after an interrupted bake.
function Close-BuildNetwork {
	if (Get-GcloudLines @('compute', 'firewall-rules', 'list', "--filter=name=$(Get-SshRuleName)", '--format=value(name)')) {
		Invoke-Gcloud @('compute', 'firewall-rules', 'delete', (Get-SshRuleName))
	}
	foreach ($line in Get-GcloudLines @('compute', 'networks', 'list', '--format=value(name,description)')) {
		$name, $description = -split $line
		if ($description -eq $BuildNetworkMarker) { Invoke-Gcloud @('compute', 'networks', 'delete', $name) }
	}
}

# An interrupted bake leaves this install's builder VM (ubacloud-<install>-bake-<time>, see builder_name in
# Invoke-Bake), its disk of the same name, the SSH rule and maybe the temporary network. Only this install's:
# another install in the project may be baking right now. The filter only narrows the list; the prefix is checked
# here, because cmd.exe (gcloud.cmd) strips a "^" anchor from the argument.
function Remove-Leftovers {
	$prefix = "ubacloud-$Install-bake-"
	foreach ($kind in 'instances', 'disks') {
		foreach ($line in Get-GcloudLines @('compute', $kind, 'list', "--filter=name~$prefix", '--format=value(name,zone.basename())')) {
			$name, $zone = -split $line
			if ($name.StartsWith($prefix)) { Invoke-Gcloud @('compute', $kind, 'delete', $name, "--zone=$zone") }
		}
	}
	Close-BuildNetwork
}

# The zone (the first of the region that offers the helper type) and a quota hint. Only the region's own zones
# are searched: a lookup across every zone worldwide takes tens of seconds.
function Test-Capacity($Saved) {
	$details = Invoke-Gcloud @('compute', 'regions', 'describe', $Region, '--format=json(quotas,zones)') -Capture | ConvertFrom-Json
	$script:Zone = Select-Zone $Saved @($details.zones | ForEach-Object { ($_ -split '/')[-1] })
	Show-QuotaHint $details.quotas
	return "zone $Zone"
}

# A saved zone stays: another zone would replace the helper groups.
function Select-Zone($Saved, [string[]]$RegionZones) {
	if ($Saved.zone -and $Saved.region -eq $Region) { return $Saved.zone }
	$zones = @(Get-GcloudLines @('compute', 'machine-types', 'list', "--zones=$($RegionZones -join ',')", "--filter=name=$HelperType", '--format=value(zone)') |
		ForEach-Object { ($_ -split '/')[-1] } | Sort-Object)
	if ($zones.Count -eq 0) { throw "No zone in $Region offers $HelperType; pass another -Region." }
	return $zones[0]
}

# A warning, never a stop: new projects often allow 24 vCPUs per region, less than one helper.
# Spot helpers count against PREEMPTIBLE_CPUS when that quota is set, otherwise against C2D_CPUS.
function Show-QuotaHint($Quotas) {
	$cores = [int]($HelperType -replace '^.*-(\d+)$', '$1')
	$need = $cores * [int]$MaxHelpers
	foreach ($quota in $Quotas | Where-Object { $_.metric -eq 'C2D_CPUS' -or ($_.metric -eq 'PREEMPTIBLE_CPUS' -and $_.limit -gt 0) }) {
		# Whole vCPUs: Windows PowerShell 5.1 reads the JSON numbers as decimals ("24.0").
		$free = [int]($quota.limit - $quota.usage)
		if ($free -lt $need) {
			Add-StepWarning "quota $($quota.metric) in $Region leaves $free vCPUs; $MaxHelpers helpers of $cores need $need. Builds still work with fewer helpers."
			Add-StepWarning "To raise it: https://console.cloud.google.com/iam-admin/quotas?project=$Project"
		}
	}
}

# A READY helper image of this install with the given content, or nothing.
function Find-HelperImage([string]$Hash) {
	$filter = "--filter=labels.ubacloud-install=$Install AND labels.ubacloud-content=$Hash"
	foreach ($line in Get-GcloudLines @('compute', 'images', 'list', '--no-standard-images', $filter, '--format=value(name,status)')) {
		$name, $status = -split $line
		if ($status -eq 'READY') { return $name }
	}
	return $null
}

# The bake's Packer variables; the image carries the install and the content as labels.
function Invoke-GcpBake([string]$Hash) {
	return Invoke-Bake 'googlecompute.helper' @"
project      = "$Project"
zone         = "$Zone"
agent_dir    = "$((Join-Path $WorkDir 'agent').Replace('\', '/'))"
image_labels = { "ubacloud-install" = "$Install", "ubacloud-content" = "$Hash" }
builder_name = "ubacloud-$Install-bake"
require_uba_crypto = $((-not $AllowUnencryptedShaders).ToString().ToLowerInvariant())
"@
}

function Get-BrokerRepository {
	return "$Region-docker.pkg.dev/$Project/ubacloud-$Install/broker"
}

# The broker container, built and pushed by the engine's .NET SDK (no Docker). The push signs in with a
# short-lived access token in the environment of this one publish, so no docker credential helper is needed;
# no build server outlives the publish with the token in its environment.
function Publish-Broker([string]$Hash) {
	$registry, $repository = (Get-BrokerRepository) -split '/', 2
	$tags = Get-GcloudLines @('artifacts', 'docker', 'images', 'list', (Get-BrokerRepository), '--include-tags', '--format=value(tags)')
	if ((($tags -join ',') -split ',') -contains $Hash) { return 'already in the registry' }
	$token = Invoke-Gcloud @('auth', 'print-access-token') -Capture
	$env:DOTNET_CONTAINER_PUSH_REGISTRY_UNAME = 'oauth2accesstoken'
	$env:DOTNET_CONTAINER_PUSH_REGISTRY_PWORD = $token
	$script:PublishStart = Get-Date
	try {
		Invoke-Tool (Get-EngineDotnet) @('publish', $Csproj, '-t:PublishContainer', '-p:PublishProfile=BrokerContainer',
			"-p:ContainerRegistry=$registry", "-p:ContainerRepository=$repository", "-p:ContainerImageTag=$Hash", '--disable-build-servers') `
			-Progress { Update-Step "building and pushing ($(Format-Elapsed $script:PublishStart) elapsed)" }
	} finally {
		Remove-Item -Path Env:DOTNET_CONTAINER_PUSH_REGISTRY_UNAME, Env:DOTNET_CONTAINER_PUSH_REGISTRY_PWORD
	}
	return Format-Elapsed $PublishStart
}

# The READY image Find-ReadyImage found, or a new bake. The SSH rule and a temporary network are deleted whatever
# happens.
function Build-HelperImage {
	if ($ReadyImage) {
		$script:Image = "projects/$Project/global/images/$ReadyImage"
		return "reused $ReadyImage"
	}
	$imageHash = Get-ImageHash
	try {
		Update-Step 'opening SSH for the builder VM ...'
		Open-BuildNetwork
		$elapsed = Invoke-GcpBake $imageHash
	} finally {
		# A failing cleanup must not hide the bake's own error; whatever it leaves goes on the next start.
		try { Close-BuildNetwork } catch {
			Close-StepLine
			Write-Host "Could not delete the temporary SSH rule or network ($($_.Exception.Message)); the next setup or destroy removes them." -ForegroundColor Yellow
		}
	}
	$name = Find-HelperImage $imageHash
	if (-not $name) { throw "Packer finished, but no READY image has the label ubacloud-content=$imageHash." }
	$script:Image = "projects/$Project/global/images/$name"
	return "$name, $elapsed"
}

function Show-Intro {
	Write-Host 'UBACloud setup on Google Cloud' -ForegroundColor Cyan
	Write-Host '  Sets up a small broker service and helper VMs that only run while you build.'
	Write-Host '  Takes about 15 minutes.'
	Write-Host '  You need a Google Cloud project with billing enabled.'
	Write-Host ''
}

# What the apply will create: the values Write-Tfvars writes once the creator confirms.
function Get-Summary {
	return @(
		''
		"Ready to create UBACloud install '$Install' (resources named ubacloud-$Install-...):"
		"  Google Cloud project:  $Project"
		"  Region/zone:           $Region / $Zone"
		"  Helpers:               up to $MaxHelpers x $HelperType, spot first, shut down after $IdleMinutes min idle"
		'  Creates:               the broker on Cloud Run, a registry, secrets, a sweep job, the helper network and groups, the helper image'
		(Get-ImageLine $Image)
		'  Billing:               your Google Cloud project; helpers run only while you build'
		'  Change with:           -Install, -MaxHelpers, -IdleMinutes (for example UBACloud.bat setup gcp -MaxHelpers 8)'
	)
}

function Invoke-Setup {
	$script:Install = Get-FirstValue $Install, 'dev'
	Test-InstallName $Install
	Assert-InstallCloud $EngineDir $Install $CloudName
	$script:WorkDir = Get-InstallDir $EngineDir $Install

	# Everything but the project has a default the summary shows; a re-run keeps the saved values. All of it is
	# checked before anything is written or run.
	$saved = Read-InstallFile
	$script:Region = Get-FirstValue $Region, $saved.region, $DefaultRegion
	$script:MaxHelpers = Get-FirstValue $MaxHelpers, (Read-TfvarsValue 'max_helpers'), $DefaultMaxHelpers
	$script:IdleMinutes = Get-FirstValue $IdleMinutes, (Read-TfvarsValue 'warm_minutes'), $DefaultIdleMinutes
	$script:HelperType = Get-FirstValue (Read-TfvarsValue 'machine_type'), $MachineType
	$script:Image = Read-TfvarsValue 'image'
	$script:BrokerImage = Read-TfvarsValue 'broker_image'
	if (-not $Project -and $Yes) { $script:Project = Read-Value -Name 'Project' -Value $saved.project -Yes }
	$script:AllowUnencryptedShaders = [bool]$AllowUnencryptedShaders
	if (-not $ShaderChoiceGiven) { $script:AllowUnencryptedShaders = $saved.allowUnencryptedShaders -eq $true }
	Assert-Settings

	Lock-Install $WorkDir
	$script:Locked = $true
	Start-Log $WorkDir 'setup'

	# Until Continue nothing is created: a new install's folder goes again when the creator declines or presses
	# Ctrl+C before it, so token, status and destroy do not find a half install later. A failed check keeps the
	# folder, because the error points at its log.
	$newInstall = -not $saved -and -not (Test-Path (Join-Path $WorkDir 'terraform.tfstate'))
	$stage = 'checking'
	try {
		Show-Intro
		Confirm-ToolDownload $SetupTools $EngineDir -Yes:$Yes
		Start-Steps 14
		Invoke-Step 'Getting Terraform, Packer and the Google Cloud CLI' { $script:Tools = Get-Tools $SetupTools $EngineDir; $ToolNote }
		Invoke-Step 'Signing in to Google Cloud' { $script:Account = Connect-Gcloud; $Account }
		if ($Project) {
			Invoke-Step "Checking project $Project" { Test-Project $Project }
		} else {
			Invoke-Step 'Finding your Google Cloud projects' {
				$script:ProjectList = @(Get-GcloudLines @('projects', 'list', '--format=value(projectId,name)'))
				"$($ProjectList.Count) found"
			}
			$script:Project = Read-Project $ProjectList $saved.project
		}
		if ($saved) { Assert-InstallPlace $Install "$($saved.project)/$($saved.region)" "$Project/$Region" }
		Invoke-Step 'Enabling the base APIs' { Enable-BaseApis }
		Invoke-Step 'Checking permissions' { Test-Permissions }
		# A first run has nothing to clean up.
		Invoke-Step 'Removing leftovers of an interrupted run' { if ($saved) { Remove-Leftovers } else { 'first setup' } }
		Invoke-Step "Checking capacity in $Region" { Test-Capacity $saved }
		# Only the generated main.tf: the install's own files change once the creator confirms.
		Invoke-Step 'Preparing Terraform' {
			Write-MainTf
			Invoke-Terraform @('init', '-input=false', '-no-color')
			Find-ReadyImage
		}

		$stage = 'asking'
		Confirm-Step -Yes:$Yes -Summary (Get-Summary) -Warning (Get-ShaderWarning)
		$stage = 'confirmed'
		# Saved only now, so a declined change (helper count, idle minutes) leaves the install as it was.
		Save-InstallFile
		Write-Tfvars
	} catch {
		if ($stage -eq 'checking') { $newInstall = $false }
		throw
	} finally {
		if ($newInstall -and $stage -ne 'confirmed') { Remove-NewInstall }
	}

	# The helper image first: the helper groups need it. The first apply keeps the broker image a re-run already
	# runs (a new install has none, so the module leaves the broker out); a new broker image can only be pushed
	# once that apply has created the registry, and the second apply starts it. Same content, one apply.
	Invoke-Step 'Building the helper image' { Build-HelperImage }
	Invoke-Step 'Creating the cloud resources' { Write-Tfvars; Invoke-Apply }
	$newBrokerImage = "$(Get-BrokerRepository):$Hash"
	if ($BrokerImage -eq $newBrokerImage) {
		Invoke-Step 'Publishing the broker service' { 'unchanged' }
		Invoke-Step 'Starting the broker' { 'unchanged' }
	} else {
		Invoke-Step 'Publishing the broker service' { Publish-Broker $Hash }
		Invoke-Step 'Starting the broker' {
			$script:BrokerImage = $newBrokerImage
			Write-Tfvars
			Invoke-Apply
		}
	}

	# A Google address seen means forwarded_for_from_end is off.
	Invoke-Step 'Checking the broker' { Test-Broker 'If the broker sees a Google address, see "Client IP check" under Troubleshooting in README.md.' }
	Complete-Setup (ConvertTo-UserName $Account)
}

# --- Destroy ------------------------------------------------------------------------------------------------------

# The firewall rule names Terraform owns.
function Get-TerraformFirewallNames {
	$state = Invoke-Terraform @('show', '-json') -Capture | ConvertFrom-Json
	return @($state.values.root_module.child_modules | ForEach-Object { $_.resources } |
		Where-Object { $_.type -eq 'google_compute_firewall' } | ForEach-Object { $_.values.name })
}

# The broker opens helper ports per client with its own rules on the install network. Terraform does not know
# them, and they would block deleting the network, so they go first.
function Remove-ClientRules {
	$owned = Get-TerraformFirewallNames
	$count = 0
	foreach ($line in Get-GcloudLines @('compute', 'firewall-rules', 'list', '--format=value(name,network.basename())')) {
		$name, $network = -split $line
		if ($network -eq "ubacloud-$Install" -and $owned -notcontains $name) {
			Invoke-Gcloud @('compute', 'firewall-rules', 'delete', $name)
			$count++
		}
	}
	return "$count"
}

# Images are not in Terraform; setup labels each with the install.
function Remove-HelperImages {
	$images = @(Get-GcloudLines @('compute', 'images', 'list', '--no-standard-images',
		"--filter=family=ubacloud-helper AND labels.ubacloud-install=$Install", '--format=value(name)'))
	if ($images.Count -gt 0) { Invoke-Gcloud (@('compute', 'images', 'delete') + $images) }
	return "$($images.Count)"
}

# Checks that nothing of the install is left, then the state; the project's APIs stay enabled, they cost nothing.
function Test-Leftovers {
	# A helper carries ubacloud-install, a builder ubacloud-bake (never both): the second field is the one it has.
	$instances = @(Get-GcloudLines @('compute', 'instances', 'list', '--format=value(name,labels.ubacloud-install,labels.ubacloud-bake)') |
		Where-Object { (-split $_)[1] -eq $Install })
	# By network, not by name: the rules of an install "dev-2" also start with "ubacloud-dev-".
	$rules = @(Get-GcloudLines @('compute', 'firewall-rules', 'list', '--format=value(name,network.basename())') | ForEach-Object {
		$name, $network = -split $_
		if ($network -eq "ubacloud-$Install" -or $name -eq (Get-SshRuleName)) { $name }
	})
	foreach ($left in $instances + $rules) { Add-StepWarning "Left over: $left" }
	$state = Invoke-Terraform @('state', 'list') -Capture
	if ($state) { throw "The Terraform state still lists resources:`n$state" }
	if ($instances.Count + $rules.Count -eq 0) { return 'none' }
}

function Invoke-Destroy {
	Open-Install 'destroy'
	Lock-Install $WorkDir
	$script:Locked = $true
	Confirm-Step -Yes:$Yes -DefaultNo -Summary @(
		"Destroys UBACloud install '$Install' in project ${Project}: the broker with its secrets and every developer token,"
		'both helper groups and their helpers, the network and the helper images. Nothing of it can be restored.'
	)
	Start-Steps 8
	Get-InstallTools
	Invoke-Step 'Removing leftovers of an interrupted run' { Remove-Leftovers }
	# A setup interrupted before its first apply may have left no initialized work folder; terraform.tfvars
	# exists whenever Terraform may have created anything.
	Invoke-Step 'Preparing Terraform' {
		Write-MainTf
		Invoke-Terraform @('init', '-input=false', '-no-color')
		$script:BrokerUrl = $null
		try { $script:BrokerUrl = Get-BrokerUrl } catch { 'no broker in the state' }
	}
	Invoke-Step "Deleting the broker's client firewall rules" { Remove-ClientRules }
	Invoke-Step 'Destroying the cloud resources' { Invoke-Apply -Destroy }
	Invoke-Step 'Deleting the helper images' { Remove-HelperImages }
	Invoke-Step 'Checking for leftovers' { Test-Leftovers }
	Invoke-Step 'Removing your developer config' {
		if (-not $BrokerUrl) { return 'no broker' }
		foreach ($path in (Get-TreeConfigPath $EngineDir), (Get-UserConfigPath)) { Remove-BuildConfiguration -Path $path -BrokerUrl $BrokerUrl }
	}
	Write-Host ''
	Write-Host "UBACloud install '$Install' is removed. terraform.tfvars and install.json stay in $WorkDir for a later setup."
}

# --- Main -----------------------------------------------------------------------------------------------------------

Invoke-CloudCommand
exit $ExitCode
