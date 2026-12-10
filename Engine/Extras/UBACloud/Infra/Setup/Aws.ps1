<#
Aws.ps1: the complete UBACloud recipe for AWS, top to bottom. UBACloud.ps1 runs it; it also runs alone:

  Aws.ps1 setup [-Profile p] [-Region r] [-MaxHelpers n] [-IdleMinutes n] [-Install i] [-AllowUnencryptedShaders[:$false]] [-Yes] [-Verbose]
  Aws.ps1 token add <user> [-MaxHelpers n] [-TtlHours h]   prints the user's BuildConfiguration.xml
  Aws.ps1 token revoke <user>
  Aws.ps1 status                                            helpers, states, broker URL
  Aws.ps1 destroy [-Yes]

UBACloud.ps1 also passes -EngineDir and -Install; alone, the script finds the engine and uses the install "dev".
An install belongs to one cloud: the commands refuse another cloud's.
setup asks one question, the AWS CLI profile (picked from a list; a profile is a sign-in such as one made with
"aws configure sso"); install, region, max helpers and idle minutes have defaults the summary shows. Every command takes -Profile
and remembers it. -AllowUnencryptedShaders lets helpers take editor shader compiles, which come without encryption;
a re-run keeps the choice until -AllowUnencryptedShaders:$false. -Yes asks nothing. The screen shows one line per
step; every command and everything the tools print go to the run log logs/<command>-<time>.log (-Verbose shows
them too). No secret is ever printed, logged or put on a command line: the admin token goes from the AWS CLI into a
request header.

