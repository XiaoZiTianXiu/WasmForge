# Tests for UBACloud.ps1 (dispatch), Infra/Setup/Common.ps1 (helpers of every cloud script) and the cloud
# scripts (gcp-tests.ps1 and aws-tests.ps1, run from here).
# Run:  pwsh -NoProfile -File Infra/Setup/tests/setup-tests.ps1 [-Quick]
#       powershell.exe -NoProfile -ExecutionPolicy Bypass -File <Windows path>\setup-tests.ps1 [-Full]
# No cloud, no network: tools are stubs (tool-stub.ps1/.cmd), the broker is a local HttpListener.
# -Quick skips the end-to-end setups marked Test -Slow; the ones that run the tools as processes (gcloud through
# cmd.exe on Windows) stay. It is the default on Windows PowerShell 5.1, so the 5.1 pass checks compatibility in
# well under a minute; -Full (or UBACLOUD_TEST_FULL=1) runs every test there too. PowerShell 7 runs every test
# unless -Quick.
param(
	[switch]$Quick,
	[switch]$Full
)

$ErrorActionPreference = 'Stop'
$SetupDir = Split-Path -Parent $PSScriptRoot
$ProgramDir = Split-Path -Parent (Split-Path -Parent $SetupDir)
$OnWindows = [Environment]::OSVersion.Platform -eq 'Win32NT'
$QuickRun = $Quick -or ($PSVersionTable.PSVersion.Major -lt 6 -and -not $Full -and $env:UBACLOUD_TEST_FULL -ne '1')

$TestRoot = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ("ubacloud-tests-" + [Guid]::NewGuid().ToString('N').Substring(0, 8)))
$env:UBACLOUD_STUB_LOG = Join-Path $TestRoot 'stub.log'
$env:UBACLOUD_TEST_TOOLS = Join-Path $TestRoot 'tools'
$ProcessToolsDir = Join-Path $TestRoot 'process-tools'
# A local folder as the working directory: cmd.exe (gcloud.cmd stub) warns on a \\wsl.localhost path.
Push-Location $TestRoot

. "$PSScriptRoot/test-helpers.ps1"
. "$SetupDir/Common.ps1"
New-StubTools $env:UBACLOUD_TEST_TOOLS
New-StubTools $ProcessToolsDir -AsProcess
$Downloads = New-Item -ItemType Directory -Path (Join-Path $TestRoot 'downloads')
$Broker = Start-FakeBroker $Downloads

# A developer's own AWS profile would show in the recorded packer calls.
$env:AWS_PROFILE = $null

# --- Read-Value: prompts with defaults --------------------------------------------------------------

Test 'Read-Value returns a given value without asking' {
	$value = Read-Value -Name 'Region' -Value 'us-central1' -Default 'europe-west4'
	Assert-Equal 'us-central1' $value 'value'
	Assert-Equal 0 $script:Prompts.Count 'prompts'
}

Test 'Read-Value shows the default in brackets and uses it on an empty answer' {
	Add-Answer ''
	$value = Read-Value -Name 'Region' -Value '' -Default 'europe-west4'
	Assert-Equal 'europe-west4' $value 'value'
	Assert-Equal 'Region [europe-west4]' $script:Prompts[0] 'prompt'
}

Test 'Read-Value takes the typed answer' {
	Add-Answer 'my-project'
	$value = Read-Value -Name 'Project' -Value $null
	Assert-Equal 'my-project' $value 'value'
	Assert-Equal 'Project' $script:Prompts[0] 'prompt without a default'
}

Test 'Read-Value with -Yes asks nothing and uses the default' {
	$value = Read-Value -Name 'MaxHelpers' -Value '' -Default '4' -Yes
	Assert-Equal '4' $value 'value'
}

Test 'Read-Value with -Yes fails on a missing required value and names the parameter' {
	Assert-Throws { Read-Value -Name 'Project' -Value '' -Yes } '-Project'
}

Test 'Read-Value fails on an empty answer to a required value' {
	Add-Answer ''
	Assert-Throws { Read-Value -Name 'Project' -Value '' } '-Project'
}

# --- Confirm-Step: one confirmation before cost or destroy ------------------------------------------

Test 'Confirm-Step shows the summary and continues on Enter' {
	Add-Answer ''
	$out = Get-Output { Confirm-Step -Summary 'Creates the broker in project p' }
	Assert-Contains $out 'Creates the broker in project p' 'output'
	Assert-Equal 'Continue? [Y/n]' $script:Prompts[0] 'prompt'
}

Test 'Confirm-Step stops on n' {
	Add-Answer 'n'
	Assert-Throws { Confirm-Step -Summary 'Deletes everything' } 'Stopped'
}

Test 'Confirm-Step with -Yes shows the summary and asks nothing' {
	$out = Get-Output { Confirm-Step -Summary 'Creates the broker' -Yes }
	Assert-Contains $out 'Creates the broker' 'output'
	Assert-Equal 0 $script:Prompts.Count 'prompts'
}

Test 'Confirm-Step shows -Warning lines in yellow after the summary, before the question' {
	Add-Answer ''
	$out = Get-Output { Confirm-Step -Summary 'Creates the broker' -Warning 'Mind the gap' }
	Assert-Match $out 'Creates the broker\r?\nMind the gap' 'output'
	Assert-Equal 'Mind the gap' ($script:YellowLines -join '|') 'yellow lines'
	Assert-Equal 'Continue? [Y/n]' $script:Prompts[0] 'prompt'
}

Test 'Confirm-Step -DefaultNo stops on Enter and shows [y/N]' {
	Add-Answer ''
	Assert-Throws { Confirm-Step -Summary 'Deletes everything' -DefaultNo } 'Stopped'
	Assert-Equal 'Continue? [y/N]' $script:Prompts[0] 'prompt'
}

Test 'Confirm-Step -DefaultNo continues only on y' {
	Add-Answer 'y'
	Confirm-Step -Summary 'Deletes everything' -DefaultNo
	Add-Answer 'x'
	Assert-Throws { Confirm-Step -Summary 'Deletes everything' -DefaultNo } 'Stopped'
}

Test 'Confirm-Step -DefaultNo with -Yes asks nothing' {
	Confirm-Step -Summary 'Deletes everything' -DefaultNo -Yes
	Assert-Equal 0 $script:Prompts.Count 'prompts'
}

# --- Steps and the run log -----------------------------------------------------------------------------

# A run log in a fresh folder, as Start-Log opens it for every command.
function Start-TestLog {
	Start-Log -WorkDir (New-TempDir) -Command 'setup'
	return $script:LogPath
}

Test 'Start-Log opens logs/<command>-<yyyyMMdd-HHmmss>.log in the work folder' {
	$dir = New-TempDir
	Start-Log -WorkDir $dir -Command 'destroy'
	Assert-Match $script:LogPath '[\\/]logs[\\/]destroy-\d{8}-\d{6}\.log$' 'log path'
	Assert-True ($script:LogPath.StartsWith($dir)) 'log in the work folder'
	Assert-True (Test-Path $script:LogPath) 'log exists'
}

