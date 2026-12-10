// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InputToolset.h"

#include "Algo/AnyOf.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Components/InputComponent.h"
#include "Containers/ArrayView.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Containers/Set.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedActionKeyMapping.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/PlayerInputDebugging.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "HAL/IConsoleManager.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputKeyEventArgs.h"
#include "InputTriggers.h"
#include "KeyState.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/EnumClassFlags.h"
#include "Misc/NotNull.h"
#include "Templates/Casts.h"
#include "Templates/Function.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtr.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InputToolset)

/**
 * Holds input until the target world has played for DurationSeconds and at least MinHeldTicks ticks, then releases it
 * and completes after one more tick of that world, so a handler that runs on release is sampled too. It samples further
 * ticks, up to MaxTicksAfterRelease after the release, while OnSample reports the input still active: a trigger that
 * fires on release (e.g. Released or Tap) triggers on the tick after it, and Enhanced Input then runs the action's
 * Completed handlers one tick later.
 *
 * All of it runs at FWorldDelegates::OnWorldTickEnd of the target world: that fires after actor tick, so after the
 * player controller has processed that tick's input. Only ticks that started after the hold count: a hold started
 * partway through a tick, after the controller processed its input, would otherwise be released on a tick that never
 * saw it. MinHeldTicks is the number of ticks it takes for injected input to be consumed once, so a zero-duration tap
 * still reaches the game. Play time is the real (undilated) time of the world's ticks, without those it does not tick
 * or is paused from the editor, and at most MaxCountedTickSeconds a tick. So a hold waits through PIE paused from the
 * editor, a world that stops ticking, a debugger break or a long hitch, and goes on once play resumes. The player still
 * processes input on ticks paused from the editor, as paused input, so a press or release that lands on one reaches
 * only bindings that run when paused. Pausing the game itself (SetPause) does not stop a hold. It ends early only if
 * the world is destroyed or the player's subsystem shuts down. With EnhancedInput.ApplyForcedInputAtConsumeTime off
 * (not the default), Enhanced Input queues a held action's value on every engine frame, and a world that does not tick
 * drains that queue only once it ticks again.
 *
 * Not in an anonymous namespace: UInputToolset needs to forward-declare it to track and cancel
 * pending watchers from Deinitialize.
 */
class FDelayedHoldWatcher : public TSharedFromThis<FDelayedHoldWatcher>
{
public:
	/**
	 * OnSample runs at the end of each target world tick, given that world and whether the input was held on that tick,
	 * and returns whether the game is still processing the input, which keeps a released hold sampling.
	 * OnRelease stops the input. OnComplete completes the result once the ticks after the release have been sampled.
	 * OnFinish runs once when the hold is over, right before its result completes or fails.
	 */
	static TWeakPtr<FDelayedHoldWatcher> Start(
		TNotNull<UAsyncFunctionResult*> InResult,
		double InDurationSeconds,
		int32 InMinHeldTicks,
		TNotNull<UWorld*> InTargetWorld,
		TFunction<bool(const UWorld&, bool)> InOnSample,
		TFunction<void()> InOnRelease,
		TFunction<void()> InOnComplete,
		TFunction<void()> InOnFinish)
	{
		TSharedRef<FDelayedHoldWatcher> Watcher = MakeShared<FDelayedHoldWatcher>();
		Watcher->Result = TStrongObjectPtr<UAsyncFunctionResult>(InResult);
		Watcher->TargetWorld = InTargetWorld;
		Watcher->DurationSeconds = InDurationSeconds;
		Watcher->MinHeldTicks = InMinHeldTicks;
		Watcher->OnSample = MoveTemp(InOnSample);
		Watcher->OnRelease = MoveTemp(InOnRelease);
		Watcher->OnComplete = MoveTemp(InOnComplete);
		Watcher->OnFinish = MoveTemp(InOnFinish);
		Watcher->TickStartHandle = FWorldDelegates::OnWorldTickStart.AddRaw(
			&Watcher.Get(), &FDelayedHoldWatcher::OnWorldTickStart);
		Watcher->TickEndHandle = FWorldDelegates::OnWorldTickEnd.AddRaw(
			&Watcher.Get(), &FDelayedHoldWatcher::OnWorldTickEnd);
		// The ticker owns the watcher until it is done, and notices a target world that will never tick again.
		Watcher->CoreTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[This = Watcher.ToSharedPtr()](float) mutable -> bool
			{
				const bool bContinue = This->OnTick();
				if (!bContinue)
				{
					This.Reset();
				}
				return bContinue;
			}));

		return Watcher;
	}

	/** Called by Deinitialize on any watcher that hasn't completed on its own yet. */
	void Cancel(const FString& Reason)
	{
		if (bIsDone)
		{
			return;
		}
		Stop();
		Release();
		OnFinish();
		Result->SetError(Reason);
		ReleaseCallbacks();
	}

private:
	/**
	 * Only TargetWorld's tick counts: other worlds (e.g. the editor world during PIE) can tick
	 * independently, without the target PlayerController having processed this input at all.
	 */
	void OnWorldTickStart(UWorld* World, ELevelTick, float)
	{
		if (World == TargetWorld.Get())
		{
			bHasSeenTickStart = true;
		}
	}

	void OnWorldTickEnd(UWorld* World, ELevelTick, float)
	{
		if (World != TargetWorld.Get() || bIsDone)
		{
			return;
		}
		if (!bHasSeenTickStart)
		{
			return;
		}
		// Stop removes the ticker that owns this watcher, so hold a reference until this call returns.
		const TSharedRef<FDelayedHoldWatcher> KeepAlive = AsShared();

		const bool bIsInputActive = OnSample(*World, !bIsReleased);
		if (bIsReleased)
		{
			++TicksAfterRelease;
			if (bIsInputActive && TicksAfterRelease < MaxTicksAfterRelease)
			{
				return;
			}
			Stop();
			OnFinish();
			OnComplete();
			ReleaseCallbacks();
			return;
		}
		if (!IsPausedFromEditor(*World))
		{
			++PlayedTicks;
			PlayedSeconds += FMath::Min(static_cast<double>(World->DeltaRealTimeSeconds), MaxCountedTickSeconds);
		}
		if (PlayedTicks >= MinHeldTicks && PlayedSeconds >= DurationSeconds)
		{
			Release();
		}
	}

	/**
	 * Whether World's play is paused from the editor (its Pause button, or a stop at a breakpoint): the world still
	 * ticks, for what ticks when paused, and its real time still runs. A single frame step plays a tick.
	 */
	static bool IsPausedFromEditor(const UWorld& World)
	{
		bool bIsPaused = World.IsPlayInEditor() && World.bDebugPauseExecution;
#if WITH_EDITOR
		bIsPaused = bIsPaused && !World.bDebugFrameStepExecutedThisFrame;
#endif
		return bIsPaused;
	}

	bool OnTick()
	{
		if (bIsDone)
		{
			return false;
		}
		if (!TargetWorld.IsValid())
		{
			/**
			 * The target world is gone (e.g. map/server travel): it will never tick again, so
			 * waiting for its next tick would hang this hold forever.
			 */
			Cancel(TEXT("The target world was destroyed while this hold was pending."));
			return false;
		}
		return true;
	}

	void Release()
	{
		if (!bIsReleased)
		{
			bIsReleased = true;
			OnRelease();
		}
	}

	/**
	 * Frees what the callbacks capture (the report, the handler counter) now, rather than when the ticker frees this
	 * watcher a frame later, so nothing of the hold outlives it.
	 */
	void ReleaseCallbacks()
	{
		OnSample = nullptr;
		OnRelease = nullptr;
		OnComplete = nullptr;
		OnFinish = nullptr;
	}

	void Stop()
	{
		bIsDone = true;
		FTSTicker::RemoveTicker(CoreTickerHandle);
		FWorldDelegates::OnWorldTickStart.Remove(TickStartHandle);
		FWorldDelegates::OnWorldTickEnd.Remove(TickEndHandle);
	}

	TStrongObjectPtr<UAsyncFunctionResult> Result;
	TWeakObjectPtr<UWorld> TargetWorld;
	FTSTicker::FDelegateHandle CoreTickerHandle;
	FDelegateHandle TickStartHandle;
	FDelegateHandle TickEndHandle;
	/** Set once the target world starts a tick after the hold began, so only ticks that can see the input are sampled. */
	bool bHasSeenTickStart = false;
	bool bIsReleased = false;
	bool bIsDone = false;
	TFunction<bool(const UWorld&, bool)> OnSample;
	TFunction<void()> OnRelease;
	TFunction<void()> OnComplete;
	TFunction<void()> OnFinish;
	/** A debugger break or a hitch is one long tick: it counts at most this much play time. */
	static constexpr double MaxCountedTickSeconds = 0.5;
	/**
	 * Ticks sampled after the release at most. The engine's release triggers need two. The limit ends a hold whose
	 * action something else keeps active, e.g. a key the player holds, or a trigger that waits for more input.
	 */
	static constexpr int32 MaxTicksAfterRelease = 4;
	double DurationSeconds = 0.0;
	/** Play time and ticks held so far, without ticks paused from the editor. */
	double PlayedSeconds = 0.0;
	int32 MinHeldTicks = 1;
	int32 PlayedTicks = 0;
	int32 TicksAfterRelease = 0;
};