Working files live in Engine/Saved/UBACloud/<install>/: install.json (the cloud, profile, region, zone, account, so token,
status and destroy ask nothing), main.tf (generated; it only calls the plain module Infra/Terraform/modules/aws),
terraform.tfvars (every value setup decides; a creator may add settings such as instance_types, and a plain
"terraform apply" there works), the Terraform state (it holds no secret), the agent publish, the broker package
(broker/, which every Terraform run zips), packer.log and logs.
#>
[CmdletBinding()]
param(
	[Parameter(Position = 0)][string]$Command,
	[Parameter(Position = 1)][string]$Action,
	[Parameter(Position = 2)][string]$User,
	# -Profile on the command line; $PROFILE is PowerShell's own.
	[Alias('Profile')][string]$AwsProfile,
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
$CloudName = 'aws'
$DefaultRegion = 'eu-west-1'
$DefaultMaxHelpers = '4'
# The module's default helper types, 32 vCPUs each; terraform.tfvars may name others. They pick the zone and size the
# quota hint.
$InstanceTypes = @('c6a.8xlarge', 'c7i.8xlarge', 'c7a.8xlarge')
$HelperCores = 32
# AWS's RSA-2048 instance identity certificate of each region, as published on
# https://docs.aws.amazon.com/AWSEC2/latest/UserGuide/regions-certs.html: the broker checks helpers' identity
# documents with it. Public data; a region without a file here is not supported.
$CertDir = Join-Path $ProgramDir 'Infra/Terraform/modules/aws/identity-certs'

# AWS CLI version 2 for Windows, pinned like Terraform and Packer in Common.ps1. AWS publishes the versioned MSI
# without a checksum, so the SHA-256 is of that MSI as downloaded (Authenticode-signed by Amazon Web Services, Inc.).
# Common's Install-Tool unpacks it with an administrative install: no install, no admin rights.
$AwsTool = @{
	Name = 'aws'; Title = 'the AWS CLI'; Short = 'AWS CLI'; Version = '2.39.5'; Exe = 'Amazon/AWSCLIV2/aws.exe'; SizeMb = 48
	MinVersion = '2.9'; Probe = @('--version'); VersionPattern = 'aws-cli/(\d+\.\d+\.\d+)'
	Unpack = 'about 1 minute'
	Url = 'https://awscli.amazonaws.com/AWSCLIV2-2.39.5.msi'
	Sha256 = '2e41a364a41ea6e33b38b34413984d4cc021c27580c6785235ffdb967d661934'
}
$SetupTools = @($TerraformTool, $PackerTool, $AwsTool)
$InstallTools = @($TerraformTool, $AwsTool)
# How long a bake usually takes, for the summary and the bake step.
$BakeMinutes = '15-20'

# Milestones in packer.log, in the order they appear, and the bake phase each one starts.
$BakePhases = [ordered]@{
	'Launching a source AWS instance' = 'starting builder instance'
	'Waiting for SSH' = 'connecting'
	'Connected to SSH' = 'installing packages'
	'Setting up winehq' = 'configuring helper'
	'Creating AMI' = 'creating image (slowest)'
	'Terminating the source AWS instance' = 'cleaning up'
}

# What setup and destroy do in the account, from the module's resources and this script's own commands (bake,
# cleanup); checked up front where AWS allows it, as a hint only.
$RequiredActions = @(
	'ec2:CreateVpc', 'ec2:DeleteVpc', 'ec2:CreateSubnet', 'ec2:CreateInternetGateway', 'ec2:AttachInternetGateway',
	'ec2:CreateRouteTable', 'ec2:CreateRoute', 'ec2:AssociateRouteTable', 'ec2:CreateSecurityGroup', 'ec2:DeleteSecurityGroup',
	'ec2:AuthorizeSecurityGroupIngress', 'ec2:AuthorizeSecurityGroupEgress', 'ec2:RevokeSecurityGroupEgress',
	'ec2:CreateLaunchTemplate', 'ec2:RunInstances', 'ec2:TerminateInstances', 'ec2:CreateTags', 'ec2:CreateKeyPair',
	'ec2:DeleteKeyPair', 'ec2:CreateImage', 'ec2:RegisterImage', 'ec2:DeregisterImage', 'ec2:DeleteSnapshot',
	'ec2:DescribeInstances', 'ec2:DescribeImages',
	'autoscaling:CreateAutoScalingGroup', 'autoscaling:UpdateAutoScalingGroup', 'autoscaling:DeleteAutoScalingGroup',
	'iam:CreateRole', 'iam:PutRolePolicy', 'iam:PassRole', 'iam:DeleteRole', 'iam:CreateServiceLinkedRole',
	'lambda:CreateFunction', 'lambda:UpdateFunctionCode', 'lambda:PutFunctionConcurrency', 'lambda:CreateFunctionUrlConfig',
	'lambda:AddPermission', 'lambda:DeleteFunction',
	'secretsmanager:CreateSecret', 'secretsmanager:GetSecretValue', 'secretsmanager:DeleteSecret',
	's3:CreateBucket', 's3:PutBucketPublicAccessBlock', 's3:PutObject', 's3:DeleteBucket',
	'logs:CreateLogGroup', 'logs:PutRetentionPolicy', 'logs:DeleteLogGroup',
	'events:PutRule', 'events:PutTargets', 'events:CreateConnection', 'events:CreateApiDestination', 'events:DeleteRule'
)

# The admin token, read from Secrets Manager whenever a broker admin call needs it. Common's helpers put it only
# into the request header: it is never printed, stored in a file or passed to another process.
$AdminToken = { Invoke-Aws @('secretsmanager', 'get-secret-value', '--secret-id', "ubacloud-$Install-admin", '--query', 'SecretString', '--output', 'text') -Capture }

# --- Tools ------------------------------------------------------------------------------------------------

# The AWS CLI with the install's profile and region; no pager (its output goes to the log, where nobody would page).
function Invoke-Aws([string[]]$Arguments, [switch]$Capture) {
	if ($AwsProfile) { $Arguments += '--profile', $AwsProfile }
	if ($Region) { $Arguments += '--region', $Region }
	$Arguments += '--no-cli-pager'
	return Invoke-Tool $Tools.aws $Arguments -Capture:$Capture
}

# Lists come back as JSON and are filtered here rather than with --query: no quoting of JMESPath on the command line.
function Get-AwsJson([string[]]$Arguments) {
	return Invoke-Aws ($Arguments + @('--output', 'json')) -Capture | ConvertFrom-Json
}

# The values of an install, checked before any tool sees them: from the command line, install.json or tfvars.
function Assert-Settings {
	if ($AwsProfile) { Assert-Format 'Profile' $AwsProfile '^[A-Za-z0-9][A-Za-z0-9._@+-]{0,63}$' 'an AWS CLI profile name: letters, digits, ".", "_", "@", "+" or "-"' }
	if ($Region) {
		Assert-Format 'Region' $Region '^[a-z]{2}-[a-z]+-\d$' 'an AWS region such as eu-west-1'
		if (-not (Test-Path (Join-Path $CertDir "$Region.pem"))) {
			$regions = @(Get-ChildItem -Path $CertDir -Filter '*.pem' | ForEach-Object { $_.BaseName } | Sort-Object)
			throw "Region '$Region' is not one UBACloud supports: $($regions -join ', ')."
		}
	}
	if ($Zone) { Assert-Format 'Zone' $Zone '^[a-z]{2}-[a-z]+-\d[a-z]$' 'an AWS availability zone such as eu-west-1a' }
	if ($MaxHelpers) { Assert-Number 'MaxHelpers' $MaxHelpers 1000 }
	if ($IdleMinutes) { Assert-Number 'IdleMinutes' $IdleMinutes 1440 }
	foreach ($type in $HelperTypes) { Assert-Format 'Instance type' $type '^[a-z0-9-]+\.[a-z0-9]+$' 'an EC2 instance type such as c6a.8xlarge' }
}

# --- Work folder --------------------------------------------------------------------------------------------

function Save-InstallFile {
	Write-TextFile (Join-Path $WorkDir 'install.json') ([ordered]@{
		cloud = $CloudName; profile = $AwsProfile; region = $Region; availabilityZone = $Zone; account = $Account
		allowUnencryptedShaders = [bool]$AllowUnencryptedShaders
	} | ConvertTo-Json)
}

# main.tf calls the module by a relative path, so Terraform uses it in place: a module given by an absolute
# path is copied into Terraform's cache once and would go stale when the engine tree updates. The optional
# settings repeat the module's defaults, because a null would not fall back to them.
function Write-MainTf {
	Write-TextFile (Join-Path $WorkDir 'main.tf') @'
# Generated by Aws.ps1 on every setup; the values are in terraform.tfvars, where you may also set the optional
# ones (instance_types, studio_cidrs, cas_partition).
terraform {
  required_providers {
    aws = {
      source  = "hashicorp/aws"
      version = ">= 6.0, < 7.0"
    }
  }
}

variable "profile" { type = string }
variable "region" { type = string }
variable "availability_zone" { type = string }
variable "install" { type = string }
variable "max_helpers" { type = number }
variable "warm_minutes" { type = number }
variable "ami" { type = string }

variable "instance_types" {
  type    = list(string)
  default = ["c6a.8xlarge", "c7i.8xlarge", "c7a.8xlarge"]
}

variable "studio_cidrs" {
  type    = list(string)
  default = []
}

variable "cas_partition" {
  type    = string
  default = "Shared"
}

provider "aws" {
  region  = var.region
  profile = var.profile == "" ? null : var.profile
}

module "ubacloud" {
  source = "../../../Extras/UBACloud/Infra/Terraform/modules/aws"

  install           = var.install
  availability_zone = var.availability_zone
  ami               = var.ami
  instance_types    = var.instance_types
  max_helpers       = var.max_helpers
  warm_minutes      = var.warm_minutes
  studio_cidrs      = var.studio_cidrs
  cas_partition     = var.cas_partition
  # The broker package setup writes next to this file; every Terraform run zips it.
  broker_dir = "${path.module}/broker"
  # The region's instance identity certificate, shipped with the module.
  identity_cert_pem = file("${path.module}/../../../Extras/UBACloud/Infra/Terraform/modules/aws/identity-certs/${var.region}.pem")
}

output "subnet_id" {
  value = module.ubacloud.subnet_id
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
		profile = """$AwsProfile"""; region = """$Region"""; availability_zone = """$Zone"""; install = """$Install"""
		max_helpers = $MaxHelpers; warm_minutes = $IdleMinutes; ami = """$Ami"""
	})
}