Test 'Invoke-Step shows a numbered step line with ok and the detail, and logs the step' {
	$log = Start-TestLog
	Start-Steps 9
	$out = Get-Output { Invoke-Step 'Checking permissions' { 'ok-detail' | Out-Null; '94 of 94' } }
	Assert-Match $out '\[1/9\] Checking permissions \.\.\.\s*ok \(94 of 94\)' 'step line'
	Assert-Contains (Get-Content -Raw $log) '[1/9] Checking permissions' 'log'
	$out = Get-Output { Invoke-Step 'Preparing Terraform' { } }
	Assert-Match $out '\[2/9\] Preparing Terraform \.\.\.\s*ok\s*$' 'step line without detail'
}

Test 'Invoke-Step shows warnings in their own lines and fails with failed' {
	Start-TestLog | Out-Null
	Start-Steps 2
	$out = Get-Output { Invoke-Step 'Checking capacity' { Add-StepWarning 'quota C2D_CPUS leaves 24 vCPUs'; 'europe-west4-a' } }
	Assert-Match $out 'Checking capacity \.\.\.\s*warning \(europe-west4-a\)\s+quota C2D_CPUS leaves 24 vCPUs' 'warning'
	$out = Get-Output { try { Invoke-Step 'Creating' { throw 'boom' } } catch { Write-Host "caught $($_.Exception.Message)" } }
	Assert-Match $out '\[2/2\] Creating \.\.\.\s*failed\s+caught boom' 'failure'
}

Test 'Write-Log recreates a deleted log folder instead of failing' {
	$log = Start-TestLog
	Remove-Item -Recurse -Force (Split-Path -Parent $log)
	$out = Get-Output { Write-Log 'after the folder went' }
	Assert-Contains (Get-Content -Raw $log) 'after the folder went' 'log'
	Assert-Equal '' $out.Trim() 'screen'
}

Test 'Write-Log falls back to the screen with one warning when the log cannot be written' {
	$file = Join-Path (New-TempDir) 'not-a-folder'
	Set-Content -Path $file -Value 'x'
	$script:LogPath = Join-Path $file 'logs/setup.log'
	$out = Get-Output { Write-Log 'first'; Write-Log 'second' }
	Assert-Contains $out 'first' 'screen'
	Assert-Contains $out 'second' 'screen'
	Assert-Equal 1 ([regex]::Matches($out, 'cannot write the run log').Count) 'one warning'
}

# --- Install lock: one setup or destroy per install ----------------------------------------------------

Test 'Lock-Install refuses while another live run holds the install and takes over a stale lock' {
	$dir = New-TempDir
	$other = Start-Process -FilePath ([Diagnostics.Process]::GetCurrentProcess().MainModule.FileName) -ArgumentList '-NoProfile', '-Command', 'Start-Sleep 30' -PassThru
	try {
		Set-Content -Path "$dir/lock" -Value "$($other.Id) $($other.StartTime.ToString('o'))"
		Assert-Throws { Lock-Install $dir } "Another UBACloud run (process $($other.Id)"
	} finally { Stop-Process -Id $other.Id -Force }
	$other.WaitForExit()
	Lock-Install $dir
	Assert-Match (Get-Content -Raw "$dir/lock") "^$PID " 'lock taken over'
	Unlock-Install $dir
	Assert-True (-not (Test-Path "$dir/lock")) 'lock removed'
}

Test 'Lock-Install takes over an empty or unreadable lock file' {
	$dir = New-TempDir
	Set-Content -Path "$dir/lock" -Value ''
	Lock-Install $dir
	Assert-Match (Get-Content -Raw "$dir/lock") "^$PID " 'empty lock taken over'
	Set-Content -Path "$dir/lock" -Value 'garbage'
	Lock-Install $dir
	Assert-Match (Get-Content -Raw "$dir/lock") "^$PID " 'unparsable lock taken over'
}

# --- Test seams: only local -----------------------------------------------------------------------------

Test 'Test-LocalUrl accepts only http(s) on localhost or 127.0.0.1' {
	foreach ($url in 'http://localhost:1234', 'https://127.0.0.1', 'http://localhost') { Assert-True (Test-LocalUrl $url) $url }
	foreach ($url in 'https://evil.example', 'http://localhost.evil.example', 'http://127.0.0.1.evil.example/x', 'file:///tmp', '', 'localhost') {
		Assert-True (-not (Test-LocalUrl $url)) "refused: $url"
	}
}

Test 'Get-TestTool honours UBACLOUD_TEST_TOOLS only below the temp folder' {
	Assert-True (Get-TestTool 'terraform') 'stub tools in the temp folder'
	$saved = $env:UBACLOUD_TEST_TOOLS
	$env:UBACLOUD_TEST_TOOLS = $ProgramDir
	try { Assert-Throws { Get-TestTool 'terraform' } 'UBACLOUD_TEST_TOOLS' } finally { $env:UBACLOUD_TEST_TOOLS = $saved }
}

# --- Processes and the bundled .NET ---------------------------------------------------------------------

Test 'Get-DotnetRid picks the bundled SDK folder of the OS and architecture' {
	Assert-Equal 'win-x64' (Get-DotnetRid -Os Windows -Arch X64) 'Windows x64'
	Assert-Equal 'win-arm64' (Get-DotnetRid -Os Windows -Arch Arm64) 'Windows arm64'
	Assert-Equal 'linux-x64' (Get-DotnetRid -Os Linux -Arch X64) 'Linux x64'
	Assert-Equal 'linux-arm64' (Get-DotnetRid -Os Linux -Arch Arm64) 'Linux arm64'
	Assert-Equal 'mac-x64' (Get-DotnetRid -Os MacOS -Arch X64) 'macOS x64'
	Assert-Equal 'mac-arm64' (Get-DotnetRid -Os MacOS -Arch Arm64) 'macOS arm64'
	Assert-Throws { Get-DotnetRid -Os Linux -Arch X86 } 'X86'
}

Test 'Start-ToolProcess writes the output to a file and Stop-ProcessTree ends the whole tree' {
	$dir = New-TempDir
	$env:UBACLOUD_STUB_PIDFILE = Join-Path $dir 'pid'
	$path = Join-Path $TestRoot 'responses.json'
	Set-Content -Path $path -Value '{"rules":[{"Match":"^packer build","Output":"started","Sleep":60}]}'
	$env:UBACLOUD_STUB_RESPONSES = $path
	try {
		# The launcher (packer.cmd on Windows) starts the stub as a child process: the tree must go.
		$process = Start-ToolProcess (Use-ProcessTools { Get-TestTool 'packer' }) @('build', 'a b') (Join-Path $dir 'out.log')
		for ($i = 0; $i -lt 100 -and -not (Test-Path $env:UBACLOUD_STUB_PIDFILE); $i++) { Start-Sleep -Milliseconds 100 }
		$stub = [int](Get-Content $env:UBACLOUD_STUB_PIDFILE)
		Stop-ProcessTree $process
		Start-Sleep -Milliseconds 500
		Assert-True (-not (Get-Process -Id $stub -ErrorAction SilentlyContinue)) 'the stub under the launcher is gone too'
		Assert-Contains (Get-StubLog) 'packer build a b' 'argument with a space kept'
	} finally { $env:UBACLOUD_STUB_PIDFILE = $null }
}

# --- Tools: asked once, downloaded together, pinned by SHA-256 -------------------------------------------