namespace
{
	/** Per-entry lookups made while starting a hold. Kept on the stack for the usual few bindings. */
	using FActionList = TArray<const UInputAction*, TInlineAllocator<4>>;
	using FLegacyNameList = TArray<FName, TInlineAllocator<8>>;

	/**
	 * Finds the local player to dispatch to: prefers a live PIE world, falls back to Game, skips
	 * worlds with no local player (e.g. a dedicated-server world), and returns null if none is live.
	 */
	ULocalPlayer* ResolveLocalPlayer()
	{
		if (!GEngine)
		{
			return nullptr;
		}

		ULocalPlayer* GameWorldLocalPlayer = nullptr;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (!World)
			{
				continue;
			}

			ULocalPlayer* LocalPlayer = World->GetFirstLocalPlayerFromController();
			if (!LocalPlayer)
			{
				continue;
			}

			if (Context.WorldType == EWorldType::PIE)
			{
				return LocalPlayer;
			}
			if (Context.WorldType == EWorldType::Game && !GameWorldLocalPlayer)
			{
				GameWorldLocalPlayer = LocalPlayer;
			}
		}

		return GameWorldLocalPlayer;
	}

	/**
	 * Whether holds of A and B would disturb each other: the same key, or an axis and its paired 2D or 3D key (e.g.
	 * Gamepad_LeftX and Gamepad_Left2D), since UPlayerInput::InputKey mirrors a component axis event into the paired key.
	 */
	bool DoKeysShareState(const FKey& A, const FKey& B)
	{
		return A == B || A.GetPairedAxisKey() == B || B.GetPairedAxisKey() == A;
	}

	/**
	 * Validates that every entry sets exactly one of Action or Key, calling ReportError with a
	 * message naming the first offending index otherwise. Returns true only if all entries are valid.
	 */
	bool ValidateEntries(const TArray<FInputToolsetEntry>& Entries, TFunctionRef<void(const FString&)> ReportError)
	{
		for (int32 Index = 0; Index < Entries.Num(); ++Index)
		{
			const bool bHasAction = Entries[Index].Action != nullptr;
			const bool bHasKey = Entries[Index].Key.IsValid();
			if (bHasAction == bHasKey)
			{
				ReportError(FString::Printf(
					TEXT("Entries[%d] must set exactly one of Action or Key, but sets %s."),
					Index, bHasAction ? TEXT("both") : TEXT("neither")));
				return false;
			}
		}
		return true;
	}

	/**
	 * True if Entry's value is zero in every component the target actually reads: just X for a Key, or
	 * the leading N components of an Action's value for its ValueType (matching the same
	 * FMath::Max(1, int32(ValueType)) component count ProcessActionMappingEvent uses).
	 */
	bool HasZeroValue(const FInputToolsetEntry& Entry)
	{
		if (!Entry.Action)
		{
			return FMath::IsNearlyZero(Entry.Value.X);
		}

		const int32 NumComponents = FMath::Max(1, static_cast<int32>(Entry.Action->ValueType));
		for (int32 Component = 0; Component < NumComponents; ++Component)
		{
			if (!FMath::IsNearlyZero(Entry.Value[Component]))
			{
				return false;
			}
		}
		return true;
	}

	/** Checks the entries a request must carry: at least one, each setting exactly one of Action or Key. */
	bool ValidateRequiredEntries(const TArray<FInputToolsetEntry>& Entries, FString& OutError)
	{
		if (Entries.IsEmpty())
		{
			OutError = TEXT("Entries is required and must not be empty.");
			return false;
		}
		return ValidateEntries(Entries, [&OutError](const FString& Error) { OutError = Error; });
	}

	/** PIE instance of World, or INDEX_NONE outside PIE. */
	int32 GetPIEInstance(const UWorld* World)
	{
		const FWorldContext* WorldContext = GEngine && World ? GEngine->GetWorldContextFromWorld(World) : nullptr;
		return WorldContext && WorldContext->WorldType == EWorldType::PIE ? WorldContext->PIEInstance : INDEX_NONE;
	}

	/**
	 * Checks ApplyInput's own fields, before the World or the session, so a mistake gets the same error whatever else
	 * is wrong, as in IsInputApplied.
	 */
	bool ValidateApplyInputRequest(const FInputToolsetApplyInputRequest& Request, FString& OutError)
	{
		const TArray<FInputToolsetEntry>& Entries = Request.Entries;
		if (!ValidateRequiredEntries(Entries, OutError))
		{
			return false;
		}
		if (!FMath::IsFinite(Request.DurationSeconds) || Request.DurationSeconds < 0.0f)
		{
			OutError = TEXT("DurationSeconds must be a finite number and must not be negative.");
			return false;
		}
		// The first release of a repeated action or key would cut the other's hold short.
		for (int32 Index = 0; Index < Entries.Num(); ++Index)
		{
			for (int32 Earlier = 0; Earlier < Index; ++Earlier)
			{
				const bool bSameAction = Entries[Index].Action && Entries[Earlier].Action == Entries[Index].Action;
				const bool bSameKey = Entries[Index].Key.IsValid() && Entries[Earlier].Key.IsValid()
					&& DoKeysShareState(Entries[Earlier].Key, Entries[Index].Key);
				if (bSameAction || bSameKey)
				{
					OutError = FString::Printf(
						TEXT("Entries[%d] repeats Entries[%d], or is its paired axis key. Each action or key can appear once per call."),
						Index, Earlier);
					return false;
				}
			}
		}
		for (int32 Index = 0; Index < Entries.Num(); ++Index)
		{
			if (HasZeroValue(Entries[Index]))
			{
				OutError = FString::Printf(
					TEXT("Entries[%d] has a zero Value, which has no effect. Set a nonzero Value, or omit this entry."), Index);
				return false;
			}
		}
		return true;
	}

	/**
	 * Injects Key on Input, simulated as coming from PC's primary device. Only needs the base
	 * UPlayerInput API (InputKey), so this works whether or not Enhanced Input is present.
	 */
	void InjectLegacyKeyEvent(
		const APlayerController& PC, UPlayerInput& Input, const FKey& Key, EInputEvent Event, float AxisValue)
	{
		const FInputDeviceId DeviceToSimulate =
			IPlatformInputDeviceMapper::Get().GetPrimaryInputDeviceForUser(PC.GetPlatformUserId());

		FInputKeyEventArgs Args = FInputKeyEventArgs::CreateSimulated(
			Key, Event, AxisValue, Key.IsAnalog() ? 1 : 0, DeviceToSimulate);
		Args.DeltaTime = PC.GetWorld() ? PC.GetWorld()->GetDeltaSeconds() : (1.0f / 60.0f);

		Input.InputKey(Args);
	}

	/** Whether a legacy action mapping or key binding to BoundKey fires for Key: the same key, or AnyKey for any digital key. */
	bool LegacyBindingMatchesKey(const FKey& BoundKey, const FKey& Key)
	{
		return BoundKey == Key || (BoundKey == EKeys::AnyKey && !Key.IsAnalog());
	}

	/**
	 * The Enhanced Input actions Key drives in the player's active mapping contexts, including AnyKey, virtual key and
	 * paired axis mappings. OutIgnoredActions, if given, gets those whose every such mapping Enhanced Input ignores
	 * until the key is released (e.g. a context added while it was down), which it tracks under the mapping's own key.
	 */
	void FindActionsMappedToKey(const UEnhancedPlayerInput& Input, const FKey& Key, FActionList& OutActions,
		FActionList* OutIgnoredActions = nullptr)
	{
		FActionList NotIgnoredActions;
		// Enhanced Input substitutes AnyKey with any non-analog digital or button axis key.
		const bool bMatchesAnyKey = !Key.IsAnalog() && (Key.IsDigital() || Key.IsButtonAxis());
		// UPlayerInput::InputKey mirrors an axis into its paired 2D or 3D key, e.g. Gamepad_LeftX into Gamepad_Left2D.
		const FKey PairedAxisKey = Key.GetPairedAxisKey();
		for (const FEnhancedActionKeyMapping& Mapping : Input.GetEnhancedActionMappingsView())
		{
			// A virtual key mapping reads the platform key it stands for, e.g. Virtual_Gamepad_Accept a face button.
			const FKey MappedKey = Mapping.Key.GetVirtualKey();
			if (Mapping.Action && (MappedKey == Key || (PairedAxisKey.IsValid() && MappedKey == PairedAxisKey)
				|| (bMatchesAnyKey && Mapping.Key == EKeys::AnyKey)))
			{
				OutActions.AddUnique(Mapping.Action.Get());
				if (OutIgnoredActions)
				{
					if (Input.IsKeyIgnored(Mapping.Key, Mapping.Action.Get()))
					{
						OutIgnoredActions->AddUnique(Mapping.Action.Get());
					}
					else
					{
						NotIgnoredActions.AddUnique(Mapping.Action.Get());
					}
				}
			}
		}
		if (OutIgnoredActions)
		{
			OutIgnoredActions->RemoveAll(
				[&NotIgnoredActions](const UInputAction* Action) { return NotIgnoredActions.Contains(Action); });
		}
	}

	/**
	 * Whether Action's triggers were still running on Input's last input pass: started, ongoing or triggered. Enhanced
	 * Input then has an event left to raise for it, Completed or Canceled, on a later tick.
	 */
	bool IsActionActive(const UEnhancedPlayerInput& Input, const UInputAction* Action)
	{
		const FInputActionInstance* ActionData = Action ? Input.FindActionInstanceData(Action) : nullptr;
		return ActionData
			&& EnumHasAnyFlags(ActionData->GetTriggerEvent(), ETriggerEvent::Started | ETriggerEvent::Ongoing | ETriggerEvent::Triggered);
	}

	/** Legacy names a key is mapped to. Action bindings only read action names, axis bindings only axis names. */
	struct FLegacyNames
	{
		FLegacyNameList Actions;
		FLegacyNameList Axes;
	};

	/**
	 * The legacy action and axis names Key is mapped to, in the mappings the player's key maps are built from: the
	 * player's own copy of the project mappings, then the engine's. Only action mappings substitute AnyKey.
	 */
	void FindLegacyNamesMappedToKey(const UPlayerInput& Input, const FKey& Key, FLegacyNames& OutNames)
	{
		for (const TArray<FInputActionKeyMapping>* Mappings : { &Input.ActionMappings, &UPlayerInput::GetEngineDefinedActionMappings() })
		{
			for (const FInputActionKeyMapping& Mapping : *Mappings)
			{
				if (LegacyBindingMatchesKey(Mapping.Key, Key))
				{
					OutNames.Actions.AddUnique(Mapping.ActionName);
				}
			}
		}
		for (const TArray<FInputAxisKeyMapping>* Mappings : { &Input.AxisMappings, &UPlayerInput::GetEngineDefinedAxisMappings() })
		{
			for (const FInputAxisKeyMapping& Mapping : *Mappings)
			{
				if (Mapping.Key == Key)
				{
					OutNames.Axes.AddUnique(Mapping.AxisName);
				}
			}
		}
	}

	/**
	 * Builds the input stack a controller processes each tick. BuildInputStack is protected, and naming it through
	 * this derived type still calls the controller's own override, so components a project adds there count too.
	 */
	struct FInputStackAccess : public APlayerController
	{
		static TArray<UInputComponent*> Build(APlayerController& Controller)
		{
			TArray<UInputComponent*> InputStack;
			(Controller.*(&FInputStackAccess::BuildInputStack))(InputStack);
			return InputStack;
		}
	};

	/**
	 * Whether an input component PC processes binds one of Actions, Key or one of LegacyNames, with a delegate that can
	 * run. Walks the stack from the top, as UPlayerInput::ProcessInputStack does, and stops after a component that blocks
	 * input, since components below it never receive the input.
	 */
	bool HasHandler(
		APlayerController& PC, TConstArrayView<const UInputAction*> Actions, const FKey& Key, const FLegacyNames& LegacyNames)
	{
		const FKey PairedAxisKey = Key.IsValid() ? Key.GetPairedAxisKey() : FKey();
		const TArray<UInputComponent*> InputStack = FInputStackAccess::Build(PC);
		for (int32 StackIndex = InputStack.Num() - 1; StackIndex >= 0; --StackIndex)
		{
			const UInputComponent* InputComponent = InputStack[StackIndex];
			if (!IsValid(InputComponent))
			{
				continue;
			}
			if (const UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(InputComponent))
			{
				/**
				 * An event binding exposes no bound state, so one whose target object was destroyed without unbinding
				 * still counts: its GetUObject is then null, as for a lambda binding.
				 */
				for (const TUniquePtr<FEnhancedInputActionEventBinding>& Binding : EnhancedInputComponent->GetActionEventBindings())
				{
					if (Binding && Actions.Contains(Binding->GetAction()))
					{
						return true;
					}
				}
				for (const FEnhancedInputActionValueBinding& Binding : EnhancedInputComponent->GetActionValueBindings())
				{
					if (Actions.Contains(Binding.GetAction()))
					{
						return true;
					}
				}
#if DEV_ONLY_KEY_BINDINGS_AVAILABLE
				// Enhanced Input evaluates debug key bindings only in builds with this set, which leaves Shipping out.
				if (Key.IsValid())
				{
					for (const TUniquePtr<FInputDebugKeyBinding>& Binding : EnhancedInputComponent->GetDebugKeyBindings())
					{
						if (Binding && Binding->Chord.Key == Key)
						{
							return true;
						}
					}
				}
#endif
			}
			if (Key.IsValid())
			{
				// Legacy bindings count only with a bound delegate, since one without cannot run.
				for (const FInputKeyBinding& Binding : InputComponent->KeyBindings)
				{
					if (Binding.KeyDelegate.IsBound() && LegacyBindingMatchesKey(Binding.Chord.Key, Key))
					{
						return true;
					}
				}
				for (const FInputAxisKeyBinding& Binding : InputComponent->AxisKeyBindings)
				{
					if (Binding.AxisDelegate.IsBound() && Binding.AxisKey == Key)
					{
						return true;
					}
				}
				for (const FInputVectorAxisBinding& Binding : InputComponent->VectorAxisBindings)
				{
					if (Binding.AxisDelegate.IsBound() && (Binding.AxisKey == Key || (PairedAxisKey.IsValid() && Binding.AxisKey == PairedAxisKey)))
					{
						return true;
					}
				}
				for (const FInputGestureBinding& Binding : InputComponent->GestureBindings)
				{
					if (Binding.GestureDelegate.IsBound() && Binding.GestureKey == Key)
					{
						return true;
					}
				}
				// Touch bindings take every touch key.
				for (const FInputTouchBinding& Binding : InputComponent->TouchBindings)
				{
					if (Key.IsTouch() && Binding.TouchDelegate.IsBound())
					{
						return true;
					}
				}
			}
			for (int32 Index = 0; Index < InputComponent->GetNumActionBindings(); ++Index)
			{
				const FInputActionBinding& Binding = InputComponent->GetActionBinding(Index);
				if (Binding.ActionDelegate.IsBound() && LegacyNames.Actions.Contains(Binding.GetActionName()))
				{
					return true;
				}
			}
			for (const FInputAxisBinding& Binding : InputComponent->AxisBindings)
			{
				if (Binding.AxisDelegate.IsBound() && LegacyNames.Axes.Contains(Binding.AxisName))
				{
					return true;
				}
			}
			if (InputComponent->bBlockInput)
			{
				break;
			}
		}
		return false;
	}

