# Helpers dot-sourced by UBACloud.ps1 and every cloud script (Gcp.ps1, Aws.ps1, later Azure.ps1).
# Each cloud script holds its cloud's own steps; this file holds what every recipe needs: the step lines and the
# run log, questions and the confirmation, tools, Terraform, the helper image bake, the broker's token API, the
# developer's BuildConfiguration.xml, and the token, status and main functions built on them.
# Runs unchanged on Windows PowerShell 5.1 and PowerShell 7, so it avoids &&, ternaries, ?. and -AsHashtable.

$ErrorActionPreference = 'Stop'

# Windows PowerShell 5.1 still defaults to TLS 1.0, which the HashiCorp, Google and broker endpoints refuse.
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$CommonDir = $PSScriptRoot

# Shared tools. A creator's own install on PATH is used when its version probe shows at least MinVersion; otherwise
# Windows downloads the pinned copy: version, vendor zip, its download size and the vendor's SHA-256 (HashiCorp
# SHA256SUMS). License is named when the download is offered. Each cloud script pins its own cloud CLI the same way.
# Terraform's minimum is the modules' required_version. Packer's template names none and its plugins publish none,
# so the pinned minor is the minimum.
$TerraformTool = @{
	Name = 'terraform'; Title = 'Terraform'; Version = '1.17.1'; Exe = 'terraform.exe'; SizeMb = 37
	License = 'IBM, Business Source License 1.1'
	MinVersion = '1.7'; Probe = @('version', '-json'); VersionPattern = '"terraform_version":\s*"(\d+\.\d+\.\d+)'
	Url = 'https://releases.hashicorp.com/terraform/1.17.1/terraform_1.17.1_windows_amd64.zip'
	Sha256 = 'a3b71365cff94c0f978cf75d86addb075ea1bb6409055ea0ab359bf057d7898a'
}
$PackerTool = @{
	Name = 'packer'; Title = 'Packer'; Version = '1.16.2'; Exe = 'packer.exe'; SizeMb = 33
	License = 'IBM, Business Source License 1.1'
	MinVersion = '1.16'; Probe = @('version'); VersionPattern = 'Packer v(\d+\.\d+\.\d+)'
	Url = 'https://releases.hashicorp.com/packer/1.16.2/packer_1.16.2_windows_amd64.zip'
	Sha256 = '1b3984ae7f5954cc3ae416b527ae5c5a747ea7bb7977366038609199be4a2710'
}
# Find-PathTool's results by tool name for this run, so the download question and Get-Tools probe each tool once.
$PathTools = @{}

# --- Files and folders ----------------------------------------------------------------------------------

# The tree's Engine folder: Common.ps1 lives in Engine/Extras/UBACloud/Infra/Setup.
function Get-EngineDir {
	return (Resolve-Path (Join-Path $CommonDir '../../../..')).Path
}

function Test-WindowsHost {
	return [Environment]::OSVersion.Platform -eq 'Win32NT'
}

# UTF-8 without a BOM: Set-Content -Encoding UTF8 writes a BOM on 5.1, which Terraform rejects in .tf files.
function Write-TextFile([string]$Path, [string]$Text) {
	New-Item -ItemType Directory -Path (Split-Path -Parent $Path) -Force | Out-Null
	[IO.File]::WriteAllText($Path, $Text, (New-Object Text.UTF8Encoding $false))
}

# Working files of one install (tfvars, local state, logs) live here, never in the source tree.
# Native separators throughout, because the creator sees these paths (log, developer config). Only the path:
# nothing is written before the install name and the other inputs are checked.
function Get-InstallDir([string]$EngineDir, [string]$Install) {
	return [IO.Path]::Combine($EngineDir, 'Saved', 'UBACloud', $Install)
}

# The module's rule (every resource is named ubacloud-<install>-...); "tools" is the folder of the downloaded tools.
function Test-InstallName([string]$Install) {
	if ($Install -cnotmatch '^[a-z][a-z0-9-]{0,12}[a-z0-9]$' -or $Install -eq 'tools') {
		throw "Install '$Install' must be 2-14 lowercase letters, digits or hyphens, starting with a letter and not ending with a hyphen; 'tools' is taken."
	}
}

# --- Input checks -------------------------------------------------------------------------------------------

# Every value that reaches a tool is checked first: gcloud on Windows is a .cmd file, so cmd.exe would act on a
# "&" or "|" in an argument, and a quote or line break would rewrite the generated Terraform and Packer files.
function Assert-Format([string]$Name, [string]$Value, [string]$Pattern, [string]$Rule) {
	if ($Value -cnotmatch $Pattern) { throw "$Name '$Value' is not valid: $Rule." }
}

# A positive number up to $Max; whole unless -Fraction.
function Assert-Number([string]$Name, [string]$Value, [double]$Max, [switch]$Fraction) {
	$pattern = '^[0-9]+$'
	if ($Fraction) { $pattern = '^[0-9]+(\.[0-9]+)?$' }
	if ($Value -notmatch $pattern -or [double]$Value -le 0 -or [double]$Value -gt $Max) {
		throw "$Name '$Value' is not valid: a number above 0 and at most $Max."
	}
}

# The broker's rule for token user names.
function Assert-UserName([string]$User) {
	Assert-Format 'User' $User '^[A-Za-z0-9._@-]{1,64}$' 'letters, digits, ".", "_", "@" or "-", at most 64'
}

function Get-Installs([string]$EngineDir) {
	$dir = Join-Path $EngineDir 'Saved/UBACloud'
	if (-not (Test-Path $dir)) { return @() }
	return @(Get-ChildItem -Path $dir -Directory | Where-Object { $_.Name -ne 'tools' } | ForEach-Object { $_.Name } | Sort-Object)
}

# Minutes a helper may stay idle before the broker shuts it down, unless -IdleMinutes or terraform.tfvars says
# otherwise; the modules' warm_minutes default.
$DefaultIdleMinutes = '5'

# How the messages name a cloud; a cloud missing here goes by its own name.
$CloudTitles = @{ gcp = 'Google Cloud'; aws = 'AWS' }

function Get-CloudTitle([string]$Cloud) {
	$title = $CloudTitles[$Cloud]
	if (-not $title) { $title = $Cloud }
	return $title
}

# The cloud an install belongs to (gcp, aws), recorded in its install.json; 'unknown' when install.json records
# none. Empty without install.json, as after a setup that stopped before Continue.
function Get-InstallCloud([string]$EngineDir, [string]$Install) {
	$path = Join-Path (Get-InstallDir $EngineDir $Install) 'install.json'
	if (-not (Test-Path $path)) { return '' }
	$saved = Get-Content -Raw -Path $path | ConvertFrom-Json
	if ($saved.cloud) { return $saved.cloud }
	return 'unknown'
}

# An install belongs to one cloud: the values of another cloud's install.json must never reach this cloud's tools.
# setup may take an install without a recorded cloud: it records its own.
function Assert-InstallCloud([string]$EngineDir, [string]$Install, [string]$Cloud) {
	$owner = Get-InstallCloud $EngineDir $Install
	if (-not $owner -or $owner -eq $Cloud -or $owner -eq 'unknown') { return }
	$title = Get-CloudTitle $owner
	$article = 'a'
	if ($title -match '^[AEIOU]') { $article = 'an' }
	throw "Install '$Install' is $article $title install. Use -Install <other name> for $(Get-CloudTitle $Cloud), for example -Install $($Cloud.ToLowerInvariant())."
}