# A tool zip on the local download site; returns its tool entry, pinned to the zip's SHA-256 unless -Sha256.
function New-ToolZip([string]$Name = 'fake', [string]$Sha256) {
	$source = New-TempDir
	Set-Content -Path "$source/$Name.exe" -Value 'not really a program'
	$zip = Join-Path $Downloads "$Name.zip"
	Remove-Item $zip -ErrorAction SilentlyContinue
	Add-Type -AssemblyName System.IO.Compression.FileSystem
	[IO.Compression.ZipFile]::CreateFromDirectory($source, $zip)
	if (-not $Sha256) { $Sha256 = (Get-FileHash -Algorithm SHA256 $zip).Hash.ToLower() }
	return @{ Name = $Name; Title = "Fake $Name"; Version = '1.0'; Exe = "$Name.exe"; SizeMb = 12; Url = "$($Broker.Url)/files/$Name.zip"; Sha256 = $Sha256 }
}

# Runs $Body as on Windows without stub tools, where the script downloads its tools.
function Invoke-AsWindowsDownload([scriptblock]$Body) {
	$saved = $env:UBACLOUD_TEST_TOOLS
	$env:UBACLOUD_TEST_TOOLS = $null
	function Test-WindowsHost { return $true }
	try { return (& $Body) } finally { $env:UBACLOUD_TEST_TOOLS = $saved }
}

Test 'Install-Tool rejects a wrong checksum and leaves nothing behind' {
	$engine = New-TempDir
	$tool = New-ToolZip -Sha256 ('0' * 64)
	Assert-Throws { Install-Tool -Tool $tool -EngineDir $engine } 'SHA-256'
	$left = @(Get-ChildItem "$engine/Saved/UBACloud/tools" -ErrorAction SilentlyContinue)
	Assert-Equal 0 $left.Count 'files left in tools'
}

Test 'Install-Tool extracts a verified download, shows its progress and reuses it later' {
	$engine = New-TempDir
	$tool = New-ToolZip
	$tool.Unpack = 'about 2 minutes'
	$out = Get-Output { Install-Tool -Tool $tool -EngineDir $engine }
	$exe = $script:Result
	Assert-Equal (Join-Path $engine 'Saved/UBACloud/tools/fake-1.0/fake.exe') $exe 'path'
	Assert-True (Test-Path $exe) 'extracted exe exists'
	foreach ($part in 'fake: downloading 12 MB', 'fake: verifying', 'fake: unpacking (about 2 minutes)') { Assert-Contains $out $part 'progress' }
	Remove-Item (Join-Path $Downloads 'fake.zip')
	$tool.Url = "$($Broker.Url)/files/gone.zip"
	Assert-Equal $exe (Install-Tool -Tool $tool -EngineDir $engine) 'reused path'
}

# The AWS CLI for Windows comes as an MSI: its administrative install unpacks the files into a folder, with no
# install, no admin rights and no entry in Windows' installed programs.
Test 'Install-Tool unpacks a verified MSI download with an administrative install and keeps no MSI' {
	$engine = New-TempDir
	$msi = Join-Path $Downloads 'fake.msi'
	Set-Content -Path $msi -Value 'not really an installer'
	$tool = @{ Name = 'fake'; Title = 'Fake'; Version = '2.0'; Exe = 'Amazon/AWSCLIV2/aws.exe'; SizeMb = 48
		Url = "$($Broker.Url)/files/fake.msi"; Sha256 = (Get-FileHash -Algorithm SHA256 $msi).Hash.ToLower() }
	$script:Expanded = @()
	function Expand-Msi([string]$Path, [string]$Destination) {
		$script:Expanded += "$Path|$Destination"
		New-Item -ItemType Directory -Path "$Destination/Amazon/AWSCLIV2" -Force | Out-Null
		Set-Content -Path "$Destination/Amazon/AWSCLIV2/aws.exe" -Value 'exe'
		Copy-Item $Path "$Destination/AWSCLIV2.msi"
	}
	$exe = Install-Tool -Tool $tool -EngineDir $engine
	$dir = Join-Path $engine 'Saved/UBACloud/tools/fake-2.0'
	Assert-Equal (Join-Path $dir 'Amazon/AWSCLIV2/aws.exe') $exe 'path'
	Assert-Equal "$dir.msi|$dir.partial" ($script:Expanded -join ';') 'unpacked into the partial folder'
	Assert-Equal 0 @(Get-ChildItem -Path (Split-Path -Parent $dir) -Recurse -Filter '*.msi').Count 'no MSI left'
	$tool.Sha256 = '0' * 64
	Assert-Throws { Install-Tool -Tool $tool -EngineDir (New-TempDir) } 'SHA-256'
}

Test 'Confirm-ToolDownload asks once for every missing tool with its license, the size and the folder' {
	$engine = New-TempDir
	$tools = @((New-ToolZip 'one'), (New-ToolZip 'two'))
	$tools[0].License = 'Vendor, Example License 1.0'
	Add-Answer ''
	Invoke-AsWindowsDownload { Confirm-ToolDownload -Tools $tools -EngineDir $engine }
	Assert-Equal 1 $script:Prompts.Count 'one question'
	Assert-Equal 'UBACloud needs Fake one (Vendor, Example License 1.0) and Fake two (about 24 MB, only into Engine\Saved\UBACloud\tools, nothing installed system-wide). Download now? [Y/n]' $script:Prompts[0] 'question'
	Add-Answer 'n'
	Assert-Throws { Invoke-AsWindowsDownload { Confirm-ToolDownload -Tools $tools -EngineDir $engine } } 'Stopped'
}

Test 'Confirm-ToolDownload asks nothing with -Yes or when every tool is present' {
	$engine = New-TempDir
	$tools = @((New-ToolZip 'one'), (New-ToolZip 'two'))
	Invoke-AsWindowsDownload { Confirm-ToolDownload -Tools $tools -EngineDir $engine -Yes }
	Invoke-AsWindowsDownload { Get-Tools -Tools $tools -EngineDir $engine } | Out-Null
	Invoke-AsWindowsDownload { Confirm-ToolDownload -Tools $tools -EngineDir $engine }
	Assert-Equal 0 $script:Prompts.Count 'prompts'
}

Test 'Get-Tools downloads all missing tools and returns their paths by name' {
	$engine = New-TempDir
	$tools = @((New-ToolZip 'one'), (New-ToolZip 'two'))
	$paths = Invoke-AsWindowsDownload { Get-Tools -Tools $tools -EngineDir $engine }
	Assert-Equal (Join-Path $engine 'Saved/UBACloud/tools/one-1.0/one.exe') $paths.one 'one'
	Assert-Equal (Join-Path $engine 'Saved/UBACloud/tools/two-1.0/two.exe') $paths.two 'two'
}

Test 'Get-Tools uses the test tool folder; Terraform and Packer are pinned by SHA-256 with a size' {
	$paths = Use-ProcessTools { Get-Tools -Tools @($TerraformTool, $PackerTool) -EngineDir (New-TempDir) }
	Assert-Equal 'terraform.ps1' ([IO.Path]::GetFileName($paths.terraform)) 'terraform stub'
	Assert-Match ([IO.Path]::GetFileName($paths.packer)) '^packer\.(cmd|sh)$' 'packer stub'
	foreach ($tool in $TerraformTool, $PackerTool) {
		Assert-True ($tool.Sha256 -match '^[0-9a-f]{64}$') "$($tool.Name) pin"
		Assert-True ($tool.SizeMb -gt 0) "$($tool.Name) size"
	}
}

