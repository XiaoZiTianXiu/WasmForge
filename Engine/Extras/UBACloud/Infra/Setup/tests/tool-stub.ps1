# Stand-in for terraform, packer, gcloud, aws or dotnet in the setup tests: records its name and arguments in
# UBACLOUD_STUB_LOG, prints UBACLOUD_STUB_PRINT (UBACLOUD_STUB_STDERR to stderr) and exits with UBACLOUD_STUB_EXIT.
# With UBACLOUD_STUB_RESPONSES (a JSON file {"rules":[{Match, Output, Stderr, Sleep, Delete, Exit, Times}]}), the first
# rule whose regex matches "<name> <arguments>" decides the output and exit code instead (Sleep seconds after the
# output, then Delete removes a folder);
# a rule with Times is used that often. terraform apply also records the broker_image (and an ami) it applies.
# Run in-process (Invoke-Tool on a .ps1), stderr must be PowerShell's error stream to reach 2>&1 as a real tool's
# would; run as a process (the .cmd and .sh launchers, or Start-ToolProcess on a .ps1), it is the process's stderr.
# The launchers run this file as <name>-stub.ps1, hence the suffix strip.
$name = [IO.Path]::GetFileNameWithoutExtension($MyInvocation.MyCommand.Name) -replace '-stub$', ''
$line = "$name $($args -join ' ')"
# Run as a process of its own (no calling script), output goes straight to the pipe or file, line by line.
$asProcess = -not $MyInvocation.ScriptName
# Only that a push password was handed over, never its value.
if ($env:DOTNET_CONTAINER_PUSH_REGISTRY_PWORD) { $line += " [push credentials for $env:DOTNET_CONTAINER_PUSH_REGISTRY_UNAME]" }
# The AWS profile Packer signs in with comes from the environment.
if ($name -eq 'packer' -and $env:AWS_PROFILE) { $line += " [AWS_PROFILE=$env:AWS_PROFILE]" }
$chdir = "$($args | Where-Object { $_ -like '-chdir=*' } | Select-Object -First 1)"
if ($name -eq 'terraform' -and $args -contains 'apply' -and $chdir) {
	$dir = $chdir.Substring(7)
	$tfvars = Get-Content -Path "$dir/terraform.tfvars"
	$value = $tfvars | Where-Object { $_ -match '^broker_image\s*=' } | ForEach-Object { ($_ -split '=', 2)[1].Trim() }
	$line += " [broker_image=$value]"
	$ami = $tfvars | Where-Object { $_ -match '^ami\s*=' } | ForEach-Object { ($_ -split '=', 2)[1].Trim() }
	if ($ami) { $line += " [ami=$ami]" }
}

function Write-Stderr([string]$Text) {
	if ($asProcess) { [Console]::Error.WriteLine($Text) }
	else { Write-Error -Message $Text -ErrorAction Continue }
}

# The Packer job and the script may write at the same moment.
function Retry([scriptblock]$Body) {
	for ($i = 0; ; $i++) {
		try { return (& $Body) } catch { if ($i -ge 50) { throw }; Start-Sleep -Milliseconds 20 }
	}
}
Retry { Add-Content -Path $env:UBACLOUD_STUB_LOG -Value $line }
if ($env:UBACLOUD_STUB_PIDFILE) { Set-Content -Path $env:UBACLOUD_STUB_PIDFILE -Value $PID }

if ($env:UBACLOUD_STUB_RESPONSES) {
	$responses = Retry { Get-Content -Raw -Path $env:UBACLOUD_STUB_RESPONSES | ConvertFrom-Json }
	foreach ($rule in $responses.rules) {
		if ($line -notmatch $rule.Match -or $rule.Times -eq 0) { continue }
		if ($null -ne $rule.Times) {
			$rule.Times--
			Retry { Set-Content -Path $env:UBACLOUD_STUB_RESPONSES -Value ($responses | ConvertTo-Json -Depth 5) }
		}
		if ($rule.Output -and $asProcess) { [Console]::Out.WriteLine($rule.Output); [Console]::Out.Flush() }
		elseif ($rule.Output) { Write-Output $rule.Output }
		if ($rule.Stderr) { Write-Stderr $rule.Stderr }
		if ($rule.Sleep) { Start-Sleep -Seconds $rule.Sleep }
		if ($rule.Delete) { Remove-Item -Recurse -Force -Path $rule.Delete }
		exit [int]$rule.Exit
	}
	exit 0
}
if ($env:UBACLOUD_STUB_PRINT) { Write-Output $env:UBACLOUD_STUB_PRINT }
if ($env:UBACLOUD_STUB_STDERR) { Write-Stderr $env:UBACLOUD_STUB_STDERR }
exit [int]$env:UBACLOUD_STUB_EXIT