# The helper types from a one-line instance_types in terraform.tfvars, else the module's default.
function Get-HelperTypes {
	$path = Get-TfvarsPath
	if (Test-Path $path) {
		$line = Select-String -Path $path -Pattern '^\s*instance_types\s*=\s*\[(.*)\]' | Select-Object -First 1
		if ($line) {
			$types = @([regex]::Matches($line.Matches[0].Groups[1].Value, '"([^"]+)"') | ForEach-Object { $_.Groups[1].Value })
			if ($types.Count) { return $types }
		}
	}
	return $InstanceTypes
}

# token, status and destroy work on an existing install and take everything from its work folder; -Profile replaces
# the saved profile once it signs in to the install's account.
function Open-Install([string]$Command) {
	$script:Install = Select-Install -EngineDir $EngineDir -Install $Install -Cloud $CloudName -Yes:$Yes
	$script:WorkDir = Get-InstallDir $EngineDir $Install
	$script:Saved = Read-InstallFile
	if (-not $Saved) { throw "Install '$Install' has no install.json in $WorkDir; run setup first." }
	$script:AwsProfile = Get-FirstValue $AwsProfile, $Saved.profile
	$script:Region = $Saved.region
	$script:Zone = $Saved.availabilityZone
	$script:AllowUnencryptedShaders = $Saved.allowUnencryptedShaders -eq $true
	Assert-Settings
	Start-Log $WorkDir $Command
}