# --- Tools from PATH: used when new enough, else the pinned download (Windows) or a clear stop -------------

$PathToolsDir = Join-Path $TestRoot 'path-tools'
New-PathTools $PathToolsDir

# The gcloud entry of Gcp.ps1, read from the script without running it.
function Get-GcloudTool {
	$ast = [Management.Automation.Language.Parser]::ParseFile("$SetupDir/Gcp.ps1", [ref]$null, [ref]$null)
	$assignment = $ast.Find({ param($Node) $Node -is [Management.Automation.Language.AssignmentStatementAst] -and "$($Node.Left)" -eq '$GcloudTool' }, $false)
	return & ([scriptblock]::Create("$($assignment.Right)"))
}

# How the creator's tools answer their version probes; $Extra rules come first and win.
function Get-ProbeRules([hashtable[]]$Extra = @()) {
	return @($Extra) + @(
		@{ Match = '^terraform version -json$'; Output = '{"terraform_version":"1.12.2","platform":"linux_amd64","terraform_outdated":true}' }
		@{ Match = '^packer version$'; Output = 'Packer v1.16.2' }
		@{ Match = '^gcloud version --format=json$'; Output = '{"Google Cloud SDK":"592.0.0","core":"2026.10.30"}' }
	)
}

function Set-StubRules([hashtable[]]$Rules) {
	$path = Join-Path $TestRoot 'responses.json'
	Set-Content -Path $path -Value (ConvertTo-Json -Depth 5 @{ rules = $Rules })
	$env:UBACLOUD_STUB_RESPONSES = $path
}

# A downloadable stand-in for one of the real tools: its name, title and version probe, a local zip.
function New-RealToolZip([hashtable]$Tool) {
	$fake = New-ToolZip $Tool.Name
	foreach ($key in 'Title', 'Short', 'MinVersion', 'Probe', 'VersionPattern') { if ($Tool.ContainsKey($key)) { $fake[$key] = $Tool[$key] } }
	return $fake
}

Test 'Get-Tools takes new enough tools from PATH, asks for and downloads nothing and says what it uses' {
	$engine = New-TempDir
	Set-StubRules (Get-ProbeRules)
	$tools = @($TerraformTool, $PackerTool, (Get-GcloudTool))
	$out = Get-Output { Use-PathTools { Invoke-AsWindowsDownload {
		Confirm-ToolDownload -Tools $tools -EngineDir $engine
		Get-Tools -Tools $tools -EngineDir $engine
	} } }
	$paths = $script:Result
	Assert-Equal 0 $script:Prompts.Count 'prompts'
	foreach ($name in 'terraform', 'packer', 'gcloud') {
		Assert-Equal $PathToolsDir (Split-Path -Parent $paths[$name]) "$name path"
		Assert-Contains $out $paths[$name] 'logged path'
		Assert-Equal 1 @((Get-StubLog) -split "`r?`n" | Where-Object { $_ -like "$name version*" }).Count "$name probed once"
	}
	Assert-True (-not (Test-Path "$engine/Saved/UBACloud/tools")) 'nothing downloaded'
	Assert-Equal 'your Terraform 1.12.2, your Packer 1.16.2, your gcloud' $ToolNote 'step detail'
	Assert-Equal 'gcloud' $ToolCommands.gcloud 'command shown in hints'
}

Test 'Get-Tools downloads the pinned copy on Windows when a PATH tool is too old, unreadable or fails its probe' {
	$engine = New-TempDir
	Set-StubRules @(
		@{ Match = '^terraform version -json$'; Output = '{"terraform_version":"1.5.7"}' }
		@{ Match = '^packer version$'; Output = 'Packer (devel)' }
		@{ Match = '^gcloud version'; Stderr = 'ERROR: gcloud crashed'; Exit = 1 }
	)
	$tools = @((New-RealToolZip $TerraformTool), (New-RealToolZip $PackerTool), (New-RealToolZip (Get-GcloudTool)))
	Add-Answer ''
	$paths = Use-PathTools { Invoke-AsWindowsDownload {
		Confirm-ToolDownload -Tools $tools -EngineDir $engine
		Get-Tools -Tools $tools -EngineDir $engine
	} }
	Assert-Equal 1 $script:Prompts.Count 'one download question'
	foreach ($name in 'terraform', 'packer', 'gcloud') {
		Assert-Equal (Join-Path $engine "Saved/UBACloud/tools/$name-1.0/$name.exe") $paths[$name] "$name path"
	}
	Assert-Equal 'Terraform downloaded, Packer downloaded, gcloud downloaded' $ToolNote 'step detail'
	Assert-Equal $paths.gcloud $ToolCommands.gcloud 'command shown in hints'
	$null = Use-PathTools { Invoke-AsWindowsDownload { Get-Tools -Tools $tools -EngineDir $engine } }
	Assert-Equal 'Terraform ready, Packer ready, gcloud ready' $ToolNote 'step detail of a later run'
}

# The aws entry of Aws.ps1, read from the script without running it.
function Get-AwsTool {
	$ast = [Management.Automation.Language.Parser]::ParseFile("$SetupDir/Aws.ps1", [ref]$null, [ref]$null)
	$assignment = $ast.Find({ param($Node) $Node -is [Management.Automation.Language.AssignmentStatementAst] -and "$($Node.Left)" -eq '$AwsTool' }, $false)
	return & ([scriptblock]::Create("$($assignment.Right)"))
}

Test 'the AWS CLI is a pinned MSI of version 2 and comes from PATH only as version 2' {
	$tool = Get-AwsTool
	Assert-Match $tool.Url "^https://awscli\.amazonaws\.com/AWSCLIV2-$([regex]::Escape($tool.Version))\.msi$" 'versioned MSI'
	Assert-True ($tool.Sha256 -match '^[0-9a-f]{64}$') 'pin'
	Assert-Equal 'Amazon/AWSCLIV2/aws.exe' $tool.Exe 'exe in the unpacked MSI'
	Assert-True ([version]$tool.MinVersion -ge [version]'2.0') 'version 2 at least'
	$engine = New-TempDir
	Set-StubRules @(@{ Match = '^aws --version$'; Output = 'aws-cli/2.31.0 Python/3.13.7 Windows/11 exe/AMD64' })
	$paths = Use-PathTools { Get-Tools -Tools @($tool) -EngineDir $engine }
	Assert-Equal $PathToolsDir (Split-Path -Parent $paths.aws) 'aws from PATH'
	Assert-Equal 'your AWS CLI 2.31.0' $ToolNote 'step detail'
	$script:PathTools = @{}
	Set-StubRules @(@{ Match = '^aws --version$'; Output = 'aws-cli/1.33.0 Python/3.11.4 Windows/10 botocore/1.34.0' })
	$fake = New-RealToolZip $tool
	$paths = Use-PathTools { Invoke-AsWindowsDownload { Get-Tools -Tools @($fake) -EngineDir $engine } }
	Assert-Equal (Join-Path $engine 'Saved/UBACloud/tools/aws-1.0/aws.exe') $paths.aws 'version 1 on PATH: the pinned download'
}

