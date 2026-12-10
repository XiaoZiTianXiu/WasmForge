# Tiny test kit for setup-tests.ps1: no Pester, because Windows PowerShell 5.1 ships Pester 3 and
# PowerShell 7 has none, and the tests must run unchanged on both.

$script:Passed = 0
$script:Failed = @()
$script:Skipped = 0

# -Slow marks a test that runs a whole command (seconds each on Windows PowerShell 5.1): a quick run
# ($QuickRun, see setup-tests.ps1) skips it.
function Test([string]$Name, [scriptblock]$Body, [switch]$Slow) {
	if ($Slow -and $QuickRun) {
		$script:Skipped++
		return
	}
	# Global as well: inside Read-Host, $script: is the scope of the script that asked (e.g. Gcp.ps1).
	$script:Answers = $global:TestAnswers = New-Object System.Collections.Queue
	$script:Prompts = $global:TestPrompts = New-Object System.Collections.ArrayList
	Set-Content -Path $env:UBACLOUD_STUB_LOG -Value $null
	$env:UBACLOUD_STUB_PRINT = $null
	$env:UBACLOUD_STUB_STDERR = $null
	$env:UBACLOUD_STUB_EXIT = '0'
	$env:UBACLOUD_STUB_CLOUD_EXIT = '0'
	$env:UBACLOUD_STUB_RESPONSES = $null
	$env:UBACLOUD_STUB_MISSING_PERMISSIONS = $null
	# Common.ps1 state: no run log, no step counter left over from the previous test.
	$script:LogPath = $null
	$script:StepNumber = 0
	$script:StepTotal = 0
	$script:PathTools = @{}
	try {
		& $Body
		$script:Passed++
		Write-Host "PASS $Name"
	} catch {
		$script:Failed += $Name
		Write-Host "FAIL $Name`n     $($_.Exception.Message)" -ForegroundColor Red
	}
}

function Complete-Tests {
	Write-Host ''
	$skipped = ''
	if ($script:Skipped) { $skipped = ", $script:Skipped slow tests skipped (quick run; -Full runs them)" }
	Write-Host "PowerShell $($PSVersionTable.PSVersion): $script:Passed passed, $($script:Failed.Count) failed$skipped"
	if ($script:Failed.Count) { exit 1 }
	exit 0
}

function Assert-True($Condition, [string]$Message) {
	if (-not $Condition) { throw $Message }
}

function Assert-Equal($Expected, $Actual, [string]$What) {
	if ("$Expected" -cne "$Actual") { throw "${What}: expected <$Expected>, got <$Actual>" }
}

function Assert-Contains([string]$Text, [string]$Part, [string]$What) {
	if (-not $Text.Contains($Part)) { throw "$What should contain <$Part>, was:`n$Text" }
}

function Assert-NotContains([string]$Text, [string]$Part, [string]$What) {
	if ($Text.Contains($Part)) { throw "$What must not contain <$Part>, was:`n$Text" }
}

function Assert-Throws([scriptblock]$Body, [string]$Part) {
	try { & $Body } catch {
		Assert-Contains $_.Exception.Message $Part 'error message'
		return
	}
	throw "expected an error containing <$Part>"
}

# Read-Host stand-in: a function wins over the cmdlet of the same name, so Common.ps1 needs no test hook.
# Answers are queued per test; a prompt without a queued answer fails the test ("asks nothing").
function global:Read-Host([string]$Prompt) {
	[void]$global:TestPrompts.Add($Prompt)
	if ($global:TestAnswers.Count -eq 0) { throw "unexpected prompt: $Prompt" }
	return $global:TestAnswers.Dequeue()
}

function Add-Answer([string[]]$Answers) {
	foreach ($answer in $Answers) { $script:Answers.Enqueue($answer) }
}

# Runs $Body and returns everything it wrote to any stream as one string; the result goes to $script:Result, the
# lines Write-Host wrote in yellow to $script:YellowLines. Wide, because Windows PowerShell 5.1 wraps Out-String at
# the console width.
function Get-Output([scriptblock]$Body) {
	$script:Result = $null
	$script:YellowLines = $global:TestYellowLines = New-Object Collections.ArrayList
	return (& { $script:Result = & $Body } *>&1 | ForEach-Object {
		if ($_ -is [Management.Automation.InformationRecord] -and "$($_.MessageData.ForegroundColor)" -eq 'Yellow') {
			[void]$global:TestYellowLines.Add("$($_.MessageData)")
		}
		$_
	} | Out-String -Width 4096)
}