# The first steps of token, status and destroy: every one needs a working sign-in to the install's account.
$InstallSteps = 2
function Get-InstallTools {
	Confirm-ToolDownload $InstallTools $EngineDir -Yes:$Yes
	Invoke-Step 'Getting Terraform and the AWS CLI' { $script:Tools = Get-Tools $InstallTools $EngineDir; $ToolNote }
	Invoke-Step 'Signing in to AWS' { Connect-Aws $Saved }
	if ($AwsProfile -ne $Saved.profile) {
		$Saved.profile = $AwsProfile
		Write-TextFile (Join-Path $WorkDir 'install.json') ($Saved | ConvertTo-Json)
		if (Test-Path (Get-TfvarsPath)) { Write-TfvarsValues ([ordered]@{ profile = """$AwsProfile""" }) }
	}
}

# The token user of the signed-in identity, so token add for the creator offers their own config.
function Get-AccountUser {
	return ConvertTo-UserName (Get-ArnName)
}

# The last part of the signed-in ARN: the user name, or the session name of a role (the person's e-mail for SSO).
function Get-ArnName {
	return ($Arn -split '/')[-1]
}

# --- Setup steps ----------------------------------------------------------------------------------------------

function Get-AwsProfiles {
	return @((Invoke-Tool $Tools.aws @('configure', 'list-profiles', '--no-cli-pager') -Capture) -split "`n" | ForEach-Object { $_.Trim() } | Where-Object { $_ })
}

# Step 2 of setup: the given profile if the AWS CLI knows it; else, with -Yes, the saved or only one; else the
# creator's pick. Without any profile there is nothing to sign in with yet.
function Select-AwsProfile($Saved) {
	if ($AwsProfile) {
		Invoke-Step "Checking profile $AwsProfile" { Assert-AwsProfile @(Get-AwsProfiles) $AwsProfile }
		return
	}
	Invoke-Step 'Finding your AWS profiles' {
		$script:ProfileList = @(Get-AwsProfiles)
		if ($ProfileList.Count -eq 0) {
			throw "UBACloud found no AWS CLI profile. Create one with: $($ToolCommands.aws) configure sso (it asks for your organization's AWS access portal URL and opens a browser), then run the setup again."
		}
		"$($ProfileList.Count) found"
	}
	if ($Yes) {
		if ($Saved.profile -and $ProfileList -contains $Saved.profile) { $script:AwsProfile = $Saved.profile }
		elseif ($ProfileList.Count -eq 1) { $script:AwsProfile = $ProfileList[0] }
		else { throw "Several AWS profiles; pass -Profile <name> (profiles: $($ProfileList -join ', '))." }
		return
	}
	$script:AwsProfile = Read-AwsProfile $ProfileList $Saved.profile
}

function Assert-AwsProfile([string[]]$Names, [string]$Name) {
	if ($Names.Count -eq 0) { throw "UBACloud found no AWS CLI profile. Create one with: $($ToolCommands.aws) configure sso, then run the setup again." }
	if ($Names -notcontains $Name) { throw "Profile '$Name' is not set up in the AWS CLI; profiles: $($Names -join ', ')." }
}

# The one question of setup: lists the profiles, proposes the saved or only one and takes a number or a name.
function Read-AwsProfile([string[]]$Names, [string]$Saved) {
	Write-Host ''
	Write-Host 'Which AWS profile should UBACloud use?'
	Write-Host 'A profile is a sign-in of the AWS CLI; its account holds the install.'
	for ($i = 0; $i -lt $Names.Count; $i++) { Write-Host ('  [{0}] {1}' -f ($i + 1), $Names[$i]) }
	$default = ''
	if ($Saved -and $Names -contains $Saved) { $default = [Array]::IndexOf($Names, $Saved) + 1 }
	elseif ($Names.Count -eq 1) { $default = '1' }
	$prompt = 'Profile (number or name)'
	if ($default) { $prompt += " [$default]" }
	$answer = "$(Read-Host $prompt)".Trim()
	if (-not $answer) { $answer = "$default" }
	if (-not $answer) { throw 'No profile chosen; pick one or pass -Profile <name>.' }
	if ($answer -match '^\d+$' -and [int]$answer -ge 1 -and [int]$answer -le $Names.Count) { return $Names[[int]$answer - 1] }
	Assert-Format 'Profile' $answer '^[A-Za-z0-9][A-Za-z0-9._@+-]{0,63}$' 'an AWS CLI profile name'
	Assert-AwsProfile $Names $answer
	return $answer
}