Test 'Get-Tools outside Windows stops with the version to install when the PATH tool is too old' {
	Set-StubRules (Get-ProbeRules @(@{ Match = '^terraform version -json$'; Output = '{"terraform_version":"1.5.7"}' }))
	function Test-WindowsHost { return $false }
	Use-PathTools { Assert-Throws { Get-Tools -Tools @($TerraformTool) -EngineDir (New-TempDir) } "install Terraform $($TerraformTool.MinVersion) or later" }
}

Test 'the minimum Terraform and Packer versions match what the Terraform modules and the Packer template require' {
	$terraform = @(Get-ChildItem -Path "$ProgramDir/Infra/Terraform" -Recurse -Filter '*.tf' | Select-String -Pattern 'required_version\s*=\s*">=\s*([0-9.]+)"' |
		ForEach-Object { $_.Matches[0].Groups[1].Value } | Sort-Object -Unique)
	Assert-Equal 1 $terraform.Count "one Terraform minimum ($($terraform -join ', '))"
	Assert-Equal $terraform[0] $TerraformTool.MinVersion 'Terraform minimum'
	# The template names no Packer version; the plugins' needs are not published, so the pinned minor is the minimum.
	$packer = [regex]::Match((Get-Content -Raw "$ProgramDir/Infra/Packer/helper.pkr.hcl"), 'required_version\s*=\s*">=\s*([0-9.]+)"')
	$expected = (($PackerTool.Version -split '\.')[0..1]) -join '.'
	if ($packer.Success) { $expected = $packer.Groups[1].Value }
	Assert-Equal $expected $PackerTool.MinVersion 'Packer minimum'
}

# Opt-in, because it needs the internet: catches a pinned URL that does not exist (acceptance finding 3).
if ($env:UBACLOUD_TEST_NETWORK -eq '1') {
	Test 'every pinned tool URL in the setup scripts answers' {
		$urls = @(Get-ChildItem -Path $SetupDir -Filter '*.ps1' | Select-String -Pattern "Url = '(https://[^']+\.zip)'" | ForEach-Object { $_.Matches[0].Groups[1].Value })
		Assert-True ($urls.Count -ge 3) "pinned URLs found: $($urls -join ', ')"
		foreach ($url in $urls) {
			$response = Invoke-WebRequest -Uri $url -Method Head -UseBasicParsing -TimeoutSec 60
			Assert-Equal 200 $response.StatusCode $url
		}
	}
} else {
	Write-Host 'SKIP every pinned tool URL in the setup scripts answers (set UBACLOUD_TEST_NETWORK=1)'
}

# --- Invoke-Tool: tool output goes to the run log ---------------------------------------------------

Test 'Invoke-Tool writes the command line and the output to the log and nothing to the screen' {
	$log = Start-TestLog
	$env:UBACLOUD_STUB_PRINT = 'Apply complete'
	$env:UBACLOUD_STUB_STDERR = 'Quota project notice'
	$out = Get-Output { Invoke-Tool (Get-TestTool 'terraform') @('apply', '-auto-approve') }
	Assert-Contains (Get-StubLog) 'terraform apply -auto-approve' 'recorded call'
	$text = Get-Content -Raw $log
	foreach ($part in '> terraform apply -auto-approve', 'Apply complete', 'Quota project notice') { Assert-Contains $text $part 'log' }
	Assert-Equal '' $out.Trim() 'screen'
	Assert-Equal $null $script:Result 'return value'
}

Test 'Invoke-Tool with -Verbose also shows the command line and the output' {
	Start-TestLog | Out-Null
	$env:UBACLOUD_STUB_PRINT = 'Apply complete'
	$VerbosePreference = 'Continue'
	try { $out = Get-Output { Invoke-Tool (Get-TestTool 'terraform') @('apply') } } finally { $VerbosePreference = 'SilentlyContinue' }
	Assert-Contains $out '> terraform apply' 'screen'
	Assert-Contains $out 'Apply complete' 'screen'
}

# This test and the next run gcloud as a process (through cmd.exe on Windows) and once in this process.
Test 'Invoke-Tool fails on a non-zero exit with the tool name and the last lines of its output' {
	Start-TestLog | Out-Null
	$env:UBACLOUD_STUB_PRINT = 'Error: quota exceeded'
	$env:UBACLOUD_STUB_EXIT = '3'
	Use-ProcessTools {
		Assert-Throws { Invoke-Tool (Get-TestTool 'gcloud') @('services', 'enable', 'x') } 'gcloud failed with exit code 3'
		Assert-Throws { Invoke-Tool (Get-TestTool 'gcloud') @('services', 'enable', 'x') } 'Error: quota exceeded'
	}
	Assert-Throws { Invoke-Tool (Get-TestTool 'gcloud') @('services', 'enable', 'x') } 'gcloud failed with exit code 3'
}

Test 'Invoke-Tool -Capture returns the output, logs the command and stderr but never the output' {
	foreach ($tools in $ProcessToolsDir, $env:UBACLOUD_TEST_TOOLS) {
		$log = Start-TestLog
		$env:UBACLOUD_STUB_PRINT = 'captured-value'
		$env:UBACLOUD_STUB_STDERR = 'Updated property [core/project].'
		$out = Get-Output { Invoke-Tool (Get-ChildItem -Path $tools -Filter 'gcloud.*').FullName @('config', 'get', 'account') -Capture }
		Assert-Equal 'captured-value' $script:Result "returned output ($tools)"
		Assert-NotContains $out 'captured-value' 'screen'
		$text = Get-Content -Raw $log
		Assert-Contains $text '> gcloud config get account' 'log'
		Assert-Contains $text 'Updated property' 'log'
		Assert-NotContains $text 'captured-value' 'log'
	}
}

Test 'Invoke-Tool -Progress sees every output line' {
	Start-TestLog | Out-Null
	$env:UBACLOUD_STUB_PRINT = 'module.x: Creation complete after 2s'
	$script:Seen = @()
	Invoke-Tool (Get-TestTool 'terraform') @('apply') -Progress { param($Line) $script:Seen += $Line }
	Assert-Equal 'module.x: Creation complete after 2s' ($script:Seen -join '|') 'lines seen'
}

# --- Broker: readiness and the token API --------------------------------------------------------------

Test 'Wait-BrokerReady returns when /health/ready answers' {
	Wait-BrokerReady -BrokerUrl $Broker.Url -TimeoutSeconds 5
	Assert-Contains ($Broker.Log -join "`n") 'GET /health/ready' 'broker log'
}

Test 'Wait-BrokerReady gives up after the timeout' {
	$probe = New-Object System.Net.Sockets.TcpListener ([Net.IPAddress]::Loopback, 0)
	$probe.Start(); $port = $probe.LocalEndpoint.Port; $probe.Stop()
	# It retries every 2 seconds; a tenth of that here keeps the test short. 127.0.0.1, because Windows takes
	# 2 seconds to report a refused connection, on localhost twice (IPv6, then IPv4).
	function Start-Sleep { [Threading.Thread]::Sleep(200) }
	Assert-Throws { Wait-BrokerReady -BrokerUrl "http://127.0.0.1:$port" -TimeoutSeconds 1 } 'not ready'
}

$AdminToken = { Invoke-Tool (Get-TestTool 'gcloud') @('secrets', 'versions', 'access', 'latest') -Capture }

