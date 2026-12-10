<#
UBACloud: sets up, uses and removes a UBACloud install (cloud helpers for Unreal Build Accelerator).

  UBACloud.bat setup [cloud] [-Install i] [-Yes] [-Verbose] [cloud options: -Project p (gcp) or -Profile p (aws), -Region r, -MaxHelpers n, -IdleMinutes n]
                     [-AllowUnencryptedShaders[:$false]]   lets helpers take the editor's unencrypted shader compiles
  UBACloud.bat token add <user> [-MaxHelpers n] [-TtlHours h]   prints the user's BuildConfiguration.xml
  UBACloud.bat token revoke <user>
  UBACloud.bat status                                            helpers, states, broker URL
  UBACloud.bat destroy [-Yes]
  UBACloud.bat help

Every option, with defaults and allowed values: Docs/Commands.md. How it works: Docs/UBACloud-Architecture.html.

The cloud is the word after setup (gcp or aws; azure: Infra/Setup/Azure.md); without it setup asks. The install name is
"dev" unless -Install names another, for every cloud. An install belongs to one cloud: setup refuses another
cloud's. Missing values are asked with a default in brackets; -Yes asks nothing
(re-runs, CI, LLMs). On aws every command takes -Profile, the AWS CLI profile to sign in with. -Verbose also
shows the tool output that otherwise goes only to the run log in Engine/Saved/UBACloud/<install>/logs.

This script only dispatches. It picks the cloud and the install, then runs the cloud script
Infra/Setup/<Cloud>.ps1, which holds that cloud's complete recipe (its tools included) and can also run on
its own. The cloud script is called as:

  <Cloud>.ps1 <command> [words] -EngineDir <Engine folder> -Install <name> [-Yes] [-Verbose]
              [the remaining options as given]

Working files live in Engine/Saved/UBACloud/<install>/; its install.json records the cloud setup used. The
install name is 2-14 lowercase letters, digits or hyphens ("tools" is taken by the downloaded tools).
#>
[CmdletBinding()]
param(
	[Parameter(Position = 0)][string]$Command,
	[string]$Cloud,
	[string]$Install,
	[switch]$Yes,
	[Parameter(ValueFromRemainingArguments = $true)][string[]]$Rest
)

. (Join-Path $PSScriptRoot 'Infra/Setup/Common.ps1')
$SetupDir = Join-Path $PSScriptRoot 'Infra/Setup'

# The help is the comment block at the top of this file.
function Show-Help {
	$text = Get-Content -Raw -Path $PSCommandPath
	Write-Host $text.Substring(2, $text.IndexOf('#>') - 2).Trim()
}

# Splits the remaining arguments into words and named options, because handing the raw strings on would
# bind "-Project" as a value. An option followed by another option, or last, is a switch. "-Switch:$false" arrives
# as one string, as "-Switch:" and False, or through -File as "-Switch" and "$false"/"False"; each turns it off
# (a string "False" would turn a switch on).
function Split-Arguments([string[]]$Arguments) {
	$words = @()
	$options = @{}
	for ($i = 0; $i -lt $Arguments.Count; $i++) {
		$argument = $Arguments[$i]
		if ($argument -notlike '-*') {
			$words += $argument
			continue
		}
		$name, $value = $argument.TrimStart('-') -split ':', 2
		if (-not $value -and $i + 1 -lt $Arguments.Count -and $Arguments[$i + 1] -notlike '-*') {
			$i++
			$value = $Arguments[$i]
		}
		if (-not $value) { $value = $true }
		elseif ($value -match '^\$?(true|false)$') { $value = $Matches[1] -eq 'true' }
		$options[$name] = $value
	}
	return [pscustomobject]@{ Words = $words; Options = $options }
}

function Get-CloudNames {
	return @(Get-ChildItem -Path $SetupDir -Filter '*.ps1' | Where-Object { $_.BaseName -ne 'Common' } | ForEach-Object { $_.BaseName } | Sort-Object)
}

# setup: the given cloud, else asked with the only cloud script as the default answer.
function Select-Cloud([string]$Cloud, [switch]$Yes) {
	$clouds = @(Get-CloudNames)
	$default = ''
	if ($clouds.Count -eq 1) { $default = $clouds[0] }
	if (-not $Cloud -and -not $Yes) { Write-Host "Which cloud should UBACloud use? Available: $($clouds -join ', ') (next time: UBACloud.bat setup <cloud>)." }
	$Cloud = Read-Value -Name 'Cloud' -Value $Cloud -Default $default -Yes:$Yes
	$match = $clouds | Where-Object { $_ -eq $Cloud } | Select-Object -First 1
	if (-not $match -and $Cloud -eq 'azure') { throw 'Azure: not tested yet; follow Infra/Setup/Azure.md (manual steps).' }
	if (-not $match) { throw "Unknown cloud '$Cloud'; available: $($clouds -join ', ')." }
	return $match
}

function Invoke-Main {
	if (-not $Command -or $Command -eq 'help') {
		Show-Help
		return 0
	}
	if ('setup', 'token', 'status', 'destroy' -notcontains $Command) {
		Show-Help
		throw "Unknown command '$Command'."
	}

	$arguments = Split-Arguments $Rest
	$words = @($arguments.Words)
	$engineDir = Get-EngineDir

	if ($Command -eq 'setup') {
		if (-not $Cloud -and $words.Count -gt 0) {
			$Cloud = $words[0]
			$words = @($words | Select-Object -Skip 1)
		}
		# Checked before anything is written; the cloud script records its cloud in install.json once the creator
		# confirms.
		if ($Install) { Test-InstallName $Install }
		$Cloud = Select-Cloud $Cloud -Yes:$Yes
		if (-not $Install) { $Install = 'dev' }
	} else {
		$Install = Select-Install -EngineDir $engineDir -Install $Install -Yes:$Yes
		$installCloud = Get-InstallCloud $engineDir $Install
		if (-not $installCloud) { throw "Install '$Install' has no install.json in $(Get-InstallDir $engineDir $Install); run setup again." }
		$Cloud = Select-Cloud $installCloud -Yes
	}

	$options = $arguments.Options
	$global:LASTEXITCODE = 0
	& (Join-Path $SetupDir "$Cloud.ps1") $Command @words @options -EngineDir $engineDir -Install $Install `
		-Yes:$Yes -Verbose:($VerbosePreference -eq 'Continue') | Out-Host
	return $LASTEXITCODE
}

try {
	exit (Invoke-Main)
} catch {
	[Console]::Error.WriteLine("UBACloud: $($_.Exception.Message)")
	exit 1
}
