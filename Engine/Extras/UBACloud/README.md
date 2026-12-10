# UBACloud (Experimental)

This feature is Experimental. You can use it, but it may change or be removed in a future release.

UBACloud runs Unreal Build Accelerator (UBA) helpers in your cloud account. UnrealBuildTool (UBT) talks to a small broker that starts helper VMs when a build needs cores and removes them when they are idle. One person, the creator, sets it up; each developer uses [one file](#developers).

Every command and option: [Docs/Commands.md](Docs/Commands.md). How it works: [Docs/UBACloud-Architecture.html](Docs/UBACloud-Architecture.html).

<a id="setup"></a>
## Set up

From the folder containing `Engine\`, run this in Windows Command Prompt (`setup aws` for AWS):

```cmd
Engine\Extras\UBACloud\UBACloud.bat setup gcp
```

Setup asks to download any missing tools, signs you in, lets you pick a cloud project (AWS: an AWS CLI profile) and shows a summary before it creates anything. You need permission to create resources in a project or account with billing enabled. It takes about 15 minutes (AWS: about 25). At the end it asks where to save your own developer config. If it stops, fix the reported problem and run the same command again. Region, number of helpers, idle time and a second install are [setup options](Docs/Commands.md#setup).

**Tools**: UBACloud uses Terraform and Packer, IBM (HashiCorp) tools under the Business Source License 1.1 (BUSL-1.1), which is not an open-source license; you accept it separately when you install them ([Terraform](https://developer.hashicorp.com/terraform/install), [Packer](https://developer.hashicorp.com/packer/install)) or let setup download them into `Engine\Saved\UBACloud\tools`. It also needs your cloud's command-line tool: [Google Cloud CLI](https://cloud.google.com/sdk/docs/install), [AWS CLI v2](https://docs.aws.amazon.com/cli/latest/userguide/getting-started-install.html) or, for the manual Azure steps, [Azure CLI](https://learn.microsoft.com/cli/azure/install-azure-cli). Setup downloads Terraform, Packer and the Google Cloud or AWS CLI if they are missing.

AWS: first create a profile with `aws configure sso` (or `aws configure` for access keys). If the AWS CLI is missing, `setup aws` downloads it and prints the full command to run. Azure: not tested yet; follow [Infra/Setup/Azure.md](Infra/Setup/Azure.md).

<a id="developers"></a>
## Developers: one file

The creator sends each developer the `BuildConfiguration.xml` printed by `token add`. Save it as `Engine\Saved\UnrealBuildTool\BuildConfiguration.xml` in your engine tree (if you already have one, add its `UnrealBuildAccelerator` and `Horde` elements to your `Configuration` element) and build as usual. To see remote work, add `-UBAForceRemote` to a build and look for `[RemoteExecutor: ...]` in UBT's output; the first actions may run locally while helpers start. The file looks like this:

```xml
<?xml version="1.0" encoding="utf-8" ?>
<Configuration xmlns="https://www.unrealengine.com/BuildConfiguration">
  <UnrealBuildAccelerator><bUseCrypto>true</bUseCrypto></UnrealBuildAccelerator>
  <Horde>
    <Server>https://YOUR-BROKER-URL</Server>
    <Token>YOUR-DEVELOPER-TOKEN</Token>
    <Pool>ubacloud</Pool>
  </Horde>
</Configuration>
```

## Teammates and status

```cmd
Engine\Extras\UBACloud\UBACloud.bat token add <name>
Engine\Extras\UBACloud\UBACloud.bat token revoke <name>
Engine\Extras\UBACloud\UBACloud.bat status
```

`token add` prints the developer's complete config; send it privately. `token revoke` invalidates all their tokens. `status` shows the broker URL, the helpers and who holds them. The broker log has one line per lease: who, from which IP, which helper, when.

<a id="shaders"></a>
## Remote shader compiles (opt-in)

The editor and cooks send shader compiles without UBA encryption, so helpers refuse them by default. To allow them, knowing that shader sources and results then cross the internet unprotected:

```cmd
Engine\Extras\UBACloud\UBACloud.bat setup {gcp|aws} -AllowUnencryptedShaders
```

`token add` then also prints the environment variables and `UserEngine.ini` lines each developer adds. Turn it off with `-AllowUnencryptedShaders:$false`.

## Billing

Your cloud provider bills you for what UBACloud creates: helper VMs while builds run, a small broker service and the stored helper image. Helpers are spot VMs where available and shut down after 5 idle minutes. For prices, see the [Google Cloud pricing calculator](https://cloud.google.com/products/calculator) or the [AWS pricing calculator](https://calculator.aws/).

## Troubleshooting

- **Setup stops:** fix what it reports, usually missing permissions or a company policy that blocks a public broker or public helper IPs (ask your cloud administrator), then run setup again. The full log is in `Engine\Saved\UBACloud\<install>\logs`.
- **Helpers do not start:** run `status` and check your cloud's vCPU quota for the region; four default helpers need up to 128 vCPUs.
- **Helpers start but never register:** check the broker log and the helper's console log in your cloud's console ([where to look](Docs/UBACloud-Architecture.html#troubleshooting)).
- **Client IP check (UBT cannot connect to a helper):** helpers accept only the IP the broker saw for your lease. If a VPN or office network uses different public IPs for broker and helper traffic, use a consistent route, or add your office's public IPv4 ranges to `studio_cidrs` in the install's `terraform.tfvars` and run setup again. Google Cloud: if setup says the broker sees a Google address, set `forwarded_for_from_end = 2` in the same file.

## Security

Developer tokens grant access to the broker. Keep tokens and `BuildConfiguration.xml` private and out of source control, send each developer only their own, and revoke tokens when access should end. UBA encrypts C++ compile traffic. The helper firewall admits a developer's client IP while they hold a lease and for up to 2 hours after their last lease ends. Google Cloud: give each install its own project, because the broker's rights to delete VMs and change firewall rules cover the whole project.

## Remove the install

```cmd
Engine\Extras\UBACloud\UBACloud.bat destroy
```

It shows a summary, asks you to confirm, then removes everything the install created in your cloud and this broker's entry in your developer config. Always remove an install this way: deleting `Engine\Saved\UBACloud\<install>` by hand leaves the cloud resources running and billed.