Test 'New-DeveloperToken mints with the admin token in the header only and never shows it' {
	$env:UBACLOUD_STUB_PRINT = 'test-admin-secret'
	$Broker.Log.Clear()
	$out = Get-Output { New-DeveloperToken -BrokerUrl $Broker.Url -AdminToken $AdminToken -User 'alice' -MaxHelpers 2 }
	Assert-Equal 'dev-token-for-alice' $script:Result 'token'
	$request = $Broker.Log -join "`n"
	Assert-Contains $request 'POST /v1/admin/tokens auth=ok' 'request'
	Assert-Contains $request '"maxHelpers":2' 'request body'
	Assert-NotContains $request 'test-admin-secret' 'request body'
	Assert-NotContains $out 'test-admin-secret' 'output'
	Assert-NotContains (Get-StubLog) 'test-admin-secret' 'recorded command lines'
}

Test 'New-DeveloperToken leaves maxHelpers out when not given (the install limit applies)' {
	$env:UBACLOUD_STUB_PRINT = 'test-admin-secret'
	$Broker.Log.Clear()
	New-DeveloperToken -BrokerUrl "$($Broker.Url)/" -AdminToken $AdminToken -User 'bob' | Out-Null
	Assert-NotContains ($Broker.Log -join "`n") 'maxHelpers' 'request body'
}

Test 'New-DeveloperToken fails with a wrong admin token and does not show it' {
	$env:UBACLOUD_STUB_PRINT = 'wrong-secret'
	$out = Get-Output { try { New-DeveloperToken -BrokerUrl $Broker.Url -AdminToken $AdminToken -User 'carol' } catch { Write-Host $_.Exception.Message } }
	Assert-Contains $out '401' 'error'
	Assert-NotContains $out 'wrong-secret' 'error'
}

Test 'Revoke-DeveloperToken posts to the revoke route' {
	$env:UBACLOUD_STUB_PRINT = 'test-admin-secret'
	$Broker.Log.Clear()
	Revoke-DeveloperToken -BrokerUrl $Broker.Url -AdminToken $AdminToken -User 'alice'
	Assert-Contains ($Broker.Log -join "`n") 'POST /v1/admin/tokens/alice/revoke auth=ok' 'request'
}

Test 'Get-BrokerStatus returns the status object' {
	$env:UBACLOUD_STUB_PRINT = 'test-admin-secret'
	$status = Get-BrokerStatus -BrokerUrl $Broker.Url -AdminToken $AdminToken
	Assert-Equal 'h1' $status.helpers[0].name 'helper name'
	Assert-Equal 1 $status.states.Idle 'idle count'
}

# --- BuildConfiguration.xml ---------------------------------------------------------------------------

$UbtConfig = @'
<?xml version="1.0" encoding="utf-8" ?>
<Configuration xmlns="https://www.unrealengine.com/BuildConfiguration">
  <UnrealBuildAccelerator><bUseCrypto>true</bUseCrypto></UnrealBuildAccelerator>
  <Horde>
    <Server>https://ubacloud-dev-1.europe-west4.run.app</Server>
    <Token>dev-token</Token>
    <Pool>ubacloud</Pool>
  </Horde>
</Configuration>
'@

function Get-BuildConfigurationPath([string]$EngineDir) { return Get-TreeConfigPath $EngineDir }

Test 'Write-BuildConfiguration creates the file without a BOM' {
	$engine = New-TempDir
	Write-BuildConfiguration -Path (Get-BuildConfigurationPath $engine) -Xml $UbtConfig
	$path = Get-BuildConfigurationPath $engine
	$bytes = [IO.File]::ReadAllBytes($path)
	Assert-True ($bytes[0] -eq [byte][char]'<') 'starts with < (no BOM)'
	$xml = [xml](Get-Content -Raw $path)
	Assert-Equal 'dev-token' $xml.Configuration.Horde.Token 'token'
}

Test 'Write-BuildConfiguration keeps unrelated settings and replaces only ours' {
	$engine = New-TempDir
	$path = Get-BuildConfigurationPath $engine
	New-Item -ItemType Directory -Path (Split-Path $path) -Force | Out-Null
	Set-Content -Path $path -Value @'
<?xml version="1.0" encoding="utf-8" ?>
<Configuration xmlns="https://www.unrealengine.com/BuildConfiguration">
  <BuildConfiguration><bAllowXGE>false</bAllowXGE></BuildConfiguration>
  <Horde><Server>https://old.example</Server><Token>old</Token><MaxCores>64</MaxCores></Horde>
</Configuration>
'@
	Write-BuildConfiguration -Path (Get-BuildConfigurationPath $engine) -Xml $UbtConfig
	$xml = [xml](Get-Content -Raw $path)
	Assert-Equal 'false' $xml.Configuration.BuildConfiguration.bAllowXGE 'unrelated element'
	Assert-Equal '64' $xml.Configuration.Horde.MaxCores 'unrelated Horde setting'
	Assert-Equal 'dev-token' $xml.Configuration.Horde.Token 'token'
	Assert-Equal 1 @($xml.Configuration.Horde.Server).Count 'one Server'
	Assert-Equal 'true' $xml.Configuration.UnrealBuildAccelerator.bUseCrypto 'crypto'
}

Test 'Remove-BuildConfiguration removes our Horde entry and keeps the rest' {
	$engine = New-TempDir
	$path = Get-BuildConfigurationPath $engine
	New-Item -ItemType Directory -Path (Split-Path $path) -Force | Out-Null
	Set-Content -Path $path -Value '<Configuration xmlns="https://www.unrealengine.com/BuildConfiguration"><BuildConfiguration><bAllowXGE>false</bAllowXGE></BuildConfiguration></Configuration>'
	Write-BuildConfiguration -Path (Get-BuildConfigurationPath $engine) -Xml $UbtConfig
	Remove-BuildConfiguration -Path (Get-BuildConfigurationPath $engine) -BrokerUrl 'https://ubacloud-dev-1.europe-west4.run.app/'
	$text = Get-Content -Raw $path
	Assert-NotContains $text 'dev-token' 'file'
	Assert-NotContains $text '<Horde' 'file'
	Assert-Contains $text 'bAllowXGE' 'file'
}

Test 'Remove-BuildConfiguration leaves another broker''s entry alone' {
	$engine = New-TempDir
	Write-BuildConfiguration -Path (Get-BuildConfigurationPath $engine) -Xml $UbtConfig
	Remove-BuildConfiguration -Path (Get-BuildConfigurationPath $engine) -BrokerUrl 'https://other.example'
	Assert-Contains (Get-Content -Raw (Get-BuildConfigurationPath $engine)) 'dev-token' 'file'
}

