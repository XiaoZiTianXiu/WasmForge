# Stand-in for Infra/Setup/<Cloud>.ps1 in the dispatch tests: records what UBACloud.ps1 passed and
# exits with UBACLOUD_STUB_CLOUD_EXIT.
[CmdletBinding()]
param(
	[string]$Command,
	[string]$Action,
	[string]$User,
	[string]$Project,
	[string]$MaxHelpers,
	[string]$EngineDir,
	[string]$Install,
	[switch]$Yes,
	[switch]$AllowUnencryptedShaders
)
$verbose = $VerbosePreference -eq 'Continue'
$shaders = 'unset'
if ($PSBoundParameters.ContainsKey('AllowUnencryptedShaders')) { $shaders = "$([bool]$AllowUnencryptedShaders)" }
Add-Content -Path $env:UBACLOUD_STUB_LOG -Value "cloud $Command action=$Action user=$User project=$Project maxHelpers=$MaxHelpers install=$Install yes=$Yes verbose=$verbose engine=$EngineDir shaders=$shaders"
exit [int]$env:UBACLOUD_STUB_CLOUD_EXIT
