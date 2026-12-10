---
name: live-debug-view
description: Show live game data in a running Unreal PIE, standalone or networked (client + server) session - world shapes (lines to targets, vision cones, distance rings, labels) and on-screen tables built from actor properties via reflection. Use when the user asks to draw, show, visualise, label, measure or tabulate anything about actors in a running game, or to query live actor values.
---

# Live Debug View (experimental)

Drive debug views in a running game through its MCP server (the engine ModelContextProtocol plugin). The game evaluates **datasets** (rows of actors, columns of reflected values) and draws **views** of them (tables, labels, lines, arrows, cones, spheres, rings, distance measures).

**Game notes:** a project can keep its own notes for this skill (cooked-build setup, in-game debuggers, cheats, AI signals, worked specs); read them too when it has them.

## 1. Connect

The editor starts its MCP server on its own (port 8000, `bAutoStartServer` in the editor settings), so PIE needs nothing. For a standalone or cooked game, start it: launch with `-ModelContextProtocolStartServer -ModelContextProtocolPort=6566` (plain command-line switches, so they work on cooked builds too), or type `ModelContextProtocol.StartServer 6566` in its console. It serves `http://127.0.0.1:<port>/mcp`. Check it is up:

```bash
python ldv.py help          # ldv.py sits next to this file; LDV_PORT picks the port (default 6566), LDV_PATH the URL path (default /mcp)
```

To use the tools natively, register the running game with Claude Code (`claude mcp add --transport http live-debug-view http://127.0.0.1:6566/mcp`; `/mcp` reconnects after a relaunch). They appear as `debugview_*`.

Where views are evaluated (every reply has a `mode` field):
- **Standalone / single-process PIE**: talk to the editor's MCP server. Mode `authority`. PIE clients draw through replication, the same path as a real server.
- **Networked game (cooked or PIE): talk to your own client's MCP server.** When the client is connected to a server running Live Debug View, every tool is forwarded to the server through the game connection and waits for the reply (up to 15 s; a slower reply returns `{"pending": id}`, collect it with `get_response`). Replies come back with `"forwarded": true` and mode `authority (dedicated server)`: full server data including AI controllers. Views/trackers added this way are **private to you**, `$Viewer` is your pawn, and `clear_views` only removes yours.
- **Server's own MCP server** (if you start one and can reach it): same data, but views are shared with every *connected* player. A client connects on its first forwarded request, on its own while its MCP server is running or `LiveDebugView.AutoConnect 1`, or with `connect` / `LiveDebugView.Run connect`. The dedicated server needs no MCP server for forwarding.
- **Client-local fallback**: if the server lacks the plugin (or `LiveDebugView.EvaluateOnClient 1`), the client evaluates its replicated copy only (mode `client-local`, no AI controllers).
- Server-side switch: `LiveDebugView.AllowClientRequests` (default 1). Only players allowed cheats can connect either way; if forwarded requests are refused, enable cheats for the player.
- In-game console: `LiveDebugView.Run <operation> [json or id]` runs any operation (e.g. `LiveDebugView.Run list_views`, `LiveDebugView.Run remove_view my_view`), forwarding from a connected client like the tools. Forwarded replies are logged to the output when they arrive.
- Dev/test servers run console commands sent by connected clients (engine `ServerExec`), so a server ignores a remote `LiveDebugView.Run` unless launched with `-LiveDebugViewAllowServerConsole`. Forwarded tools don't need it.
- Busy limit: at most 4 forwarded requests in flight per player; extra ones get a `busy` error.
- If a connect times out, the client asks again with back-off (10 s, doubling to 60 s); `not_forwarded_because` says when.
- Requires **Development** builds (Test compiles out debug drawing; tables still draw).
- Ports: one per process; client 6566 (server 6565 if you start one there).
- Bandwidth: each view has one payload in flight (client acks); sends pause while the connection is saturated and use at most `LiveDebugView.ConnectionShare` (0.25) of its net speed, capped by `LiveDebugView.MaxBytesPerSecondPerViewer` (32 KB/s). Fast-changing views show slightly older data rather than backing up. Shapes keep drawing while the game is paused (evaluation pauses).
- Shared views and trackers (added on the server itself) that use `$Viewer` are evaluated for each connected player, so each sees results relative to their own pawn. A shared tracker's per-player stats start when that player connects; `get_stats` on the server reports the first player's.
- Keep networked views small: `LiveDebugView.MaxReplicatedShapes` (500) truncates bigger ones with an error. Filter with `"near": {"location": "$Viewer", "radius_m": 50}` or `where` and prefer tables over hundreds of shapes.