Test 'Select-ConfigPath offers this tree (default), all engine trees of the user, or showing only' {
	$engine = New-TempDir
	$saved = $env:APPDATA
	$env:APPDATA = New-TempDir
	try {
		Add-Answer ''
		$out = Get-Output { Select-ConfigPath -EngineDir $engine }
		Assert-Equal (Get-TreeConfigPath $engine) $script:Result 'default'
		Assert-Contains $out "[1] This engine tree: $(Get-TreeConfigPath $engine)   (default)" 'choice 1'
		Assert-Contains $out "[2] All your engine trees: $([IO.Path]::Combine($env:APPDATA, 'Unreal Engine', 'UnrealBuildTool', 'BuildConfiguration.xml'))" 'choice 2'
		Assert-Contains $out "[3] Don't write it, just show it" 'choice 3'
		Assert-Equal 'Choice [1]' $script:Prompts[0] 'prompt'
		Add-Answer '2'
		Assert-Equal ([IO.Path]::Combine($env:APPDATA, 'Unreal Engine', 'UnrealBuildTool', 'BuildConfiguration.xml')) (Select-ConfigPath -EngineDir $engine) 'choice 2'
		Add-Answer '3'
		Assert-Equal '' "$(Select-ConfigPath -EngineDir $engine)" 'choice 3'
		$script:Prompts.Clear()
		Assert-Equal (Get-TreeConfigPath $engine) (Select-ConfigPath -EngineDir $engine -Yes) '-Yes'
		Assert-Equal 0 $script:Prompts.Count 'prompts with -Yes'
	} finally { $env:APPDATA = $saved }
}

# --- Installs -----------------------------------------------------------------------------------------

Test 'Select-Install picks the only install and ignores the tools folder' {
	$tree = New-TestTree
	New-Install $tree 'dev' 'Stub'
	New-Item -ItemType Directory -Path "$($tree.EngineDir)/Saved/UBACloud/tools" | Out-Null
	Assert-Equal 'dev' (Select-Install -EngineDir $tree.EngineDir -Install '') 'install'
	Assert-Equal 0 $script:Prompts.Count 'prompts'
}

Test 'Select-Install asks when there are several' {
	$tree = New-TestTree
	New-Install $tree 'dev' 'Stub'
	New-Install $tree 'prod' 'Stub'
	Add-Answer 'prod'
	Assert-Equal 'prod' (Select-Install -EngineDir $tree.EngineDir -Install '') 'install'
	Assert-Contains $script:Prompts[0] 'dev, prod' 'prompt'
}

Test 'Select-Install with -Yes and several installs fails and lists them' {
	$tree = New-TestTree
	New-Install $tree 'dev' 'Stub'
	New-Install $tree 'prod' 'Stub'
	Assert-Throws { Select-Install -EngineDir $tree.EngineDir -Install '' -Yes } 'dev, prod'
}

Test 'Select-Install rejects an unknown -Install and fails when none exists' {
	$tree = New-TestTree
	Assert-Throws { Select-Install -EngineDir $tree.EngineDir -Install '' } 'setup'
	New-Install $tree 'dev' 'Stub'
	Assert-Throws { Select-Install -EngineDir $tree.EngineDir -Install 'nope' } 'nope'
}

$GcpInstallJson = '{"cloud":"gcp","project":"my-project","region":"europe-west4","zone":"europe-west4-a","allowUnencryptedShaders":false}'

Test 'Get-InstallCloud reads the cloud from install.json; one without "cloud" is unknown' {
	$tree = New-TestTree
	New-Install $tree 'a1' 'aws'
	New-Install $tree 'g1' -Json $GcpInstallJson
	New-Install $tree 'old' -Json '{"project":"my-project","region":"europe-west4","zone":"europe-west4-a"}'
	New-Install $tree 'half'
	$clouds = foreach ($name in 'a1', 'g1', 'old', 'half', 'none') { Get-InstallCloud $tree.EngineDir $name }
	Assert-Equal 'aws|gcp|unknown||' (@($clouds) -join '|') 'clouds'
}

Test 'token, status and destroy stop on an install.json without "cloud"; setup may record it' {
	$tree = New-TestTree
	New-Install $tree 'old' -Json '{"project":"my-project","region":"europe-west4","zone":"europe-west4-a"}'
	$message = "Install 'old' has no cloud recorded; run setup <cloud> -Install old again."
	Assert-Throws { Select-Install -EngineDir $tree.EngineDir -Install 'old' -Cloud 'gcp' } $message
	Assert-Throws { Select-Install -EngineDir $tree.EngineDir -Install '' -Cloud 'aws' } $message
	Assert-Throws { Select-Install -EngineDir $tree.EngineDir -Install '' } $message
	Assert-InstallCloud $tree.EngineDir 'old' 'gcp'
	$run = Invoke-Root $tree @('status')
	Assert-Equal 1 $run.Code 'status exit code'
	Assert-Contains $run.Output $message 'status message'
	Assert-NoStubCall '^cloud '
}

Test 'Select-Install with a cloud lists and picks only that cloud''s installs' {
	$tree = New-TestTree
	New-Install $tree 'dev' -Json $GcpInstallJson
	New-Install $tree 'aws' 'aws'
	Assert-Equal 'aws' (Select-Install -EngineDir $tree.EngineDir -Install '' -Cloud 'aws') 'the only AWS install'
	Assert-Equal 0 $script:Prompts.Count 'prompts'
	New-Install $tree 'prod' 'aws'
	Add-Answer 'prod'
	Assert-Equal 'prod' (Select-Install -EngineDir $tree.EngineDir -Install '' -Cloud 'aws') 'picked'
	Assert-Equal 'Install (aws, prod)' $script:Prompts[0] 'prompt'
	Assert-Equal 'dev' (Select-Install -EngineDir $tree.EngineDir -Install '' -Cloud 'gcp') 'the only Google Cloud install'
}

Test 'Select-Install with a cloud refuses another cloud''s install and names the install to use' {
	$tree = New-TestTree
	New-Install $tree 'dev' -Json $GcpInstallJson
	Assert-Throws { Select-Install -EngineDir $tree.EngineDir -Install 'dev' -Cloud 'aws' } "Install 'dev' is a Google Cloud install. Use -Install <other name> for AWS, for example -Install aws."
	New-Install $tree 'dev' 'aws'
	Assert-Throws { Select-Install -EngineDir $tree.EngineDir -Install 'dev' -Cloud 'gcp' } "Install 'dev' is an AWS install. Use -Install <other name> for Google Cloud, for example -Install gcp."
}

# --- UBACloud.ps1: dispatch to the cloud script ------------------------------------------------------

Test 'setup passes the command, options, -Yes and -Verbose to the cloud script' {
	$tree = New-TestTree
	$run = Invoke-Root $tree @('setup', 'stub', '-Project', 'p1', '-Install', 'dev', '-Yes', '-Verbose') -Process
	Assert-Equal 0 $run.Code "exit code; output: $($run.Output)"
	$log = Get-StubLog
	Assert-Contains $log 'cloud setup action= user= project=p1 maxHelpers= install=dev yes=True verbose=True' 'cloud call'
	Assert-Contains $log "engine=$($tree.EngineDir)" 'engine dir'
	Assert-True (-not (Test-Path "$($tree.EngineDir)/Saved/UBACloud/dev")) 'the dispatcher writes nothing; the cloud script records its cloud'
}

# A creator types the switch at cmd.exe; -File hands "-Name:$false" on as "-Name" and "$false" (Windows PowerShell)
# or "False" (PowerShell 7), and an interactive & as "-Name:" and False.
Test 'setup passes -AllowUnencryptedShaders on as a switch, and -AllowUnencryptedShaders:$false as off' {
	$tree = New-TestTree
	foreach ($case in @(@{ Arguments = @('-AllowUnencryptedShaders'); Want = 'True' }, @{ Arguments = @('-AllowUnencryptedShaders:$false'); Want = 'False' },
		@{ Arguments = @('-AllowUnencryptedShaders:'); Want = 'False'; Value = $false }, @{ Arguments = @(); Want = 'unset' })) {
		Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
		$arguments = @('setup', 'stub', '-Yes') + $case.Arguments
		if ($case.ContainsKey('Value')) {
			& $tree.Script setup stub -Yes '-AllowUnencryptedShaders:' $case.Value 6>&1 | Out-Null
			$code = $LASTEXITCODE
		} else {
			$run = Invoke-Root $tree $arguments -Process
			$code = $run.Code
		}
		Assert-Equal 0 $code "exit code for $($case.Arguments -join ' ')"
		Assert-Contains (Get-StubLog) " shaders=$($case.Want)" "cloud call for <$($case.Arguments -join ' ')>"
	}
}