#if UE_PLAYER_INPUT_INCLUDE_DEBUG
	class FHandlerCounter;

	/**
	 * Counters of the holds in progress, game thread only. The engine event is bound once for the module's lifetime
	 * (StartHandlerEvents), not per hold, so InputToolset never adds or removes a binding while a hold runs. Events off
	 * the game thread are ignored.
	 */
	TArray<FHandlerCounter*> ActiveHandlerCounters;
	FDelegateHandle HandlerExecutedHandle;

	/**
	 * Records, per entry of a hold, the ticks on which the game ran an input handler for it. It listens to the engine's
	 * player input debugging event, which Enhanced Input and the legacy input system both broadcast for every delegate
	 * they execute, so both systems count the same way and nothing is added to the game's input stack. What a key maps
	 * to is read when each tick of the target world starts, before the controller processes input, so handlers that
	 * change mappings during that tick do not change what counts for it.
	 */
	class FHandlerCounter
	{
	public:
		static constexpr bool bIsAvailable = true;

		FHandlerCounter(UPlayerInput& InInput, UWorld& InWorld, TConstArrayView<FInputToolsetEntry> Entries)
			: Input(&InInput)
			, World(&InWorld)
		{
			EntryActions.Reserve(Entries.Num());
			EntryKeys.Reserve(Entries.Num());
			for (const FInputToolsetEntry& Entry : Entries)
			{
				EntryActions.Add(Entry.Action.Get());
				EntryKeys.Add(Entry.Action ? FKey() : Entry.Key);
			}
			EntryNames.SetNum(Entries.Num());
			bHandledSinceSample.Init(false, Entries.Num());
			bKeyDownAtTickStart.Init(false, Entries.Num());
			bSkipActionEventsThisTick = InWorld.bInTick;
			bSkipKeyEventsThisTick.Init(false, Entries.Num());
			for (int32 Index = 0; Index < EntryKeys.Num(); ++Index)
			{
				const FKey& Key = EntryKeys[Index];
				bSkipKeyEventsThisTick[Index] = InWorld.bInTick && Key.IsValid() && InInput.IsPressed(Key);
			}
			RefreshMatchNames();
			TickStartHandle = FWorldDelegates::OnWorldTickStart.AddRaw(this, &FHandlerCounter::OnWorldTickStart);
			check(IsInGameThread());
			ActiveHandlerCounters.Add(this);
		}

		~FHandlerCounter()
		{
			FWorldDelegates::OnWorldTickStart.Remove(TickStartHandle);
			ActiveHandlerCounters.RemoveSingleSwap(this);
		}

		/**
		 * Called for every handler the engine reports. Off the game thread it can only be PhysicsAsyncInput evaluating
		 * its own mirror player input, a separate object that is never a hold's target, so ignoring those events drops
		 * none a hold could count. Handlers bound on that physics-thread route are not counted.
		 */
		static void DispatchHandlerExecuted(const UPlayerInput* PlayerInput, const UE::Input::FPlayerInputDebuggingArgs& Args)
		{
			if (!IsInGameThread() || ActiveHandlerCounters.IsEmpty())
			{
				return;
			}
			// A handler can start or end a hold, so walk a copy and skip counters that are gone.
			const TArray<FHandlerCounter*> Counters = ActiveHandlerCounters;
			for (FHandlerCounter* Counter : Counters)
			{
				if (ActiveHandlerCounters.Contains(Counter))
				{
					Counter->OnHandlerExecuted(PlayerInput, Args);
				}
			}
		}

		/**
		 * Whether a handler ran for entry EntryIndex since the previous sample, then clears it. A hold started inside a
		 * tick, before the controller processed input, so counts that tick's key handlers on the first tick it samples.
		 */
		bool ConsumeHandled(int32 EntryIndex)
		{
			const bool bHandled = bHandledSinceSample[EntryIndex];
			bHandledSinceSample[EntryIndex] = false;
			return bHandled;
		}

		/** Object paths of the Enhanced Input actions entry EntryIndex mapped to when the current tick started. */
		const TSet<FString>& GetTickStartActionPaths(int32 EntryIndex) const
		{
			return EntryNames[EntryIndex].EnhancedActions;
		}

	private:
		void OnWorldTickStart(UWorld* TickedWorld, ELevelTick, float)
		{
			if (TickedWorld == World.Get())
			{
				bSkipActionEventsThisTick = false;
				bSkipKeyEventsThisTick.Init(false, EntryKeys.Num());
				RefreshMatchNames();
				RefreshKeyStates();
			}
		}

		/**
		 * Whether each key entry's key is down when the tick starts, before the controller processes input. A handler
		 * that flushes the player's keys (e.g. when it opens a menu) clears bDown before it is reported, so this keeps
		 * the key active for that tick. The key's press and release events this tick survive a flush, which resets only
		 * RawValue, bDown and bDownPrevious, so those are read live.
		 */
		void RefreshKeyStates()
		{
			const UPlayerInput* PlayerInput = Input.Get();
			for (int32 Index = 0; Index < EntryKeys.Num(); ++Index)
			{
				const FKey& Key = EntryKeys[Index];
				bKeyDownAtTickStart[Index] = PlayerInput && Key.IsValid() && PlayerInput->IsPressed(Key);
			}
		}

		/** The names the engine reports for one entry's handlers, kept by the kind of binding that reports each. */
		struct FEntryNames
		{
			/** Object paths of the Enhanced Input actions: the entry's action, or the actions its key maps to. */
			TSet<FString> EnhancedActions;
			/**
			 * Those the key's mapping to which Enhanced Input ignores until the key is released, e.g. a context added while
			 * it was down: another key's trigger of the action is not this key's.
			 */
			TSet<FString> IgnoredEnhancedActions;
			/** Legacy action mapping names, which action bindings report. */
			TSet<FString> LegacyActions;
			/** Legacy axis mapping names, which axis bindings report. */
			TSet<FString> LegacyAxes;
			/** The key and its paired axis, which axis key and vector axis bindings report. */
			TSet<FString> Keys;
			/**
			 * Enhanced Input actions the key drove on the previous tick whose triggers still ran on its input pass. Once
			 * the key is up, their end is still the key's: a trigger that fires on release (e.g. Released or Tap)
			 * completes its action one tick after the tick of the release. Known limit: neither input system reports
			 * which key drove a handler, so if another key drives one of these actions too and is released on those
			 * ticks, that end counts for this key as well.
			 */
			TArray<TWeakObjectPtr<const UInputAction>> EndingActions;
		};

		void RefreshMatchNames()
		{
			const UPlayerInput* PlayerInput = Input.Get();
			const UEnhancedPlayerInput* EnhancedInput = Cast<UEnhancedPlayerInput>(PlayerInput);
			for (int32 Index = 0; Index < EntryNames.Num(); ++Index)
			{
				FEntryNames& Names = EntryNames[Index];
				TSet<FString> PreviousIgnoredActions = MoveTemp(Names.IgnoredEnhancedActions);
				/**
				 * Read before RefreshKeyStates, so the key's state is still the one the previous tick started with. A key
				 * that was down then drove the actions it maps to, except through a mapping Enhanced Input ignored. Once
				 * it is up, only the actions already ending stay, so one another input starts meanwhile does not join.
				 */
				const bool bWasKeyDown = bKeyDownAtTickStart[Index];
				const TArray<TWeakObjectPtr<const UInputAction>> PreviousEndingActions = MoveTemp(Names.EndingActions);
				Names = FEntryNames();
				if (const UInputAction* Action = EntryActions[Index].Get())
				{
					Names.EnhancedActions.Add(Action->GetPathName());
					continue;
				}
				const FKey& Key = EntryKeys[Index];
				if (!Key.IsValid() || !PlayerInput)
				{
					continue;
				}
				Names.Keys.Add(Key.GetFName().ToString());
				const FKey PairedAxisKey = Key.GetPairedAxisKey();
				if (PairedAxisKey.IsValid())
				{
					Names.Keys.Add(PairedAxisKey.GetFName().ToString());
				}
				if (EnhancedInput)
				{
					FActionList Actions;
					FActionList IgnoredActions;
					FindActionsMappedToKey(*EnhancedInput, Key, Actions, &IgnoredActions);
					for (const UInputAction* Action : Actions)
					{
						FString ActionPath = Action->GetPathName();
						const bool bDroveAction = bWasKeyDown
							? !(IgnoredActions.Contains(Action) || PreviousIgnoredActions.Contains(ActionPath))
							: PreviousEndingActions.Contains(Action);
						if (bDroveAction && IsActionActive(*EnhancedInput, Action))
						{
							Names.EndingActions.Add(Action);
						}
						Names.EnhancedActions.Add(MoveTemp(ActionPath));
					}
					for (const UInputAction* Action : IgnoredActions)
					{
						Names.IgnoredEnhancedActions.Add(Action->GetPathName());
					}
					/**
					 * Injecting the key's release clears the ignore before this tick evaluates it, so on a tick that starts
					 * with a release queued its mappings stay ignored. Without one, a mapping found not ignored is in use.
					 */
					const FKeyState* KeyState = PlayerInput->GetKeyState(Key);
					if (KeyState && KeyState->EventAccumulator[IE_Released].Num() > 0)
					{
						for (const FString& ActionPath : PreviousIgnoredActions)
						{
							if (Names.EnhancedActions.Contains(ActionPath))
							{
								Names.IgnoredEnhancedActions.Add(ActionPath);
							}
						}
					}
				}
				FLegacyNames LegacyNames;
				FindLegacyNamesMappedToKey(*PlayerInput, Key, LegacyNames);
				for (const FName& LegacyName : LegacyNames.Actions)
				{
					Names.LegacyActions.Add(LegacyName.ToString());
				}
				for (const FName& LegacyName : LegacyNames.Axes)
				{
					Names.LegacyAxes.Add(LegacyName.ToString());
				}
			}
		}

		void OnHandlerExecuted(const UPlayerInput* PlayerInput, const UE::Input::FPlayerInputDebuggingArgs& Args)
		{
			const UWorld* TargetWorld = World.Get();
			const UPlayerInput* TargetInput = Input.Get();
			if (!TargetInput || PlayerInput != TargetInput || !TargetWorld)
			{
				return;
			}
			// Enhanced Input reports the action's object path, which starts with a slash, and only once a handler ran.
			const bool bIsEnhancedInputEvent = Args.ActionName.StartsWith(TEXT("/"));
			// Raw key, touch and gesture bindings report Unknown, which can also be a legacy action or axis name.
			const bool bIsUnnamedEvent = Args.ActionName == TEXT("Unknown");
			const bool bHasValue = !Args.InputValue.IsNearlyZero();
			if (!bIsEnhancedInputEvent)
			{
				// Legacy handlers are reported when collected, and an input mode that suppresses legacy delegates (e.g. UI only) then drops them.
				const APlayerController* Controller = TargetInput->GetOuterAPlayerController();
				if (Controller && Controller->ShouldSuppressLegacyInputDelegates())
				{
					return;
				}
				/**
				 * Legacy axis handlers run on every tick while bound, so only ticks where they receive a value count. Unnamed
				 * events are left out of that test: they carry no axis value, and a gesture's value may be left unset.
				 */
				if (!bIsUnnamedEvent && !bHasValue)
				{
					return;
				}
			}
			const UInputComponent* Component = Args.InputComponent.Get();
			for (int32 Index = 0; Index < EntryNames.Num(); ++Index)
			{
				const FKey& Key = EntryKeys[Index];
				/**
				 * Neither input system reports which key drove a handler, so a key entry only counts while its key is down or
				 * had an event on this tick. While it is, a handler of an action it maps to counts even if another key also
				 * drives that action, since the action's value then includes this key's input. Down is read when the tick
				 * started too, since a handler may flush the keys before it is reported. Once the key is up, only the end
				 * of an action it drove still counts, Completed or Canceled, not what another key goes on triggering.
				 */
				const bool bKeyHadEvent = Key.IsValid() && HadKeyEvent(*TargetInput, Key);
				const bool bIsKeyActive = bKeyDownAtTickStart[Index] || bKeyHadEvent || TargetInput->IsPressed(Key);
				if (Key.IsValid() && !bIsKeyActive
					&& !(bIsEnhancedInputEvent && IsEndOfDrivenAction(*TargetInput, EntryNames[Index], Args.ActionName)))
				{
					continue;
				}
				if (Key.IsValid() ? bSkipKeyEventsThisTick[Index] : bSkipActionEventsThisTick)
				{
					continue;
				}
				if (IsEventForEntry(*TargetInput, EntryNames[Index], Key, bKeyHadEvent, Component, Args.ActionName,
					bIsEnhancedInputEvent, bIsUnnamedEvent, bHasValue))
				{
					bHandledSinceSample[Index] = true;
				}
			}
		}

		static bool IsEventForEntry(const UPlayerInput& KeyInput, const FEntryNames& Names, const FKey& Key,
			bool bKeyHadEvent, const UInputComponent* Component, const FString& ActionName, bool bIsEnhancedInputEvent,
			bool bIsUnnamedEvent, bool bHasValue)
		{
			if (bIsEnhancedInputEvent)
			{
				return Names.EnhancedActions.Contains(ActionName) && !Names.IgnoredEnhancedActions.Contains(ActionName);
			}
			if (bIsUnnamedEvent && bKeyHadEvent && IsUnnamedEventForKey(KeyInput, Component, Key))
			{
				return true;
			}
			// An Unknown event may also be a legacy action or axis of that name, which counts only with a value.
			if (bIsUnnamedEvent && !bHasValue)
			{
				return false;
			}
			/**
			 * A legacy name counts only through the kind of binding it is mapped as: action names through action bindings,
			 * which run only on the key event they bind (a press, a release, a repeat or a double click), axis names
			 * through axis bindings, key names through axis key bindings. The engine reports only the name, so an action
			 * and an axis sharing one name on one component can still be confused on a tick where this key has an event
			 * the action binds.
			 */
			return (Names.Keys.Contains(ActionName) && HasAxisKeyBindingNamed(Component, ActionName))
				|| (Names.LegacyActions.Contains(ActionName) && HasActionBindingNamed(KeyInput, Key, Component, ActionName))
				|| (Names.LegacyAxes.Contains(ActionName) && HasAxisBindingNamed(Component, ActionName));
		}

		/** Whether ActionName is one of Names' ending actions and Enhanced Input ended it on this input pass. */
		static bool IsEndOfDrivenAction(const UPlayerInput& KeyInput, const FEntryNames& Names, const FString& ActionName)
		{
			const UEnhancedPlayerInput* EnhancedInput = Cast<UEnhancedPlayerInput>(&KeyInput);
			for (const TWeakObjectPtr<const UInputAction>& WeakAction : Names.EndingActions)
			{
				const UInputAction* Action = WeakAction.Get();
				const FInputActionInstance* ActionData = EnhancedInput && Action ? EnhancedInput->FindActionInstanceData(Action) : nullptr;
				if (ActionData && EnumHasAnyFlags(ActionData->GetTriggerEvent(), ETriggerEvent::Completed | ETriggerEvent::Canceled)
					&& Action->GetPathName() == ActionName)
				{
					return true;
				}
			}
			return false;
		}

		/** Whether Key had a press, release, repeat or double-click event on this tick. Events survive a flush of keys. */
		static bool HadKeyEvent(const UPlayerInput& KeyInput, const FKey& Key)
		{
			if (KeyInput.WasJustPressed(Key) || KeyInput.WasJustReleased(Key))
			{
				return true;
			}
			const FKeyState* KeyState = KeyInput.GetKeyState(Key);
			return KeyState
				&& (KeyState->EventCounts[IE_Repeat].Num() > 0 || KeyState->EventCounts[IE_DoubleClick].Num() > 0);
		}

		/**
		 * Name bindings count with a bound delegate only, since one without cannot run. An action binding also has to
		 * bind an event Key had on this tick.
		 */
		static bool HasActionBindingNamed(
			const UPlayerInput& KeyInput, const FKey& Key, const UInputComponent* Component, const FString& ActionName)
		{
			for (int32 Index = 0; Component && Index < Component->GetNumActionBindings(); ++Index)
			{
				const FInputActionBinding& Binding = Component->GetActionBinding(Index);
				if (Binding.ActionDelegate.IsBound() && Binding.GetActionName().ToString() == ActionName
					&& BindingEventMatchesKey(KeyInput, Key, Binding.KeyEvent))
				{
					return true;
				}
			}
			return false;
		}

		/** Axis key and vector axis bindings report the key they are bound to. */
		static bool HasAxisKeyBindingNamed(const UInputComponent* Component, const FString& KeyName)
		{
			if (Component)
			{
				for (const FInputAxisKeyBinding& Binding : Component->AxisKeyBindings)
				{
					if (Binding.AxisDelegate.IsBound() && Binding.AxisKey.GetFName().ToString() == KeyName)
					{
						return true;
					}
				}
				for (const FInputVectorAxisBinding& Binding : Component->VectorAxisBindings)
				{
					if (Binding.AxisDelegate.IsBound() && Binding.AxisKey.GetFName().ToString() == KeyName)
					{
						return true;
					}
				}
			}
			return false;
		}

		static bool HasAxisBindingNamed(const UInputComponent* Component, const FString& AxisName)
		{
			if (Component)
			{
				for (const FInputAxisBinding& Binding : Component->AxisBindings)
				{
					if (Binding.AxisDelegate.IsBound() && Binding.AxisName.ToString() == AxisName)
					{
						return true;
					}
				}
			}
			return false;
		}

		/**
		 * Raw key, touch and gesture bindings report neither their key nor a name, so whether an unnamed event can be
		 * Key's: its component binds Key with a delegate (any touch key, for a touch binding), for what Key did on this
		 * tick. The engine reports a touch binding without a delegate too, so a press binding without one next to a
		 * release binding with one does not count a press. The caller also requires Key to have had an event on this tick. Two
		 * keys bound on one component that both get events on the same tick cannot be told apart.
		 */
		static bool IsUnnamedEventForKey(
			const UPlayerInput& KeyInput, const UInputComponent* Component, const FKey& Key)
		{
			if (!Component || !Key.IsValid())
			{
				return false;
			}
			for (const FInputKeyBinding& Binding : Component->KeyBindings)
			{
				if (Binding.KeyDelegate.IsBound() && LegacyBindingMatchesKey(Binding.Chord.Key, Key)
					&& BindingEventMatchesKey(KeyInput, Key, Binding.KeyEvent))
				{
					return true;
				}
			}
			for (const FInputGestureBinding& Binding : Component->GestureBindings)
			{
				if (Binding.GestureDelegate.IsBound() && Binding.GestureKey == Key)
				{
					return true;
				}
			}
			if (Key.IsTouch())
			{
				for (const FInputTouchBinding& Binding : Component->TouchBindings)
				{
					if (Binding.TouchDelegate.IsBound() && BindingEventMatchesKey(KeyInput, Key, Binding.KeyEvent))
					{
						return true;
					}
				}
			}
			return false;
		}

		/**
		 * Whether a binding of KeyEvent can run for what Key did on this tick, as the engine decides it: Key had that event
		 * (a press, a release, a repeat or a double click). Events survive a flush of the keys.
		 */
		static bool BindingEventMatchesKey(const UPlayerInput& KeyInput, const FKey& Key, EInputEvent KeyEvent)
		{
			const FKeyState* KeyState = KeyInput.GetKeyState(Key);
			return KeyState && KeyEvent < IE_MAX && KeyState->EventCounts[KeyEvent].Num() > 0;
		}

		TWeakObjectPtr<const UPlayerInput> Input;
		TWeakObjectPtr<const UWorld> World;
		TArray<TWeakObjectPtr<const UInputAction>> EntryActions;
		TArray<FKey> EntryKeys;
		TArray<FEntryNames> EntryNames;
		/** Per entry, whether a handler ran since the last sample. */
		TArray<bool> bHandledSinceSample;
		/** Per entry, whether its key was down when the current tick started. */
		TArray<bool> bKeyDownAtTickStart;
		/**
		 * Set when the hold starts while its world ticks actors, until that world's next tick starts. The controller may
		 * then be processing input already, and Enhanced Input reports a handler only after it ran, so a handler that
		 * started the hold, and those after it on that tick, would count for the action it injects too late for them.
		 */
		bool bSkipActionEventsThisTick = false;
		/**
		 * The same for a key entry, but only when something else already has the key down: the handlers it reports on
		 * that tick may then be that input's. A key nothing else drives is down only once the next input pass evaluates
		 * the hold's press, so its handlers on the start tick are the hold's. The key's events are not read here: until
		 * this tick's input pass they are still the previous pass's, e.g. the release of an earlier tap of the key. So
		 * a handler that runs on another input's release of the key and starts a hold of it counts for that hold.
		 */
		TArray<bool> bSkipKeyEventsThisTick;
		FDelegateHandle TickStartHandle;
	};