# Any credentials the profile yields will do (SSO, a credential process, keys); only an expired SSO sign-in can be
# renewed here, in the browser. With -Yes nobody is there to sign in, so setup stops and says how. The root user and
# a profile of another account than the install's are refused.
function Connect-Aws($Saved) {
	$identity = Get-CallerIdentity
	if (-not $identity) {
		if (-not (Test-SsoProfile)) { throw "Your AWS sign-in for profile $AwsProfile has expired or is missing; sign in again the way your organization provides, then run the setup again." }
		Assert-CanSignIn
		Update-Step 'your sign-in has expired: a browser window opens, sign in there ...'
		Invoke-Aws @('sso', 'login')
		$identity = Get-CallerIdentity
		if (-not $identity) { throw (Get-LoginMessage) }
	}
	if ($identity.Arn -match ':root$') {
		throw "Profile $AwsProfile signs in as the account's root user, which UBACloud does not use. Pick a profile of an IAM Identity Center or IAM user."
	}
	if ($Saved.account -and $Saved.account -ne $identity.Account) {
		throw "Install '$Install' lives in AWS account $($Saved.account), but profile $AwsProfile signs in to $($identity.Account). Pass -Profile with a profile of that account."
	}
	$script:Account = $identity.Account
	$script:Arn = $identity.Arn
	return "$(Get-ArnName) in account $Account"
}

# Who the profile signs in as, or nothing when AWS refuses its credentials (AWS's answer is in the run log).
function Get-CallerIdentity {
	try { return Get-AwsJson @('sts', 'get-caller-identity') } catch { return $null }
}

function Test-SsoProfile {
	foreach ($key in 'sso_session', 'sso_start_url') {
		try { if (Invoke-Aws @('configure', 'get', $key) -Capture) { return $true } } catch { }
	}
	return $false
}

function Get-LoginMessage {
	return "Your AWS sign-in for profile $AwsProfile has expired. Run: $($ToolCommands.aws) sso login --profile $AwsProfile, then run the setup again."
}

# A hint, never a stop: the policy simulator sees the identity's own policies, but an SSO role may not be allowed to
# ask, and conditions it cannot evaluate look like gaps.
function Test-Permissions {
	try {
		$source = $Arn
		# The simulator takes the role, not the session: arn:aws:sts::<account>:assumed-role/<role>/<session>.
		if ($Arn -match '^arn:aws:sts::\d+:assumed-role/([^/]+)/') { $source = (Get-AwsJson @('iam', 'get-role', '--role-name', $Matches[1])).Role.Arn }
		$results = @((Get-AwsJson (@('iam', 'simulate-principal-policy', '--policy-source-arn', $source, '--action-names') + $RequiredActions)).EvaluationResults)
	} catch {
		Add-StepWarning 'Could not check your permissions (your role may not be allowed to); setup goes on.'
		Add-StepWarning 'AdministratorAccess in the account covers everything UBACloud creates.'
		return 'skipped'
	}
	$denied = @($results | Where-Object { $_.EvalDecision -ne 'allowed' } | ForEach-Object { $_.EvalActionName })
	if ($denied.Count) {
		Add-StepWarning "$(Get-ArnName) may lack $($denied.Count) of the permissions UBACloud uses: $($denied -join ', ')."
		Add-StepWarning 'AdministratorAccess in the account covers them; if the apply fails, ask your AWS administrator for it.'
	}
	return "$($RequiredActions.Count - $denied.Count) of $($RequiredActions.Count)"
}

