# MCP stack smoke (`Engine/Extras/AgentTools/mcp`)

`mcp_smoke.py` is a standard-library MCP client (Streamable HTTP: initialize, tools/list with paging, one tools/call, session
DELETE) and the start of a re-pin gate: one command that proves the MCP stack after every refresh of the UE6 pin.

```bat
python Engine\Extras\AgentTools\mcp\mcp_smoke.py selftest
python Engine\Extras\AgentTools\mcp\mcp_smoke.py wait --port 8111
python Engine\Extras\AgentTools\mcp\mcp_smoke.py live --port 8111 --min-tools 1 [--call <tool> --arguments "{}"] --out <dir>
```

The editor under test is started by the caller on its own port (`-ModelContextProtocolPort=<port>`; give each editor
its own port). Still to come: the UE6 automation suites
(`AIAssistant.ModelContextProtocol.*`, `AIAssistant.ToolsetRegistry.*`, `AIAssistant.Toolsets.*`) with `-nullrhi`, a
deliberately broken toolset that must fail the gate, the packaged-game run and the web bridge. The HTTPServer
and MCP automation tests bind fixed ports (8888, 15872-15885), so they run in one tree at a time (D-17).