#else
	/** Builds without UE_PLAYER_INPUT_INCLUDE_DEBUG (Shipping by default) have no handler event, so HandledTicks reads -1. */
	class FHandlerCounter
	{
	public:
		static constexpr bool bIsAvailable = false;

		FHandlerCounter(UPlayerInput&, UWorld&, TConstArrayView<FInputToolsetEntry>)
		{
		}

		bool ConsumeHandled(int32)
		{
			return false;
		}

		const TSet<FString>& GetTickStartActionPaths(int32) const
		{
			static const TSet<FString> None;
			return None;
		}

	};
#endif
}

namespace UE::InputToolset::Private
{
	void StartHandlerEvents()
	{
#if UE_PLAYER_INPUT_INCLUDE_DEBUG
		/**
		 * Known limit, thread safety: OnPlayerInputEventExecuted is a plain multicast delegate, not a thread-safe one,
		 * and the engine broadcasts it only while something is bound. PhysicsAsyncInput evaluates a mirror player input
		 * on the physics thread, so with this binding in place its broadcasts can overlap the game thread's, a race
		 * inside the delegate's own broadcast that the game-thread check in DispatchHandlerExecuted cannot prevent. It
		 * needs a game that routes input through PhysicsAsyncInput, and the engine's PlayerInputDebugger has the same
		 * exposure while it captures. The fix belongs in the engine: broadcast this event on the game thread only.
		 */
		HandlerExecutedHandle = UE::Input::FPlayerInputDebugging::OnPlayerInputEventExecuted.AddStatic(&FHandlerCounter::DispatchHandlerExecuted);
#endif
	}

