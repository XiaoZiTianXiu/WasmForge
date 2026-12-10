# UBACloud on Azure: manual steps

> **Not tested yet.** No one has run these steps against a real Azure subscription. Expect to fix things on the way.

`UBACloud.bat setup azure` has no script yet. These are the steps the GCP and AWS setup scripts run, adapted to Azure, in the same order. Run them yourself, or hand this file to your AI agent and let it go step by step.

Run every block in one PowerShell 7 window (Windows PowerShell 5.1 also works), from the folder that contains `Engine\`. Later blocks reuse the variables set by earlier ones. You need an Azure subscription where you may create resource groups, role definitions and role assignments (Owner, for example).

## 1. Tools

Get the same Terraform and Packer versions as the setup scripts, in the same folder:

```powershell
$Tools = "$PWD\Engine\Saved\UBACloud\tools"
foreach ($t in @(
	@{ Name = 'terraform'; Version = '1.17.1'; Sha256 = 'a3b71365cff94c0f978cf75d86addb075ea1bb6409055ea0ab359bf057d7898a' },
	@{ Name = 'packer'; Version = '1.16.2'; Sha256 = '1b3984ae7f5954cc3ae416b527ae5c5a747ea7bb7977366038609199be4a2710' })) {
	$dir = "$Tools\$($t.Name)-$($t.Version)"
	if (Test-Path "$dir\$($t.Name).exe") { continue }
	$zip = "$dir.zip"
	Invoke-WebRequest "https://releases.hashicorp.com/$($t.Name)/$($t.Version)/$($t.Name)_$($t.Version)_windows_amd64.zip" -OutFile $zip -UseBasicParsing
	if ((Get-FileHash -Algorithm SHA256 $zip).Hash -ne $t.Sha256) { Remove-Item $zip; throw "$($t.Name): wrong SHA-256" }
	Expand-Archive $zip $dir; Remove-Item $zip
}
$Terraform = "$Tools\terraform-1.17.1\terraform.exe"
$Packer = "$Tools\packer-1.16.2\packer.exe"
$Dotnet = "$PWD\Engine\Binaries\ThirdParty\DotNet\10.0\win-x64\dotnet.exe"
```

Install the Azure CLI: <https://learn.microsoft.com/cli/azure/install-azure-cli-windows>. Open a new PowerShell window afterwards so `az` is on PATH, and run the block above again to set the variables.

## 2. Sign in and choose

```powershell
az login
az account list --output table
az account set --subscription "<subscription name or id>"

$Install = 'dev'            # 2-14 lowercase letters, digits, hyphens; resources are named ubacloud-<install>
$Location = 'westeurope'
$MaxHelpers = 4
$IdleMinutes = 5
$AllowUnencryptedShaders = $false   # see "Remote shader compiles" in README.md

