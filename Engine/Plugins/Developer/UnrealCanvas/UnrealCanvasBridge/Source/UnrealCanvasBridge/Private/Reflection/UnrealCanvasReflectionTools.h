// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UnrealCanvasBridgeTools.h"
#include "UnrealCanvasToolList.h"

#include "Containers/ArrayView.h"
#include "UObject/GCObject.h"

namespace UE::UnrealCanvasBridge
{

/**
 * GC-rooted holding pen for UObjects returned by CallBlueprintFunction — the
 * "implicit GC transaction" behind a Unreal Canvas graph run.
 *
 * Returned objects cross the bridge as object-path strings, so a transient
 * whose only reference was the return value is otherwise live only until the
 * next GC pass — a real window when minutes of generation sit between the
 * producing call and the downstream consumer. When the caller supplies a
 * `scopeId` (Unreal Canvas passes its per-run id), every UObject in the call's
 * return/out parameters is rooted here until the scope is released
 * (ReleaseExecutionScope from the run's finally) or expires.
 *
 * Lifecycle is implicit-open / explicit-close: the first Retain under a new
 * id creates the scope; Release drops it. A pre-GC sweep expires scopes idle
 * past a TTL as the backstop for a frontend that died mid-run — sweeping just
 * before GC is sufficient because rooting only ever matters at GC time.
 * Rooted objects that get destroyed anyway (editor undo of a transacted call,
 * ForceDelete) null out via AddStableReferenceArray rather than resurrecting.
 *
 * Game thread only (tools Run() on the game thread; so do GC callbacks).
 */
class FUnrealCanvasObjectScopeRegistry final : public FGCObject
{
public:
	static FUnrealCanvasObjectScopeRegistry& Get();

	/** Root InObjects under ScopeId, lazily creating the scope and refreshing its TTL. */
	void Retain(const FString& ScopeId, TArrayView<UObject* const> InObjects);

	/** Release every object rooted under ScopeId. Returns how many were held (0 for an unknown/expired scope). */
	int32 Release(const FString& ScopeId);

	//~ Begin FGCObject API
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;
	//~ End FGCObject API

private:
	FUnrealCanvasObjectScopeRegistry();
	virtual ~FUnrealCanvasObjectScopeRegistry() override;

	/** Drop scopes idle past the TTL. Runs from the pre-GC delegate. */
	void SweepExpired();

	struct FScope
	{
		TArray<TObjectPtr<UObject>> Objects;
		double LastTouchedSeconds = 0.0;
	};
	TMap<FString, FScope> Scopes;
	FDelegateHandle PreGcSweepHandle;
};

/**
 * Adds ReleaseExecutionScope, and the Blueprint function tools while
 * UUnrealCanvasBridgeSettings::bAllowBlueprintFunctionExecution is on.
 */
void AddReflectionTools(FUnrealCanvasToolList& OutTools);

} // namespace UE::UnrealCanvasBridge

/** MCP tool: enumerate BlueprintCallable STATIC functions (BlueprintFunctionLibrary
 *  statics — native and Blueprint-authored). By default restricted to the editor-safe
 *  subset (BlueprintPure natives + Blueprint-generated libraries); `showAll: true`
 *  lifts that to every callable static. Functions that can never be invoked over the
 *  bridge (latent, net, custom-thunk/wildcard, delegate/interface/map/set params) are
 *  excluded outright, not merely hidden. Tool name: ListBlueprintFunctions */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasListBlueprintFunctionsTool, "ListBlueprintFunctions");

/** MCP tool: describe one bridge-callable function's signature — each parameter's
 *  name, direction (in/out/inout/return), a neutral type descriptor (kind + cppType,
 *  enum options, struct/object class paths, array inner type), and the C++ default
 *  value when one is declared. Drives the Unreal Canvas blueprintCall node's dynamic pins.
 *  Tool name: GetBlueprintFunctionSignature */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasGetBlueprintFunctionSignatureTool, "GetBlueprintFunctionSignature");

/** MCP tool: invoke a bridge-callable static function on its class default object.
 *  Arguments arrive as a JSON object keyed by parameter name; enums accept value or
 *  display names, object params accept object-path strings (loaded synchronously),
 *  struct params accept nested JSON objects. Returns a JSON object of the return
 *  value and out-params. Runs synchronously on the game thread; `transact: true`
 *  wraps the call in an editor transaction so level mutations are undoable. An
 *  optional `scopeId` roots returned UObjects in FUnrealCanvasObjectScopeRegistry until
 *  the scope is released, so transients survive GC across a multi-call graph run.
 *  Tool name: CallBlueprintFunction */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasCallBlueprintFunctionTool, "CallBlueprintFunction");

/** MCP tool: release a CallBlueprintFunction retention scope (see
 *  FUnrealCanvasObjectScopeRegistry) — Unreal Canvas's executor calls this when a graph run
 *  finishes so objects rooted for the run become collectable again. Releasing
 *  an unknown (never-created or already-expired) scope is a valid no-op.
 *  Tool name: ReleaseExecutionScope */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasReleaseExecutionScopeTool, "ReleaseExecutionScope");