	void StopHandlerEvents()
	{
#if UE_PLAYER_INPUT_INCLUDE_DEBUG
		UE::Input::FPlayerInputDebugging::OnPlayerInputEventExecuted.Remove(HandlerExecutedHandle);
		HandlerExecutedHandle.Reset();
#endif
	}
}

UObject* UInputToolset::ResolveToolDispatchTarget() const
{
	ULocalPlayer* LocalPlayer = ResolveLocalPlayer();
	return LocalPlayer ? LocalPlayer->GetSubsystem<UInputToolset>() : nullptr;
}

void UInputToolset::Deinitialize()
{
	/**
	 * Cancel completes each result, and a completion callback may call ApplyInput again. StartHold refuses once
	 * bIsShuttingDown is set, and the loop walks a moved-out copy of the list.
	 */
	bIsShuttingDown = true;
	const TArray<TWeakPtr<FDelayedHoldWatcher>> Watchers = MoveTemp(PendingWatchers);
	PendingWatchers.Reset();
	for (const TWeakPtr<FDelayedHoldWatcher>& WeakWatcher : Watchers)
	{
		if (TSharedPtr<FDelayedHoldWatcher> Watcher = WeakWatcher.Pin())
		{
			Watcher->Cancel(TEXT("The local player is shutting down."));
		}
	}

	Super::Deinitialize();
}