function Get-StubLog { return (Get-Content -Raw -Path $env:UBACLOUD_STUB_LOG) + '' }

function Assert-NoStubCall([string]$Pattern) {
	$hit = @((Get-StubLog) -split "`r?`n" | Where-Object { $_ -match $Pattern }) | Select-Object -First 1
	if ($hit) { throw "unexpected call <$hit>" }
}

function Assert-Match([string]$Text, [string]$Pattern, [string]$What) {
	if ($Text -notmatch $Pattern) { throw "$What should match <$Pattern>, was:`n$Text" }
}

function Assert-NotMatch([string]$Text, [string]$Pattern, [string]$What) {
	if ($Text -match $Pattern) { throw "$What must not match <$Pattern> (found <$($Matches[0])>), was:`n$Text" }
}

# Under $TestRoot, which setup-tests.ps1 deletes at the end.
function New-TempDir {
	$dir = Join-Path $TestRoot ([Guid]::NewGuid().ToString('N').Substring(0, 8))
	New-Item -ItemType Directory -Path $dir | Out-Null
	return $dir
}

# The stub tools a test run uses instead of the real ones. A .ps1 stub runs in this process (Invoke-Tool), which
# saves a PowerShell start per call (about a second on Windows); Start-ToolProcess (packer build) starts it in a
# PowerShell of its own. -AsProcess makes the tools launchers as the real ones are: gcloud a .cmd on Windows, so
# its calls go through cmd.exe, and packer a .cmd (a shell script elsewhere) that starts the stub as a child, so
# stopping the process tree is tested. The few tests that use these tools (Use-ProcessTools, Invoke-Gcp -Process)
# catch arguments cmd.exe would mangle. Elsewhere gcloud is a .ps1 either way: no shell sits in between.
function New-StubTools([string]$Dir, [switch]$AsProcess) {
	New-Item -ItemType Directory -Path $Dir -Force | Out-Null
	foreach ($name in 'terraform', 'dotnet') { Copy-Item "$PSScriptRoot/tool-stub.ps1" "$Dir/$name.ps1" }
	foreach ($name in 'gcloud', 'packer', 'aws') {
		$onWindows = [Environment]::OSVersion.Platform -eq 'Win32NT'
		$launcher = $AsProcess -and ($onWindows -or $name -eq 'packer')
		if (-not $launcher) { Copy-Item "$PSScriptRoot/tool-stub.ps1" "$Dir/$name.ps1"; continue }
		Copy-Item "$PSScriptRoot/tool-stub.ps1" "$Dir/$name-stub.ps1"
		if ($onWindows) { Copy-Item "$PSScriptRoot/tool-stub.cmd" "$Dir/$name.cmd"; continue }
		Set-Content -Path "$Dir/$name.sh" -Value "#!/bin/sh`nexec pwsh -NoProfile -File `"`$(dirname `"`$0`")/$name-stub.ps1`" `"`$@`""
		& chmod +x "$Dir/$name.sh"
	}
}

# Stub tools as a creator's own installs on PATH: launchers Get-Command finds as applications (a .cmd on Windows, a
# shell script without extension elsewhere) that start the stub as a process of its own.
function New-PathTools([string]$Dir) {
	New-Item -ItemType Directory -Path $Dir -Force | Out-Null
	foreach ($name in 'terraform', 'packer', 'gcloud', 'aws') {
		Copy-Item "$PSScriptRoot/tool-stub.ps1" "$Dir/$name-stub.ps1"
		if ([Environment]::OSVersion.Platform -eq 'Win32NT') { Copy-Item "$PSScriptRoot/tool-stub.cmd" "$Dir/$name.cmd"; continue }
		Set-Content -Path "$Dir/$name" -Value "#!/bin/sh`nexec pwsh -NoProfile -File `"`$(dirname `"`$0`")/$name-stub.ps1`" `"`$@`""
		& chmod +x "$Dir/$name"
	}
}