# An interrupted bake leaves this install's builder instance, Packer's temporary security group and key pair. Packer
# tags them with the builder tags (ubacloud-bake=<install>, see Invoke-AwsBake); only this install's go, because
# another install in the account may be baking right now.
function Remove-Leftovers {
	$filter = "Name=tag:ubacloud-bake,Values=$Install"
	$instances = @((Get-AwsJson @('ec2', 'describe-instances', '--filters', $filter, 'Name=instance-state-name,Values=pending,running,stopping,stopped')).Reservations |
		ForEach-Object { $_.Instances } | ForEach-Object { $_.InstanceId })
	if ($instances.Count) {
		Invoke-Aws (@('ec2', 'terminate-instances', '--instance-ids') + $instances)
		# The security group can go only once its instance is gone.
		Invoke-Aws (@('ec2', 'wait', 'instance-terminated', '--instance-ids') + $instances)
	}
	foreach ($group in (Get-AwsJson @('ec2', 'describe-security-groups', '--filters', $filter)).SecurityGroups) {
		Invoke-Aws @('ec2', 'delete-security-group', '--group-id', $group.GroupId)
	}
	foreach ($pair in (Get-AwsJson @('ec2', 'describe-key-pairs', '--filters', $filter)).KeyPairs) {
		Invoke-Aws @('ec2', 'delete-key-pair', '--key-name', $pair.KeyName)
	}
}

# The zone and quota hints.
function Test-Capacity($Saved) {
	$script:Zone = Select-Zone $Saved
	Show-QuotaHints
	return "zone $Zone"
}

# A saved zone stays: another zone would replace the helper subnet. Otherwise the zone that offers the most helper
# types, which gives spot the most capacity pools.
function Select-Zone($Saved) {
	if ($Saved.availabilityZone -and $Saved.region -eq $Region) { return $Saved.availabilityZone }
	$offers = (Get-AwsJson @('ec2', 'describe-instance-type-offerings', '--location-type', 'availability-zone', '--filters', "Name=instance-type,Values=$($HelperTypes -join ',')")).InstanceTypeOfferings
	$best = @($offers | Group-Object Location | Sort-Object @{ Expression = 'Count'; Descending = $true }, Name)
	if ($best.Count -eq 0) { throw "No zone in $Region offers $($HelperTypes -join ', '); pass another -Region." }
	return $best[0].Name
}

# Warnings, never a stop or a request: new accounts often allow fewer vCPUs than one helper, and only 10 concurrent
# Lambda executions, which leaves no room for the broker's reserved one (AWS keeps 10 unreserved).
function Show-QuotaHints {
	$need = $HelperCores * [int]$MaxHelpers
	foreach ($quota in @(@{ Code = 'L-34B43A08'; Name = 'spot vCPU quota' }, @{ Code = 'L-1216C47A'; Name = 'on-demand vCPU quota' })) {
		try { $limit = [int](Get-AwsJson @('service-quotas', 'get-service-quota', '--service-code', 'ec2', '--quota-code', $quota.Code)).Quota.Value } catch { continue }
		if ($limit -lt $need) {
			Add-StepWarning "$($quota.Name) in $Region is $limit; $MaxHelpers helpers of $HelperCores vCPUs need $need. Builds still work with fewer helpers."
			Add-StepWarning "To raise it: https://$Region.console.aws.amazon.com/servicequotas/home/services/ec2/quotas/$($quota.Code)"
		}
	}
	try { $lambda = (Get-AwsJson @('lambda', 'get-account-settings')).AccountLimit } catch { return }
	if ([int]$lambda.UnreservedConcurrentExecutions -lt 11) {
		Add-StepWarning "Lambda allows $([int]$lambda.ConcurrentExecutions) concurrent executions in $Region; the broker reserves 1 and AWS keeps 10 unreserved, so creating the broker fails."
		Add-StepWarning "Ask for 100 or more: https://$Region.console.aws.amazon.com/servicequotas/home/services/lambda/quotas/L-B99A9384"
	}
}

# An available AMI of this install with the given content, or nothing.
function Find-HelperImage([string]$Hash) {
	$images = (Get-AwsJson @('ec2', 'describe-images', '--owners', 'self', '--filters', "Name=tag:ubacloud-install,Values=$Install",
		"Name=tag:ubacloud-content,Values=$Hash", 'Name=state,Values=available')).Images
	return @($images | Sort-Object CreationDate -Descending | ForEach-Object { $_.ImageId })[0]
}