Test 'setup without a cloud explains and asks only the cloud; the install is dev unless -Install' {
	$tree = New-TestTree
	$run = Invoke-Root $tree @('setup') @('') -Process
	Assert-Equal 0 $run.Code "exit code; output: $($run.Output)"
	Assert-Contains (Get-StubLog) 'cloud setup action= user= project= maxHelpers= install=dev yes=False verbose=False' 'cloud call'
	Assert-Contains $run.Output 'Which cloud should UBACloud use? Available: Stub' 'explaining line'
	Assert-NotContains $run.Output 'Install' 'no install question'
}

Test 'setup without -Install hands dev to the cloud script even when dev is another cloud''s install' {
	$tree = New-TestTree
	New-Install $tree 'dev' -Json $GcpInstallJson
	$run = Invoke-Root $tree @('setup', 'stub', '-Yes')
	Assert-Equal 0 $run.Code "exit code; output: $($run.Output)"
	Assert-Contains (Get-StubLog) 'cloud setup action= user= project= maxHelpers= install=dev yes=True' 'cloud call'
}

Test 'setup with an invalid or reserved install name fails and creates no install folder' {
	$tree = New-TestTree
	foreach ($name in 'my_install', 'tools', 'x', 'Dev', 'dev-') {
		$run = Invoke-Root $tree @('setup', 'stub', '-Install', $name, '-Yes')
		Assert-Equal 1 $run.Code "exit code for '$name'"
		Assert-Contains $run.Output "Install '$name'" "message for '$name'"
		Assert-True (-not (Test-Path "$($tree.EngineDir)/Saved/UBACloud/$name")) "no folder for '$name'"
	}
	Assert-NoStubCall '^cloud '
}

Test 'Test-InstallName accepts the module rule and refuses the tools folder' {
	foreach ($name in 'dev', 'useast', 'a1', 'team-2-build-x') { Test-InstallName $name }
	foreach ($name in 'tools', 'd', 'Dev', '1dev', 'dev-', 'dev_x', 'abcdefghijklmno') { Assert-Throws { Test-InstallName $name } "Install '$name'" }
}

Test 'setup with an unknown cloud fails and lists the clouds' {
	$tree = New-TestTree
	$run = Invoke-Root $tree @('setup', 'nimbus', '-Yes')
	Assert-Equal 1 $run.Code 'exit code'
	Assert-Contains $run.Output 'Stub' 'output'
}

Test 'setup azure points to the manual steps in Infra/Setup/Azure.md and fails' {
	$tree = New-TestTree
	$run = Invoke-Root $tree @('setup', 'azure', '-Yes')
	Assert-Equal 1 $run.Code 'exit code'
	Assert-Contains $run.Output 'Azure: not tested yet; follow Infra/Setup/Azure.md' 'output'
	Assert-NoStubCall '^cloud '
	Assert-True (-not (Test-Path "$($tree.EngineDir)/Saved/UBACloud/dev")) 'no install folder'
}

Test 'token add passes its words and options to the cloud remembered for the only install' {
	$tree = New-TestTree
	New-Install $tree 'dev' 'Stub'
	$run = Invoke-Root $tree @('token', 'add', 'bob', '-MaxHelpers', '2')
	Assert-Equal 0 $run.Code "exit code; output: $($run.Output)"
	Assert-Contains (Get-StubLog) 'cloud token action=add user=bob project= maxHelpers=2 install=dev yes=False verbose=False' 'cloud call'
}

Test 'status with several installs and -Yes fails without -Install and works with it' {
	$tree = New-TestTree
	New-Install $tree 'dev' 'Stub'
	New-Install $tree 'prod' 'Stub'
	$run = Invoke-Root $tree @('status', '-Yes')
	Assert-Equal 1 $run.Code 'exit code without -Install'
	Assert-Contains $run.Output 'dev, prod' 'output'
	$run = Invoke-Root $tree @('status', '-Install', 'prod', '-Yes')
	Assert-Equal 0 $run.Code "exit code with -Install; output: $($run.Output)"
	Assert-Contains (Get-StubLog) 'cloud status action= user= project= maxHelpers= install=prod yes=True verbose=False' 'cloud call'
}

Test 'the cloud script''s exit code is passed through' {
	$tree = New-TestTree
	New-Install $tree 'dev' 'Stub'
	$env:UBACLOUD_STUB_CLOUD_EXIT = '3'
	$run = Invoke-Root $tree @('destroy', '-Yes') -Process
	Assert-Equal 3 $run.Code 'exit code'
}

Test 'help lists the commands; an unknown command fails' {
	$tree = New-TestTree
	$run = Invoke-Root $tree @('help')
	Assert-Equal 0 $run.Code 'help exit code'
	foreach ($word in 'setup', 'token add', 'token revoke', 'status', 'destroy', '-Yes', '(gcp or aws; azure: Infra/Setup/Azure.md)') { Assert-Contains $run.Output $word 'help' }
	$run = Invoke-Root $tree @('frobnicate')
	Assert-Equal 1 $run.Code 'unknown command exit code'
}

Test 'the scripts creators read name no internal tracking references' {
	$files = @(Get-Item "$ProgramDir/UBACloud.ps1", "$ProgramDir/UBACloud.bat") + @(Get-ChildItem -Path $SetupDir -Filter '*.ps1') +
		@(Get-ChildItem -Path "$ProgramDir/Infra/Terraform/modules" -Recurse -Filter '*.tf')
	foreach ($hit in $files | Select-String -Pattern '\bT\d{1,2}\b|\(T\d|#\d{1,2}\b|owner decision|plan decision|review fix') {
		throw "internal reference in $($hit.Filename):$($hit.LineNumber): $($hit.Line.Trim())"
	}
}

if ($OnWindows) {
	Test 'UBACloud.bat runs the script and passes the exit code through' {
		$tree = New-TestTree
		New-Install $tree 'dev' 'Stub'
		$env:UBACLOUD_STUB_CLOUD_EXIT = '4'
		Push-Location ([IO.Path]::GetTempPath())
		try {
			$ErrorActionPreference = 'Continue'
			& cmd.exe /c "`"$($tree.Program)\UBACloud.bat`" status -Yes" 2>&1 | Out-Null
			Assert-Equal 4 $LASTEXITCODE 'exit code'
		} finally { Pop-Location }
		Assert-Contains (Get-StubLog) 'cloud status' 'cloud call'
	}
}

. "$PSScriptRoot/gcp-tests.ps1"
. "$PSScriptRoot/aws-tests.ps1"

$Broker.Listener.Stop()
Pop-Location
Remove-Item -Recurse -Force $TestRoot -ErrorAction SilentlyContinue
Complete-Tests
