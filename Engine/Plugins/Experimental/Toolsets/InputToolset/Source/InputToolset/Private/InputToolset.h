// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "InputCoreTypes.h"
#include "Math/Vector.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Templates/SharedPointer.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/ObjectKey.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "InputToolset.generated.h"

class UInputAction;
class UWorld;
class FDelayedHoldWatcher;

namespace UE::InputToolset::Private
{
	/** Binds and unbinds the engine's handler event for HandledTicks, once for the module's lifetime. */
	void StartHandlerEvents();
	void StopHandlerEvents();
}

/**
 * Identifies either an Enhanced Input action or a legacy key (set exactly one, not both) and the
 * value to inject for it, for holding several inputs together in one call.
 */
USTRUCT(meta = (PythonType))
struct FInputToolsetEntry
{
	GENERATED_BODY()

	/** The Enhanced Input action to target. Set this or Key, not both. */
	UPROPERTY(meta = (PythonReadWrite))
	TObjectPtr<const UInputAction> Action = nullptr;

	/** The legacy key to target, for mappings not yet on Enhanced Input. Set this or Action, not both. */
	UPROPERTY(meta = (PythonReadWrite))
	FKey Key;

	/**
	 * The value to inject; must be nonzero. For Action, components map to its ValueType: Boolean/Axis1D
	 * use X, Axis2D uses X/Y, Axis3D uses X/Y/Z. For Key, only X is used, as the depression amount --
	 * same for digital and analog keys; pass 1 for a normal press.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	FVector Value = FVector::ZeroVector;
};

/** Fields every InputToolset request takes. Each field's comment says whether it is required or optional. */
USTRUCT(meta = (PythonType))
struct FInputToolsetRequestBase
{
	GENERATED_BODY()

	/**
	 * Optional. The PIE or Game world whose player gets or is queried for the input, from SceneCaptureToolset.ListWorlds.
	 * Unset picks the first PIE world with a local player (a listen server's host, or the first client of a dedicated
	 * server), else the Game world.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	TObjectPtr<UWorld> World = nullptr;
};

/** Inputs to ApplyInput. A struct, so the tool can gain fields without changing its signature. */
USTRUCT(meta = (PythonType))
struct FInputToolsetApplyInputRequest : public FInputToolsetRequestBase
{
	GENERATED_BODY()

	/**
	 * Required. The actions or keys to press together, with their values. At least one, each action or key once, an
	 * axis key and its paired axis key (e.g. Gamepad_LeftX and Gamepad_Left2D) counting as one.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	TArray<FInputToolsetEntry> Entries;

	/**
	 * Optional. How long to hold before releasing, in seconds the target world plays: real (undilated) time, without
	 * ticks it does not play (PIE paused from the editor, a world that stops ticking) and at most 0.5 s a tick, so a
	 * debugger break or a long hitch does not use it up. The hold waits through those and goes on once play resumes.
	 * A press, or the release, that lands on a tick paused from the editor still reaches only bindings that run when
	 * paused, so start a tap with play running. Pausing the game itself (SetPause) does not stop the hold. 0, the
	 * default, holds for a single real tick, as a discrete tap. Must be finite and not negative.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	float DurationSeconds = 0.0f;
};

/** Inputs to IsInputApplied. A struct, so the tool can gain fields without changing its signature. */
USTRUCT(meta = (PythonType))
struct FInputToolsetIsInputAppliedRequest : public FInputToolsetRequestBase
{
	GENERATED_BODY()

	/** Required. The actions or keys to query. At least one. Value is ignored. */
	UPROPERTY(meta = (PythonReadWrite))
	TArray<FInputToolsetEntry> Entries;
};

/** Fields every InputToolset result carries. */
USTRUCT(meta = (PythonType))
struct FInputToolsetResultBase
{
	GENERATED_BODY()

