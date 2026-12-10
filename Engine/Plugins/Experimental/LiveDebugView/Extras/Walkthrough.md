# Live Debug View: from a question to shapes on screen

For usage (connecting, the tools, the spec language) see `Claude/skills/live-debug-view/SKILL.md`; this file covers
how the code works.

This follows one request from "show me X" to lines and a table in the game, in two parts:

- **Part 1:** how Claude works out the query from the running game, when nobody has told it which properties hold the
  data.
- **Part 2:** how the plugin turns that query into shapes on screen: standalone and PIE first, then what changes when
  the game is a client connected to a dedicated server.

# Part 1: Working out the query

Someone asks for something nobody has drawn before:

> "Show me what each combat robot is focused on."

Claude doesn't know the class name, which object holds the focus, or what the property is called, and it shouldn't
guess. The plugin gives it a loop of read-only questions to ask the live game first, and the game's answers are the
only source of names.

```
  user's ask
      |
  SKILL.md          when to use the plugin, how to connect, the tools, the workflow, the language essentials
      |
  help              full spec reference + expression_reference generated from the code
      |
  find_actors       which actors exist: names, classes, distances
      |
  describe_actor    which paths exist on one of them, with types and CURRENT VALUES
      |
  query             try the columns once; errors name the failing column and segment
      |                       ^
      +---- wrong? ----------+
      |
  add_view          draw it; read preview + errors; iterate with the user
```

## 1. Knowing the tool exists: the skill