## 2. Call tools

Each operation is the MCP tool `debugview_<operation>`, taking the arguments below. Specs and selectors are JSON objects (JSON text works too). The result is the reply JSON as text, flagged as an error when it has `"ok": false`.

From the shell, use `ldv.py` (it does the MCP session handshake) with a heredoc so quoting stays sane:

```bash
python ldv.py add_view <<'EOF'
{ "Spec": { "id": "nearby", "select": {"class": "Pawn", "near": {"location": "$Viewer", "radius_m": 100}},
  "columns": [ {"name": "Name", "expr": "$Name"}, {"name": "Dist", "expr": "$distance($Self, $Viewer)", "format": "%.1f m"} ],
  "sort": "Dist", "views": [ {"type": "table", "title": "Pawns within 100m"}, {"type": "measure", "from": "$Viewer", "to": "$Self"} ] } }
EOF
```

Scripts can `import ldv` and call `ldv.call("query", {"Spec": {...}})`: it returns the parsed reply and raises `ldv.ToolError` on `"ok": false`.

| Operation | Arguments | Purpose |
|---|---|---|
| `help` | - | Full spec language reference. Read it before writing non-trivial specs. |
| `find_actors` | `{"Select": {selector}}` | Names, classes, distances. |
| `describe_actor` | `{"Name": "<actor or $Viewer>", "Filter": "health", "Depth": 2}` | **Valid paths with current values.** Use this instead of guessing property names. Callable functions (const, no params, not `BlueprintPure=false`) are called for their value. |
| `query` | `{"Spec": {dataset}}` | Evaluate once; returns rows. Answer questions without drawing. A full view spec works too (its id/views are ignored). |
| `add_view` | `{"Spec": {view}}` | Add or replace (same id) a view. Returns errors with JSON paths, or a preview. |
| `list_views` | - | Row/shape counts, cost, latest errors. |
| `remove_view` | `{"Id": "..."}` | |
| `clear_views` | - | Removes views and trackers. |
| `add_tracker` | `{"Spec": {tracker}}` | Count events / sample values per row over a rolling window; live table with TOTAL row. |
| `get_stats` | `{"Id": "..."}` | Every stat for every row plus totals. Use this to answer "how many / how often" questions. |
| `get_response` | `{"Id": n}` | Collects a forwarded reply that took longer than a tool waits (`{"pending": n}`). |
| `connect` | - | Client only: ask the server for a replicator now. |
| (console commands) | `call_tool` `{"toolset_name": "ConsoleToolset.ConsoleToolset", "tool_name": "RunConsoleCommand", "arguments": {"command": "cheat God"}}` (with `ldv.py`: `python ldv.py call_tool '<that json>'`) | Not a Live Debug View tool: the engine's ConsoleToolset runs a console command in the process you call (cheats, `BugItGo X Y Z Pitch Yaw Roll`, `showdebug none`); prefix `cheat ` to send a cheat to the server. While the debug camera is on, a plain `cheat ...` is silently dropped (its controller is local only); use `LiveDebugView.Cheat <command>` instead, which sends it as your real controller. Output goes to the log. Ask before running anything that changes the game for other players. |

## 3. Workflow

1. **Discover**: `find_actors` for the class, then `describe_actor` on one instance with a `Filter` for what the user mentioned (health, target, speed...). Depth 2 expands components, referenced objects and array elements (`Arr[Class]`, or `Arr[i]` when two share a class).
   Narrow filters work better than broad words (`target` and `move` also match aim assist, render targets and audio).