# An install's Terraform state and resources stay where setup first created them: applying them in another
# project or region strands the old resources or breaks the apply. $Saved and $Asked read like project/region.
function Assert-InstallPlace([string]$Install, [string]$Saved, [string]$Asked) {
	if (-not $Saved -or $Saved -eq $Asked) { return }
	throw "Install '$Install' is in $Saved. Destroy it first (UBACloud.bat destroy -Install $Install) or use -Install <other name>."
}

# token, status and destroy work on one install: the given one, the only one, or the one the creator picks. With a
# cloud, other clouds' installs do not count (a folder without install.json or without a recorded cloud stays, so
# its message says what is missing).
function Select-Install([string]$EngineDir, [string]$Install, [string]$Cloud, [switch]$Yes) {
	if ($Install -and $Cloud) { Assert-InstallCloud $EngineDir $Install $Cloud }
	$installs = @(Get-Installs $EngineDir | Where-Object { -not $Cloud -or @('', 'unknown', $Cloud) -contains (Get-InstallCloud $EngineDir $_) })
	if ($installs.Count -eq 0) { throw "No UBACloud install found in $EngineDir/Saved/UBACloud; run setup first." }
	if (-not $Install -and $installs.Count -eq 1) { $Install = $installs[0] }
	if (-not $Install) {
		if ($Yes) { throw "Several installs ($($installs -join ', ')); pass -Install <name>." }
		$Install = Read-Host "Install ($($installs -join ', '))"
	}
	if ($installs -notcontains $Install) { throw "No install named '$Install'; installs: $($installs -join ', ')." }
	if ((Get-InstallCloud $EngineDir $Install) -eq 'unknown') { throw "Install '$Install' has no cloud recorded; run setup <cloud> -Install $Install again." }
	return $Install
}

# --- One run per install ---------------------------------------------------------------------------------

# A setup or destroy holds <work folder>/lock ("<process id> <process start time>"): two at once would fight
# over the Terraform state and the image bake. The lock of a process that no longer runs is taken over.
function Lock-Install([string]$WorkDir) {
	New-Item -ItemType Directory -Path $WorkDir -Force | Out-Null
	$path = Join-Path $WorkDir 'lock'
	$me = Get-Process -Id $PID
	for ($attempt = 0; $attempt -lt 2; $attempt++) {
		try {
			# CreateNew fails when the file exists, so two runs starting together cannot both get the lock.
			$stream = [IO.File]::Open($path, [IO.FileMode]::CreateNew)
			$bytes = [Text.Encoding]::UTF8.GetBytes("$PID $($me.StartTime.ToString('o'))")
			$stream.Write($bytes, 0, $bytes.Length)
			$stream.Close()
			return
		} catch [IO.IOException] {
			$owner, $started = "$(Get-Content -Raw -Path $path -ErrorAction SilentlyContinue)".Trim() -split ' ', 2
			# An empty or garbled lock (a run that died while writing it) is stale.
			$alive = $false
			if ($owner -match '^[1-9][0-9]*$' -and $started) {
				$process = Get-Process -Id ([int]$owner) -ErrorAction SilentlyContinue
				if ($process) { try { $alive = $process.StartTime.ToString('o') -eq $started } catch { $alive = $true } }
			}
			if ($alive) { throw "Another UBACloud run (process $owner, started $started) is working on this install; wait for it to finish or stop it." }
			Remove-Item -Path $path -Force -ErrorAction SilentlyContinue
		}
	}
	throw "Could not take the install lock $path."
}

function Unlock-Install([string]$WorkDir) {
	Remove-Item -Path (Join-Path $WorkDir 'lock') -Force -ErrorAction SilentlyContinue
}

# --- Step lines and the run log ---------------------------------------------------------------------------

# The screen shows one line per step ("[3/9] Checking permissions ... ok (94 of 94)"); everything the tools
# print, and every command line, goes to the run log. -Verbose shows the log lines on the screen as well.

$LogPath = $null
$StepNumber = 0
$StepTotal = 0
$StepLabel = ''
$StepOpen = $false
$StepWidth = 0

# One log per run: <work folder>/logs/<command>-<yyyyMMdd-HHmmss>.log.
function Start-Log([string]$WorkDir, [string]$Command) {
	$dir = Join-Path $WorkDir 'logs'
	New-Item -ItemType Directory -Path $dir -Force | Out-Null
	$script:LogPath = Join-Path $dir ("$Command-{0:yyyyMMdd-HHmmss}.log" -f (Get-Date))
	Write-TextFile $script:LogPath ''
}

# Never pass a secret: the log is a plain file the creator may share when asking for help. Never throws, so a
# lost log cannot fail a step or stop a cleanup: a deleted folder is created again, and a log that cannot be
# written at all is replaced by the screen.
function Write-Log([string[]]$Lines) {
	$text = ($Lines -join [Environment]::NewLine) + [Environment]::NewLine
	if ($script:LogPath) {
		try {
			New-Item -ItemType Directory -Path (Split-Path -Parent $script:LogPath) -Force | Out-Null
			[IO.File]::AppendAllText($script:LogPath, $text)
		} catch {
			Close-StepLine
			Write-Host "UBACloud cannot write the run log $script:LogPath ($($_.Exception.Message)); showing it here instead." -ForegroundColor Yellow
			$script:LogPath = $null
		}
	}
	if (-not $script:LogPath -or $VerbosePreference -eq 'Continue') {
		Close-StepLine
		foreach ($line in $Lines) { Write-Host $line -ForegroundColor DarkGray }
	}
}

function Start-Steps([int]$Total) {
	$script:StepTotal = $Total
	$script:StepNumber = 0
}

# Rewrites the open step line with $Text after the step's title, e.g. the phase and elapsed time of a long wait.
function Update-Step([string]$Text, [string]$Color = 'Gray') {
	$line = "$script:StepLabel $Text".TrimStart()
	Write-Host ("`r" + $line.PadRight($script:StepWidth)) -NoNewline -ForegroundColor $Color
	$script:StepWidth = $line.Length
	$script:StepOpen = $true
}

function Close-StepLine {
	if ($script:StepOpen) { Write-Host '' }
	$script:StepOpen = $false
}

function Add-StepWarning([string]$Text) {
	[void]$script:StepWarnings.Add($Text)
}

# Runs one step: shows "[n/total] Title ..." before the work starts (no silent wait), then ok with the detail
# the body returns, warning (yellow) with the lines given to Add-StepWarning, or failed (red) before the error
# goes on to the caller. The body passes results on in $script: variables.
function Invoke-Step([string]$Title, [scriptblock]$Body) {
	$script:StepNumber++
	$script:StepLabel = "[$script:StepNumber/$script:StepTotal] $Title ..."
	$script:StepWarnings = New-Object Collections.ArrayList
	$script:StepWidth = 0
	Write-Log $script:StepLabel
	Update-Step ''
	try {
		$detail = "$(@(& $Body) -join ' ')".Trim()
	} catch {
		Update-Step 'failed' Red
		Close-StepLine
		throw
	}
	$status = 'ok'
	$color = 'Green'
	if ($script:StepWarnings.Count) { $status = 'warning'; $color = 'Yellow' }
	if ($detail) { $status += " ($detail)" }
	Update-Step $status $color
	Close-StepLine
	foreach ($warning in $script:StepWarnings) { Write-Host "      $warning" -ForegroundColor Yellow }
	Write-Log (@("$script:StepLabel $status") + @($script:StepWarnings))
}