`Extras/Claude/skills/live-debug-view/SKILL.md` is a Claude Code skill. Its description ("draw, show, visualise, label,
measure or tabulate anything about actors in a running game...") is what makes Claude reach for it when the user asks.
It tells Claude:

- **How to connect:** starting the game's MCP server (`-ModelContextProtocolStartServer -ModelContextProtocolPort=N`),
  which port to use for a standalone game, a client or a server, and how forwarding works.
- **The tools** (`debugview_<operation>`), with example calls through `ldv.py`, the skill's small MCP client.
- **The workflow:** discover, check, draw, iterate.
- **The language essentials,** plus a cookbook of worked examples for common asks (AI vision cones, lines to focus
  targets, collision capsules, move destinations, volumes, distance rings, a stats table with colour rules and labels).

The skill tells Claude to read `help` before writing a non-trivial spec. Its `expression_reference` is generated from
the expression function registry and the operations table (`GetExpressionReference`, `GetOperations`), so it always
matches the build that's running.

## 2. What's there: `find_actors`

```json
debugview_find_actors   {"Select": {"class": "Pawn", "near": {"location": "$Viewer", "radius_m": 100}}}
```

This runs an ordinary dataset query (`HandleFindActors` builds one with name, class and distance columns and `limit`
200, so at most 200 rows), so it uses exactly the selection code a view will. The reply gives Claude real names and
class names, for example `BP_EnemyBot_C_3` of class `BP_EnemyBot_C`. Those go straight into `select.class` and
`describe_actor`.

## 3. What it's made of: `describe_actor`

```json
debugview_describe_actor   {"Name": "BP_EnemyBot_C_3", "Filter": "focus", "Depth": 2}
```

This is the step that replaces guessing. `DescribeObject` (`LiveDebugReflection.cpp`) walks the actor by reflection and
returns every **path that is valid in an expression**, each with its kind, type and **current value**:

- **What it lists:**
  - UPROPERTYs, including Blueprint variables and fixed-size arrays;
  - the functions expressions may call (`IsCallableFunction`, see Part 2 section 5), which it calls to show their
    value;
  - components, as `Components[CharacterMovementComponent]`.
- **What `Depth` adds:** each extra level (up to 4) expands referenced objects (the controller, its perception
  component), structs and array elements (`Arr[Class]`, or `Arr[i]` when two elements share a class).
- **What `Filter` does:** it's a case-insensitive substring over paths. Objects are still walked when their own name
  doesn't match, so `focus` finds `Controller.GetFocusActor()` two levels down.
- **Notes instead of values** (`value_note`): an object reached again by another path is listed once more as an
  `alias` (or its component entry) saying "also at <first path>", where its members are listed; members whose names
  aren't one identifier (Blueprint variables with spaces) say "not readable from expressions"; members whose type
  metadata didn't resolve (cooked builds) say "unresolved type" and aren't read.
- **Limits:** engine base-class members (UObject, AActor, UActorComponent, USceneComponent) are skipped by default
  because builtins like `$Location` cover them. Output is capped at `MaxEntries` (300) entries and `MaxVisitedObjects`
  (2000) objects walked (`FDescribeOptions`), and marked `truncated` when it stops or when an array's elements are cut
  off after `MaxArrayElementsDescribed` (8).

The paths come back in the expression syntax itself, so Claude can paste one straight into a column. The values are
what make the choice reliable: if `Controller.GetFocusActor()` is `BP_PlayerPawn_C_0` while the robot is shooting
at you and `None` when it's idle, that's the property the user meant. A name alone wouldn't tell you that. `Name`
matches an actor's name exactly, then as a case-insensitive substring (`FindActorByName`); `Name: "$Viewer"` describes
the player's own pawn the same way.

A game project can keep its own notes for the skill, recording what has worked. Narrow filters (`Focus`, `MoveStatus`,
`Destination`) beat broad ones like `target`, which also match aim assist, render targets and audio.

## 4. Checking it: `query`

```json
debugview_query   {"Spec": {"select": {"class": "BP_EnemyBot_C"},
                              "columns": [{"name": "Focus", "expr": "Controller.GetFocusActor()"}]}}
```

`query` evaluates a dataset once and returns the rows without drawing anything, so Claude can check its columns against
every robot, not just the one it described. The two kinds of mistake are caught at different times:

- **At parse time** (`ParseViewSpec`): unknown spec fields, wrong types, bad syntax, unknown `$functions` or builtins,
  wrong argument counts, lets used before they're defined, and specs over their limits (Part 2 section 3). Each error
  has its JSON path, and spec fields get a "did you mean".
- **At evaluation time** (`ResolveMember`): property and function names. Rows can be different classes (a `Pawn`
  select returns players and robots), so each name is looked up on the row's actual class. A wrong name comes back
  as, for example, "BP_X_C has no property or component named 'FocusActor'", tagged with the failing column. The same
  error is reported once (`AddUniqueError`), not once per row, and a result keeps at most `FViewResult::MaxErrors` (50)
  distinct errors; further ones are only counted (`NumDroppedErrors`).

## 5. Drawing it, and iterating

Once the columns return what's expected, Claude adds the view. In this example that's a line from each robot to
`Controller.GetFocusActor()`, a label with its name, and a table:

```json
{ "id": "robot_focus",
  "select":  { "class": "BP_EnemyBot_C", "near": { "location": "$Viewer", "radius_m": 100 } },
  "let":     { "Focus": "Controller.GetFocusActor()" },
  "columns": [ { "name": "Robot", "expr": "$Name" },
               { "name": "Focus", "expr": "$isvalid(Focus) ? Focus.$Name : \"-\"" } ],
  "views":   [ { "type": "table", "title": "Robot focus" },
               { "type": "arrow", "from": "$Self", "to": "Focus", "color": "Red" } ] }
```

The `add_view` reply includes a preview of the first evaluation and any errors. Claude fixes them and resends with the
same `id`, which replaces the view in place. After that `list_views` shows each view's live errors, for example a path
that only fails on some actors, and the conversation carries on: "only the ones shooting at me", "colour by distance".

The rest of this document is what happens inside the game once that spec arrives.

# Part 2: From the spec to the screen

## The example

"Show me every pawn within 50 m, a line from me to each one, and a table of their names and distances."

```json
{ "id": "nearby",
  "select":  { "class": "Pawn", "near": { "location": "$Viewer", "radius_m": 50 } },
  "columns": [ { "name": "Name", "expr": "$Name" },
               { "name": "Dist", "expr": "$distance($Self, $Viewer)", "format": "%.1f m" } ],
  "sort": "Dist",
  "views": [ { "type": "table", "title": "Pawns within 50m" },
             { "type": "line", "from": "$Viewer", "to": "$Self" } ] }
```

It goes to the MCP tool `debugview_add_view` on the process's MCP server.

## The path at a glance

```
 MCP debugview_add_view              console: LiveDebugView.Run add_view {...}
          |                                         |
 FOperationTool::RunAsync                LiveDebugViewCommands Run()
          \_________________  __________________/
                            \/
             ULiveDebugViewSubsystem::Submit         one entry point for every caller
                     |                     \
        (standalone / server)        (client connected to a server)
                     |                       ForwardRequest -> ServerRequest RPC -> server's ExecuteRequest
                     v
             ExecuteRequest -> AddView
                     |
             ParseViewSpec       JSON -> FDebugViewSpec; every expression compiled and name-checked now
                     |
             Views list          evaluated at the spec's rate_hz from Tick
                     |
             EvaluateView        select rows -> columns -> sort/limit -> tables + shapes = FViewResult
                     |
        +------------+---------------------------------+
        |                                              |
   draw here (has a local player)           replicate (server with connected viewers)
   DrawShapes + DrawCanvas                  serialize -> FSendScheduler -> chunked reliable RPCs
                                                       -> client reassembles -> ReplicatedResults -> draw
```

## 1. The request arrives

**MCP.** The `LiveDebugViewMcp` plugin (its own plugin, NoRedist like the MCP server, so `LiveDebugView` itself
isn't) registers one `IModelContextProtocolTool` per operation, plus `debugview_help`, with the engine's MCP server
(`IModelContextProtocolModule::AddTool`, in `LiveDebugViewMcpTools.cpp`), so they're served next to the engine's other
MCP tools. Each tool's schema comes from a small table of parameters; `RunAsync` turns the arguments into the operation's
parameters (spec and selector objects become JSON text) and calls `Submit`. Registering tools directly, rather than as a
`UToolsetDefinition`, keeps them working in cooked builds without a cook-time manifest. On shutdown the module calls
`CancelPendingCalls`, which completes every waiting call with an error and removes its ticker.

**Console.** `LiveDebugView.Run add_view {...}` (`LiveDebugViewCommands.cpp`) builds the same parameters with
`MakeOperationParams` and calls the same `Submit`, asking for forwarded replies to be logged since a console user can't
poll for them.

Both share one operations table (`GetOperationTable` in `LiveDebugViewSubsystem.cpp`), so the tools and the console
can't drift apart.

## 2. Deciding where it runs

`ULiveDebugViewSubsystem::Submit` decides:

- **Client-side operations** (`connect`, `get_response`) run here and are never forwarded.
- **A client connected to a server running Live Debug View** forwards the request (`PrepareForwarding`). The first
  request asks the server for a replicator by sending the `LiveDebugViewConnect` cheat (`ServerExec`, handled by
  `ULiveDebugViewCheatExtension`) and returns "retry". If no replicator comes within 3 s, requests run client-locally
  until the next ask, with back-off (10 s, doubling to 60 s). Once the replicator arrives, `ForwardRequest` sends
  `ServerRequest(RequestId, Operation, ParamsJson)` and returns `{"pending": id}`. Before sending, the client itself
  refuses a request while 4 are still pending, or one longer than `GetMaxRequestLength`.
- **Otherwise** (standalone, PIE, or the server itself) it calls `ExecuteRequest` here.

A client also connects on its own (`WantsAutoConnect`) while `LiveDebugView.AutoConnect` is on or
`OnIsAgentTransportServing` returns true, which `LiveDebugViewMcp` binds to "the MCP server is running".

The MCP tool hides the retry and the pending id. It pins the world's subsystem when the call is submitted, so retries
and polls never move to another world, then resubmits while connecting and polls `get_response` on a core ticker until
the reply arrives. Ticks are skipped while an editor slow task or a modal window is up, the same check the MCP server
makes. Only if the reply takes over 15 s (`ForwardedReplyWaitSeconds`) does it return the pending id, recorded against
the MCP session so another session's `get_response` can't collect it.

On the server, `ALiveDebugViewReplicator::ServerRequest` runs the request as that player only if all of these hold:

- The player has fewer than `MaxResponsesInFlight` (4) replies, and under `MaxQueuedResponseBytes` (8 MB), still going
  out (`CanAcceptRequest`). Otherwise it isn't run and gets a `busy` error, or past `MaxBusyResponsesQueued` no reply.
- `LiveDebugView.AllowClientRequests` is on.
- The player is allowed cheats (`IsAllowedLiveDebugView`: a cheat manager, or the game mode's `AllowCheats`).
- The request is within `GetMaxRequestLength` (`MaxRequestLength`, 65534 characters when pure ANSI and fewer
  otherwise, in `Public/LiveDebugViewReplicator.h`), the most its RPC string can carry.
- It parses.

A reply over `MaxChunksPerPayload` chunks (4 MB) is replaced by a short error, as is one that would take the queued
replies past 8 MB. The reply comes back as `ClientResponseChunk`s. The client keeps it in `CompletedResponses` (at most
64, for 60 s) until `get_response` collects it (the waiting MCP tool does this), or logs it if it came from the
console. Views a player adds this way are private to them, and `$Viewer` means their pawn.

## 3. Compiling the spec

`AddView` calls `ParseViewSpec` (`LiveDebugViewSpec.cpp`). Nothing about the spec is left to evaluation time:

- **Strict JSON.** An unknown field or a wrong type is an error with its JSON path and a "did you mean" suggestion
  (`CheckFields`), so a typo can't silently do nothing. Brackets that don't match or nest deeper than `MaxJsonDepth`
  (64) are refused before the engine's reader sees them (`HasUnsafeJsonNesting`, `LiveDebugViewJson.h`).
- **Bounded.** Limits are checked here too, as constants at the top of `LiveDebugViewSpec.cpp`: ids at most
  `MaxIdLength` (128) characters of letters, digits, `_ . -`; at most 64 each of columns, views, table rules, rings,
  tracker metrics, computed columns and shown stats; `MaxTablesPerResult` (16) tables. Expressions take at most
  `MaxFunctionArguments` (16) arguments per call and nest at most `MaxExpressionDepth` (64) deep; label templates hold
  at most 64 placeholders and are cut at `MaxTemplateLength` (4096) characters.
- **Expressions compile now.** Each `expr`, `where`, shape parameter and `let` goes through
  `FExpression::Compile`:
  lexer (`LiveDebugExpressionLexer`), then parser (`LiveDebugExpressionParser`, a syntax tree), then binder
  (`LiveDebugExpressionBinder`). The binder resolves every name into an `FExpressionNode` tree:
  - builtins such as `$Name`;
  - `$functions` such as `$distance`, with their argument counts checked;
  - lets, in order;
  - references to column values.

  Evaluation then never compares strings to decide what to do. `$distance($Self, $Viewer)` becomes a Function node
  with Self and Viewer children.
- **Viewer dependence is recorded.** `bUsesViewer` is set when `$Viewer` is reachable from anything the view
  evaluates, including through lets. That matters for replication (section 7).

If anything fails, the response lists every error at once and nothing is added.

## 4. Registering the view

Still in `AddView`:

- **Ownership.** With a requester (a forwarded request), the key `view:nearby` is recorded in `PrivateOwners` so only
  that player sees it. `CanRequesterClaim` stops one player replacing another's view.
- **Caps.** A world keeps at most `MaxViews` (64) views and `MaxTrackers` (32) trackers, and one remote player at most
  `MaxViewsPerPlayer` (16) and `MaxTrackersPerPlayer` (8), so one player can't fill the world's slots.
- **First evaluation now**, so the response includes a preview of the first 10 rows and any runtime errors (for
  example "no loaded class named ...").
- **Staggered start.** The first re-evaluation is delayed by a random fraction of `1 / rate_hz`, so views added
  together don't all evaluate on the same frames.

## 5. Evaluating every tick

`ULiveDebugViewSubsystem` is a tickable world subsystem, but it only ticks while there is something to do
(`IsTickable`):

- views or trackers exist;
- replicators exist;
- a player has asked for a replicator;
- replicated results or uncollected forwarded replies are held;
- a client wants to connect on its own (`WantsAutoConnect`).

Each `Tick` counts each view down in real time (so views stay live under slomo; trackers sample in game time) and calls
`EvaluateView` when its time comes. It ticks while paused too, but nothing is re-evaluated then; the last results keep
drawing and replicating.

`UE::LiveDebugView::EvaluateView` (`LiveDebugViewEvaluator.cpp`) works in four steps:

1. **Select rows** (`SelectObjects`). The class is found once and cached (`FindClassByName`,
   `LiveDebugExpressionClasses.cpp`): a full path, or a short name also tried without its `A`/`U` prefix and with
   `_C`. Short names are looked up with `StaticFindAllObjectsFast` on an existing `FName`, so nothing is logged or
   added to the name table; a native class wins, and several Blueprint classes sharing the name are an error listing
   their full paths. Actor classes use `TActorIterator`; component classes come straight from the object hash
   (`GetObjectsOfClass`). `name` keeps objects whose name contains it (case-sensitive). Then `near` keeps those
   within the radius, nearest first, then `where` filters (its lets carry over to the row), then `max` caps.
2. **Evaluate columns** per row. A bare name like `Health` or `Controller.Pawn` is looked up by reflection on the row
   (`ResolveMember`): UPROPERTYs including Blueprint variables, and functions `IsCallableFunction` accepts: const,
   no parameters, a return value, not net, exec or static, and not BlueprintCallable ones marked `BlueprintPure=false`
   (a const function that opts out of purity is taken to have side effects). `describe_actor` lists and calls the
   same set. Each let is evaluated at most once per row. Column values are stored as display values (structs and
   arrays become text), so views that need a struct's members read them through a let rather than the column.
3. **Sort and limit.** With a sort, only the sort column is evaluated for every candidate; the other columns are
   evaluated only for rows that survive the limit.
4. **Build what each view draws.** A `table` becomes an `FTableResult` (cells formatted, rule colours applied). A
   `line` adds one `FShape` per row from `$Viewer` to `$Self`. Shape parameters reuse the row's lets and column values
   rather than evaluating them again. A view stops at `MaxShapesPerView` (2000) shapes, with an error.

The output is an `FViewResult`: columns, rows, tables, shapes and errors, with no live object pointers in what gets
drawn.

## 6. Drawing locally

When the world has a local player (standalone, PIE, a listen-server host, or a client), `Tick` draws:

- **World shapes.** `DrawShapes` (`LiveDebugViewDrawing.cpp`) calls the engine's `DrawDebugLine`,
  `DrawDebugSphere`, `DrawDebugCone` and so on, for one frame, every frame.
- **Tables and labels.** `DrawCanvas` is registered with `UDebugDrawService` on the `Game` channel and calls
  `DrawResultsOnCanvas`, which stacks tables at their screen anchors and projects text labels.

In the example, that's a line from your pawn to each pawn within 50 m and a "Pawns within 50m" table, sorted by
distance.

## 7. When the game is a client of a dedicated server

The server has the authoritative data but no screen, so results travel to each viewer.

**One replicator per connected viewer.** `SyncReplicators` (about once a second, and straight after a request)
spawns an `ALiveDebugViewReplicator`, an owner-only `AInfo`, for each remote player who asked for one and is allowed
cheats. It destroys replicators for players who left, lost cheats, or after `AllowClientRequests` is turned off.

**Per viewer, per tick** (`UpdateReplication`):

- Skip views this player can't see (another player's private views). Trackers are sent every 0.1 s.
- A view with `bUsesViewer` is evaluated again for this viewer when its result was evaluated for someone else, so
  `$Viewer` is always *their* pawn. A view that doesn't use the viewer is serialized once per tick
  (`SerializeForClient`, capped at `LiveDebugView.MaxReplicatedShapes`) and the same bytes are shared by every
  replicator.
- Only what a client draws is serialized (`SaveDrawable`): tables are clipped to `MaxTableRowsDrawn` (40) rows plus the
  TOTAL row and cells to `MaxCellCharactersDrawn` (48) characters, with the rows left out counted in `NumOmittedRows`;
  only the first 5 errors go.
- Each payload's CRC is computed once (`FSerializedPayload`) and the replicator's `FSendScheduler` decides what goes
  when:
  - **Only changed results.** A payload whose CRC and bytes both match the last one queued for that view is skipped.
  - **One in flight per view.** The client acks each payload; newer versions wait until then. An unacked payload is
    resent `AckTimeoutSeconds` (5 s) after its last chunk went out, but not after `MaxAckTimeoutsPerPayload` (3)
    timeouts in a row on the same payload, since a client that can't read it never acks.
  - **A byte budget.** It refills in real time at min(`MaxBytesPerSecondPerViewer`, `ConnectionShare` x net speed),
    banking at most a second's worth. Sending pauses while the connection isn't net-ready, and new payloads wait while
    the chunks already queued would take over `MaxQueuedPayloadSeconds` (2 s) to send.
  - **Taking turns.** Payloads are split into `ChunkSize` (4 KB) chunks, queued least recently sent first, and views
    send round-robin, a chunk each, so one large view can't hold up the others.
  - **Size cap.** A payload over `MaxChunksPerPayload` (1024) chunks is dropped with one warning and remembered by CRC,
    so the client keeps its last good result.
  - **Reliable buffer cap.** Chunks go as `ClientReceiveChunk` reliable RPCs, at most `MaxChunksPerDrain` (8) per drain
    and never with more than a quarter of the channel's reliable buffer outstanding.
  - **Ordering.** Forwarded replies go first (they may overdraw the budget by a second's worth), then removals, then
    view data.

**On the client:**

- `ClientReceiveChunk` reassembles a payload, deserializes it (`SerializeDrawable`, format `DrawableVersion`) and
  acks it. A payload it can't read, such as one from a different build, isn't acked and warns once.
- `SetReplicatedResult` stores it in `ReplicatedResults`.
- The same `DrawShapes` and `DrawCanvas` draw it alongside any client-local views.
- When a view is removed on the server, `RemoveInactive` queues a `ClientRemoveResult` and the client drops it.
- Results only count from the current replicator, so a replicator being replaced can't leave stale shapes behind.

In single-process PIE with a client and server, the client world draws through this same replication path, so PIE
tests the networked code.

## 8. Trackers, briefly

`add_tracker` follows the same path (parse, register, tick, draw or replicate). The difference is that an `FTracker`
keeps state between ticks:

- It samples its metrics at `rate_hz` into a rolling window per row.
- Count metrics record transitions; sample metrics record min/mean/max/p95; history metrics record recent values.
- It rebuilds its table at most about 10 times a second.

Its memory is budgeted at parse time: `window_s` x `rate_hz` at most `MaxSamplesPerRow` (6000), a history's `keep` 1 to
`MaxHistoryLength` (50), and rows x metrics x samples plus history entries at most `MaxTrackedSamples` (16 bytes each)
per tracker. All trackers in a world, per-viewer copies included, share `MaxTotalTrackedSamples` (about 256 MB).

Because the stats build up over time, a shared tracker that uses `$Viewer` keeps a separate tracker per connected
viewer rather than being re-evaluated. A viewer whose copy would go over the budget gets an error instead of someone
else's stats.

## 9. What it costs when nobody is using it

- **Shipping:** the plugin is not built (denied in Shipping). It's Development/Test only, Win64 and Linux only, and
  off by default: a project enables it and `LiveDebugViewMcp`, both Optional, in its `.uproject`. Test builds compile
  out the engine's debug drawing, so only tables draw there.
- **Development/Test:** the subsystem doesn't tick until a view or tracker is added, a client connects, or (on a
  client) its MCP server is running, which makes it ask the server for a replicator. No replicators exist until a
  player with cheats connects. The tools are only reachable while the MCP server runs
  (`-ModelContextProtocolStartServer`, or `ModelContextProtocol.StartServer` in the console), on localhost.
- **Console commands:** Live Debug View doesn't run them; agents use the engine's ConsoleToolset (`RunConsoleCommand`).
  `LiveDebugView.Cheat <command>` (`LiveDebugViewCommands.cpp`) covers the one case that can't: a cheat sent while the
  debug camera is on, which it sends as the real controller (`FScopedDebugCameraOwner`) so the server RPC has a
  connection.
- **Server console:** dev/test servers run console commands from connected clients (the engine's `ServerExec` RPC), so
  a game server with client connections refuses `LiveDebugView.Run` unless launched with
  `-LiveDebugViewAllowServerConsole` (the editor is exempt). Forwarded tools go through the cheat-gated replicator
  instead.

## Where to look

| Step | Files |
|---|---|
| MCP tools (`LiveDebugViewMcp` plugin) | `Source/LiveDebugViewMcp/Private/LiveDebugViewMcpTools.h/.cpp`, `LiveDebugViewMcpModule.cpp` |
| Console | `LiveDebugViewCore/Private/LiveDebugViewCommands.cpp`, `LiveDebugViewDebugCamera.h/.cpp` |
| Submit, forwarding, ownership, ticking, replication | `LiveDebugViewCore/Private/LiveDebugViewSubsystem.cpp` |
| Connect cheat | `LiveDebugViewCore/Private/LiveDebugViewCheatExtension.cpp` |
| Spec parsing | `LiveDebugViewCore/Private/LiveDebugViewSpec.cpp`, `Public/LiveDebugViewSpec.h`, `LiveDebugViewJson.cpp` |
| Expressions | `LiveDebugViewCore/Private/Expression/*` (lexer, parser, binder, eval, functions, classes) |
| describe_actor | `LiveDebugViewCore/Private/LiveDebugReflection.cpp` |
| Row selection and evaluation | `LiveDebugViewCore/Private/LiveDebugViewEvaluator.cpp` |
| Drawing | `LiveDebugViewCore/Private/LiveDebugViewDrawing.cpp` |
| Network transport | `LiveDebugViewCore/Private/LiveDebugViewReplicator.cpp`, `LiveDebugViewSendScheduler.h/.cpp` |
| Serialization | `LiveDebugViewCore/Private/LiveDebugViewResult.cpp` |
| Trackers | `LiveDebugViewCore/Private/LiveDebugTracker.cpp`, `LiveDebugTrackerStats.cpp` |