2. **Check**: `query` the columns first when unsure - errors name the failing column and segment.
3. **Draw**: `add_view`. Read `errors` and `preview` in the reply; fix and resend with the same id.
4. **Iterate** with the user; `list_views` shows live errors (e.g. a path that only fails on some actors).

## 4. Language essentials

- Paths resolve on the row (`$Self`): `Health`, `Controller.Pawn`, `Components[CharacterMovementComponent].Velocity`, `SensesConfig[AISenseConfig_Sight].SightRadius`, `GetFocusActor()` (const UFUNCTIONs with no params; BlueprintCallable ones marked `BlueprintPure=false` are refused as side-effecting).
- Builtins (`$Self $Viewer $Time $Name $Location $Controller $BoundsCenter $BoundsExtent`...) apply to the row, or after a dot to that object (`Controller.GetFocusActor().$Location`). Functions: `$distance` (metres), `$angle`, `$isvalid`, `$lerpcolor`... Full list: `expression_reference` in the help reply.
- Fixed-size C arrays index like TArrays: `Values[2]`.
- `near` = spatial scope + nearest-first ordering, applied before `max`. `where` = any other filter (combine with `&&`, `||`). `select.name` is a case-sensitive substring of the object name.
- Lets must be defined before the lets and columns that use them.
- Views and templates can name columns (`"{Dist}"`, `"to": "Target"`); the row's value is reused, not re-evaluated.
- Column values are display values: a struct or array column is text, so `Hit.Location` on a column named `Hit` fails. Put the struct/array path in a `let` and use `Hit.Location` on that.
- Function results are display values too unless they are objects, vectors or rotators: `GetHit().Location` and `GetList()[0]` fail. Read the property instead.
- Formats: `%.1f`, `%d`, flags/width (`%+.1f`, `%05.1f`), `%%` for a literal `%`. `%f` without a precision gives 2 decimals. `%.4d` zero-pads to 4 digits.
- `$strip(text, prefix, suffix)` trims long names for tables: `$strip(X.$Class, "IB_", "_C")`. Strings can use single quotes, handy when the text has double quotes: `'(TagName="'`.
- `+` concatenates only when one side is a string; `$vec(1,2,3) + 1` is an error.
- Maps, sets and arrays over 64 entries display as `[N items]`; `change`/`history` metrics on them only see the first 64 entries (plain-data arrays are hashed in full).
- Null along a path shows `-` instead of failing, so guard with `$isvalid(...)` or `?:`. NaN/inf display as `NaN`/`inf`.
- Specs are strict: unknown fields and wrong types are errors with a "did you mean".
- Limits: ids are up to 128 chars of `A-Z a-z 0-9 _ . -`; column names are non-empty and don't start with `_`; 64 columns per dataset, 64 views per spec and per world, 32 trackers per world, and per player 16 views and 8 trackers; `lt/le/gt/ge` take numbers; labels are cut at 4096 chars; functions take at most 16 arguments; 64 rules per table, 64 `radii_m` per rings view (each at most 100000 m); per tracker 64 metrics, 64 `computed` columns and 64 `table.show` stats, none repeated; each history metric adds `keep` x about 22 samples per row to the tracker's sample budget.
- `Components[Name]` is a component lookup on actors; on other objects, or with a number (`Components[0]`), it indexes a property named `Components`.
- Units: positions and shape sizes in cm; `$distance` and `radius_m` / `radii_m` in metres.

## Gameplay Debugger (engine)

The engine's Gameplay Debugger (GDT) shows per-AI categories (AI, BehaviorTree, EQS, Perception, Navmesh, Abilities...) for the AI under the crosshair. Run these on the **client**:

