param(
	[string]$Configuration = "Release",
	[string]$Runtime = "win-x64",
	[string]$PublishDir = "",
	[string]$DataDir = "",
	[int]$TimeoutSeconds = 20,
	[switch]$SkipPublish
)

$ErrorActionPreference = "Stop"

$existingProcess = Get-Process UnrealToolbox -ErrorAction SilentlyContinue
if ($existingProcess)
{
	throw "UnrealToolbox is already running. Close it before running this smoke test."
}

$testsDir = Split-Path -Parent $PSCommandPath
$programsDir = Split-Path -Parent $testsDir
$toolboxDir = Join-Path $programsDir "UnrealToolbox"
$projectPath = Join-Path $toolboxDir "UnrealToolbox.csproj"

if ([String]::IsNullOrWhiteSpace($PublishDir))
{
	$PublishDir = Join-Path $env:TEMP ("UnrealToolbox-FullSmoke-Publish-" + [Guid]::NewGuid().ToString("N"))
}

if ([String]::IsNullOrWhiteSpace($DataDir))
{
	$DataDir = Join-Path $env:TEMP ("UnrealToolbox-FullSmoke-Data-" + [Guid]::NewGuid().ToString("N"))
}

if (-not $SkipPublish)
{
	& dotnet publish $projectPath -c $Configuration -r $Runtime --self-contained false -o $PublishDir -p:UseSharedCompilation=false -p:BuildInParallel=false -m:1
	if ($LASTEXITCODE -ne 0)
	{
		exit $LASTEXITCODE
	}
}

$exe = Join-Path $PublishDir "UnrealToolbox.exe"
if (-not (Test-Path $exe))
{
	throw "Published executable not found: $exe"
}

$deployJson = @'
{
  "hordeAgent": { "enabled": false },
  "hordeProxy": { "enabled": false },
  "hordeMarketplace": { "enabled": false },
  "gitHubMarketplace": { "enabled": false, "defaultServerUrl": "" },
  "unrealGameSyncMarketplace": { "enabled": false },
  "telemetry": { "enabled": false }
}
'@
Set-Content -Path (Join-Path $PublishDir "Deploy.json") -Value $deployJson -Encoding UTF8
New-Item -ItemType Directory -Path $DataDir -Force | Out-Null

$protocolRegistryRoot = "HKCU:\SOFTWARE\Classes\horde-artifact"
$protocolRegistryRootForRegExe = "HKCU\SOFTWARE\Classes\horde-artifact"
$registryPath = "$protocolRegistryRoot\shell\open\command"
$protocolRegistryExisted = Test-Path $protocolRegistryRoot
$registryBackupFile = Join-Path $env:TEMP ("UnrealToolbox-FullSmoke-Registry-" + [Guid]::NewGuid().ToString("N") + ".reg")
if ($protocolRegistryExisted)
{
	& reg.exe export $protocolRegistryRootForRegExe $registryBackupFile /y | Out-Null
	if ($LASTEXITCODE -ne 0)
	{
		throw "Unable to back up protocol registry key."
	}
}
$resident = $null

function Restore-ProtocolRegistry
{
	if (Test-Path $protocolRegistryRoot)
	{
		Remove-Item -Path $protocolRegistryRoot -Recurse -Force
	}

	if ($protocolRegistryExisted)
	{
		& reg.exe import $registryBackupFile | Out-Null
		if ($LASTEXITCODE -ne 0)
		{
			throw "Unable to restore protocol registry key."
		}
	}
}

try
{
	$resident = Start-Process -FilePath $exe -ArgumentList @("-NoUpdate", "-Quiet", "-DataDir=$DataDir") -PassThru
	Start-Sleep -Seconds 5
	if ($resident.HasExited)
	{
		throw "Resident process exited early with code $($resident.ExitCode)."
	}

	$second = Start-Process -FilePath $exe -ArgumentList @("-NoUpdate", "-DataDir=$DataDir") -PassThru -Wait
	Start-Sleep -Seconds 3

	Add-Type -AssemblyName UIAutomationClient
	Add-Type -AssemblyName UIAutomationTypes

	$root = [System.Windows.Automation.AutomationElement]::RootElement
	$processCondition = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ProcessIdProperty, $resident.Id)
	$nameCondition = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::NameProperty, "Settings")
	$windowCondition = New-Object System.Windows.Automation.AndCondition($processCondition, $nameCondition)
	$window = $root.FindFirst([System.Windows.Automation.TreeScope]::Children, $windowCondition)
	if ($null -eq $window)
	{
		throw "Settings window was not found in the UI Automation tree."
	}

	$registeredCommand = (Get-ItemProperty -Path $registryPath -ErrorAction SilentlyContinue)."(default)"
	if ([String]::IsNullOrWhiteSpace($registeredCommand))
	{
		throw "Protocol registry command was not written during smoke test."
	}

	$logPath = Join-Path $DataDir "Log.txt"
	if (-not (Test-Path $logPath))
	{
		throw "Expected log file was not written to isolated DataDir: $logPath"
	}

	Start-Process -FilePath $exe -ArgumentList @("-NoUpdate", "-Close", "-Quiet") -Wait
	if (-not $resident.WaitForExit($TimeoutSeconds * 1000))
	{
		throw "Resident process did not exit after close event."
	}

	Write-Host "Full app smoke passed."
	Write-Host "PublishDir=$PublishDir"
	Write-Host "DataDir=$DataDir"
	Write-Host "ResidentExitCode=$($resident.ExitCode)"
	Write-Host "SecondExitCode=$($second.ExitCode)"
}
finally
{
	if ($resident -and -not $resident.HasExited)
	{
		Stop-Process -Id $resident.Id -Force
	}

	Restore-ProtocolRegistry
	if (Test-Path $registryBackupFile)
	{
		Remove-Item -Path $registryBackupFile -Force
	}
}

if ($protocolRegistryExisted -ne (Test-Path $protocolRegistryRoot))
{
	throw "Protocol registry key existence was not restored."
}