# The bake's Packer variables; the AMI carries the install and the content as tags, the builder the install as
# ubacloud-bake (the install's broker treats every instance tagged ubacloud-install as one of its helpers). The
# builder runs in the install's own helper subnet, so the account needs no default VPC. Packer signs in with the
# profile from its environment, set for this one bake.
function Invoke-AwsBake([string]$Hash) {
	$subnet = Invoke-Terraform @('output', '-raw', 'subnet_id') -Capture
	$saved = $env:AWS_PROFILE
	$env:AWS_PROFILE = $AwsProfile
	try {
		return Invoke-Bake 'amazon-ebs.helper' @"
region       = "$Region"
subnet_id    = "$subnet"
agent_dir    = "$((Join-Path $WorkDir 'agent').Replace('\', '/'))"
image_labels = { "ubacloud-install" = "$Install", "ubacloud-content" = "$Hash" }
builder_name = "ubacloud-$Install-bake"
require_uba_crypto = $((-not $AllowUnencryptedShaders).ToString().ToLowerInvariant())
"@
	} finally { $env:AWS_PROFILE = $saved }
}

# The available AMI Find-ReadyImage found, or a new bake.
function Build-HelperImage {
	if ($ReadyImage) {
		$script:Ami = $ReadyImage
		return "reused $ReadyImage"
	}
	$imageHash = Get-ImageHash
	$elapsed = Invoke-AwsBake $imageHash
	$id = Find-HelperImage $imageHash
	if (-not $id) { throw "Packer finished, but no available AMI has the tag ubacloud-content=$imageHash." }
	$script:Ami = $id
	return "$id, $elapsed"
}

# The broker is the agent's self-contained publish started by a bootstrap script; Terraform zips the folder into the
# Lambda function. Unix line ends, because Lambda runs it with /bin/sh.
function Publish-Broker {
	$out = Join-Path $WorkDir 'broker'
	if (Test-Path $out) { Remove-Item -Recurse -Force $out }
	Copy-Item -Recurse -Path (Join-Path $WorkDir 'agent') -Destination $out
	Write-BrokerBootstrap $out
}

function Write-BrokerBootstrap([string]$Dir) {
	Write-TextFile (Join-Path $Dir 'bootstrap') "#!/bin/sh`nexec /var/task/UBACloud serve`n"
}

function Show-Intro {
	Write-Host 'UBACloud setup on AWS' -ForegroundColor Cyan
	Write-Host '  Sets up a small broker service and helper VMs that only run while you build.'
	Write-Host '  Takes about 25 minutes.'
	Write-Host '  You need an AWS account and an AWS CLI profile with administrator rights in it.'
	Write-Host ''
}

# What the apply will create: the values Write-Tfvars writes once the creator confirms.
function Get-Summary {
	return @(
		''
		"Ready to create UBACloud install '$Install' (resources named ubacloud-$Install-...):"
		"  AWS account:           $Account   (profile $AwsProfile)"
		"  Region/zone:           $Region / $Zone"
		"  Helpers:               up to $MaxHelpers x $HelperCores vCPUs ($($HelperTypes -join ', ')), spot first, shut down after $IdleMinutes min idle"
		'  Creates:               the broker on Lambda, its secrets and package bucket, a sweep rule, the helper network and groups, the helper image'
		(Get-ImageLine $Ami)
		'  Billing:               your AWS account; helpers run only while you build'
		'  Change with:           -Install, -MaxHelpers, -IdleMinutes (for example UBACloud.bat setup aws -MaxHelpers 8)'
	)
}