UInputToolset* UInputToolset::ResolveTarget(UWorld* World, FString& OutError)
{
	if (!World)
	{
		return this;
	}
	if (!World->IsGameWorld())
	{
		OutError = FString::Printf(
			TEXT("%s is not a PIE or Game world. Pass a world from SceneCaptureToolset.ListWorlds."), *World->GetPathName());
		return nullptr;
	}

	ULocalPlayer* LocalPlayer = World->GetFirstLocalPlayerFromController();
	UInputToolset* Target = LocalPlayer ? LocalPlayer->GetSubsystem<UInputToolset>() : nullptr;
	if (!Target)
	{
		OutError = FString::Printf(
			TEXT("%s has no local player, e.g. it is a dedicated server. Pass a client world."), *World->GetPathName());
		return nullptr;
	}
	return Target;
}

UInputToolsetApplyInputResult* UInputToolset::ApplyInput(const FInputToolsetApplyInputRequest& Request)
{
	FString Error;
	if (!ValidateApplyInputRequest(Request, Error))
	{
		return UE::AsyncFunctionResult::MakeErrorResult<UInputToolsetApplyInputResult>(Error);
	}
	UInputToolset* Target = ResolveTarget(Request.World, Error);
	if (!Target)
	{
		return UE::AsyncFunctionResult::MakeErrorResult<UInputToolsetApplyInputResult>(Error);
	}
	// The hold runs on the target player's own subsystem, so its Deinitialize cancels it with that player.
	return Target->StartHold(Request.Entries, Request.DurationSeconds);
}