# m:ss since $Start.
function Format-Elapsed([datetime]$Start) {
	$elapsed = (Get-Date) - $Start
	return '{0}:{1:00}' -f [int][Math]::Floor($elapsed.TotalMinutes), $elapsed.Seconds
}

# --- Questions --------------------------------------------------------------------------------------------

# Returns $Value when given; otherwise asks, showing the default in brackets. With -Yes nothing is asked:
# the default is used, and a value without a default is an error naming the parameter to pass.
# Callers pass optional numbers as strings, because an [int] parameter that was not given reads as 0.
function Read-Value([string]$Name, $Value, [string]$Default, [switch]$Yes) {
	if ($null -ne $Value -and "$Value" -ne '') { return "$Value" }
	if (-not $Yes) {
		$prompt = $Name
		if ($Default) { $prompt = "$Name [$Default]" }
		$answer = Read-Host $prompt
		if ($answer) { return $answer.Trim() }
	}
	if ($Default) { return $Default }
	throw "Missing value: pass -$Name <value>."
}

# One confirmation before anything that costs money and before destroy; -Yes skips the question.
# -DefaultNo (destroy) continues only on an explicit y, so a stray Enter deletes nothing. -Warning lines follow the
# summary in yellow.
function Confirm-Step([string[]]$Summary, [string[]]$Warning, [switch]$Yes, [switch]$DefaultNo) {
	foreach ($line in $Summary) { Write-Host $line }
	foreach ($line in $Warning) { Write-Host $line -ForegroundColor Yellow }
	if ($Yes) { return }
	if ($DefaultNo) {
		$answer = Read-Host 'Continue? [y/N]'
		if ($answer -notmatch '^\s*y') { throw 'Stopped at your request.' }
		return
	}
	$answer = Read-Host 'Continue? [Y/n]'
	if ($answer -match '^\s*n') { throw 'Stopped at your request.' }
}

# --- Tools ------------------------------------------------------------------------------------------------

function Get-ToolDir([hashtable]$Tool, [string]$EngineDir) {
	return Join-Path $EngineDir "Saved/UBACloud/tools/$($Tool.Name)-$($Tool.Version)"
}

# Downloads a pinned zip or MSI into Engine/Saved/UBACloud/tools/<name>-<version>, checks its SHA-256 and unpacks
# it, showing each phase in the step line; a later call reuses the folder. Nothing is installed system-wide
# and PATH is never changed.
function Install-Tool([hashtable]$Tool, [string]$EngineDir) {
	$dir = Get-ToolDir $Tool $EngineDir
	$exePath = Join-Path $dir $Tool.Exe
	if (Test-Path $exePath) { return $exePath }

	New-Item -ItemType Directory -Path (Split-Path -Parent $dir) -Force | Out-Null
	$extension = [IO.Path]::GetExtension($Tool.Url)
	$download = "$dir$extension"
	Update-Step "$($Tool.Name): downloading $($Tool.SizeMb) MB ..."
	Write-Log "Downloading $($Tool.Url)"
	# WebClient instead of Invoke-WebRequest: 5.1's progress bar makes large downloads many times slower.
	(New-Object Net.WebClient).DownloadFile($Tool.Url, $download)
	Update-Step "$($Tool.Name): verifying ..."
	$actual = (Get-FileHash -Algorithm SHA256 -Path $download).Hash
	if ($actual -ne $Tool.Sha256) {
		Remove-Item $download
		throw "SHA-256 mismatch for $($Tool.Name) $($Tool.Version) from $($Tool.Url): expected $($Tool.Sha256), got $actual. Nothing was installed."
	}
	$unpacking = "$($Tool.Name): unpacking"
	if ($Tool.Unpack) { $unpacking += " ($($Tool.Unpack))" }
	Update-Step "$unpacking ..."
	# Unpack next to the final folder and rename, so an interrupted unpack is never mistaken for a tool.
	$partial = "$dir.partial"
	if (Test-Path $partial) { Remove-Item -Recurse -Force $partial }
	if ($extension -eq '.msi') {
		Expand-Msi $download $partial
		Get-ChildItem -Path $partial -Recurse -Filter '*.msi' | Remove-Item -Force
	} else {
		Add-Type -AssemblyName System.IO.Compression.FileSystem
		[IO.Compression.ZipFile]::ExtractToDirectory($download, $partial)
	}
	Rename-Item -Path $partial -NewName (Split-Path -Leaf $dir)
	Remove-Item $download
	return $exePath
}

# An administrative install only unpacks the MSI's files into $Destination (with a copy of the MSI): nothing is
# installed or registered, and it needs no admin rights.
function Expand-Msi([string]$Path, [string]$Destination) {
	$arguments = '/a', "`"$([IO.Path]::GetFullPath($Path))`"", '/qn', "TARGETDIR=`"$([IO.Path]::GetFullPath($Destination))`""
	$process = Start-Process -FilePath 'msiexec.exe' -ArgumentList $arguments -Wait -PassThru
	if ($process.ExitCode -ne 0) { throw "msiexec could not unpack $Path (exit code $($process.ExitCode)); nothing was installed." }
}

# The creator's own install of $Tool on PATH, if its version probe answers with at least MinVersion (any version
# when the tool has none): @{ Path; Version }, else nothing. A probe that fails or prints no version counts as no
# install.
function Find-PathTool([hashtable]$Tool) {
	if ($script:PathTools.ContainsKey($Tool.Name)) { return $script:PathTools[$Tool.Name] }
	$found = $null
	$command = Get-Command $Tool.Name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
	if ($command) {
		$output = ''
		try { $output = Invoke-Tool $command.Source $Tool.Probe -Capture } catch { }
		$match = [regex]::Match($output, $Tool.VersionPattern)
		if (-not $match.Success) {
			Write-Log "Not using $($command.Source): no version in its answer to '$($Tool.Name) $($Tool.Probe -join ' ')'"
		} elseif ($Tool.MinVersion -and [version]$match.Groups[1].Value -lt [version]$Tool.MinVersion) {
			Write-Log "Not using $($command.Source): version $($match.Groups[1].Value), UBACloud needs $($Tool.MinVersion) or later"
		} else {
			Write-Log "Using $($Tool.Name) $($match.Groups[1].Value) from PATH: $($command.Source)"
			$found = @{ Path = $command.Source; Version = $match.Groups[1].Value }
		}
	}
	$script:PathTools[$Tool.Name] = $found
	return $found
}

# The tools this machine still has to download: on Windows only (elsewhere they come from PATH), and none that PATH
# has in a new enough version.
function Get-MissingTools([hashtable[]]$Tools, [string]$EngineDir) {
	if ($env:UBACLOUD_TEST_TOOLS -or -not (Test-WindowsHost)) { return @() }
	return @($Tools | Where-Object { -not (Test-Path (Join-Path (Get-ToolDir $_ $EngineDir) $_.Exe)) -and -not (Find-PathTool $_) })
}