function Invoke-Setup {
	$script:Install = Get-FirstValue $Install, 'dev'
	Test-InstallName $Install
	Assert-InstallCloud $EngineDir $Install $CloudName
	$script:WorkDir = Get-InstallDir $EngineDir $Install

	# Everything but the profile has a default the summary shows; a re-run keeps the saved values. All of it is
	# checked before anything is written or run.
	$saved = Read-InstallFile
	$script:Region = Get-FirstValue $Region, $saved.region, $DefaultRegion
	$script:MaxHelpers = Get-FirstValue $MaxHelpers, (Read-TfvarsValue 'max_helpers'), $DefaultMaxHelpers
	$script:IdleMinutes = Get-FirstValue $IdleMinutes, (Read-TfvarsValue 'warm_minutes'), $DefaultIdleMinutes
	$script:HelperTypes = Get-HelperTypes
	$script:Ami = Read-TfvarsValue 'ami'
	$script:AllowUnencryptedShaders = [bool]$AllowUnencryptedShaders
	if (-not $ShaderChoiceGiven) { $script:AllowUnencryptedShaders = $saved.allowUnencryptedShaders -eq $true }
	Assert-Settings
	Assert-InstallPlace $Install $saved.region $Region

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
		Start-Steps 13
		Invoke-Step 'Getting Terraform, Packer and the AWS CLI' { $script:Tools = Get-Tools $SetupTools $EngineDir; $ToolNote }
		Select-AwsProfile $saved
		Invoke-Step 'Signing in to AWS' { Connect-Aws $saved }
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
		# Saved only now, so a declined change (profile, helper count) leaves the install as it was.
		Save-InstallFile
		Write-Tfvars
	} catch {
		if ($stage -eq 'checking') { $newInstall = $false }
		throw
	} finally {
		if ($newInstall -and $stage -ne 'confirmed') { Remove-NewInstall }
	}

	# The first apply keeps the AMI a re-run already runs; a new install has none, so the module creates only the
	# network, whose subnet the image is baked in. The second apply starts the helpers on the AMI and the broker
	# from its package.
	Invoke-Step 'Creating the helper network' { Invoke-Apply }
	Invoke-Step 'Building the helper image' { Build-HelperImage }
	Invoke-Step 'Packaging the broker' { Publish-Broker }
	Invoke-Step 'Creating the cloud resources' { Write-Tfvars; Invoke-Apply }
	# Lambda sees the address the request comes from; another one means traffic leaves this machine by two routes.
	Invoke-Step 'Checking the broker' { Test-Broker 'If a VPN or office network uses different public addresses, see "Client IP check" under Troubleshooting in README.md.' }
	Complete-Setup (Get-AccountUser)
}

# --- Destroy ------------------------------------------------------------------------------------------------------

# AMIs are not in Terraform; setup tags each with the install. Their snapshots go with them.
function Remove-HelperImages {
	$images = @((Get-AwsJson @('ec2', 'describe-images', '--owners', 'self', '--filters', "Name=tag:ubacloud-install,Values=$Install")).Images)
	foreach ($image in $images) {
		Invoke-Aws @('ec2', 'deregister-image', '--image-id', $image.ImageId)
		foreach ($snapshot in @($image.BlockDeviceMappings | ForEach-Object { $_.Ebs.SnapshotId } | Where-Object { $_ })) {
			Invoke-Aws @('ec2', 'delete-snapshot', '--snapshot-id', $snapshot)
		}
	}
	return "$($images.Count)"
}

# Checks that no instance of the install (a helper, or a builder) is left, then the state.
function Test-Leftovers {
	$instances = @((Get-AwsJson @('ec2', 'describe-instances', '--filters', 'Name=instance-state-name,Values=pending,running,stopping,stopped')).Reservations |
		ForEach-Object { $_.Instances } |
		Where-Object { @($_.Tags | Where-Object { ('ubacloud-install', 'ubacloud-bake') -contains $_.Key -and $_.Value -eq $Install }).Count } |
		ForEach-Object { $_.InstanceId })
	foreach ($left in $instances) { Add-StepWarning "Left over: $left" }
	$state = Invoke-Terraform @('state', 'list') -Capture
	if ($state) { throw "The Terraform state still lists resources:`n$state" }
	if ($instances.Count -eq 0) { return 'none' }
}

function Invoke-Destroy {
	Open-Install 'destroy'
	Lock-Install $WorkDir
	$script:Locked = $true
	Confirm-Step -Yes:$Yes -DefaultNo -Summary @(
		"Destroys UBACloud install '$Install' in AWS account $($Saved.account): the broker with its secrets and every developer token,"
		'both helper groups and their helpers, the network and the helper images. Nothing of it can be restored.'
	)
	Start-Steps 8
	Get-InstallTools
	Invoke-Step 'Removing leftovers of an interrupted run' { Remove-Leftovers }
	Invoke-Step 'Preparing Terraform' {
		Write-MainTf
		# Terraform zips the broker package on destroy too; any package does for that.
		if (-not (Test-Path (Join-Path $WorkDir 'broker/bootstrap'))) { Write-BrokerBootstrap (Join-Path $WorkDir 'broker') }
		Invoke-Terraform @('init', '-input=false', '-no-color')
		$script:BrokerUrl = $null
		try { $script:BrokerUrl = Get-BrokerUrl } catch { 'no broker in the state' }
	}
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