	/**
	 * The world whose player got or was queried for the input, to pass to SceneCaptureToolset or to a later call. Weak,
	 * so a result kept after the session ends does not keep its world alive, and reads as none once that world is gone.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	TWeakObjectPtr<UWorld> World;

	/** PIE instance of World, or INDEX_NONE outside PIE. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 PIEInstance = INDEX_NONE;
};

/** What the game did with one ApplyInput entry, sampled at the end of each tick of the target world. */
USTRUCT(meta = (PythonType))
struct FInputToolsetEntryResult
{
	GENERATED_BODY()

	/** Ticks of the target world on which the entry was held. At least 1. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 HeldTicks = 0;

	/**
	 * Ticks, from the press to the last tick sampled after the release, on which the game ran an input handler for the
	 * entry: an Enhanced Input event binding of the action, on any trigger event, or for a Key a binding of an Enhanced
	 * Input action, legacy action or axis it mapped to when that tick started, or a raw binding of the key. One tick is
	 * sampled after the release, and up to four while an Enhanced Input action of an entry still runs its triggers, so
	 * the Completed handler of an action whose trigger fires on release (e.g. Released or Tap) counts. For a Key, once
	 * the key is up, only the end (Completed or Canceled) of an action it drove still counts. Counted the same
	 * way for Enhanced Input and legacy input, from what the engine reports for every handler it runs. 0 means no handler
	 * ran: bHasHandler and MappedTo tell why, and while the game is paused only bindings that execute when paused run.
	 * Legacy axis handlers count on ticks where they receive a nonzero value, so opposing keys that cancel out do not
	 * count. A key entry of a hold started during a tick, before the player processed that tick's input, counts that
	 * tick's handlers with its first held tick. An action entry of a hold started while its world ticks actors, e.g.
	 * from an input handler, counts from the next tick, and so does a key entry whose key something else holds down.
	 * Not counted: Enhanced Input value bindings and debug key bindings, which the engine runs without reporting, and
	 * code that polls key or action state. Counted though its
	 * callback is skipped: an Enhanced Input event binding whose target object was destroyed without unbinding, and a
	 * legacy binding whose target an earlier handler destroyed on the same tick, both of which the engine still reports.
	 * -1 in builds without UE_PLAYER_INPUT_INCLUDE_DEBUG, which Shipping leaves out by default: those sample one tick
	 * after the release only.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	int32 HandledTicks = 0;

	/**
	 * For a Key, the Enhanced Input actions mapped to it in the player's active contexts, then the legacy action and
	 * axis names mapped to it, then any Enhanced Input action mapped to it later during the hold (e.g. by a context the
	 * press itself added). With UE_PLAYER_INPUT_INCLUDE_DEBUG, that includes a mapping a handler removed again on the
	 * same tick. Empty for an Action.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FString> MappedTo;

	/**
	 * Whether, when the press starts, an input component the player controller processes binds the action, or for a
	 * Key the key itself or what it maps to then. Components below one that blocks input do not count. A binding is an
	 * event handler or an Enhanced Input value binding, which code reads with GetBoundActionValue. False means nothing in
	 * the player's input stack could react when the press started: a mapping added during the hold can still make
	 * HandledTicks nonzero. Not covered: UI bindings such as CommonUI actions, which this input never reaches, and code
	 * polling key or action state directly. An Enhanced Input event binding whose target object was destroyed without
	 * unbinding still counts, since the engine exposes no bound state for it.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	bool bHasHandler = false;
};

/** Where ApplyInput sent its input and what the game did with each entry. */
USTRUCT(meta = (PythonType))
struct FInputToolsetApplyResult : public FInputToolsetResultBase
{
	GENERATED_BODY()

	/** One result per request entry, in the same order. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FInputToolsetEntryResult> Entries;
};

/** Whether one IsInputApplied entry is active. */
USTRUCT(meta = (PythonType))
struct FInputToolsetEntryState
{
	GENERATED_BODY()

	/** For an Action, whether InputToolset is injecting it. For a Key, whether the player's input has it pressed. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsApplied = false;
};

/** Which player IsInputApplied queried and whether each entry is active. */
USTRUCT(meta = (PythonType))
struct FInputToolsetIsInputAppliedResult : public FInputToolsetResultBase
{
	GENERATED_BODY()