# Asks once before downloading anything, naming each tool's license; -Yes downloads without asking and says so.
# Nothing is asked when all are there.
function Confirm-ToolDownload([hashtable[]]$Tools, [string]$EngineDir, [switch]$Yes) {
	$missing = @(Get-MissingTools $Tools $EngineDir)
	if ($missing.Count -eq 0) { return }
	$titles = @($missing | ForEach-Object { if ($_.License) { "$($_.Title) ($($_.License))" } else { $_.Title } })
	$names = $titles[0]
	if ($titles.Count -gt 1) { $names = ($titles[0..($titles.Count - 2)] -join ', ') + ' and ' + $titles[-1] }
	$size = 0
	foreach ($tool in $missing) { $size += $tool.SizeMb }
	$what = "$names (about $size MB, only into Engine\Saved\UBACloud\tools, nothing installed system-wide)"
	if ($Yes) {
		Write-Host "Downloading $what."
		return
	}
	$answer = Read-Host "UBACloud needs $what. Download now? [Y/n]"
	if ($answer -match '^\s*n') { throw 'Stopped at your request; nothing was downloaded.' }
}

# UBACLOUD_TEST_TOOLS is for setup-tests.ps1 only: it points at a folder of stub tools, always below the temp
# folder, so a stray variable cannot swap a real tool for another program.
function Get-TestTool([string]$Name) {
	$dir = [IO.Path]::GetFullPath($env:UBACLOUD_TEST_TOOLS)
	if (-not $dir.StartsWith([IO.Path]::GetFullPath([IO.Path]::GetTempPath()))) {
		throw "UBACLOUD_TEST_TOOLS is for the setup tests only and must point below $([IO.Path]::GetTempPath()); unset it."
	}
	return (Get-ChildItem -Path $dir -Filter "$Name.*" | Select-Object -First 1).FullName
}

# The test seams that redirect web calls take only a local address: the creator's access token goes with them.
function Test-LocalUrl([string]$Url) {
	return $Url -match '^https?://(localhost|127\.0\.0\.1)(:[0-9]+)?(/|$)'
}

# The engine's bundled .NET folder for the OS (Windows, Linux, MacOS) and architecture (X64, Arm64).
function Get-DotnetRid([string]$Os, [string]$Arch) {
	$prefix = @{ Windows = 'win'; Linux = 'linux'; MacOS = 'mac' }[$Os]
	$suffix = @{ X64 = 'x64'; Arm64 = 'arm64' }[$Arch]
	if (-not $prefix -or -not $suffix) { throw "The engine bundles .NET for x64 and Arm64 on Windows, Linux and macOS, not for $Os $Arch." }
	return "$prefix-$suffix"
}

# Starts a long-running tool as a process of its own, its output going straight into $Log (stderr into
# <log>.err), so the caller can follow the log while it runs and stop the whole process tree.
function Start-ToolProcess([string]$Path, [string[]]$Arguments, [string]$Log) {
	Write-Log "> $([IO.Path]::GetFileNameWithoutExtension($Path)) $($Arguments -join ' ')", "  (output in $Log)"
	# Start-Process joins the arguments with spaces, so one with a space or quote is quoted here.
	$quoted = @($Arguments | ForEach-Object { if ($_ -match '[\s"]' -or $_ -eq '') { '"' + ($_ -replace '"', '\"') + '"' } else { $_ } })
	# Only the setup tests hand over a .ps1 (a stub tool that Invoke-Tool runs in-process): here it runs in a
	# PowerShell of its own, as the tool would.
	if ($Path -like '*.ps1') {
		$quoted = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$Path`"") + $quoted
		$Path = [Diagnostics.Process]::GetCurrentProcess().MainModule.FileName
	}
	$process = Start-Process -FilePath $Path -ArgumentList $quoted -RedirectStandardOutput $Log -RedirectStandardError "$Log.err" -NoNewWindow -PassThru
	# Windows PowerShell 5.1 reports no exit code later unless the handle is taken now.
	$null = $process.Handle
	return $process
}

# Ends a process and everything it started (Packer runs plugins; on Windows a .cmd runs its own children).
function Stop-ProcessTree([Diagnostics.Process]$Process) {
	if ($Process.HasExited) { return }
	if ($PSVersionTable.PSVersion.Major -ge 7) { $Process.Kill($true) }
	else { & taskkill.exe /T /F /PID $Process.Id 2>&1 | Out-Null }
	$Process.WaitForExit(10000) | Out-Null
}

# The paths of the tools by name: the creator's own installs from PATH when new enough, else the pinned downloads on
# Windows; elsewhere a missing or old tool stops the run. Also sets $ToolNote, the step detail naming what is used
# ("your Terraform 1.12.2, Packer downloaded" now, "Packer ready" when an earlier run downloaded it), and $ToolCommands, the command a hint tells the creator to type: the
# plain name for a PATH tool, the full path of a downloaded one.
function Get-Tools([hashtable[]]$Tools, [string]$EngineDir) {
	$paths = @{}
	$notes = @()
	$script:ToolCommands = @{}
	foreach ($tool in $Tools) {
		$label = $tool.Title
		if ($tool.Short) { $label = $tool.Short }
		$found = $null
		if (-not $env:UBACLOUD_TEST_TOOLS) { $found = Find-PathTool $tool }
		if ($env:UBACLOUD_TEST_TOOLS) {
			$path = Get-TestTool $tool.Name
		} elseif ($found) {
			$path = $found.Path
			if ($tool.MinVersion) { $notes += "your $label $($found.Version)" } else { $notes += "your $label" }
		} elseif (Test-WindowsHost) {
			$state = 'ready'
			if (-not (Test-Path (Join-Path (Get-ToolDir $tool $EngineDir) $tool.Exe))) { $state = 'downloaded' }
			$path = Install-Tool $tool $EngineDir
			Write-Log "Using the downloaded $($tool.Name) $($tool.Version): $path"
			$notes += "$label $state"
		} else {
			$version = ''
			if ($tool.MinVersion) { $version = " $($tool.MinVersion) or later" }
			throw "UBACloud found no usable $($tool.Name) on PATH; install $($tool.Title)$version (the run log shows what was found; the script downloads tools only on Windows)."
		}
		$paths[$tool.Name] = $path
		$command = $tool.Name
		if (-not $found) { $command = $path }
		if ($command -match ' ') { $command = "`"$command`"" }
		$script:ToolCommands[$tool.Name] = $command
	}
	$script:ToolNote = $notes -join ', '
	return $paths
}

