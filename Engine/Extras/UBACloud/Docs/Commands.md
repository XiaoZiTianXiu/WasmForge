# UBACloud commands

This feature is Experimental. You can use it, but it may change or be removed in a future release.

`Engine\Extras\UBACloud\UBACloud.bat` sets up, uses and removes UBACloud helpers in your cloud. Run it from the folder that contains `Engine\`:

```cmd
Engine\Extras\UBACloud\UBACloud.bat <command> [arguments]
```

## Every command

- `-Install <name>`: the install. Setup default: `dev`. Other commands default to the only install, else ask. 2-14 lowercase letters, digits or hyphens, starting with a letter, not ending with a hyphen; not `tools`.
- `-Profile <name>` (AWS only): the AWS CLI profile to sign in with. Default: setup asks from a list; later commands use the saved one.
- `-Yes`: ask nothing; use given, saved and default values.
- `-Verbose`: also show the tool output that otherwise goes only to the run log in `Engine\Saved\UBACloud\<install>\logs`.

## setup

`setup [gcp|aws] [options]`: creates or updates an install. A re-run keeps the saved values unless given again; the project and region of an existing install can't change.

- `gcp|aws` (or `-Cloud <name>`): the cloud. Default: asked.
- `-Project <id>` (GCP only): the Google Cloud project id, 6-30 lowercase letters, digits or hyphens. Default: asked from a list.
- `-Region <region>`: GCP default `europe-west4`; AWS default `eu-west-1`, any region with a file in `Infra/Terraform/modules/aws/identity-certs`.
- `-MaxHelpers <n>`: most helpers at once, 1-1000. Default: `4`.
- `-IdleMinutes <n>`: idle minutes before a helper is removed, 1-1440. Default: `5`.
- `-AllowUnencryptedShaders` / `-AllowUnencryptedShaders:$false`: let helpers take the editor's unencrypted shader compiles, or stop it. Default: off.

## token add

`token add <user> [options]`: prints the user's `BuildConfiguration.xml`.

- `<user>`: 1-64 letters, digits, `.`, `_`, `@` or `-`.
- `-MaxHelpers <n>`: most helpers this user holds at once. Default: the install's `-MaxHelpers`.
- `-TtlHours <h>`: token lifetime in hours, above 0 and at most 87600, fractions allowed. Default: no expiry.

## token revoke

`token revoke <user>`: invalidates all of the user's tokens.

## status

`status`: shows the broker URL, the helpers and their states, and the helpers each developer holds.

## destroy

`destroy`: removes the install from your cloud after a summary and a confirmation (`-Yes` skips it).

## help

`help`: prints a short summary of the commands.

## Azure

Not tested yet; follow [Infra/Setup/Azure.md](../Infra/Setup/Azure.md).
