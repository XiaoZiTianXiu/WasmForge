---
name: ModularTestFramework
purpose: 'Authoring surface and execution substrate for modular plugin tests.'
status: experimental
---

## Purpose

This module defines what a test is and what it can do; the sibling ModularTestRunner module decides which tests run and how results leave the process. `UModularTest` runs three phases (Setup -> RunTest -> Teardown) with polling companions; a test passes when it records no unexpected errors and every expected-error pattern is met (XFAIL tests pass only if they recorded errors). `UModularTestSuite` brackets its tests - one suite instance per (plugin, companion, suite class) bucket - and provides the test world: `UTransientWorldTestSuite` creates and owns one, the base suite borrows the current play world.

## Status

- Treat the warm worker pool as an optimization, not a behavior contract. `-MTF.E2E.DisablePrewarmPool` disables only the eager pre-spawn; the claim/configure/release path is always live.

## Usage Notes

- Starting a test plugin? Begin from the test-plugin template shipped with the Modular Test Runner editor plugin, subclass `UModularTestSuite` (or `UTransientWorldTestSuite` for your own world) and `UModularTest`, and run it with `-ModularTest.Run=<YourPlugin> -MTF.Backend=InProcess`.
- Tests are backend-agnostic by construction: test-facing APIs carry no process-local types (`UObject*`, `UClass*`, `UWorld*`). World access happens inside op handlers running in the worker's process; test code holds only handles and wire-safe values. Do not widen the wire-safety trait to make a test compile.
- Author against both `-MTF.Backend=InProcess` and `MultiProcess` from the start. `FMTFEnvBuilder::RequireBackend` skips a mismatched suite rather than switching backends, and a failed suite setup skips the bucket's remaining tests - a green run may mean skipped, not passed.
- Role and op-handler methods are game-thread only. Content ops live on op handlers reached via `GetOps<THandler>()`, never on the role classes.
- `TickUntilInline` lambdas must be captureless and idempotent - they may run many times on the worker.
- Construct latent commands via `UE::MTF::MakeLatentCommand`.
- `FMTFObjectHandle::IsValid()` is identity (the producing op succeeded), never liveness - use the existence ops for liveness. `Refresh` runs worker-side (inside an op or `RunInline` lambda) after anything reparents or re-registers the target.
- The wire-safety trait rejects UObject pointers at the top level only; a forbidden pointer inside a wrapper USTRUCT compiles and is rejected at runtime on the worker.
- Op macro argument names must match the UFUNCTION parameter names exactly; on the multi-process backend a mismatch hard-fails the dispatch with a `LogMTFOpDispatch` error and the caller sees a default-constructed return.
- Widen a wait per call via `FMTFWaitOptions::MaxSeconds` rather than raising the `UMTFTimeoutSettings` globals. `bExpectTimeout` waits are dead test time - keep them in the low seconds.
- Deadlines suppress under a debugger or `-MTF.NoTimeouts`; join-in-progress provisioning waits are neither clamped by nor charged against the per-test deadline.

## Testing

- The framework tests itself: the companion plugin `Engine/Plugins/Tests/ModularTestFrameworkTests` holds unit-shaped `*SelfTests`, `MTFAcc_*` acceptance tests, and Python cases. Run locally with `-ModularTest.Run=<Plugin>` plus `-MTF.Backend=InProcess|MultiProcess`.
- Do not add plain automation tests for cases an MTF test can express; the only exceptions are cases MTF cannot express by definition, such as inline-assertion reporting outside any test or op scope.

## Dependencies

- Never depend on ModularTestRunner: the framework defines what a test is, the runner decides what runs. The dependency is one-way by design.
- ModularTestResolver is a public dependency so resolution strategies register as modular features; concrete resolvers live in the runner and never link into the framework.
- The public dependency set is minimal by policy. New dependencies go in PrivateDependencyModuleNames with a one-line reason comment; promoting one to public is an API decision.
- `WITH_MODULAR_TEST_RUNNER` is defined by this module's Build.cs; ModularTestRunner.Build.cs recomputes the same expression locally - change both together.

## Adding new code

- New author-facing override? Add it as BlueprintNativeEvent on both `UModularTest` and `UModularTestSuite`; assertions ship BlueprintCallable so scripting front ends keep parity.
- New op? Pick one authoring path - inline `MTF_OP`, named `DefineServerOp` tokens, or `MTF_DEFINE_SERVER_OPERATION` UCLASS methods - and preserve the proxy-mode direct-call fast path: it is why one body reads identically on both backends.
- New backend? Implement `IMTFBackendState` as an FGCObject and extend `AddReferencedObjects` for any held UObjects. Drive pool progression from the wait loop - the pool never self-ticks, because a ticker-driven pool stalls exactly when a test blocks the game thread.
- Worker-side message handlers run on any thread. Hop to the game thread with `FTSTicker` (fires at frame start), not `AsyncTask(GameThread)` (drains between tick groups mid-frame), before destroying actors or running GC.
- Touching the pool's reset path? Its claim-clear, re-advertise, and pump-ordering invariants are load-bearing and documented at their enforcement sites - break any one and the next suite's wait hangs.
- New wire-crossing type? A reflected USTRUCT in `Public/E2E` passing the wire-safety trait. A struct with a native serializer bypasses both runtime safety walkers - the author owns everything it carries across (`FNetIDVariant` is the precedent).
- Layout: backend, session, and transport implementations stay in `Private/`; wire message structs, the wire-safety trait, and the pool header are public because public templates and role headers instantiate them at call sites. Framework-internal helpers that must sit in public headers go under `UE::MTF::Private`.

## Deviations

- `FMTFAutomationShim` unregisters itself from `FAutomationTestFramework` in its constructor. Reason: MTF reports through the automation framework but is driven by its own executor and registry.
- `IMTFBackendState` derives `FGCObject`. Reason: non-UObject backends must keep staged role objects rooted across PIE start and in-test wait loops.
- Op identity for macro-authored ops is an FNV-1a string hash (compile-time for inline ops) rather than FName. Reason: FName indices are process-local, and the hash crosses the wire as int64 - uint64 zeroes through MessageBus reflection.
- Public UCLASSes are MinimalAPI and USTRUCTs carry no type-level export - exports are per-symbol - and friend declarations are the access-control scheme. Reason: headers must be public for authors while mutation stays with the framework's drivers; do not add a public setter to bypass a friend.
- thread_local scope stacks back the assertion macros. Reason: assertions need ambient context without an explicit argument.

## Performance Expectations

- The direct-call op shape is free by contract on the in-process path: no marshaling, no ProcessEvent, no per-op timeout. Changes that add cost there are regressions.
- Default waits are deliberately tight so a hung predicate surfaces in seconds.
- Liveness bounds silence, not slowness: a healthy worker whose game thread is starved by a long boot is not reaped.

## See also

- `../ModularTestRunner` - the runner side of the split: discovery, scheduling, executor, commandlet.
- `../../../ModularTestResolver` - interface-only resolver plugin; the modular-feature seam.
- `../../../Editor/ModularTestRunnerEditor` - runner UI, toolset, and the test-plugin template.
- `../../../Tests/ModularTestFrameworkTests` - the self-test companion.