$Program = "$PWD\Engine\Extras\UBACloud"
$Work = "$PWD\Engine\Saved\UBACloud\$Install"
$ResourceGroup = "ubacloud-$Install"
# Terraform and Packer get the subscription from here, so no file holds it.
$env:TF_VAR_subscription_id = az account show --query id --output tsv
$MyIp = (Invoke-RestMethod https://checkip.amazonaws.com).Trim()
```

Check the regional vCPU quota for the helpers (each default helper has 32 vCPUs; spot and the `FSv2` family count separately):

```powershell
az vm list-usage --location $Location --output table | Select-String 'Spot|FSv2|Total Regional'
```

## 3. Work folder and the first, targeted apply

The work folder is where the other clouds' setup keeps an install. `install.json` marks it as an Azure install, so `UBACloud.bat` commands for GCP and AWS leave it alone.

```powershell
New-Item -ItemType Directory -Force $Work | Out-Null
Set-Content "$Work\install.json" '{"cloud":"azure"}'
(Get-Content -Raw "$Program\Infra\Terraform\examples\azure\main.tf").Replace('"../../modules/azure"', '"../../../Extras/UBACloud/Infra/Terraform/modules/azure"') |
	Set-Content -NoNewline "$Work\main.tf"
@"
install      = "$Install"
location     = "$Location"
max_helpers  = $MaxHelpers
warm_minutes = $IdleMinutes
broker_image = ""
"@ | Set-Content "$Work\terraform.tfvars"

& $Terraform "-chdir=$Work" init -input=false
```

The module reads the helper image and the broker image when it plans, so the first apply creates only the resource group and the registry (and the broker's pull right on it):

```powershell
& $Terraform "-chdir=$Work" apply -input=false -target=module.ubacloud.azurerm_role_assignment.broker_acr_pull
$Repository = & $Terraform "-chdir=$Work" output -raw broker_image_repository
```

## 4. The helper agent and its content hash

The same publish and hash as the setup scripts: same content, same hash, so a later run can skip the bake and the push.

```powershell
. "$Program\Infra\Setup\Common.ps1"   # for Get-ContentHash, Get-TextHash and Write-BuildConfiguration
$ErrorActionPreference = 'Continue'   # Common.ps1 sets Stop, which on Windows PowerShell 5.1 turns az warnings into errors
$Agent = "$Work\agent"
if (Test-Path $Agent) { Remove-Item -Recurse -Force $Agent }
& $Dotnet publish "$Program\UBACloud\UBACloud.csproj" -c Release -r linux-x64 --self-contained true `
	-p:PublishSingleFile=false -p:PublishTrimmed=false -o $Agent
$Hash = Get-ContentHash @($Agent, "$Program\Infra\Image")
$ImageHash = $Hash
if ($AllowUnencryptedShaders) { $ImageHash = Get-TextHash "$Hash require_uba_crypto=false" }
```

## 5. Bake the helper image

The image is `ubacloud-helper` in the install's resource group. Skip the bake when it already has this content:

```powershell
$tags = az image show --resource-group $ResourceGroup --name ubacloud-helper --query tags --output json 2>$null | ConvertFrom-Json
$tags.'ubacloud-content' -eq $ImageHash
```

Otherwise bake. The builder VM runs in its own temporary resource group `ubacloud-<install>-bake-<time>` with its own network, and only your address may connect to it over SSH. `-force` replaces an existing image; do that only while nobody builds, because new helpers cannot start until the new image exists.

```powershell
$Template = "$Program\Infra\Packer\helper.pkr.hcl"
& $Packer init $Template
& $Packer build -force -only=azure-arm.helper `
	-var "subscription_id=$env:TF_VAR_subscription_id" -var "location=$Location" -var "resource_group=$ResourceGroup" `
	-var "agent_dir=$($Agent.Replace('\', '/'))" -var "ssh_source_ip=$MyIp" -var "builder_name=ubacloud-$Install-bake" `
	-var "require_uba_crypto=$((-not $AllowUnencryptedShaders).ToString().ToLowerInvariant())" $Template
$ImageId = az image show --resource-group $ResourceGroup --name ubacloud-helper --query id --output tsv
az resource tag --ids $ImageId --is-incremental --tags "ubacloud-content=$ImageHash" | Out-Null
```

An image that accepts unencrypted shader compiles carries the tag `ubacloud-crypto=optional`; check with `az image show --resource-group $ResourceGroup --name ubacloud-helper --query tags`.

The bake takes about 10 minutes. If it stops halfway, delete what it left (step 10, leftovers) and run it again.

## 6. Publish the broker

The engine's .NET SDK builds the broker container and pushes it to the install's registry with a short-lived registry token; no Docker is needed. Skip the push when the registry already has the tag:

```powershell
$Registry, $null = $Repository -split '/', 2
$RegistryName = $Registry.Split('.')[0]
$tags = az acr repository show-tags --name $RegistryName --repository broker --output tsv 2>$null
if (@($tags) -notcontains $Hash) {
	$env:DOTNET_CONTAINER_PUSH_REGISTRY_UNAME = '00000000-0000-0000-0000-000000000000'
	$env:DOTNET_CONTAINER_PUSH_REGISTRY_PWORD = az acr login --name $RegistryName --expose-token --query accessToken --output tsv
	try {
		& $Dotnet publish "$Program\UBACloud\UBACloud.csproj" -t:PublishContainer -p:PublishProfile=BrokerContainer `
			"-p:ContainerRegistry=$Registry" -p:ContainerRepository=broker "-p:ContainerImageTag=$Hash" --disable-build-servers
	} finally {
		Remove-Item Env:DOTNET_CONTAINER_PUSH_REGISTRY_UNAME, Env:DOTNET_CONTAINER_PUSH_REGISTRY_PWORD
	}
}
```

## 7. The full apply

```powershell
(Get-Content "$Work\terraform.tfvars") -replace '^broker_image .*', "broker_image = ""${Repository}:$Hash""" | Set-Content "$Work\terraform.tfvars"
& $Terraform "-chdir=$Work" apply -input=false
$BrokerUrl = & $Terraform "-chdir=$Work" output -raw broker_url
```

To change settings later (`max_helpers`, `warm_minutes`, `vm_size`, `studio_cidrs`, `cas_partition`, `forwarded_for_from_end`), edit `terraform.tfvars` and run this apply again. After a change to the agent or `Infra\Image`, run steps 4 to 7 again.

## 8. Check the broker and get your developer token

The broker creates its admin token in Key Vault on its first start. Terraform prints the command that reads it; the token goes only into a variable and a request header. Never write it to a file or a log, and never hand it out.

```powershell
$AdminTokenCommand = & $Terraform "-chdir=$Work" output -raw admin_token_command
$deadline = (Get-Date).AddMinutes(10)
while ($true) {
	try { Invoke-WebRequest "$BrokerUrl/health/ready" -UseBasicParsing -TimeoutSec 10 | Out-Null; break }
	catch { if ((Get-Date) -gt $deadline) { throw 'The broker was not ready after 10 minutes.' }; Start-Sleep 2 }
}
$Admin = @{ Authorization = 'Bearer ' + (Invoke-Expression $AdminTokenCommand) }

(Invoke-RestMethod "$BrokerUrl/v1/admin/whoami" -Headers $Admin).clientIp   # should be $MyIp
```

If the address the broker sees is not yours, set `forwarded_for_from_end = 2` in `terraform.tfvars` and run step 7 again.

Mint your own developer token and write your `BuildConfiguration.xml` (merged into an existing file: only the UBACloud settings change):

```powershell
$User = 'alice'   # letters, digits, ".", "_", "@" and "-"
$Token = (Invoke-RestMethod "$BrokerUrl/v1/admin/tokens" -Method Post -Headers $Admin -ContentType 'application/json' `
	-Body (@{ user = $User } | ConvertTo-Json -Compress)).token
$Config = (& $Terraform "-chdir=$Work" output -raw ubt_config_block).Replace('YOUR-DEVELOPER-TOKEN', $Token)
Write-BuildConfiguration -Path "$PWD\Engine\Saved\UnrealBuildTool\BuildConfiguration.xml" -Xml $Config
Remove-Variable Token, Config
```

Build as usual. To see remote compile actions: `Engine\Build\BatchFiles\Build.bat <target> Win64 Development -UBAForceRemote`.

## 9. Teammates and status

For every command below, a new PowerShell window first needs the variables of step 1 and step 2 (`$Install` and the lines after it), `$BrokerUrl` from step 7 and `$Admin` from step 8.

Add a teammate. The output is their complete `BuildConfiguration.xml`; send it privately. Add `maxHelpers = 2` to limit their helpers, or `ttlHours = 720` to give the token an expiry.

```powershell
$body = @{ user = 'bob' } | ConvertTo-Json -Compress
$token = (Invoke-RestMethod "$BrokerUrl/v1/admin/tokens" -Method Post -Headers $Admin -ContentType 'application/json' -Body $body).token
(& $Terraform "-chdir=$Work" output -raw ubt_config_block).Replace('YOUR-DEVELOPER-TOKEN', $token)
```

Revoke every token of a user:

```powershell
Invoke-RestMethod "$BrokerUrl/v1/admin/tokens/bob/revoke" -Method Post -Headers $Admin
```

Status: helpers, their states, and the leases per user:

```powershell
$status = Invoke-RestMethod "$BrokerUrl/v1/admin/status" -Headers $Admin
$status.leasesByUser
$status.helpers | Format-Table -AutoSize
```

## 10. Remove the install

Wait until status shows no helpers (idle helpers go after `warm_minutes`), then destroy. This removes the resource group with everything in it: the broker, Key Vault with every token, the registry, the network, the helper scale sets and the helper image.

```powershell
& $Terraform "-chdir=$Work" destroy -input=false
```

Check for leftovers; each command should print nothing:

```powershell
az group list --output json | ConvertFrom-Json | Where-Object { $_.name -eq $ResourceGroup -or $_.name -like "$ResourceGroup-bake-*" } | ForEach-Object name
az resource list --tag "ubacloud-install=$Install" --output json | ConvertFrom-Json | ForEach-Object id
az keyvault list-deleted --output json | ConvertFrom-Json | Where-Object { $_.properties.tags.'ubacloud-install' -eq $Install } | ForEach-Object name
& $Terraform "-chdir=$Work" state list
```

A leftover `ubacloud-<install>-bake-...` group is from an interrupted bake: `az group delete --name <group> --yes`. A deleted Key Vault that was not purged: `az keyvault purge --name <vault>`.

Finally remove the broker from your `BuildConfiguration.xml`: delete the `Server`, `Token` and `Pool` elements under `Horde`.