	/** One state per request entry, in the same order. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FInputToolsetEntryState> Entries;
};

/** Async result of ApplyInput, completing once every entry is released. */
UCLASS()
class UInputToolsetApplyInputResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	bool SetValue(const FInputToolsetApplyResult& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(FInputToolsetApplyResult(InValue), Value);
	}

	UPROPERTY(meta = (PythonReadOnly))
	FInputToolsetApplyResult Value;
};

/**
 * Presses, holds and releases keys or Enhanced Input actions for the player in a running game (PIE or standalone),
 * e.g. to move, jump, fire or hold a key that shows a widget. Works for legacy key bindings and Enhanced Input,
 * without window focus. To click or type in UI widgets, use SlateInspectorToolset instead.
 */
UCLASS(MinimalAPI)
class UInputToolset : public ULocalPlayerSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
#if !UE59_COMPAT // USubsystem::ShouldRequireModuleLoadedForCreation is UE6-only (56897598)
	virtual bool ShouldRequireModuleLoadedForCreation() const override { return true; }
#endif
	virtual void Deinitialize() override;

	//~ Begin IToolsetProvider
	virtual bool UsesInstanceDispatch() const override { return true; }
	virtual UObject* ResolveToolDispatchTarget() const override;
	//~ End IToolsetProvider

	/**
	 * Presses one or more actions/keys together, holds them for DurationSeconds, then releases them,
	 * completing one tick after the release, or up to four while an Enhanced Input action still runs its triggers.
	 * Input goes straight into the player's input: no window focus is needed, the UI input mode does not block it,
	 * and UI bindings routed by the game viewport (e.g. CommonUI actions) never see it.
	 * PIE clients running in another process cannot be reached.
	 * An entry whose action or key another ApplyInput call on the same player still holds is refused until that call
	 * completes, since the first release would cut the other hold short.
	 * Example: {"request": {"entries": [{"key": {"keyName": "SpaceBar"}, "value": {"x": 1, "y": 0, "z": 0}}],
	 * "durationSeconds": 0.2}}.
	 * @param Request The entries to hold (required), how long, and the World whose player gets them (optional).
	 * @return An async result with the world that got the input and, per entry, the held and handled tick counts,
	 *         what a key is mapped to and whether a handler is bound. Check HandledTicks and bHasHandler before
	 *         concluding that the game ignored the input, then check the game state itself.
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Write"), Category = "InputToolset")
	UInputToolsetApplyInputResult* ApplyInput(const FInputToolsetApplyInputRequest& Request);

	/**
	 * Reports whether each entry is currently active. Only Key reads player input.
	 * @param Request The entries to query (required) and the World whose player to query (optional), as for ApplyInput.
	 * @return The world queried and one state per request entry, in the same order.
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Read"), Category = "InputToolset")
	FInputToolsetIsInputAppliedResult IsInputApplied(const FInputToolsetIsInputAppliedRequest& Request);

private:
	/** Starts the hold on this subsystem's own player, once ApplyInput has checked the arguments and picked the player. */
	UInputToolsetApplyInputResult* StartHold(const TArray<FInputToolsetEntry>& Entries, float DurationSeconds);

	/** The subsystem of World's local player, or this one when World is unset. Null with OutError set on failure. */
	UInputToolset* ResolveTarget(UWorld* World, FString& OutError);

	/**
	 * Holds on this local player that haven't completed yet, so Deinitialize can cancel them
	 * before this local player (and, if it's unloading, the module) goes away. Pruned of expired
	 * entries each time a hold starts on this player.
	 */
	TArray<TWeakPtr<FDelayedHoldWatcher>> PendingWatchers;

	/** Set when Deinitialize starts, so a completion callback cannot start a hold that would outlive this player. */
	bool bIsShuttingDown = false;

	/** Keys and actions the holds in progress on this player hold, so another hold of the same one is refused. */
	TSet<FKey> HeldKeys;
	TSet<TObjectKey<UInputAction>> HeldActions;
};