| Command | Effect |
|---|---|
| `EnableGDT` / `gdt.Toggle` | Open/close GDT (Development builds have the replicator already). |
| `gdt.EnableCategoryName <part> 1\|0` | Turn categories on/off by name, e.g. `gdt.EnableCategoryName BehaviorTree 1`. `gdt.ToggleCategory <index>` uses the number shown in the GDT header. |
| `gdt.SelectLocalPlayer`, `gdt.SelectNextRow`, `gdt.SelectPreviousRow` | Debug yourself; move between rows in the category list. |
| `gdt.fontsize <n>` | Text size (default 10); bigger reads better on video. |

Category numpad keys follow the order in the GDT header and differ per game.
`gdt.EnableCategoryName` only turns on; the numpad key toggles, so using both can switch a category back off. Prefer the name.

Some category actions are keyboard-only, so console commands can't trigger them. Press them by posting WM_KEYDOWN/WM_KEYUP to the game window (works without focus),
or tell the user which key. EQS (`CycleQueries` etc.):
Numpad `*` cycles the AI's recent queries (header shows `[index] name` and how long ago), Numpad `/` toggles the per-item score table,
Shift+Numpad `+`/`-` scrolls it, Ctrl+Numpad `+`/`-` shows more/fewer items. `ai.debug.EQS.RefreshInterval` sets how often EQS data is gathered.

GDT debugs the AI nearest the centre of the view when it opens or when you reselect, so aim at it first;
it can still pick a neighbour near the line of sight, so check on the server and reopen (`EnableGDT` twice) until it's right:
`{"select": {"class": "GameplayDebuggerCategoryReplicator"}, "columns": [{"name": "Debugging", "expr": "DebugActor.Actor.$Name"}, {"name": "On", "expr": "bIsEnabled"}]}`.
The selection stays when the camera is released.
MassAI adds `gdt.mass.*` commands. Live Debug View and GDT draw at the same time; GDT's on-screen text sits top left, so anchor tables elsewhere.

## Investigating "why" questions

For "why does X keep doing Y?": state 2-3 candidate causes, then measure them all at once rather than guessing.
1. `describe_actor` the actor and its controller (filters like `leash`, `move`, `target`) to find a reflected signal for each cause.
2. One tracker, `count: "change"` per cause (works on objects too: zone, focus actor, current behavior) plus `sample`s for context (zone occupancy, distances). Rows = the actors in question; use a 30 s window.
3. Draw the evidence alongside (zone boxes, move arrows) so the user sees it happen.
4. Let it run, then `get_stats` and answer with numbers: the outlier versus the average of the others, the likely mechanism, and where to look in code/data. Say plainly if nothing stands out.

## Trackers: stats over time

Use for "how many times / how often / on average" questions. Metrics are sampled per row at `rate_hz`; stats cover the last `window_s`. Limits: `window_s` x `rate_hz` at most 6000 samples per row, and `max_rows` x (window samples per metric + about 22 per `keep` entry of each history metric) at most 4M; for long windows lower `rate_hz`. Metric names can't start with `_` or be `true`/`false`/`null`.

- `{"name": "x", "count": "change|rising|falling", "expr": ...}` counts transitions. Exposes `x` (count in window), `x_total`, `x_rate` (/min), `x_ago` (s since last), `x_amount` (sum of numeric change - e.g. damage).
- `{"name": "x", "sample": "<expr>"}` exposes `x` (latest), `x_min`, `x_mean`, `x_max`, `x_p95`.
- `{"name": "x", "history": "<expr>", "keep": 8}` records each change of value in order with its time, the last `keep` values regardless of the window. Exposes `x` (current), `x_history` (`"A > B > C"`, oldest first), `x_changes`, `x_ago` (seconds in the current value). `get_stats` rows add `_history.x = [{t, ago, value}]`. Use it to verify a flow (state machine, behavior, alert level) rather than count it.
- `computed` columns combine stats by name: `"shots - hits"`.
- `max_rows` (default 2 x select.max, 200-2000). Rows keep being sampled after leaving the selection until destroyed: dimmed = out of the selection, silver = destroyed. Past `max_rows` the oldest dead, then the longest-unselected rows are dropped. `get_stats` rows have `_selected`.
- Errors shown are from the last 5 s, with `(xN)` counts.
- Counting tips: a value that changes on each event is the most reliable signal (e.g. `CurrentWeapon.GetLastFireTime()` changes per shot). Several events between samples count once, so raise `rate_hz` for fast events. Use `falling` on health+shield to count hits taken and `_amount` for damage.