# Runs a tool and fails on a non-zero exit. The command line and everything the tool prints go to the run log,
# so secrets never go into arguments: they travel in headers, files or stdin. -Capture returns the standard
# output instead and keeps it out of the log (for values such as the admin token); stderr is logged either way.
# -Progress is called with each logged line, e.g. to count resources. A failure carries the tool's last lines.
function Invoke-Tool([string]$Path, [string[]]$Arguments, [switch]$Capture, [scriptblock]$Progress) {
	$name = [IO.Path]::GetFileNameWithoutExtension($Path)
	# Tools write progress to stderr; with 'Stop', Windows PowerShell 5.1 turns the first such line into an error.
	$ErrorActionPreference = 'Continue'
	Write-Log "> $name $($Arguments -join ' ')"
	$output = New-Object Collections.ArrayList
	$tail = New-Object Collections.ArrayList
	$global:LASTEXITCODE = 0
	& $Path @Arguments 2>&1 | ForEach-Object {
		$line = "$_"
		if ($Capture -and $_ -isnot [Management.Automation.ErrorRecord]) {
			[void]$output.Add($line)
			return
		}
		Write-Log $line
		[void]$tail.Add($line)
		if ($tail.Count -gt 20) { $tail.RemoveAt(0) }
		if ($Progress) { & $Progress $line }
	}
	if ($LASTEXITCODE -ne 0) {
		throw (@("$name failed with exit code $LASTEXITCODE. Its last lines:") + @($tail | ForEach-Object { "  $_" })) -join "`n"
	}
	if ($Capture) { return (@($output) -join "`n").Trim() }
}

# --- Broker -----------------------------------------------------------------------------------------------

# A new broker answers /health/ready only after it has created its secrets, so tokens can be minted from then on.
function Wait-BrokerReady([string]$BrokerUrl, [int]$TimeoutSeconds = 600) {
	$url = $BrokerUrl.TrimEnd('/') + '/health/ready'
	Write-Log "Waiting for $url"
	$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
	do {
		try {
			Invoke-WebRequest -Uri $url -UseBasicParsing -TimeoutSec 10 | Out-Null
			return
		} catch {
			Start-Sleep -Seconds 2
		}
	} while ((Get-Date) -lt $deadline)
	throw "The broker was not ready after $TimeoutSeconds s: $url"
}

# Calls a /v1/admin route. $AdminToken is a script block that returns the admin token (for example a
# captured cloud CLI call); the token goes only into the Authorization header, never into output or arguments.
function Invoke-AdminApi([string]$BrokerUrl, [scriptblock]$AdminToken, [string]$Method, [string]$Path, $Body) {
	$request = @{
		Uri = $BrokerUrl.TrimEnd('/') + $Path
		Method = $Method
		Headers = @{ Authorization = 'Bearer ' + (& $AdminToken) }
		UseBasicParsing = $true
		TimeoutSec = 60
	}
	if ($null -ne $Body) {
		$request.Body = $Body | ConvertTo-Json -Compress
		$request.ContentType = 'application/json'
	}
	return Invoke-RestMethod @request
}

# Leave -MaxHelpers out to give the user the install's limit.
function New-DeveloperToken([string]$BrokerUrl, [scriptblock]$AdminToken, [string]$User, [int]$MaxHelpers, [double]$TtlHours) {
	$body = @{ user = $User }
	if ($PSBoundParameters.ContainsKey('MaxHelpers')) { $body.maxHelpers = $MaxHelpers }
	if ($PSBoundParameters.ContainsKey('TtlHours')) { $body.ttlHours = $TtlHours }
	return (Invoke-AdminApi $BrokerUrl $AdminToken 'Post' '/v1/admin/tokens' $body).token
}

function Revoke-DeveloperToken([string]$BrokerUrl, [scriptblock]$AdminToken, [string]$User) {
	Invoke-AdminApi $BrokerUrl $AdminToken 'Post' "/v1/admin/tokens/$([Uri]::EscapeDataString($User))/revoke" | Out-Null
}

function Get-BrokerStatus([string]$BrokerUrl, [scriptblock]$AdminToken) {
	return Invoke-AdminApi $BrokerUrl $AdminToken 'Get' '/v1/admin/status'
}

# --- BuildConfiguration.xml -----------------------------------------------------------------------------

function Get-ChildElements($Node) {
	return @($Node.ChildNodes | Where-Object { $_.NodeType -eq 'Element' })
}

function Find-ChildElement($Node, [string]$Name) {
	return Get-ChildElements $Node | Where-Object { $_.LocalName -eq $Name } | Select-Object -First 1
}

function Save-Xml([xml]$Document, [string]$Path) {
	New-Item -ItemType Directory -Path (Split-Path -Parent $Path) -Force | Out-Null
	$settings = New-Object Xml.XmlWriterSettings
	$settings.Indent = $true
	$settings.IndentChars = "`t"
	$settings.Encoding = New-Object Text.UTF8Encoding $false
	$writer = [Xml.XmlWriter]::Create($Path, $settings)
	try { $Document.Save($writer) } finally { $writer.Close() }
}

# UBT reads both: this engine tree's file and the user's file for every engine tree.
function Get-TreeConfigPath([string]$EngineDir) {
	return [IO.Path]::Combine($EngineDir, 'Saved', 'UnrealBuildTool', 'BuildConfiguration.xml')
}

function Get-UserConfigPath {
	$appData = $env:APPDATA
	if (-not $appData) { $appData = [Environment]::GetFolderPath('ApplicationData') }
	return [IO.Path]::Combine($appData, 'Unreal Engine', 'UnrealBuildTool', 'BuildConfiguration.xml')
}

# Where the creator's own developer config goes: this tree (default, also with -Yes), every engine tree of the
# user, or nowhere (an empty result: the caller shows it instead).
function Select-ConfigPath([string]$EngineDir, [switch]$Yes) {
	if ($Yes) { return Get-TreeConfigPath $EngineDir }
	Write-Host ''
	Write-Host 'Write your developer config so builds use the cloud?'
	Write-Host "  [1] This engine tree: $(Get-TreeConfigPath $EngineDir)   (default)"
	Write-Host "  [2] All your engine trees: $(Get-UserConfigPath)"
	Write-Host "  [3] Don't write it, just show it"
	switch ((Read-Host 'Choice [1]').Trim()) {
		'2' { return Get-UserConfigPath }
		'3' { return '' }
		default { return Get-TreeConfigPath $EngineDir }
	}
}

# The Horde server the file at $Path points UBT at, without a trailing slash; empty when there is none.
function Get-ConfigServer([string]$Path) {
	if (-not (Test-Path $Path)) { return '' }
	$document = New-Object Xml.XmlDocument
	$document.Load($Path)
	$horde = Find-ChildElement $document.DocumentElement 'Horde'
	if (-not $horde) { return '' }
	$server = Find-ChildElement $horde 'Server'
	if (-not $server) { return '' }
	return $server.InnerText.Trim().TrimEnd('/')
}

# Merges $Xml (the module's complete developer BuildConfiguration.xml, token filled in) into the file at $Path:
# each setting in it replaces the same setting in the file, and everything else the creator has there stays.
function Write-BuildConfiguration([string]$Path, [string]$Xml) {
	$new = [xml]$Xml
	if (-not (Test-Path $Path)) {
		Save-Xml $new $Path
		return
	}
	$document = New-Object Xml.XmlDocument
	$document.Load($Path)
	foreach ($section in Get-ChildElements $new.DocumentElement) {
		$target = Find-ChildElement $document.DocumentElement $section.LocalName
		if (-not $target) { $target = $document.DocumentElement.AppendChild($document.ImportNode($section, $false)) }
		foreach ($setting in Get-ChildElements $section) {
			Get-ChildElements $target | Where-Object { $_.LocalName -eq $setting.LocalName } | ForEach-Object { [void]$target.RemoveChild($_) }
			[void]$target.AppendChild($document.ImportNode($setting, $true))
		}
	}
	Save-Xml $document $Path
}