# Runs $Body without the test tool folder and with the tools of New-PathTools ($PathToolsDir) first on PATH, as on a
# machine where the creator installed them.
function Use-PathTools([scriptblock]$Body) {
	$saved = $env:UBACLOUD_TEST_TOOLS, $env:PATH
	$env:UBACLOUD_TEST_TOOLS = $null
	$env:PATH = $PathToolsDir + [IO.Path]::PathSeparator + $env:PATH
	try { return (& $Body) } finally { $env:UBACLOUD_TEST_TOOLS, $env:PATH = $saved }
}

# Runs $Body with the tools of New-StubTools -AsProcess, which setup-tests.ps1 puts in $ProcessToolsDir.
function Use-ProcessTools([scriptblock]$Body) {
	$saved = $env:UBACLOUD_TEST_TOOLS
	$env:UBACLOUD_TEST_TOOLS = $ProcessToolsDir
	try { return (& $Body) } finally { $env:UBACLOUD_TEST_TOOLS = $saved }
}

# A throwaway engine tree with the real UBACloud.ps1, .bat and Common.ps1 and the stub as the only cloud,
# so $PSScriptRoot-based paths resolve exactly as in a real tree. It is copied once per run; every call
# returns it as new, without what an earlier test wrote below Engine (installs, configs).
function New-TestTree {
	if (-not $script:TestTree) {
		$root = New-TempDir
		$program = Join-Path $root 'Engine/Extras/UBACloud'
		New-Item -ItemType Directory -Path "$program/Infra/Setup" -Force | Out-Null
		Copy-Item "$ProgramDir/UBACloud.ps1", "$ProgramDir/UBACloud.bat" $program
		Copy-Item "$SetupDir/Common.ps1" "$program/Infra/Setup/Common.ps1"
		Copy-Item "$PSScriptRoot/stub-cloud.ps1" "$program/Infra/Setup/Stub.ps1"
		$script:TestTree = [pscustomobject]@{ EngineDir = (Join-Path $root 'Engine'); Program = $program; Script = "$program/UBACloud.ps1" }
	}
	Reset-Tree $script:TestTree.EngineDir
	return $script:TestTree
}

# Removes everything below a shared test tree's Engine folder but the copied sources.
function Reset-Tree([string]$EngineDir) {
	Get-ChildItem -Path $EngineDir -Force | Where-Object { $_.Name -ne 'Extras' } | Remove-Item -Recurse -Force
}

# An install of $Cloud as setup leaves it; -Json writes that install.json instead.
function New-Install($Tree, [string]$Name, [string]$Cloud, [string]$Json) {
	$dir = Join-Path $Tree.EngineDir "Saved/UBACloud/$Name"
	New-Item -ItemType Directory -Path $dir -Force | Out-Null
	if ($Cloud) { $Json = "{""cloud"":""$Cloud""}" }
	if ($Json) { Set-Content -Path "$dir/install.json" -Value $Json }
}