Behavior flow per AI (a state that changes over time, here the path-following status):
```json
{ "id": "move_flow", "select": {"class": "AIController", "where": "$isvalid(Pawn)"},
  "metrics": [ {"name": "status", "history": "GetMoveStatus()", "keep": 6} ],
  "table": {"title": "Move status", "show": ["status_history", "status_ago"]} }
```

Shots per AI (a value that changes on each shot counts it; raise `rate_hz` for fast events):
```json
{ "id": "ai_shots", "select": {"class": "Character", "near": {"location": "$Viewer", "radius_m": 100}},
  "window_s": 10, "rate_hz": 60,
  "metrics": [ {"name": "shots", "count": "change", "expr": "<path to the weapon's last fire time>"} ],
  "table": {"title": "Shots", "show": ["shots", "shots_rate", "shots_ago", "shots_total"]} }
```

## Cookbook

AI vision cones, red when focused on something:
```json
{ "id": "ai_vision", "select": {"class": "AIController", "near": {"location": "$Viewer", "radius_m": 150}},
  "let": {"Sight": "Components[AIPerceptionComponent].SensesConfig[AISenseConfig_Sight]"},
  "views": [ {"type": "cone", "origin": "Pawn.$Location", "direction": "Pawn.$Forward",
              "length": "Sight.SightRadius", "half_angle": "Sight.PeripheralVisionAngleDegrees",
              "color": "$isvalid(GetFocusActor()) ? \"Red\" : \"Green\""} ] }
```

Lines from AI to what they're focused on:
```json
{ "id": "ai_targets", "select": {"class": "AIController"},
  "views": [ {"type": "arrow", "from": "Pawn.$Location", "to": "GetFocusActor()", "color": "Orange"} ] }
```

Collision capsules on characters (no params needed; uses each row's CapsuleComponent):
```json
{ "id": "capsules", "select": {"class": "Character", "near": {"location": "$Viewer", "radius_m": 50}}, "views": [ {"type": "capsule", "color": "Orange"} ] }
```

Where each AI is going (end of its current path segment; idle controllers keep a stale point, so filter on status):
```json
{ "id": "going", "select": {"class": "AIController", "where": "$isvalid(Pawn) && GetMoveStatus() == \"Moving\""},
  "views": [ {"type": "arrow", "from": "Pawn.$Location", "to": "GetImmediateMoveDestination()", "color": "Cyan"} ] }
```

Volumes (trigger boxes, zones): `box` with no params draws the row's own oriented bounds; through a path use `$BoundsCenter` / `$BoundsExtent` / `$Rotation`:
```json
{ "id": "volumes", "select": {"class": "TriggerBox", "near": {"location": "$Viewer", "radius_m": 100}}, "views": [ {"type": "box", "color": "Magenta"} ] }
```

Distance rings around the player:
```json
{ "id": "rings", "select": {"viewer": true}, "views": [ {"type": "rings", "radii_m": [10, 25, 50, 100]} ] }
```

Stats table with colour rules and overhead labels:
```json
{ "id": "stats", "select": {"class": "Pawn", "near": {"location": "$Viewer", "radius_m": 200}},
  "columns": [ {"name": "Name", "expr": "$Name"},
               {"name": "Dist", "expr": "$distance($Self, $Viewer)", "format": "%.0f m"},
               {"name": "Speed", "expr": "$len($Velocity) / 100", "format": "%.1f m/s"} ],
  "sort": "Dist",
  "views": [ {"type": "table", "anchor": "TopRight", "rules": [ {"column": "Dist", "lt": 20, "color": "Red"} ]},
             {"type": "label", "text": "{Speed}"} ] }
```
