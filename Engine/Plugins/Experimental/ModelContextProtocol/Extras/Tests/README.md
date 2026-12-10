# MCP protocol tests

These tests use `github.com/modelcontextprotocol/go-sdk` as an external implementation.
The SDK is a comparison target.
The MCP specification remains the authority.

The Go SDK update to `v1.8.0` needs TPS approval before integration.

## Checks

Run protocol tests from `Extras/Tests`:

```powershell
gofmt -l .
go vet ./...
go test ./... -count=1
```

The unit tests include live SDK client and server tests for every supported protocol version.
They do not start Unreal Editor.
They run through the standard Go test command.
They are not Unreal AutomationTests.
Proxy unit tests remain in `Extras/Proxy` and run separately with `go test ./... -count=1` from that directory.

## Reference server

Start a stateful reference server for the legacy protocol versions:

```powershell
go run . serve --port 18058 --maximum-version 2025-11-25
```

Add `--sse` to return `text/event-stream` responses.

Start a stateless reference server for `2026-07-28`:

```powershell
go run . serve --port 18058 --maximum-version 2026-07-28
```

The official Go SDK uses a stateless handler for `2026-07-28`.
The reference server exposes empty tool and resource catalogs.
The reference includes each official SDK version up to the selected maximum.
This includes `2025-03-26`.

## Raw HTTP comparison

Use a dedicated editor process and an unused loopback port.
Start the editor with `-ModelContextProtocolStartServer -ModelContextProtocolPort=18057`.
Confirm that its endpoint is `http://127.0.0.1:18057/mcp`.

Run a self-comparison first:

```powershell
go run . compare --reference http://127.0.0.1:18058/mcp --candidate http://127.0.0.1:18058/mcp --output ../../../../../../.sandbox/mcp-parity/self
```

Then compare the reference server with Unreal:

```powershell
go run . compare --reference http://127.0.0.1:18058/mcp --candidate http://127.0.0.1:18057/mcp --output ../../../../../../.sandbox/mcp-parity/unreal
```

`--version` selects a legacy protocol version.
`--case` selects an exact scenario name.
Both options can repeat.
`--timeout` sets the request timeout in seconds.
`--wait` sets the endpoint wait in seconds.

The command writes `results.json` and `results.md`.
It returns `0` for a match.
It returns `1` for response differences.
It returns `2` for a test or transport failure.

The comparison covers initialization, ping, session handling, tools, resources, cancellation, HTTP methods, headers, and invalid requests.
It compares behavior, but it does not prove specification compliance.

## SDK client interoperability

Set the plugin's `Maximum Protocol Version` preference before each run.
Then run the SDK client against the actual plugin:

```powershell
go run . interoperate --endpoint http://127.0.0.1:18057/mcp --maximum-version 2025-11-25
go run . interoperate --endpoint http://127.0.0.1:18057/mcp --maximum-version 2026-07-28
```

The command tests every available legacy version.
It tests automatic SDK negotiation.
It tests direct modern negotiation when `2026-07-28` is available.
It verifies the `-32022` response before the SDK falls back to a legacy version.
Each successful connection lists tools and resources.
Legacy connections also send ping.