# Undoes Write-BuildConfiguration on destroy: removes Server, Token and Pool when Server is this broker.
# bUseCrypto stays; it is harmless without a Horde server and the creator may have set it before.
function Remove-BuildConfiguration([string]$Path, [string]$BrokerUrl) {
	if (-not (Test-Path $Path)) { return }
	$document = New-Object Xml.XmlDocument
	$document.Load($Path)
	$horde = Find-ChildElement $document.DocumentElement 'Horde'
	if (-not $horde) { return }
	$server = Find-ChildElement $horde 'Server'
	if (-not $server -or $server.InnerText.Trim().TrimEnd('/') -ne $BrokerUrl.TrimEnd('/')) { return }
	Get-ChildElements $horde | Where-Object { 'Server', 'Token', 'Pool' -contains $_.LocalName } | ForEach-Object { [void]$horde.RemoveChild($_) }
	if ((Get-ChildElements $horde).Count -eq 0) { [void]$document.DocumentElement.RemoveChild($horde) }
	Save-Xml $document $Path
}

# --- The cloud scripts' shared recipe ---------------------------------------------------------------------
#
# These run in the cloud script that dot-sources this file and use its variables: $EngineDir, $Install, $WorkDir,
# $Tools, $AdminToken, $BrokerUrl, $BakePhases, $AllowUnencryptedShaders and the command's parameters. The token,
# status and main functions call what each cloud script defines: Open-Install, Get-InstallTools (the first steps,
# $InstallSteps of them), Get-AccountUser, Get-LoginMessage, Invoke-Setup and Invoke-Destroy.

$ProgramDir = (Resolve-Path (Join-Path $CommonDir '../..')).Path
$Csproj = Join-Path $ProgramDir 'UBACloud/UBACloud.csproj'

# UBACLOUD_TEST_WEB_URL is for setup-tests.ps1 only: a local fake answers the IP lookup. Taken only when local.
$CheckIpUrl = 'https://checkip.amazonaws.com'
if (Test-LocalUrl $env:UBACLOUD_TEST_WEB_URL) { $CheckIpUrl = "$env:UBACLOUD_TEST_WEB_URL/checkip" }

function Get-FirstValue([string[]]$Values) {
	return $Values | Where-Object { $_ } | Select-Object -First 1
}

function Invoke-Terraform([string[]]$Arguments, [switch]$Capture, [scriptblock]$Progress) {
	return Invoke-Tool $Tools.terraform (@("-chdir=$WorkDir") + $Arguments) -Capture:$Capture -Progress $Progress
}

# apply (or destroy), showing the resources done so far and the elapsed time in the step line.
function Invoke-Apply([switch]$Destroy) {
	$verb = 'apply'
	if ($Destroy) { $verb = 'destroy' }
	$script:ApplyStart = Get-Date
	$script:Changed = 0
	Invoke-Terraform @($verb, '-input=false', '-auto-approve', '-no-color') -Progress {
		param($Line)
		if ($Line -match ': (Creation|Modifications|Destruction) complete') { $script:Changed++ }
		Update-Step "$script:Changed done ($(Format-Elapsed $script:ApplyStart) elapsed)"
	}
	return "$Changed changed, $(Format-Elapsed $ApplyStart)"
}

# The engine's bundled .NET SDK; no other .NET is needed.
function Get-EngineDotnet {
	if ($env:UBACLOUD_TEST_TOOLS) { return Get-TestTool 'dotnet' }
	$os = 'Linux'
	$exe = 'dotnet'
	if (Test-WindowsHost) { $os = 'Windows'; $exe = 'dotnet.exe' }
	elseif ($IsMacOS) { $os = 'MacOS' }
	$rid = Get-DotnetRid $os ([Runtime.InteropServices.RuntimeInformation]::OSArchitecture)
	return [IO.Path]::Combine($EngineDir, 'Binaries', 'ThirdParty', 'DotNet', '10.0', $rid, $exe)
}

function Read-InstallFile {
	$path = Join-Path $WorkDir 'install.json'
	if (Test-Path $path) { return Get-Content -Raw -Path $path | ConvertFrom-Json }
	return $null
}

function Get-TfvarsPath { return Join-Path $WorkDir 'terraform.tfvars' }

# A single-line value setup wrote to terraform.tfvars, without quotes; empty when absent.
function Read-TfvarsValue([string]$Key) {
	if (-not (Test-Path (Get-TfvarsPath))) { return '' }
	foreach ($line in Get-Content -Path (Get-TfvarsPath)) {
		if ($line -match "^\s*$Key\s*=\s*""?([^""]*)""?\s*$") { return $Matches[1] }
	}
	return ''
}

# Writes the values setup decides (HCL, strings quoted) into terraform.tfvars: an existing line of a key is replaced
# in place, a missing one appended. Every other line (the creator's own settings and comments) stays as it is.
function Write-TfvarsValues([Collections.Specialized.OrderedDictionary]$Values) {
	$lines = New-Object Collections.ArrayList
	if (Test-Path (Get-TfvarsPath)) { $lines.AddRange(@(Get-Content -Path (Get-TfvarsPath))) }
	foreach ($key in $Values.Keys) {
		$entry = '{0,-12} = {1}' -f $key, $Values[$key]
		$existing = $lines | Where-Object { $_ -match "^\s*$key\s*=" } | Select-Object -First 1
		if ($existing) { $lines[$lines.IndexOf($existing)] = $entry } else { [void]$lines.Add($entry) }
	}
	Write-TextFile (Get-TfvarsPath) (($lines -join "`n") + "`n")
}

function Get-BrokerUrl {
	return Invoke-Terraform @('output', '-raw', 'broker_url') -Capture
}

# The module's complete developer BuildConfiguration.xml with the token filled in.
function Get-DeveloperConfig([string]$Token) {
	return (Invoke-Terraform @('output', '-raw', 'ubt_config_block') -Capture).Replace('YOUR-DEVELOPER-TOKEN', $Token)
}

function Get-PublicIp {
	Write-Log "> GET $CheckIpUrl"
	$ip = (Invoke-WebRequest -Uri $CheckIpUrl -UseBasicParsing -TimeoutSec 30).Content.Trim()
	if ($ip -notmatch '^\d{1,3}(\.\d{1,3}){3}$') { throw "Could not find this machine's public IPv4 address ($CheckIpUrl answered '$ip')." }
	return $ip
}

# --- Helper image -------------------------------------------------------------------------------------------

# The helper binary, cross-published as Infra/Image/build-agent.sh does: self-contained linux-x64, so the helper
# needs no .NET. Returns the SHA-256 over the published files and Infra/Image, which names both images.
function Publish-Agent {
	$out = Join-Path $WorkDir 'agent'
	if (Test-Path $out) { Remove-Item -Recurse -Force $out }
	New-Item -ItemType Directory -Path $out | Out-Null
	Invoke-Tool (Get-EngineDotnet) @('publish', $Csproj, '-c', 'Release', '-r', 'linux-x64', '--self-contained', 'true',
		'-p:PublishSingleFile=false', '-p:PublishTrimmed=false', '-o', $out)
	return Get-ContentHash @($out, (Join-Path $ProgramDir 'Infra/Image'))
}