UInputToolsetApplyInputResult* UInputToolset::StartHold(const TArray<FInputToolsetEntry>& Entries, float DurationSeconds)
{
	using namespace UE::AsyncFunctionResult;

	if (bIsShuttingDown)
	{
		return MakeErrorResult<UInputToolsetApplyInputResult>(TEXT("The local player is shutting down."));
	}
	/**
	 * Two holds of one key or action would cut each other short: the first release lifts the key, or stops the
	 * action's single injection slot, while the other hold still reports it held. An axis and its paired axis key
	 * count as one key.
	 */
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		const FInputToolsetEntry& Entry = Entries[Index];
		const bool bIsHeld = Entry.Action
			? HeldActions.Contains(Entry.Action.Get())
			: Algo::AnyOf(HeldKeys, [&Entry](const FKey& HeldKey) { return DoKeysShareState(HeldKey, Entry.Key); });
		if (bIsHeld)
		{
			return MakeErrorResult<UInputToolsetApplyInputResult>(FString::Printf(
				TEXT("Entries[%d] is already held by another ApplyInput call on this player. Wait for it to complete."), Index));
		}
	}
	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
	if (!PC)
	{
		return MakeErrorResult<UInputToolsetApplyInputResult>(TEXT("No local player controller found. Start a Play In Editor or standalone session first."));
	}

	UPlayerInput* Input = PC->PlayerInput;
	if (!Input)
	{
		return MakeErrorResult<UInputToolsetApplyInputResult>(TEXT("The local player has no player input."));
	}

	// Only Action entries need Enhanced Input; a Key-only call works off PC->PlayerInput alone.
	const bool bHasAnyAction = Entries.ContainsByPredicate([](const FInputToolsetEntry& Entry) { return Entry.Action != nullptr; });
	UEnhancedInputLocalPlayerSubsystem* Subsystem =
		bHasAnyAction ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (bHasAnyAction && !Subsystem)
	{
		return MakeErrorResult<UInputToolsetApplyInputResult>(TEXT("The local player has no Enhanced Input subsystem. Is the Enhanced Input plugin enabled?"));
	}

	UWorld* TargetWorld = PC->GetWorld();
	TSharedRef<FInputToolsetApplyResult> Report = MakeShared<FInputToolsetApplyResult>();
	Report->PIEInstance = GetPIEInstance(TargetWorld);

	/**
	 * Per entry, what MappedTo lists: for a Key, the Enhanced Input actions and legacy names it maps to when the press
	 * starts, then any Enhanced Input action it maps to later in the hold (e.g. through a context the press itself adds).
	 */
	UEnhancedPlayerInput* EnhancedInput = Cast<UEnhancedPlayerInput>(Input);
	TArray<FKey> EntryKeys;
	TArray<TWeakObjectPtr<const UInputAction>> EntryActions;
	EntryKeys.Reserve(Entries.Num());
	EntryActions.Reserve(Entries.Num());
	Report->Entries.Reserve(Entries.Num());
	for (const FInputToolsetEntry& Entry : Entries)
	{
		FInputToolsetEntryResult& EntryReport = Report->Entries.AddDefaulted_GetRef();
		FActionList Actions;
		FLegacyNames LegacyNames;
		if (Entry.Action)
		{
			Actions.Add(Entry.Action.Get());
		}
		else
		{
			if (EnhancedInput)
			{
				FindActionsMappedToKey(*EnhancedInput, Entry.Key, Actions);
			}
			FindLegacyNamesMappedToKey(*Input, Entry.Key, LegacyNames);
			EntryReport.MappedTo.Reserve(Actions.Num() + LegacyNames.Actions.Num() + LegacyNames.Axes.Num());
			for (const UInputAction* Action : Actions)
			{
				EntryReport.MappedTo.Add(Action->GetPathName());
			}
			for (const FLegacyNameList* Names : { &LegacyNames.Actions, &LegacyNames.Axes })
			{
				for (const FName& LegacyName : *Names)
				{
					EntryReport.MappedTo.AddUnique(LegacyName.ToString());
				}
			}
		}
		EntryReport.bHasHandler = HasHandler(*PC, Actions, Entry.Key, LegacyNames);
		EntryReport.HandledTicks = FHandlerCounter::bIsAvailable ? 0 : INDEX_NONE;
		EntryKeys.Add(Entry.Action ? FKey() : Entry.Key);
		EntryActions.Add(Entry.Action);
	}

	// Started before the press, so only handlers that run from here on count for it.
	TSharedRef<FHandlerCounter> Counter = MakeShared<FHandlerCounter>(*Input, *TargetWorld, Entries);

	TArray<UInputModifier*> Modifiers;
	TArray<UInputTrigger*> Triggers;
	TArray<TWeakObjectPtr<const UInputAction>> WeakActions;
	TArray<FKey> Keys;
	WeakActions.Reserve(Entries.Num());
	Keys.Reserve(Entries.Num());
	for (const FInputToolsetEntry& Entry : Entries)
	{
		if (Entry.Action)
		{
			Subsystem->StartContinuousInputInjectionForAction(Entry.Action, FInputActionValue(Entry.Value), Modifiers, Triggers);
			WeakActions.Add(Entry.Action);
		}
		else
		{
			InjectLegacyKeyEvent(*PC, *Input, Entry.Key, IE_Pressed, Entry.Value.X);
			Keys.Add(Entry.Key);
		}
	}
	TArray<TObjectKey<UInputAction>> ActionKeys;
	ActionKeys.Reserve(WeakActions.Num());
	for (const TWeakObjectPtr<const UInputAction>& WeakAction : WeakActions)
	{
		ActionKeys.Emplace(WeakAction.Get());
	}
	HeldActions.Append(ActionKeys);
	HeldKeys.Append(Keys);
	/**
	 * Frees them once the hold is over, not at its release: the ticks after the release still sample it, so another
	 * hold of the same action or key would overlap that tick. Actions go by the identity stored above, which an action
	 * collected since still has.
	 */
	TFunction<void()> FreeHeldInput =
		[ActionKeys = MoveTemp(ActionKeys), Keys, WeakThis = TWeakObjectPtr<UInputToolset>(this)]()
	{
		if (UInputToolset* This = WeakThis.Get())
		{
			for (const TObjectKey<UInputAction>& ActionKey : ActionKeys)
			{
				This->HeldActions.Remove(ActionKey);
			}
			for (const FKey& Key : Keys)
			{
				This->HeldKeys.Remove(Key);
			}
		}
	};

	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> WeakSubsystem(Subsystem);
	TWeakObjectPtr<APlayerController> WeakPC(PC);
	TWeakObjectPtr<UPlayerInput> WeakInput(Input);
	TWeakObjectPtr<UEnhancedPlayerInput> WeakEnhancedInput(EnhancedInput);
	UInputToolsetApplyInputResult* Result = NewObject<UInputToolsetApplyInputResult>();
	TWeakObjectPtr<UInputToolsetApplyInputResult> WeakResult(Result);
	TWeakObjectPtr<UWorld> WeakTargetWorld(TargetWorld);
	/**
	 * With EnhancedInput.ApplyForcedInputAtConsumeTime off, injected actions are queued after the world tick and only
	 * consumed on the next one, so they must stay held for two ticks to reach the game.
	 */
	static const IConsoleVariable* ApplyForcedInputAtConsumeTime =
		IConsoleManager::Get().FindConsoleVariable(TEXT("EnhancedInput.ApplyForcedInputAtConsumeTime"));
	const bool bActionsConsumedNextTick = bHasAnyAction && ApplyForcedInputAtConsumeTime && !ApplyForcedInputAtConsumeTime->GetBool();
	const int32 MinHeldTicks = bActionsConsumedNextTick ? 2 : 1;

	TWeakPtr<FDelayedHoldWatcher> Watcher = FDelayedHoldWatcher::Start(Result, DurationSeconds, MinHeldTicks, TargetWorld,
		[Report, EntryKeys = MoveTemp(EntryKeys), EntryActions = MoveTemp(EntryActions), WeakEnhancedInput, Counter](
			const UWorld& World, bool bIsHeld)
		{
			const UEnhancedPlayerInput* PlayerInput = WeakEnhancedInput.Get();
			/**
			 * Whether an entry's action, or an action its key maps to, still runs its triggers. After the release that
			 * means a handler can still run for it, so the hold samples another tick. A key's actions are read from
			 * its current mappings, so one whose mapping a handler removed meanwhile is not waited for.
			 */
			bool bIsInputActive = false;
			for (int32 Index = 0; Index < Report->Entries.Num(); ++Index)
			{
				FInputToolsetEntryResult& EntryReport = Report->Entries[Index];
				if (bIsHeld)
				{
					++EntryReport.HeldTicks;
				}
				if (Counter->ConsumeHandled(Index))
				{
					++EntryReport.HandledTicks;
				}
				/**
				 * Lists Enhanced Input actions the key mapped to on this tick that are not listed yet: those it mapped to
				 * when the tick started, which includes a mapping a handler removed during the tick (only the counter of
				 * debug builds takes that snapshot), then those after it.
				 */
				if (EntryKeys[Index].IsValid())
				{
					for (const FString& ActionPath : Counter->GetTickStartActionPaths(Index))
					{
						EntryReport.MappedTo.AddUnique(ActionPath);
					}
					if (PlayerInput)
					{
						FActionList CurrentActions;
						FindActionsMappedToKey(*PlayerInput, EntryKeys[Index], CurrentActions);
						for (const UInputAction* Action : CurrentActions)
						{
							EntryReport.MappedTo.AddUnique(Action->GetPathName());
							bIsInputActive = bIsInputActive || IsActionActive(*PlayerInput, Action);
						}
					}
				}
				else if (PlayerInput)
				{
					bIsInputActive = bIsInputActive || IsActionActive(*PlayerInput, EntryActions[Index].Get());
				}
			}
			// Without the handler counter there is nothing to count on those ticks, so the hold does not wait for them.
			return FHandlerCounter::bIsAvailable && bIsInputActive;
		},
		[WeakSubsystem, WeakPC, WeakInput, WeakActions = MoveTemp(WeakActions), Keys = MoveTemp(Keys)]()
		{
			if (UEnhancedInputLocalPlayerSubsystem* Sys = WeakSubsystem.Get())
			{
				for (const TWeakObjectPtr<const UInputAction>& WeakAction : WeakActions)
				{
					if (const UInputAction* Action = WeakAction.Get())
					{
						Sys->StopContinuousInputInjectionForAction(Action);
					}
				}
			}
			if (APlayerController* Controller = WeakPC.Get())
			{
				if (UPlayerInput* PlayerInput = WeakInput.Get())
				{
					for (const FKey& Key : Keys)
					{
						InjectLegacyKeyEvent(*Controller, *PlayerInput, Key, IE_Released, 0.0f);
					}
				}
			}
		},
		[WeakResult, WeakTargetWorld, Report]()
		{
			if (UInputToolsetApplyInputResult* CompletedResult = WeakResult.Get())
			{
				Report->World = WeakTargetWorld;
				CompletedResult->SetValue(*Report);
			}
		},
		MoveTemp(FreeHeldInput));

	PendingWatchers.RemoveAll([](const TWeakPtr<FDelayedHoldWatcher>& Weak) { return !Weak.IsValid(); });
	PendingWatchers.Add(MoveTemp(Watcher));

	return Result;
}