# Runs UBACloud.ps1 with $InputLines as the answers; returns exit code and output (stderr included).
# -Process runs it in a fresh process of the same PowerShell with $InputLines on stdin, as a creator does; without
# it, it runs in this process (a PowerShell start less), its arguments bound as on a command line: an array
# splatted into & would bind "-Install" as a value. What it writes to [Console]::Error is captured meanwhile.
function Invoke-Root($Tree, [string[]]$Arguments, [string[]]$InputLines = @(''), [switch]$Process) {
	if ($Process) {
		$exe = [Diagnostics.Process]::GetCurrentProcess().MainModule.FileName
		$ErrorActionPreference = 'Continue'
		$output = $InputLines | & $exe -NoProfile -ExecutionPolicy Bypass -File $Tree.Script @Arguments 2>&1 | Out-String -Width 4096
		return [pscustomobject]@{ Code = $LASTEXITCODE; Output = $output }
	}
	$script:Answers.Clear()
	Add-Answer $InputLines
	$words = @($Arguments | ForEach-Object { if ($_ -match '^-[A-Za-z]+$') { $_ } else { "'" + ($_ -replace "'", "''") + "'" } })
	$command = [scriptblock]::Create("& '$($Tree.Script -replace "'", "''")' $($words -join ' ')")
	$stderr = New-Object IO.StringWriter
	$savedError = [Console]::Error
	[Console]::SetError($stderr)
	try {
		$output = Get-Output { & $command; $global:RootExit = $LASTEXITCODE }
	} finally { [Console]::SetError($savedError) }
	return [pscustomobject]@{ Code = $global:RootExit; Output = $output + $stderr.ToString() }
}

# A local broker on HttpListener in a background runspace, answering the routes Common.ps1 calls.
# Only the admin token "test-admin-secret" is accepted; requests are logged without the token value.
# It also serves $FilesDir under /files/ as the download site in the tool tests, and stands in for the
# Google and IP-lookup endpoints of Gcp.ps1 (UBACLOUD_TEST_WEB_URL; the IP lookup answers UBACLOUD_TEST_CHECKIP
# when set, else the address whoami reports): testIamPermissions with the user token
# "user-token-secret" grants everything except UBACLOUD_STUB_MISSING_PERMISSIONS (comma-separated).
function Start-FakeBroker([string]$FilesDir) {
	$probe = New-Object System.Net.Sockets.TcpListener ([Net.IPAddress]::Loopback, 0)
	$probe.Start(); $port = $probe.LocalEndpoint.Port; $probe.Stop()
	$listener = New-Object System.Net.HttpListener
	$listener.Prefixes.Add("http://localhost:$port/")
	$listener.Start()
	$log = [Collections.ArrayList]::Synchronized((New-Object Collections.ArrayList))
	$serve = {
		param($Listener, $Log, $FilesDir)
		while ($Listener.IsListening) {
			try { $context = $Listener.GetContext() } catch { return }
			$request = $context.Request
			$body = (New-Object IO.StreamReader($request.InputStream)).ReadToEnd()
			$auth = switch ($request.Headers['Authorization']) {
				'Bearer test-admin-secret' { 'ok' }
				'Bearer user-token-secret' { 'user' }
				default { 'missing' }
			}
			$path = $request.Url.AbsolutePath
			[void]$Log.Add("$($request.HttpMethod) $path auth=$auth body=$body")
			$status = 200; $reply = ''
			$bytes = $null
			if ($path -like '/files/*') { $bytes = [IO.File]::ReadAllBytes((Join-Path $FilesDir $path.Substring(7))) }
			elseif ($path -eq '/health/ready') { $reply = 'ready' }
			elseif ($path -eq '/checkip') { $reply = "$(if ($env:UBACLOUD_TEST_CHECKIP) { $env:UBACLOUD_TEST_CHECKIP } else { '203.0.113.7' })`n" }
			elseif ($path -like '*:testIamPermissions' -and $auth -eq 'user') {
				$missing = @("$env:UBACLOUD_STUB_MISSING_PERMISSIONS" -split ',')
				$granted = @(($body | ConvertFrom-Json).permissions | Where-Object { $missing -notcontains $_ })
				$reply = ConvertTo-Json -Compress @{ permissions = $granted }
			}
			elseif ($auth -ne 'ok') { $status = 401 }
			elseif ($path -eq '/v1/admin/tokens') { $reply = '{"token":"dev-token-for-' + ($body | ConvertFrom-Json).user + '"}' }
			elseif ($path -eq '/v1/admin/whoami') { $reply = '{"clientIp":"203.0.113.7","source":"ForwardedFor"}' }
			elseif ($path -eq '/v1/admin/status') { $reply = if ($env:UBACLOUD_TEST_STATUS) { $env:UBACLOUD_TEST_STATUS } else { '{"helpers":[{"name":"h1","state":"Idle"}],"states":{"Idle":1}}' } }
			$context.Response.StatusCode = $status
			$context.Response.ContentType = 'application/json'
			if ($null -eq $bytes) { $bytes = [Text.Encoding]::UTF8.GetBytes($reply) }
			$context.Response.OutputStream.Write($bytes, 0, $bytes.Length)
			$context.Response.Close()
		}
	}
	$runspace = [powershell]::Create().AddScript($serve).AddArgument($listener).AddArgument($log).AddArgument($FilesDir)
	[void]$runspace.BeginInvoke()
	return [pscustomobject]@{ Url = "http://localhost:$port"; Log = $log; Listener = $listener }
}