# The bake writes the crypto choice into the image, so an image that accepts unencrypted leases gets content of
# its own: a strict install never reuses it, nor the reverse.
function Get-ImageHash {
	if ($AllowUnencryptedShaders) { return Get-TextHash "$Hash require_uba_crypto=false" }
	return $Hash
}

# Hashing the published files, not the sources, also catches changes in shared engine code (EpicGames.Horde).
# Same content, same hash: a re-run reuses the images instead of baking and pushing again.
function Get-ContentHash([string[]]$Folders) {
	$lines = foreach ($folder in $Folders) {
		$root = (Resolve-Path $folder).Path
		Get-ChildItem -Path $root -Recurse -File | ForEach-Object {
			"$((Get-FileHash -Algorithm SHA256 -Path $_.FullName).Hash) $($_.FullName.Substring($root.Length).Replace('\', '/'))"
		}
	}
	return Get-TextHash ((@($lines) | Sort-Object) -join "`n")
}

function Get-TextHash([string]$Text) {
	$sha = [Security.Cryptography.SHA256]::Create()
	$bytes = $sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($Text))
	# 20 hex digits: unique enough, and fits a GCP label value and an image tag.
	return (-join ($bytes | ForEach-Object { $_.ToString('x2') })).Substring(0, 20)
}

# Before the summary: the agent (its files name the image) and an image of the same content, so the summary can say
# whether setup bakes and Build-HelperImage reuses what it found. Sets $Hash and $ReadyImage.
function Find-ReadyImage {
	Update-Step 'building the helper agent ...'
	$script:Hash = Publish-Agent
	$script:ReadyImage = Find-HelperImage (Get-ImageHash)
}

# The summary's helper image line; $Current is the image the install runs now, if any.
function Get-ImageLine([string]$Current) {
	if ($ReadyImage) { return '  Helper image:          unchanged, reused' }
	$what = 'new, built'
	if ($Current) { $what = 'changed, rebuilt' }
	return "  Helper image:          $what (about $BakeMinutes min)"
}

# Packer builds $Source of helper.pkr.hcl as a background job (the bake takes $BakeMinutes minutes) and writes its noisy
# output to packer.log; meanwhile the step line shows the phase from the log's milestones ($BakePhases) and the
# elapsed time. $Variables go in a file, because Windows PowerShell 5.1 strips the quotes of a map on the command line.
function Invoke-Bake([string]$Source, [string]$Variables) {
	$template = Join-Path $ProgramDir 'Infra/Packer/helper.pkr.hcl'
	$file = Join-Path $WorkDir 'bake.pkrvars.hcl'
	Write-TextFile $file $Variables
	Invoke-Tool $Tools.packer @('init', $template)
	$log = Join-Path $WorkDir 'packer.log'
	$script:BakePhase = 'starting'
	$start = Get-Date
	$packer = Start-ToolProcess $Tools.packer @('build', "-only=$Source", "-var-file=$file", $template) $log
	try {
		while (-not $packer.HasExited) {
			Update-Step "$(Get-BakePhase $log) ($(Format-Elapsed $start) elapsed, usually $BakeMinutes min)"
			# Back as soon as Packer ends rather than a full second later.
			[void]$packer.WaitForExit(1000)
		}
		$packer.WaitForExit()
		$code = $packer.ExitCode
	} finally {
		# Also after an error or Ctrl+C: Packer and its plugins must not outlive the run (a builder VM they leave goes
		# on the next start).
		Stop-ProcessTree $packer
	}
	if ($code -ne 0) {
		$tail = @(Get-Content -Tail 20 -Path $log, "$log.err" -ErrorAction SilentlyContinue | ForEach-Object { "  $_" })
		throw (@("Packer failed with exit code $code. The last lines of ${log}:") + $tail) -join "`n"
	}
	return Format-Elapsed $start
}