FInputToolsetIsInputAppliedResult UInputToolset::IsInputApplied(const FInputToolsetIsInputAppliedRequest& Request)
{
	const TArray<FInputToolsetEntry>& Entries = Request.Entries;
	FString Error;
	if (!ValidateRequiredEntries(Entries, Error))
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return {};
	}

	const UInputToolset* Target = ResolveTarget(Request.World, Error);
	if (!Target)
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return {};
	}

	ULocalPlayer* LocalPlayer = Target->GetLocalPlayer();
	APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
	UPlayerInput* Input = PC ? PC->PlayerInput.Get() : nullptr;
	if (!Input && Entries.ContainsByPredicate([](const FInputToolsetEntry& Entry) { return !Entry.Action; }))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The local player has no player input."));
		return {};
	}

	// Only Action entries need Enhanced Input; a Key-only call works off PC->PlayerInput alone.
	UEnhancedInputLocalPlayerSubsystem* Subsystem = nullptr;
	if (Entries.ContainsByPredicate([](const FInputToolsetEntry& Entry) { return Entry.Action != nullptr; }))
	{
		Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
		if (!Subsystem)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("The local player has no Enhanced Input subsystem. Is the Enhanced Input plugin enabled?"));
			return {};
		}
	}

	FInputToolsetIsInputAppliedResult Result;
	UWorld* QueriedWorld = PC ? PC->GetWorld() : nullptr;
	Result.World = QueriedWorld;
	Result.PIEInstance = GetPIEInstance(QueriedWorld);
	Result.Entries.Reserve(Entries.Num());
	for (const FInputToolsetEntry& Entry : Entries)
	{
		FInputToolsetEntryState& State = Result.Entries.AddDefaulted_GetRef();
		if (Entry.Action)
		{
			State.bIsApplied = Subsystem && Subsystem->HasContinuousInputInjectionForAction(Entry.Action);
		}
		else
		{
			State.bIsApplied = Input && Input->IsPressed(Entry.Key);
		}
	}
	return Result;
}