# The last milestone in the log, read past Packer's open handle; the previous phase when it cannot be read.
function Get-BakePhase([string]$Log) {
	try {
		$stream = New-Object IO.FileStream($Log, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
		try { $text = (New-Object IO.StreamReader($stream)).ReadToEnd() } finally { $stream.Dispose() }
	} catch { return $BakePhase }
	foreach ($milestone in $BakePhases.Keys) { if ($text.Contains($milestone)) { $script:BakePhase = $BakePhases[$milestone] } }
	return $BakePhase
}

# --- The broker and the creator's config ------------------------------------------------------------------

# Waits for /health/ready, then compares the address the broker sees with this machine's: the broker opens
# helper ports only to the address it sees. $Hint is the cloud's line on what to do when they differ.
function Test-Broker([string]$Hint) {
	$script:BrokerUrl = Get-BrokerUrl
	Update-Step 'waiting until it is ready ...'
	Wait-BrokerReady $BrokerUrl
	$seen = (Invoke-AdminApi $BrokerUrl $AdminToken 'Get' '/v1/admin/whoami').clientIp
	$mine = $seen
	try { $mine = Get-PublicIp } catch { Write-Log "IP lookup failed: $($_.Exception.Message)" }
	if ($seen -ne $mine) {
		Add-StepWarning "This machine's public address is $mine, so helpers would not accept its connections."
		Add-StepWarning $Hint
	}
	return "sees you as $seen"
}

# With -Yes or without a console nobody is there to sign in: stop with the cloud's Get-LoginMessage.
function Assert-CanSignIn {
	if ($Yes -or -not [Environment]::UserInteractive) { throw (Get-LoginMessage) }
}

# The broker accepts letters, digits, ".", "_", "@" and "-": alice@example.com gets the token user "alice".
function ConvertTo-UserName([string]$Account) {
	return ($Account -split '@')[0] -replace '[^A-Za-z0-9._-]', '-'
}

# Writes the creator's own developer config to $Path, or shows it when $Path is empty; returns where it went.
function Save-CreatorConfig([string]$Path, [string]$Config, [string]$User) {
	if (-not $Path) {
		Write-Host ''
		Write-Host $Config
		return "not written, shown above (token for $User)"
	}
	$replaced = ''
	$server = Get-ConfigServer $Path
	if ($server -and $server -ne $BrokerUrl.TrimEnd('/')) { $replaced = ", replaced $server" }
	Write-BuildConfiguration -Path $Path -Xml $Config
	return "$Path (token for $User$replaced)"
}

# What setup does with the creator's config, decided before a token is minted: 'write', 'show', 'current' (the file
# already uses this install) or 'keep' (it uses another server, switched only when the creator says so). Every
# setup run would otherwise leave another valid token behind and could move a creator's builds to another install.
function Select-CreatorConfig {
	$script:ConfigPath = Select-ConfigPath -EngineDir $EngineDir -Yes:$Yes
	if (-not $ConfigPath) { return 'show' }
	$script:ConfigServer = Get-ConfigServer $ConfigPath
	if (-not $ConfigServer) { return 'write' }
	if ($ConfigServer -eq $BrokerUrl.TrimEnd('/')) { return 'current' }
	if (-not $Yes -and (Read-Host "Your config $ConfigPath uses $ConfigServer. Switch it to this install? [y/N]") -match '^\s*y') { return 'write' }
	return 'keep'
}

# The last steps of setup: the creator's token (as Select-CreatorConfig decides) and the success screen.
function Complete-Setup([string]$CreatorUser) {
	$configAction = Select-CreatorConfig
	Invoke-Step 'Your developer token' {
		switch ($configAction) {
			'current' { 'already set up' }
			'keep' { 'kept your config' }
			default {
				$script:CreatorConfig = Get-DeveloperConfig (New-DeveloperToken -BrokerUrl $BrokerUrl -AdminToken $AdminToken -User $CreatorUser)
				"user $CreatorUser"
			}
		}
	}
	switch ($configAction) {
		'current' { Show-Ready "Your config:  $ConfigPath (already uses this install)" }
		'keep' { Show-Ready "Your config still uses $ConfigServer. To switch: UBACloud.bat token add $CreatorUser -Install $Install" }
		default { Show-Ready "Your config:  $(Save-CreatorConfig $ConfigPath $CreatorConfig $CreatorUser)" }
	}
}

# The summary's yellow line while the install lets helpers take unencrypted shader compiles; none otherwise.
function Get-ShaderWarning {
	if ($AllowUnencryptedShaders) { return "  Shader compiles: allowed WITHOUT encryption $([char]0x2014) shader sources and results cross the internet unprotected" }
}

function Show-Ready([string]$ConfigLine) {
	Write-Host ''
	Write-Host 'UBACloud is ready.' -ForegroundColor Green
	Write-Host "  Broker:       $BrokerUrl"
	Write-Host "  $ConfigLine"
	foreach ($line in Get-ShaderWarning) { Write-Host $line -ForegroundColor Yellow }
	Write-Host 'Next: build as usual. To see the cloud at work: Build.bat <target> Win64 Development -UBAForceRemote'
	Write-Host '  Add a teammate:  UBACloud.bat token add <name>'
	Write-Host '  Status:          UBACloud.bat status'
	Write-Host '  Remove it all:   UBACloud.bat destroy'
}

function Remove-NewInstall {
	Remove-Item -Recurse -Force -Path $WorkDir
	$script:LogPath = $null
	Close-StepLine
	Write-Host "Nothing was created; removed $WorkDir."
}

# --- Token and status ---------------------------------------------------------------------------------------

function Add-Token {
	if (-not $User) { throw 'Usage: token add <user> [-MaxHelpers n] [-TtlHours h]' }
	Assert-UserName $User
	if ($TtlHours) { Assert-Number 'TtlHours' $TtlHours 87600 -Fraction }
	Open-Install 'token'
	Start-Steps ($InstallSteps + 1)
	Get-InstallTools
	Invoke-Step "Creating a token for $User" {
		$script:BrokerUrl = Get-BrokerUrl
		$mint = @{ BrokerUrl = $BrokerUrl; AdminToken = $AdminToken; User = $User }
		if ($MaxHelpers) { $mint.MaxHelpers = [int]$MaxHelpers }
		if ($TtlHours) { $mint.TtlHours = [double]$TtlHours }
		$script:UserConfig = Get-DeveloperConfig (New-DeveloperToken @mint)
		$script:IsCreator = (Get-AccountUser) -eq $User
	}
	if ($IsCreator) {
		Write-Host "Your config: $(Save-CreatorConfig (Select-ConfigPath -EngineDir $EngineDir -Yes:$Yes) $UserConfig $User)"
	} else {
		Write-Host ''
		Write-Host "BuildConfiguration.xml for ${User}: send it privately, it holds their personal token. They save it as"
		Write-Host 'Engine\Saved\UnrealBuildTool\BuildConfiguration.xml in their engine tree and build as usual.'
		Write-Host ''
		Write-Host $UserConfig
	}
	if ($AllowUnencryptedShaders) { Show-ShaderInstructions ([xml]$UserConfig).Configuration.Horde.Pool }
}

# The editor and cook send shader compiles through UbaCoordinatorHorde, which reads neither the server nor the
# token of BuildConfiguration.xml: the URL comes from UE_HORDE_URL and the token from UE_HORDE_TOKEN, used only
# while both are set; [Uba.Provider.Horde] in any Engine ini turns the provider on and names the pool.
function Show-ShaderInstructions([string]$Pool) {
	Write-Host ''
	Write-Host "Shader compiles: this install allows them WITHOUT encryption $([char]0x2014) shader sources and results cross the internet unprotected." -ForegroundColor Yellow
	Write-Host 'To send the editor''s shader compiles here as well, run in cmd.exe, then restart the editor:'
	Write-Host "    setx UE_HORDE_URL $BrokerUrl"
	Write-Host '    setx UE_HORDE_TOKEN <the Token value of the BuildConfiguration.xml>'
	Write-Host 'and add to %LOCALAPPDATA%\Unreal Engine\Engine\Config\UserEngine.ini:'
	Write-Host '    [Uba.Provider.Horde]'
	Write-Host '    Enabled=True'
	Write-Host "    Pool=$Pool"
}

function Remove-Token {
	if (-not $User) { throw 'Usage: token revoke <user>' }
	Assert-UserName $User
	Open-Install 'token'
	Start-Steps ($InstallSteps + 1)
	Get-InstallTools
	Invoke-Step "Revoking every token of $User" { Revoke-DeveloperToken -BrokerUrl (Get-BrokerUrl) -AdminToken $AdminToken -User $User }
}

function Show-Status {
	Open-Install 'status'
	Start-Steps ($InstallSteps + 1)
	Get-InstallTools
	Invoke-Step 'Asking the broker' {
		$script:BrokerUrl = Get-BrokerUrl
		$script:BrokerStatus = Get-BrokerStatus -BrokerUrl $BrokerUrl -AdminToken $AdminToken
	}
	Write-Host ''
	Write-Host "Broker: $BrokerUrl"
	# A broker older than leasesByUser has no such field; then the line is left out.
	$leases = @($BrokerStatus.leasesByUser.PSObject.Properties | Sort-Object Name | ForEach-Object { "$($_.Name) $($_.Value)" })
	if ($leases.Count -gt 0) { Write-Host "Leases: $($leases -join ', ')" }
	if (@($BrokerStatus.helpers).Count -eq 0) {
		Write-Host 'No helpers running.'
		return
	}
	$BrokerStatus.helpers | Format-Table -AutoSize | Out-String | Write-Host
}

# --- Main -----------------------------------------------------------------------------------------------------

# Runs the command and sets $ExitCode for the script's exit; an error ends as one red line and the log path.
function Invoke-CloudCommand {
	$script:ExitCode = 0
	try {
		if (-not $EngineDir) { $script:EngineDir = Get-EngineDir }
		switch ($Command) {
			'setup' { Invoke-Setup }
			'token' {
				if ($Action -eq 'add') { Add-Token }
				elseif ($Action -eq 'revoke') { Remove-Token }
				else { throw "Unknown token action '$Action'; use token add <user> or token revoke <user>." }
			}
			'status' { Show-Status }
			'destroy' { Invoke-Destroy }
			default { throw "Unknown command '$Command'; use setup, token add|revoke, status or destroy." }
		}
	} catch {
		$message = $_.Exception.Message
		Close-StepLine
		Write-Host ''
		Write-Host "UBACloud: $message" -ForegroundColor Red
		if ($LogPath) {
			Write-Log "Stopped: $message"
			Write-Host "Full log: $LogPath"
		}
		$script:ExitCode = 1
	} finally {
		# Also on Ctrl+C.
		if ($Locked) { Unlock-Install $WorkDir }
	}
}
