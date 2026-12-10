// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "InputToolset.h"

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Components/InputComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/InputSettings.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "HAL/IConsoleManager.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "InputMappingContext.h"
#include "InputTriggers.h"
#include "Misc/AutomationTest.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"

#include <limits>

#if WITH_EDITOR
#include "Editor.h"
#include "Misc/App.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Tests/AutomationEditorCommon.h"
#endif

namespace UE::InputToolset::Test
{
	FInputToolsetApplyInputRequest MakeApplyRequest(
		const TArray<FInputToolsetEntry>& Entries, float DurationSeconds, UWorld* World = nullptr)
	{
		FInputToolsetApplyInputRequest Request;
		Request.Entries = Entries;
		Request.DurationSeconds = DurationSeconds;
		Request.World = World;
		return Request;
	}

	FInputToolsetIsInputAppliedRequest MakeIsAppliedRequest(const TArray<FInputToolsetEntry>& Entries, UWorld* World = nullptr)
	{
		FInputToolsetIsInputAppliedRequest Request;
		Request.Entries = Entries;
		Request.World = World;
		return Request;
	}

	/** Whether Result has exactly one entry, in the given state. */
	bool HasSingleState(const FInputToolsetIsInputAppliedResult& Result, bool bIsApplied)
	{
		return Result.Entries.Num() == 1 && Result.Entries[0].bIsApplied == bIsApplied;
	}
}

#if WITH_EDITOR
namespace UE::InputToolset::Test
{
	/**
	 * PIE worlds whose local player controller is ready for input, in world context order. A joining client's
	 * controller gets its PlayerInput a few frames after the local player exists.
	 */
	TArray<UWorld*> GetPIEWorldsReadyForInput()
	{
		TArray<UWorld*> Worlds;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			if (Context.WorldType == EWorldType::PIE && PC && PC->IsLocalController() && PC->PlayerInput)
			{
				Worlds.Add(World);
			}
		}
		return Worlds;
	}

	UInputToolset* GetToolset(UWorld* World)
	{
		ULocalPlayer* LocalPlayer = World ? World->GetFirstLocalPlayerFromController() : nullptr;
		return LocalPlayer ? LocalPlayer->GetSubsystem<UInputToolset>() : nullptr;
	}

	FInputToolsetEntry MakeActionEntry(const UInputAction* Action)
	{
		FInputToolsetEntry Entry;
		Entry.Action = Action;
		Entry.Value = FVector(1.0, 0.0, 0.0);
		return Entry;
	}

	FInputToolsetEntry MakeKeyEntry(const FKey& Key)
	{
		FInputToolsetEntry Entry;
		Entry.Key = Key;
		Entry.Value = FVector(1.0, 0.0, 0.0);
		return Entry;
	}

	/** Runs Cleanup when destroyed. Shared into a poll, it runs when the poll ends, whether it completed or timed out. */
	struct FDeferredCleanup
	{
		explicit FDeferredCleanup(TFunction<void()> InCleanup)
			: Cleanup(MoveTemp(InCleanup))
		{
		}

		~FDeferredCleanup()
		{
			Cleanup();
		}

		TFunction<void()> Cleanup;
	};

	/**
	 * Binds a game handler for Action's TriggerEvent on the local player of World, as gameplay code would, and returns
	 * how many times it ran. The component goes away with the controller when PIE ends.
	 */
	TSharedRef<int32> BindCountingHandler(UWorld* World, const UInputAction* Action, ETriggerEvent TriggerEvent = ETriggerEvent::Triggered)
	{
		TSharedRef<int32> Calls = MakeShared<int32>(0);
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (PC && Action)
		{
			UEnhancedInputComponent* Component = NewObject<UEnhancedInputComponent>(PC);
			Component->BindActionInstanceLambda(Action, TriggerEvent, [Calls](const FInputActionInstance&) { ++*Calls; });
			PC->PushInputComponent(Component);
		}
		return Calls;
	}

	/**
	 * Runs Action once, in World's next tick after its actors (and so its player controller) have ticked, as a caller
	 * inside the game's own tick would. The returned cleanup removes the delegate, keep it until Action has run.
	 */
	TSharedRef<FDeferredCleanup> RunOnceAfterActorTick(UWorld* World, TFunction<void()> Action)
	{
		TSharedRef<bool> bHasRun = MakeShared<bool>(false);
		const FDelegateHandle Handle = FWorldDelegates::OnWorldPostActorTick.AddLambda(
			[WeakWorld = TWeakObjectPtr<UWorld>(World), Action = MoveTemp(Action), bHasRun](UWorld* TickedWorld, ELevelTick, float)
			{
				if (!*bHasRun && TickedWorld == WeakWorld.Get())
				{
					*bHasRun = true;
					Action();
				}
			});
		return MakeShared<FDeferredCleanup>([Handle]() { FWorldDelegates::OnWorldPostActorTick.Remove(Handle); });
	}

	/** Runs Action once, in World's next tick before its actors (and so its player controller) tick. */
	TSharedRef<FDeferredCleanup> RunOnceBeforeActorTick(UWorld* World, TFunction<void()> Action)
	{
		TSharedRef<bool> bHasRun = MakeShared<bool>(false);
		const FDelegateHandle Handle = FWorldDelegates::OnWorldPreActorTick.AddLambda(
			[WeakWorld = TWeakObjectPtr<UWorld>(World), Action = MoveTemp(Action), bHasRun](UWorld* TickedWorld, ELevelTick, float)
			{
				if (!*bHasRun && TickedWorld == WeakWorld.Get())
				{
					*bHasRun = true;
					Action();
				}
			});
		return MakeShared<FDeferredCleanup>([Handle]() { FWorldDelegates::OnWorldPreActorTick.Remove(Handle); });
	}

	/** Plays as a listen server with one client in this process while alive, then restores the play settings. */
	struct FScopedListenServerPlaySettings
	{
		FScopedListenServerPlaySettings()
		{
			ULevelEditorPlaySettings* Settings = GetMutableDefault<ULevelEditorPlaySettings>();
			Settings->GetPlayNetMode(PreviousNetMode);
			Settings->GetPlayNumberOfClients(PreviousNumberOfClients);
			Settings->GetRunUnderOneProcess(bPreviousRunUnderOneProcess);
			Settings->SetPlayNetMode(PIE_ListenServer);
			Settings->SetPlayNumberOfClients(2);
			Settings->SetRunUnderOneProcess(true);
		}

		~FScopedListenServerPlaySettings()
		{
			ULevelEditorPlaySettings* Settings = GetMutableDefault<ULevelEditorPlaySettings>();
			Settings->SetPlayNetMode(PreviousNetMode);
			Settings->SetPlayNumberOfClients(PreviousNumberOfClients);
			Settings->SetRunUnderOneProcess(bPreviousRunUnderOneProcess);
		}

		EPlayNetMode PreviousNetMode = PIE_Standalone;
		int32 PreviousNumberOfClients = 1;
		bool bPreviousRunUnderOneProcess = true;
	};
}
#endif

BEGIN_DEFINE_SPEC(FInputToolsetSpec,
	"AIAssistant.Toolsets.InputToolset.InputToolsetSpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// Builds a UInputToolset for validation-only tests.
	UInputToolset* MakeTestToolset()
	{
		// ULocalPlayer is Within=Engine, not the transient package.
		ULocalPlayer* FakeLocalPlayer = NewObject<ULocalPlayer>(GEngine);
		return NewObject<UInputToolset>(FakeLocalPlayer);
	}

	// Runs Call and asserts it raises a script error whose message contains ExpectedSubstring.
	void TestRaises(const TCHAR* WhatFailed, TFunction<void()> Call, const TCHAR* ExpectedSubstring)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn(MoveTemp(Call));
		TestTrue(FString::Printf(TEXT("%s: raised an error"), WhatFailed), !Handler.GetException().IsEmpty());
		TestTrue(
			FString::Printf(TEXT("%s: error mentions '%s'"), WhatFailed, ExpectedSubstring),
			Handler.GetException().Contains(ExpectedSubstring));
	}

	// Asserts Result is non-null and already completed with an Error mentioning ExpectedSubstring.
	void TestResultErrors(const TCHAR* WhatFailed, UAsyncFunctionResult* Result, const TCHAR* ExpectedSubstring)
	{
		if (!TestNotNull(FString::Printf(TEXT("%s: result returned"), WhatFailed), Result))
		{
			return;
		}
		TestTrue(FString::Printf(TEXT("%s: result is complete"), WhatFailed), Result->bIsComplete);
		TestTrue(
			FString::Printf(TEXT("%s: error mentions '%s'"), WhatFailed, ExpectedSubstring),
			Result->Error.Contains(ExpectedSubstring));
	}

#if WITH_EDITOR
	// Whether this run can start a real PIE session, noting why not otherwise.
	bool CanRunLivePIE()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: no rendering available on this run."));
			return false;
		}
		if (GIsBuildMachine)
		{
			AddInfo(TEXT("Skipped: running on a build machine."));
			return false;
		}
		if (GEditor && GEditor->PlayWorld)
		{
			AddInfo(TEXT("Skipped: PIE is already running from a prior test."));
			return false;
		}
		return true;
	}

	/**
	 * Starts PIE on a known-clean map and waits until NumWorlds PIE worlds are ready for input, then calls Start with
	 * them. Start returns a poll, run every frame until it returns true. PIE ends after that, or on a timeout.
	 * FEndPlayMapCommand is enqueued only once the poll resolves, not up front: it would otherwise sit ahead of the
	 * dynamically queued poll and tear PIE down before a hold ever completes.
	 */
	void AddLivePIECommands(int32 NumWorlds, TFunction<TFunction<bool()>(const TArray<UWorld*>&)> Start)
	{
		// Mirrors EditorAppToolset's own PIE tests, so no project Blueprint errors from whichever map is open.
		FAutomationEditorCommonUtils::LoadMap(TEXT("/Engine/Maps/Templates/Template_Default"));
		ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(/*bSimulateInEditor=*/false));

		const double StartTime = FPlatformTime::Seconds();
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
			[this, NumWorlds, Start = MoveTemp(Start), StartTime]() -> bool
			{
				const TArray<UWorld*> Worlds = UE::InputToolset::Test::GetPIEWorldsReadyForInput();
				if (Worlds.Num() < NumWorlds)
				{
					if (FPlatformTime::Seconds() - StartTime > 30.0)
					{
						AddError(FString::Printf(TEXT("Timed out waiting for %d PIE worlds ready for input."), NumWorlds));
						ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
						return true;
					}
					return false;
				}

				TFunction<bool()> Poll = Start(Worlds);
				const double PollStartTime = FPlatformTime::Seconds();
				ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
					[this, Poll = MoveTemp(Poll), PollStartTime]() -> bool
					{
						const bool bIsDone = !Poll || Poll();
						const bool bHasTimedOut = !bIsDone && FPlatformTime::Seconds() - PollStartTime > 10.0;
						if (bHasTimedOut)
						{
							AddError(TEXT("Timed out waiting for the hold to complete."));
						}
						if (bIsDone || bHasTimedOut)
						{
							ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
							return true;
						}
						return false;
					}));
				return true;
			}));
	}

	// Asserts Result completed without error and returns its value, or null.
	const FInputToolsetApplyResult* GetCompletedValue(const UInputToolsetApplyInputResult* Result)
	{
		// A non-empty Error means Deinitialize cancelled the hold (e.g. PIE ended early).
		if (!TestTrue(TEXT("Hold completed without error"), Result->Error.IsEmpty()))
		{
			AddInfo(Result->Error);
			return nullptr;
		}
		return &Result->Value;
	}
#endif

END_DEFINE_SPEC(FInputToolsetSpec)

void FInputToolsetSpec::Define()
{
	using namespace UE::InputToolset::Test;

	Describe(TEXT("Entry validation (Action/Key exactly one)"), [this]()
	{
		It(TEXT("ApplyInput errors when an entry sets neither Action nor Key"), [this]()
		{
			// ApplyInput is async: it reports failures via the returned result, not RaiseScriptError.
			TestResultErrors(TEXT("ApplyInput"),
				MakeTestToolset()->ApplyInput(MakeApplyRequest({ FInputToolsetEntry() }, 0.0f)), TEXT("neither"));
		});

		It(TEXT("ApplyInput errors when an entry sets both Action and Key"), [this]()
		{
			UInputAction* TestAction = NewObject<UInputAction>(GetTransientPackage());
			FInputToolsetEntry Entry;
			Entry.Action = TestAction;
			Entry.Key = EKeys::SpaceBar;
			TestResultErrors(TEXT("ApplyInput"),
				MakeTestToolset()->ApplyInput(MakeApplyRequest({ Entry }, 0.0f)), TEXT("both"));
		});

		It(TEXT("IsInputApplied raises for an invalid entry"), [this]()
		{
			UInputToolset* Toolset = MakeTestToolset();
			TestRaises(TEXT("IsInputApplied"),
				[Toolset]() { Toolset->IsInputApplied(MakeIsAppliedRequest({ FInputToolsetEntry() })); },
				TEXT("neither"));
		});
	});

	Describe(TEXT("ApplyInput"), [this]()
	{
		It(TEXT("errors when Entries is empty"), [this]()
		{
			TestResultErrors(TEXT("ApplyInput"),
				MakeTestToolset()->ApplyInput(MakeApplyRequest({}, 0.0f)), TEXT("must not be empty"));
		});

		It(TEXT("errors when an entry repeats an earlier one"), [this]()
		{
			FInputToolsetEntry Entry;
			Entry.Key = EKeys::SpaceBar;
			Entry.Value = FVector(1.0, 0.0, 0.0);
			TestResultErrors(TEXT("ApplyInput"),
				MakeTestToolset()->ApplyInput(MakeApplyRequest({ Entry, Entry }, 0.0f)), TEXT("repeats Entries[0]"));
		});

		It(TEXT("errors when an entry is the paired axis key of an earlier one"), [this]()
		{
			FInputToolsetEntry AxisEntry;
			AxisEntry.Key = EKeys::Gamepad_LeftX;
			AxisEntry.Value = FVector(1.0, 0.0, 0.0);
			FInputToolsetEntry PairedEntry;
			PairedEntry.Key = EKeys::Gamepad_Left2D;
			PairedEntry.Value = FVector(1.0, 0.0, 0.0);
			TestResultErrors(TEXT("ApplyInput"),
				MakeTestToolset()->ApplyInput(MakeApplyRequest({ AxisEntry, PairedEntry }, 0.0f)), TEXT("repeats Entries[0]"));
		});

		It(TEXT("IsInputApplied raises when Entries is empty"), [this]()
		{
			UInputToolset* Toolset = MakeTestToolset();
			TestRaises(TEXT("IsInputApplied"),
				[Toolset]() { Toolset->IsInputApplied(MakeIsAppliedRequest({})); },
				TEXT("Entries is required"));
		});

		It(TEXT("exposes the shared base fields on each request, as tool schemas and Python read them"), [this]()
		{
			for (const UScriptStruct* RequestStruct : { FInputToolsetApplyInputRequest::StaticStruct(), FInputToolsetIsInputAppliedRequest::StaticStruct() })
			{
				TestNotNull(FString::Printf(TEXT("%s has World"), *RequestStruct->GetName()),
					RequestStruct->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FInputToolsetRequestBase, World)));
				TestNotNull(FString::Printf(TEXT("%s has Entries"), *RequestStruct->GetName()),
					RequestStruct->FindPropertyByName(TEXT("Entries")));
			}
			const FInputToolsetApplyInputRequest DefaultRequest;
			TestEqual(TEXT("DurationSeconds defaults to a tap"), DefaultRequest.DurationSeconds, 0.0f);
		});

		It(TEXT("errors when DurationSeconds is negative"), [this]()
		{
			UInputAction* TestAction = NewObject<UInputAction>(GetTransientPackage());
			FInputToolsetEntry Entry;
			Entry.Action = TestAction;
			Entry.Value = FVector(1.0, 0.0, 0.0);
			TestResultErrors(TEXT("ApplyInput"),
				MakeTestToolset()->ApplyInput(MakeApplyRequest({ Entry }, -1.0f)), TEXT("must not be negative"));
		});

		It(TEXT("errors when DurationSeconds is not a finite number"), [this]()
		{
			UInputAction* TestAction = NewObject<UInputAction>(GetTransientPackage());
			FInputToolsetEntry Entry;
			Entry.Action = TestAction;
			Entry.Value = FVector(1.0, 0.0, 0.0);
			// Either would make the hold's end time unreachable, so the input would never be released.
			TestResultErrors(TEXT("ApplyInput NaN"),
				MakeTestToolset()->ApplyInput(MakeApplyRequest({ Entry }, std::numeric_limits<float>::quiet_NaN())), TEXT("finite"));
			TestResultErrors(TEXT("ApplyInput infinity"),
				MakeTestToolset()->ApplyInput(MakeApplyRequest({ Entry }, std::numeric_limits<float>::infinity())), TEXT("finite"));
		});

		It(TEXT("errors when an Action entry has a zero Value"), [this]()
		{
			UInputAction* TestAction = NewObject<UInputAction>(GetTransientPackage());
			FInputToolsetEntry Entry;
			Entry.Action = TestAction;
			// Entry.Value left at its default (zero) -- a caller who forgot to set it.
			TestResultErrors(TEXT("ApplyInput"),
				MakeTestToolset()->ApplyInput(MakeApplyRequest({ Entry }, 0.0f)), TEXT("zero Value"));
		});

		It(TEXT("errors when a Key entry has a zero Value"), [this]()
		{
			FInputToolsetEntry Entry;
			Entry.Key = EKeys::SpaceBar;
			Entry.Value = FVector(0.0, 5.0, 5.0); // X is what a Key reads; nonzero Y/Z shouldn't matter.
			TestResultErrors(TEXT("ApplyInput"),
				MakeTestToolset()->ApplyInput(MakeApplyRequest({ Entry }, 0.0f)), TEXT("zero Value"));
		});

		It(TEXT("errors when an Axis1D Action entry has a zero X with nonzero Y"), [this]()
		{
			UInputAction* TestAction = NewObject<UInputAction>(GetTransientPackage());
			TestAction->ValueType = EInputActionValueType::Axis1D;
			FInputToolsetEntry Entry;
			Entry.Action = TestAction;
			Entry.Value = FVector(0.0, 5.0, 0.0); // Axis1D only reads X; Y is irrelevant to it.
			TestResultErrors(TEXT("ApplyInput"),
				MakeTestToolset()->ApplyInput(MakeApplyRequest({ Entry }, 0.0f)), TEXT("zero Value"));
		});

#if WITH_EDITOR
		It(TEXT("errors when World is not a PIE or Game world"), [this]()
		{
			UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			if (!EditorWorld)
			{
				AddInfo(TEXT("Skipped: no editor world."));
				return;
			}
			TestResultErrors(TEXT("ApplyInput"),
				MakeTestToolset()->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::SpaceBar) }, 0.0f, EditorWorld)),
				TEXT("not a PIE or Game world"));

			UInputToolset* Toolset = MakeTestToolset();
			TestRaises(TEXT("IsInputApplied"),
				[Toolset, EditorWorld]() { Toolset->IsInputApplied(MakeIsAppliedRequest({ MakeKeyEntry(EKeys::SpaceBar) }, EditorWorld)); },
				TEXT("not a PIE or Game world"));
		});

		It(TEXT("reports a bad entry before a bad World, in both ApplyInput and IsInputApplied"), [this]()
		{
			UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			if (!EditorWorld)
			{
				AddInfo(TEXT("Skipped: no editor world."));
				return;
			}
			TestResultErrors(TEXT("ApplyInput"),
				MakeTestToolset()->ApplyInput(MakeApplyRequest({ FInputToolsetEntry() }, 0.0f, EditorWorld)), TEXT("neither"));

			UInputToolset* Toolset = MakeTestToolset();
			TestRaises(TEXT("IsInputApplied"),
				[Toolset, EditorWorld]() { Toolset->IsInputApplied(MakeIsAppliedRequest({ FInputToolsetEntry() }, EditorWorld)); },
				TEXT("neither"));
		});
#endif
	});

#if WITH_EDITOR
	Describe(TEXT("ApplyInput (live PIE)"), [this]()
	{
		It(TEXT("holds an action, reports it active, then releases it when the hold ends"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			/**
			 * A fresh, unmapped action: injection targets actions by identity, not via a mapping
			 * context, so this exercises ApplyInput/IsInputApplied without needing any real input bindings.
			 */
			TStrongObjectPtr<UInputAction> TestAction(NewObject<UInputAction>(GetTransientPackage()));

			AddLivePIECommands(1, [this, TestAction](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				using namespace UE::InputToolset::Test;

				/**
				 * The real, subsystem-collection-managed instance for the live session's local
				 * player -- not a throwaway MakeTestToolset(), since this exercises the actual
				 * dispatch path a real tool call would use.
				 */
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				/**
				 * Held strongly by the test: nothing else keeps this result rooted once
				 * FDelayedHoldWatcher itself lets go of it after completing.
				 */
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeActionEntry(TestAction.Get()) }, 0.2f)));
				const FInputToolsetIsInputAppliedResult HeldAfterStart = Toolset->IsInputApplied(MakeIsAppliedRequest({ MakeActionEntry(TestAction.Get()) }));
				TestTrue(TEXT("Held immediately after ApplyInput"), HasSingleState(HeldAfterStart, true));

				return [this, Result, TestAction, WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset), World = TWeakObjectPtr<UWorld>(Worlds[0])]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					UInputToolset* Toolset = WeakToolset.Get();
					if (!Value || !TestNotNull(TEXT("InputToolset subsystem still alive"), Toolset))
					{
						return true;
					}

					const FInputToolsetIsInputAppliedResult HeldAfterTimeout = Toolset->IsInputApplied(MakeIsAppliedRequest({ MakeActionEntry(TestAction.Get()) }));
					TestTrue(TEXT("Not held once the hold completes"), HasSingleState(HeldAfterTimeout, false));

					TestTrue(TEXT("Reports the world that got the input"), Value->World == World.Get());
					TestEqual(TEXT("Reports PIE instance 0"), Value->PIEInstance, 0);
					if (TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						const FInputToolsetEntryResult& Entry = Value->Entries[0];
						TestTrue(TEXT("Held for at least one tick"), Entry.HeldTicks >= 1);
						TestEqual(TEXT("No handler ran for a fresh action"), Entry.HandledTicks, 0);
						TestFalse(TEXT("No handler is bound to a fresh action"), Entry.bHasHandler);
						TestTrue(TEXT("An action entry maps to nothing"), Entry.MappedTo.IsEmpty());
					}
					return true;
				};
			});
		});

		It(TEXT("counts a handler that runs on release"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			// Released triggers on the tick after the input stops, which the hold samples before completing.
			TStrongObjectPtr<UInputAction> ReleasedAction(NewObject<UInputAction>(GetTransientPackage()));
			ReleasedAction->Triggers.Add(NewObject<UInputTriggerReleased>(ReleasedAction.Get()));

			AddLivePIECommands(1, [this, ReleasedAction](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				using namespace UE::InputToolset::Test;

				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				const TSharedRef<int32> HandlerCalls = BindCountingHandler(Worlds[0], ReleasedAction.Get());
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeActionEntry(ReleasedAction.Get()) }, 0.1f)));
				return [this, Result, HandlerCalls]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestEqual(TEXT("The handler ran once, on release"), *HandlerCalls, 1);
						TestEqual(TEXT("Counted once"), Value->Entries[0].HandledTicks, 1);
					}
					return true;
				};
			});
		});

		It(TEXT("counts a press handler and a release handler of one action"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			// Without triggers, Started runs on the press tick and Completed on the tick after the release.
			TStrongObjectPtr<UInputAction> PlainAction(NewObject<UInputAction>(GetTransientPackage()));

			AddLivePIECommands(1, [this, PlainAction](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				using namespace UE::InputToolset::Test;

				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				const TSharedRef<int32> StartedCalls = BindCountingHandler(Worlds[0], PlainAction.Get(), ETriggerEvent::Started);
				const TSharedRef<int32> CompletedCalls = BindCountingHandler(Worlds[0], PlainAction.Get(), ETriggerEvent::Completed);
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeActionEntry(PlainAction.Get()) }, 0.1f)));
				return [this, Result, StartedCalls, CompletedCalls]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestEqual(TEXT("The press handler ran once"), *StartedCalls, 1);
						TestEqual(TEXT("The release handler ran once"), *CompletedCalls, 1);
						TestEqual(TEXT("Counted on both ticks"), Value->Entries[0].HandledTicks, 2);
					}
					return true;
				};
			});
		});

		It(TEXT("counts the Completed handler of an action whose trigger fires on release"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			/**
			 * Released starts on the press, triggers on the tick after the release and completes one tick later, so the
			 * Completed handler runs two ticks after the release.
			 */
			TStrongObjectPtr<UInputAction> ReleasedAction(NewObject<UInputAction>(GetTransientPackage()));
			ReleasedAction->Triggers.Add(NewObject<UInputTriggerReleased>(ReleasedAction.Get()));

			AddLivePIECommands(1, [this, ReleasedAction](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				using namespace UE::InputToolset::Test;

				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				const TSharedRef<int32> StartedCalls = BindCountingHandler(Worlds[0], ReleasedAction.Get(), ETriggerEvent::Started);
				const TSharedRef<int32> CompletedCalls = BindCountingHandler(Worlds[0], ReleasedAction.Get(), ETriggerEvent::Completed);
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeActionEntry(ReleasedAction.Get()) }, 0.1f)));
				return [this, Result, StartedCalls, CompletedCalls]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestEqual(TEXT("The press handler ran once"), *StartedCalls, 1);
						TestEqual(TEXT("The Completed handler ran before the hold completed"), *CompletedCalls, 1);
						TestEqual(TEXT("Counted on both ticks"), Value->Entries[0].HandledTicks, 2);
					}
					return true;
				};
			});
		});

		It(TEXT("counts the Completed handler of a key's action whose trigger fires on release"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> ReleasedAction(NewObject<UInputAction>(GetTransientPackage()));
			ReleasedAction->Triggers.Add(NewObject<UInputTriggerReleased>(ReleasedAction.Get()));
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(ReleasedAction.Get(), EKeys::NumPadTwo);

			AddLivePIECommands(1, [this, ReleasedAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				using namespace UE::InputToolset::Test;

				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem) || !TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(MappingContext.Get(), 0, Options);

				const TSharedRef<int32> StartedCalls = BindCountingHandler(Worlds[0], ReleasedAction.Get(), ETriggerEvent::Started);
				const TSharedRef<int32> CompletedCalls = BindCountingHandler(Worlds[0], ReleasedAction.Get(), ETriggerEvent::Completed);
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadTwo) }, 0.1f)));
				return [this, Result, StartedCalls, CompletedCalls, MappingContext,
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem)]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
					{
						EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get());
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestEqual(TEXT("The press handler ran once"), *StartedCalls, 1);
						TestEqual(TEXT("The Completed handler ran before the hold completed"), *CompletedCalls, 1);
						TestEqual(TEXT("Counted on both ticks"), Value->Entries[0].HandledTicks, 2);
					}
					return true;
				};
			});
		});

		It(TEXT("does not count the end of a key's other action that another input drives after the release"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			// The key maps to both. The Released trigger keeps the tap's hold sampling for two ticks after its release.
			TStrongObjectPtr<UInputAction> ReleasedAction(NewObject<UInputAction>(GetTransientPackage()));
			ReleasedAction->Triggers.Add(NewObject<UInputTriggerReleased>(ReleasedAction.Get()));
			TStrongObjectPtr<UInputAction> OtherAction(NewObject<UInputAction>(GetTransientPackage()));
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(ReleasedAction.Get(), EKeys::NumPadTwo);
			MappingContext->MapKey(OtherAction.Get(), EKeys::NumPadTwo);

			AddLivePIECommands(1, [this, ReleasedAction, OtherAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				using namespace UE::InputToolset::Test;

				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem) || !TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(MappingContext.Get(), 0, Options);

				const TSharedRef<int32> CompletedCalls = BindCountingHandler(Worlds[0], OtherAction.Get(), ETriggerEvent::Completed);
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadTwo) }, 0.0f)));

				/**
				 * The tap holds the key on the first tick and the key goes up on the second, where the other action
				 * completes for the key. Another input then triggers that action on the third tick, with the key up, so
				 * its second Completed, on the fourth tick, is not the key's.
				 */
				TSharedRef<int32> Ticks = MakeShared<int32>(0);
				const FDelegateHandle TickHandle = FWorldDelegates::OnWorldPreActorTick.AddLambda(
					[Ticks, OtherAction, WeakWorld = TWeakObjectPtr<UWorld>(Worlds[0]),
						WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem)](UWorld* TickedWorld, ELevelTick, float)
					{
						UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get();
						if (TickedWorld == WeakWorld.Get() && ++*Ticks == 3 && EnhancedInputSubsystem)
						{
							EnhancedInputSubsystem->InjectInputForAction(OtherAction.Get(), FInputActionValue(true), {}, {});
						}
					});
				TSharedRef<FDeferredCleanup> RemoveTickHandle =
					MakeShared<FDeferredCleanup>([TickHandle]() { FWorldDelegates::OnWorldPreActorTick.Remove(TickHandle); });

				return [this, Result, CompletedCalls, MappingContext, RemoveTickHandle,
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem)]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
					{
						EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get());
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestEqual(TEXT("The other action completed twice before the hold completed"), *CompletedCalls, 2);
						TestEqual(TEXT("Only its end on the key's release counts"), Value->Entries[0].HandledTicks, 1);
					}
					return true;
				};
			});
		});

		It(TEXT("completes a few ticks after the release when something else keeps the key's action triggered"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> SharedAction(NewObject<UInputAction>(GetTransientPackage()));
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(SharedAction.Get(), EKeys::NumPadTwo);

			AddLivePIECommands(1, [this, SharedAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				using namespace UE::InputToolset::Test;

				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem) || !TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(MappingContext.Get(), 0, Options);

				// Another input source, as a player holding a second key of the action would be: it outlasts the tap.
				Subsystem->StartContinuousInputInjectionForAction(SharedAction.Get(), FInputActionValue(true), {}, {});

				// The hold starts between two ticks, so every tick the target world starts until it completes is one of its own.
				TSharedRef<int32> HoldTicks = MakeShared<int32>(0);
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadTwo) }, 0.0f)));
				const FDelegateHandle TickHandle = FWorldDelegates::OnWorldTickStart.AddLambda(
					[HoldTicks, Result, WeakWorld = TWeakObjectPtr<UWorld>(Worlds[0])](UWorld* TickedWorld, ELevelTick, float)
					{
						if (TickedWorld == WeakWorld.Get() && !Result->bIsComplete)
						{
							++*HoldTicks;
						}
					});
				TSharedRef<FDeferredCleanup> RemoveTickHandle =
					MakeShared<FDeferredCleanup>([TickHandle]() { FWorldDelegates::OnWorldTickStart.Remove(TickHandle); });

				return [this, Result, SharedAction, MappingContext, HoldTicks, RemoveTickHandle,
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem)]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
					{
						EnhancedInputSubsystem->StopContinuousInputInjectionForAction(SharedAction.Get());
						EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get());
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestEqual(TEXT("Held for the tap's single tick"), Value->Entries[0].HeldTicks, 1);
						const int32 TicksAfterRelease = *HoldTicks - Value->Entries[0].HeldTicks;
						TestTrue(TEXT("Sampled more than one tick after the release"), TicksAfterRelease > 1);
						TestTrue(TEXT("Completed within the limit of ticks after the release"), TicksAfterRelease <= 4);
					}
					return true;
				};
			});
		});

		It(TEXT("reports what a key is mapped to, whether a handler is bound and whether it ran"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> MappedAction(NewObject<UInputAction>(GetTransientPackage()));
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(MappedAction.Get(), EKeys::NumPadNine);

			AddLivePIECommands(1, [this, MappedAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				using namespace UE::InputToolset::Test;

				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("Player controller"), PC) || !TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem)
					|| !TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(MappingContext.Get(), 0, Options);

				TSharedRef<int32> HandlerCalls = MakeShared<int32>(0);
				UEnhancedInputComponent* InputComponent = NewObject<UEnhancedInputComponent>(PC);
				InputComponent->BindActionInstanceLambda(MappedAction.Get(), ETriggerEvent::Triggered,
					[HandlerCalls](const FInputActionInstance&) { ++*HandlerCalls; });
				// A raw binding on the key itself counts as a handler, with nothing mapped.
				FInputVectorAxisBinding VectorAxisBinding;
				VectorAxisBinding.AxisKey = EKeys::NumPadSeven;
				VectorAxisBinding.AxisDelegate.GetDelegateForManualSet().BindLambda([](FVector) {});
				InputComponent->VectorAxisBindings.Add(VectorAxisBinding);
				PC->PushInputComponent(InputComponent);

				// NumPadEight is mapped to nothing, so it shows what an ignored key reports.
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(Toolset->ApplyInput(MakeApplyRequest(
					{ MakeKeyEntry(EKeys::NumPadNine), MakeKeyEntry(EKeys::NumPadEight), MakeKeyEntry(EKeys::NumPadSeven) }, 0.1f)));

				return [this, Result, MappedAction, MappingContext, HandlerCalls,
					WeakPC = TWeakObjectPtr<APlayerController>(PC),
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem),
					WeakInputComponent = TWeakObjectPtr<UEnhancedInputComponent>(InputComponent)]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (APlayerController* Controller = WeakPC.Get())
					{
						Controller->PopInputComponent(WeakInputComponent.Get());
					}
					if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
					{
						EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get());
					}

					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (!Value || !TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 3))
					{
						return true;
					}

					const FInputToolsetEntryResult& Mapped = Value->Entries[0];
					TestTrue(TEXT("Mapped key lists its action"), Mapped.MappedTo.Contains(MappedAction->GetPathName()));
					TestTrue(TEXT("A handler ran for the mapped key"), Mapped.HandledTicks >= 1);
					TestTrue(TEXT("Mapped key has a handler"), Mapped.bHasHandler);
					TestTrue(TEXT("The handler ran"), *HandlerCalls >= 1);

					const FInputToolsetEntryResult& Unmapped = Value->Entries[1];
					TestTrue(TEXT("Unmapped key was held"), Unmapped.HeldTicks >= 1);
					TestTrue(TEXT("Unmapped key maps to nothing"), Unmapped.MappedTo.IsEmpty());
					TestEqual(TEXT("No handler ran for the unmapped key"), Unmapped.HandledTicks, 0);
					TestFalse(TEXT("Unmapped key has no handler"), Unmapped.bHasHandler);

					const FInputToolsetEntryResult& RawBound = Value->Entries[2];
					TestTrue(TEXT("Key with a raw binding maps to nothing"), RawBound.MappedTo.IsEmpty());
					TestTrue(TEXT("Key with a raw binding has a handler"), RawBound.bHasHandler);
					TestTrue(TEXT("The raw vector axis handler ran for its key"), RawBound.HandledTicks >= 1);
					return true;
				};
			});
		});

		It(TEXT("matches AnyKey mappings and bindings for a digital key, and reads only the player's legacy mappings"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> AnyKeyAction(NewObject<UInputAction>(GetTransientPackage()));
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(AnyKeyAction.Get(), EKeys::AnyKey);

			AddLivePIECommands(1, [this, AnyKeyAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				using namespace UE::InputToolset::Test;

				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UPlayerInput* PlayerInput = PC ? PC->PlayerInput.Get() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !PlayerInput || !Subsystem || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Player input"), PlayerInput);
					TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(MappingContext.Get(), 0, Options);

				/**
				 * A legacy action mapping to AnyKey on this player, and a project mapping this player never copied, as when
				 * a game removes a default mapping at runtime. The project mapping is removed when the poll ends.
				 */
				PlayerInput->AddActionMapping(FInputActionKeyMapping(TEXT("InputToolsetTestAnyKey"), EKeys::AnyKey));
				const FInputActionKeyMapping SettingsOnlyMapping(TEXT("InputToolsetTestSettingsOnly"), EKeys::NumPadSix);
				GetMutableDefault<UInputSettings>()->AddActionMapping(SettingsOnlyMapping, /*bForceRebuildKeymaps=*/false);
				TSharedRef<FDeferredCleanup> RemoveSettingsMapping = MakeShared<FDeferredCleanup>([SettingsOnlyMapping]()
				{
					GetMutableDefault<UInputSettings>()->RemoveActionMapping(SettingsOnlyMapping, /*bForceRebuildKeymaps=*/false);
				});

				// A raw AnyKey binding, and no handler on the Enhanced Input action, so only this binding handles the key.
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				FInputKeyBinding& AnyKeyBinding = InputComponent->KeyBindings.Emplace_GetRef(FInputChord(EKeys::AnyKey), IE_Pressed);
				AnyKeyBinding.bConsumeInput = false;
				AnyKeyBinding.KeyDelegate.GetDelegateForManualSet().BindLambda([]() {});
				PC->PushInputComponent(InputComponent);

				// AnyKey never stands for an analog key, in either input system.
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(Toolset->ApplyInput(MakeApplyRequest(
					{ MakeKeyEntry(EKeys::NumPadSix), MakeKeyEntry(EKeys::Gamepad_Special_Left_X) }, 0.1f)));

				return [this, Result, AnyKeyAction, MappingContext, RemoveSettingsMapping,
					WeakPC = TWeakObjectPtr<APlayerController>(PC),
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem),
					WeakInputComponent = TWeakObjectPtr<UInputComponent>(InputComponent)]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (APlayerController* Controller = WeakPC.Get())
					{
						Controller->PopInputComponent(WeakInputComponent.Get());
					}
					if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
					{
						EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get());
					}

					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (!Value || !TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 2))
					{
						return true;
					}

					const FInputToolsetEntryResult& Digital = Value->Entries[0];
					TestTrue(TEXT("Digital key lists the Enhanced Input AnyKey action"), Digital.MappedTo.Contains(AnyKeyAction->GetPathName()));
					TestTrue(TEXT("Digital key lists the legacy AnyKey action"), Digital.MappedTo.Contains(TEXT("InputToolsetTestAnyKey")));
					TestFalse(TEXT("Digital key skips a project mapping the player does not have"), Digital.MappedTo.Contains(TEXT("InputToolsetTestSettingsOnly")));
					TestTrue(TEXT("The raw AnyKey binding ran for the digital key"), Digital.HandledTicks >= 1);
					TestTrue(TEXT("Digital key is handled by the AnyKey binding"), Digital.bHasHandler);

					const FInputToolsetEntryResult& Analog = Value->Entries[1];
					TestTrue(TEXT("Analog key maps to nothing"), Analog.MappedTo.IsEmpty());
					TestEqual(TEXT("No handler ran for the analog key"), Analog.HandledTicks, 0);
					TestFalse(TEXT("Analog key has no handler"), Analog.bHasHandler);
					return true;
				};
			});
		});

		It(TEXT("keeps a zero-duration action held until it is consumed when forced input is applied after the world tick"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			IConsoleVariable* ApplyAtConsumeTime =
				IConsoleManager::Get().FindConsoleVariable(TEXT("EnhancedInput.ApplyForcedInputAtConsumeTime"));
			if (!TestNotNull(TEXT("EnhancedInput.ApplyForcedInputAtConsumeTime exists"), ApplyAtConsumeTime))
			{
				return;
			}
			TStrongObjectPtr<UInputAction> TapAction(NewObject<UInputAction>(GetTransientPackage()));

			AddLivePIECommands(1, [this, TapAction, ApplyAtConsumeTime](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				using namespace UE::InputToolset::Test;

				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				BindCountingHandler(Worlds[0], TapAction.Get());

				// Injected actions then only reach the game on the tick after they are queued. Restored when the poll ends.
				const bool bPreviousValue = ApplyAtConsumeTime->GetBool();
				ApplyAtConsumeTime->Set(false, ECVF_SetByCode);
				TSharedRef<FDeferredCleanup> RestoreConsoleVariable = MakeShared<FDeferredCleanup>([ApplyAtConsumeTime, bPreviousValue]()
				{
					ApplyAtConsumeTime->Set(bPreviousValue, ECVF_SetByCode);
				});

				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeActionEntry(TapAction.Get()) }, 0.0f)));
				return [this, Result, RestoreConsoleVariable]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestTrue(TEXT("Held for the tick that queues it and the tick that consumes it"), Value->Entries[0].HeldTicks >= 2);
						TestTrue(TEXT("The tap reached a game handler"), Value->Entries[0].HandledTicks >= 1);
					}
					return true;
				};
			});
		});

		It(TEXT("does not count a handler that ran before the hold or on ticks where the controller processed no input"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> HeldAction(NewObject<UInputAction>(GetTransientPackage()));

			AddLivePIECommands(1, [this, HeldAction](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("Player controller"), PC) || !TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				BindCountingHandler(Worlds[0], HeldAction.Get());
				// The second hold presses a key mapped to the same action, since a second hold of the action itself is refused.
				TStrongObjectPtr<UInputMappingContext> LateContext(NewObject<UInputMappingContext>(GetTransientPackage()));
				LateContext->MapKey(HeldAction.Get(), EKeys::NumPadNine);
				if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr)
				{
					FModifyContextOptions Options;
					Options.bForceImmediately = true;
					Subsystem->AddMappingContext(LateContext.Get(), 0, Options);
				}

				/**
				 * A long hold runs the action's handler on every tick. A second hold, of a key mapped to that action, starts
				 * inside a tick after the controller processed that tick's input, and stops the controller: neither that tick's
				 * handlers nor anything on later ticks may count for it.
				 */
				TStrongObjectPtr<UInputToolsetApplyInputResult> LongHold(
					Toolset->ApplyInput(MakeApplyRequest({ MakeActionEntry(HeldAction.Get()) }, 2.0f)));
				TSharedRef<TStrongObjectPtr<UInputToolsetApplyInputResult>> LateHold =
					MakeShared<TStrongObjectPtr<UInputToolsetApplyInputResult>>();
				TSharedRef<TSharedPtr<FDeferredCleanup>> AfterActorTick = MakeShared<TSharedPtr<FDeferredCleanup>>();
				TSharedRef<int32> Polls = MakeShared<int32>(0);
				TWeakObjectPtr<APlayerController> WeakPC(PC);
				TWeakObjectPtr<UInputToolset> WeakToolset(Toolset);
				TSharedRef<FDeferredCleanup> ResumeController = MakeShared<FDeferredCleanup>([WeakPC]()
				{
					if (APlayerController* Controller = WeakPC.Get())
					{
						Controller->SetActorTickEnabled(true);
					}
				});

				return [this, LongHold, LateHold, AfterActorTick, Polls, HeldAction, LateContext, WeakPC, WeakToolset, ResumeController,
					WeakWorld = TWeakObjectPtr<UWorld>(Worlds[0])]() -> bool
				{
					APlayerController* Controller = WeakPC.Get();
					if (!TestNotNull(TEXT("Player controller still alive"), Controller))
					{
						return true;
					}
					// Lets the long hold trigger for a few ticks first.
					if (++*Polls < 5)
					{
						return false;
					}
					if (!AfterActorTick->IsValid())
					{
						*AfterActorTick = RunOnceAfterActorTick(WeakWorld.Get(), [LateHold, HeldAction, WeakPC, WeakToolset]()
						{
							APlayerController* TickedController = WeakPC.Get();
							UInputToolset* Tool = WeakToolset.Get();
							if (TickedController && Tool)
							{
								TickedController->SetActorTickEnabled(false);
								*LateHold = TStrongObjectPtr<UInputToolsetApplyInputResult>(
									Tool->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadNine) }, 0.1f)));
							}
						}).ToSharedPtr();
						return false;
					}
					if (!LateHold->IsValid() || !(*LateHold)->bIsComplete)
					{
						return false;
					}
					Controller->SetActorTickEnabled(true);

					const FInputToolsetApplyResult* Value = GetCompletedValue(LateHold->Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestTrue(TEXT("Held while the controller was not ticking"), Value->Entries[0].HeldTicks >= 1);
						TestEqual(TEXT("No handler counted from before the hold or without input processing"), Value->Entries[0].HandledTicks, 0);
					}
					return true;
				};
			});
		});

		It(TEXT("still reaches the game when a zero-duration action starts after the controller processed input in that tick"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> TapAction(NewObject<UInputAction>(GetTransientPackage()));

			AddLivePIECommands(1, [this, TapAction](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				BindCountingHandler(Worlds[0], TapAction.Get());

				// Started inside the game's tick, after the controller's input pass, as a gameplay caller would.
				TSharedRef<TStrongObjectPtr<UInputToolsetApplyInputResult>> Tap =
					MakeShared<TStrongObjectPtr<UInputToolsetApplyInputResult>>();
				TSharedRef<FDeferredCleanup> AfterActorTick = RunOnceAfterActorTick(Worlds[0],
					[Tap, TapAction, WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)]()
					{
						if (UInputToolset* Tool = WeakToolset.Get())
						{
							*Tap = TStrongObjectPtr<UInputToolsetApplyInputResult>(
								Tool->ApplyInput(MakeApplyRequest({ MakeActionEntry(TapAction.Get()) }, 0.0f)));
						}
					});

				return [this, Tap, AfterActorTick]() -> bool
				{
					if (!Tap->IsValid() || !(*Tap)->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Tap->Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestTrue(TEXT("Held for at least one tick that processed input"), Value->Entries[0].HeldTicks >= 1);
						TestTrue(TEXT("The tap reached a game handler"), Value->Entries[0].HandledTicks >= 1);
					}
					return true;
				};
			});
		});

		It(TEXT("does not report a handler below an input component that blocks input"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				// A raw binding on the key, then a component above it that blocks input, so the binding never receives it.
				UInputComponent* Bound = NewObject<UInputComponent>(PC);
				FInputVectorAxisBinding VectorAxisBinding;
				VectorAxisBinding.AxisKey = EKeys::NumPadFour;
				VectorAxisBinding.AxisDelegate.GetDelegateForManualSet().BindLambda([](FVector) {});
				Bound->VectorAxisBindings.Add(VectorAxisBinding);
				PC->PushInputComponent(Bound);
				UInputComponent* Blocker = NewObject<UInputComponent>(PC);
				Blocker->bBlockInput = true;
				PC->PushInputComponent(Blocker);

				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadFour) }, 0.1f)));
				return [this, Result, WeakPC = TWeakObjectPtr<APlayerController>(PC),
					WeakBound = TWeakObjectPtr<UInputComponent>(Bound), WeakBlocker = TWeakObjectPtr<UInputComponent>(Blocker)]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (APlayerController* Controller = WeakPC.Get())
					{
						Controller->PopInputComponent(WeakBlocker.Get());
						Controller->PopInputComponent(WeakBound.Get());
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestFalse(TEXT("A binding below a blocking component is not a handler"), Value->Entries[0].bHasHandler);
					}
					return true;
				};
			});
		});

		It(TEXT("matches an Enhanced Input mapping to a virtual key for the platform key it stands for"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> AcceptAction(NewObject<UInputAction>(GetTransientPackage()));
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(AcceptAction.Get(), EKeys::Virtual_Gamepad_Accept);

			AddLivePIECommands(1, [this, AcceptAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!Subsystem || !Toolset)
				{
					TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(MappingContext.Get(), 0, Options);

				BindCountingHandler(Worlds[0], AcceptAction.Get());

				// The platform's accept button, which the virtual key reads at runtime.
				const FKey PlatformKey = EKeys::Virtual_Gamepad_Accept.GetVirtualKey();
				TestNotEqual(TEXT("The virtual key stands for another key"), PlatformKey, EKeys::Virtual_Gamepad_Accept);
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(PlatformKey) }, 0.1f)));

				return [this, Result, AcceptAction, MappingContext,
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem)]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
					{
						EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get());
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestTrue(TEXT("The platform key lists the virtual key's action"), Value->Entries[0].MappedTo.Contains(AcceptAction->GetPathName()));
						TestTrue(TEXT("Its handler ran for the platform key"), Value->Entries[0].HandledTicks >= 1);
					}
					return true;
				};
			});
		});

		It(TEXT("watches a mapping that becomes active while a key is held"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> LateAction(NewObject<UInputAction>(GetTransientPackage()));
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(LateAction.Get(), EKeys::NumPadFive);

			AddLivePIECommands(1, [this, LateAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!Subsystem || !Toolset)
				{
					TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				BindCountingHandler(Worlds[0], LateAction.Get());

				// NumPadFive maps to nothing when the press starts. The context mapping it arrives during the hold.
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadFive) }, 2.0f)));
				TSharedRef<int32> Polls = MakeShared<int32>(0);

				return [this, Result, LateAction, MappingContext, Polls,
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem)]() -> bool
				{
					UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get();
					if (++*Polls == 5 && EnhancedInputSubsystem)
					{
						TestFalse(TEXT("The context arrives while the key is still held"), Result->bIsComplete);
						// By default a newly mapped key that is already down only triggers after a release, so opt out.
						FModifyContextOptions Options;
						Options.bForceImmediately = true;
						Options.bIgnoreAllPressedKeysUntilRelease = false;
						EnhancedInputSubsystem->AddMappingContext(MappingContext.Get(), 0, Options);
					}
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (EnhancedInputSubsystem)
					{
						EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get());
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestTrue(TEXT("The key lists the action mapped during the hold"), Value->Entries[0].MappedTo.Contains(LateAction->GetPathName()));
						TestTrue(TEXT("The late mapping's handler counts"), Value->Entries[0].HandledTicks >= 1);
					}
					return true;
				};
			});
		});

		It(TEXT("matches an Enhanced Input mapping to a paired 2D axis for one of its component axes"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> StickAction(NewObject<UInputAction>(GetTransientPackage()));
			StickAction->ValueType = EInputActionValueType::Axis2D;
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(StickAction.Get(), EKeys::Gamepad_Left2D);

			AddLivePIECommands(1, [this, StickAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!Subsystem || !Toolset)
				{
					TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(MappingContext.Get(), 0, Options);

				BindCountingHandler(Worlds[0], StickAction.Get());

				// The player input mirrors Gamepad_LeftX into Gamepad_Left2D, which the mapping reads.
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::Gamepad_LeftX) }, 0.1f)));

				return [this, Result, StickAction, MappingContext,
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem)]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
					{
						EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get());
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestTrue(TEXT("The X axis lists the 2D axis action"), Value->Entries[0].MappedTo.Contains(StickAction->GetPathName()));
						TestTrue(TEXT("Its handler ran for the X axis"), Value->Entries[0].HandledTicks >= 1);
					}
					return true;
				};
			});
		});

		It(TEXT("matches legacy action bindings only to action mapping names, not axis mapping names"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UPlayerInput* PlayerInput = PC ? PC->PlayerInput.Get() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !PlayerInput || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Player input"), PlayerInput);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				// The key has only an axis mapping, and the only binding of that name is an action binding.
				const FName SharedName(TEXT("InputToolsetTestAxisOnly"));
				PlayerInput->AddAxisMapping(FInputAxisKeyMapping(SharedName, EKeys::NumPadThree, 1.0f));
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				FInputActionBinding& ActionBinding = InputComponent->AddActionBinding(FInputActionBinding(SharedName, IE_Pressed));
				ActionBinding.ActionDelegate.GetDelegateForManualSet().BindLambda([]() {});
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadThree) }, 0.1f)));
				return [this, Result, SharedName, WeakPC = TWeakObjectPtr<APlayerController>(PC),
					WeakInputComponent = TWeakObjectPtr<UInputComponent>(InputComponent)]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (APlayerController* Controller = WeakPC.Get())
					{
						Controller->PopInputComponent(WeakInputComponent.Get());
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestTrue(TEXT("The key lists its axis mapping"), Value->Entries[0].MappedTo.Contains(SharedName.ToString()));
						TestFalse(TEXT("An action binding of the axis mapping's name is not a handler"), Value->Entries[0].bHasHandler);
					}
					return true;
				};
			});
		});

		It(TEXT("does not count another key's handler of an action this key no longer maps to"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> SharedAction(NewObject<UInputAction>(GetTransientPackage()));
			TStrongObjectPtr<UInputMappingContext> FirstContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			FirstContext->MapKey(SharedAction.Get(), EKeys::NumPadOne);
			TStrongObjectPtr<UInputMappingContext> SecondContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			SecondContext->MapKey(SharedAction.Get(), EKeys::NumPadTwo);

			AddLivePIECommands(1, [this, SharedAction, FirstContext, SecondContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!Subsystem || !Toolset)
				{
					TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(FirstContext.Get(), 0, Options);

				const TSharedRef<int32> HandlerCalls = BindCountingHandler(Worlds[0], SharedAction.Get());

				/**
				 * The first key triggers the action, then its mapping moves to a second key that is held for longer: the
				 * second key's triggers must not count for the first, which still holds but no longer maps to the action.
				 */
				TStrongObjectPtr<UInputToolsetApplyInputResult> FirstHold(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadOne) }, 2.0f)));
				TSharedRef<TStrongObjectPtr<UInputToolsetApplyInputResult>> SecondHold =
					MakeShared<TStrongObjectPtr<UInputToolsetApplyInputResult>>();
				TSharedRef<int32> Polls = MakeShared<int32>(0);
				TSharedRef<int32> CallsBeforeMove = MakeShared<int32>(0);

				return [this, FirstHold, SecondHold, Polls, HandlerCalls, CallsBeforeMove, FirstContext, SecondContext,
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem),
					WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)]() -> bool
				{
					UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get();
					UInputToolset* Tool = WeakToolset.Get();
					if (!EnhancedInputSubsystem || !Tool)
					{
						AddError(TEXT("The player went away during the test."));
						return true;
					}
					if (++*Polls == 5)
					{
						TestFalse(TEXT("The mapping moves while the first key is still held"), FirstHold->bIsComplete);
						*CallsBeforeMove = *HandlerCalls;
						FModifyContextOptions SwapOptions;
						SwapOptions.bForceImmediately = true;
						EnhancedInputSubsystem->RemoveMappingContext(FirstContext.Get(), SwapOptions);
						EnhancedInputSubsystem->AddMappingContext(SecondContext.Get(), 0, SwapOptions);
						*SecondHold = TStrongObjectPtr<UInputToolsetApplyInputResult>(
							Tool->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadTwo) }, 0.5f)));
					}
					if (!FirstHold->bIsComplete || !SecondHold->IsValid() || !(*SecondHold)->bIsComplete)
					{
						return false;
					}
					EnhancedInputSubsystem->RemoveMappingContext(SecondContext.Get());

					const FInputToolsetApplyResult* First = GetCompletedValue(FirstHold.Get());
					const FInputToolsetApplyResult* Second = GetCompletedValue(SecondHold->Get());
					if (First && Second && TestEqual(TEXT("One result for the first key"), First->Entries.Num(), 1)
						&& TestEqual(TEXT("One result for the second key"), Second->Entries.Num(), 1))
					{
						TestTrue(TEXT("The handler ran before and after the move"), *CallsBeforeMove >= 1 && *HandlerCalls > *CallsBeforeMove);
						TestEqual(TEXT("The first key counts only the runs before its mapping moved, though still held"),
							First->Entries[0].HandledTicks, *CallsBeforeMove);
						TestEqual(TEXT("The second key counts the runs after"), Second->Entries[0].HandledTicks, *HandlerCalls - *CallsBeforeMove);
					}
					return true;
				};
			});
		});

		It(TEXT("counts a handler that removes the action's mapping at once"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> ToggleAction(NewObject<UInputAction>(GetTransientPackage()));
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(ToggleAction.Get(), EKeys::NumPadZero);

			AddLivePIECommands(1, [this, ToggleAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !Subsystem || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(MappingContext.Get(), 0, Options);

				// Like a toggle that swaps contexts at once: Enhanced Input then drops the action's state this same tick.
				TSharedRef<int32> HandlerCalls = MakeShared<int32>(0);
				UEnhancedInputComponent* InputComponent = NewObject<UEnhancedInputComponent>(PC);
				InputComponent->BindActionInstanceLambda(ToggleAction.Get(), ETriggerEvent::Triggered,
					[HandlerCalls, MappingContext, WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem)](
						const FInputActionInstance&)
					{
						++*HandlerCalls;
						if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
						{
							FModifyContextOptions RemoveOptions;
							RemoveOptions.bForceImmediately = true;
							EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get(), RemoveOptions);
						}
					});
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadZero) }, 0.1f)));
				return [this, Result, HandlerCalls, WeakPC = TWeakObjectPtr<APlayerController>(PC),
					WeakInputComponent = TWeakObjectPtr<UEnhancedInputComponent>(InputComponent)]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (APlayerController* Controller = WeakPC.Get())
					{
						Controller->PopInputComponent(WeakInputComponent.Get());
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestTrue(TEXT("The handler ran"), *HandlerCalls >= 1);
						TestTrue(TEXT("It counts although it removed the action's mapping"), Value->Entries[0].HandledTicks >= 1);
						TestTrue(TEXT("The game's handler is reported"), Value->Entries[0].bHasHandler);
					}
					return true;
				};
			});
		});

		It(TEXT("counts legacy key and action handlers, and leaves them working, for a key whose action consumes keys"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			// Consumes its keys for legacy bindings once triggered, but only through components that bind it.
			TStrongObjectPtr<UInputAction> ConsumingAction(NewObject<UInputAction>(GetTransientPackage()));
			ConsumingAction->bConsumesActionAndAxisMappings = true;
			ConsumingAction->TriggerEventsThatConsumeLegacyKeys =
				static_cast<int32>(ETriggerEvent::Started) | static_cast<int32>(ETriggerEvent::Triggered);
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(ConsumingAction.Get(), EKeys::Decimal);

			AddLivePIECommands(1, [this, ConsumingAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !Subsystem || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(MappingContext.Get(), 0, Options);

				/**
				 * The game binds the key only through legacy bindings, as with the legacy gameplay bindings: a raw key binding,
				 * and a legacy action mapping bound by name.
				 */
				TSharedRef<int32> LegacyCalls = MakeShared<int32>(0);
				TSharedRef<int32> LegacyActionCalls = MakeShared<int32>(0);
				const FName LegacyActionName(TEXT("InputToolsetTestLegacyAction"));
				PC->PlayerInput->AddActionMapping(FInputActionKeyMapping(LegacyActionName, EKeys::Decimal));
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				FInputKeyBinding& KeyBinding = InputComponent->KeyBindings.Emplace_GetRef(FInputChord(EKeys::Decimal), IE_Pressed);
				KeyBinding.KeyDelegate.GetDelegateForManualSet().BindLambda([LegacyCalls]() { ++*LegacyCalls; });
				FInputActionBinding& ActionBinding = InputComponent->AddActionBinding(FInputActionBinding(LegacyActionName, IE_Pressed));
				ActionBinding.ActionDelegate.GetDelegateForManualSet().BindLambda([LegacyActionCalls]() { ++*LegacyActionCalls; });
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::Decimal) }, 0.1f)));
				return [this, Result, LegacyCalls, LegacyActionCalls, MappingContext, WeakPC = TWeakObjectPtr<APlayerController>(PC),
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem),
					WeakInputComponent = TWeakObjectPtr<UInputComponent>(InputComponent)]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (APlayerController* Controller = WeakPC.Get())
					{
						Controller->PopInputComponent(WeakInputComponent.Get());
					}
					if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
					{
						EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get());
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						AddInfo(FString::Printf(TEXT("Legacy key binding calls %d, legacy action binding calls %d, handled ticks %d."),
							*LegacyCalls, *LegacyActionCalls, Value->Entries[0].HandledTicks));
						TestTrue(TEXT("The legacy key binding still fired"), *LegacyCalls >= 1);
						TestTrue(TEXT("The legacy action binding still fired"), *LegacyActionCalls >= 1);
						TestTrue(TEXT("The legacy handlers count"), Value->Entries[0].HandledTicks >= 1);
					}
					return true;
				};
			});
		});

		It(TEXT("does not count legacy handlers that the input mode suppresses"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UPlayerInput* PlayerInput = PC ? PC->PlayerInput.Get() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !PlayerInput || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Player input"), PlayerInput);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				// A legacy action mapping and its handler, while UI-only input mode drops legacy delegates before they run.
				const FName ActionName(TEXT("InputToolsetTestSuppressed"));
				PlayerInput->AddActionMapping(FInputActionKeyMapping(ActionName, EKeys::NumPadNine));
				TSharedRef<int32> LegacyCalls = MakeShared<int32>(0);
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				FInputActionBinding& ActionBinding = InputComponent->AddActionBinding(FInputActionBinding(ActionName, IE_Pressed));
				ActionBinding.ActionDelegate.GetDelegateForManualSet().BindLambda([LegacyCalls]() { ++*LegacyCalls; });
				PC->PushInputComponent(InputComponent);
				PC->SetInputMode(FInputModeUIOnly());
				TWeakObjectPtr<APlayerController> WeakPC(PC);
				TSharedRef<FDeferredCleanup> RestoreInputMode = MakeShared<FDeferredCleanup>([WeakPC]()
				{
					if (APlayerController* Controller = WeakPC.Get())
					{
						Controller->SetInputMode(FInputModeGameOnly());
					}
				});

				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadNine) }, 0.1f)));
				return [this, Result, LegacyCalls, RestoreInputMode]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestEqual(TEXT("The suppressed legacy handler did not run"), *LegacyCalls, 0);
						TestEqual(TEXT("Nothing counts as handled"), Value->Entries[0].HandledTicks, 0);
					}
					return true;
				};
			});
		});

		It(TEXT("counts an unnamed raw key event only for a key that had an event on that tick"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				// One component with raw press bindings on two keys: the first key is held, the second is pressed later.
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				for (const FKey& BoundKey : { EKeys::NumPadOne, EKeys::NumPadTwo })
				{
					FInputKeyBinding& KeyBinding = InputComponent->KeyBindings.Emplace_GetRef(FInputChord(BoundKey), IE_Pressed);
					KeyBinding.KeyDelegate.GetDelegateForManualSet().BindLambda([]() {});
				}
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> FirstHold(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadOne) }, 1.5f)));
				TSharedRef<TStrongObjectPtr<UInputToolsetApplyInputResult>> SecondTap =
					MakeShared<TStrongObjectPtr<UInputToolsetApplyInputResult>>();
				TSharedRef<int32> Polls = MakeShared<int32>(0);

				return [this, FirstHold, SecondTap, Polls, WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)]() -> bool
				{
					UInputToolset* Tool = WeakToolset.Get();
					if (!TestNotNull(TEXT("InputToolset subsystem still alive"), Tool))
					{
						return true;
					}
					if (++*Polls == 5)
					{
						TestFalse(TEXT("The second key is pressed while the first is still held"), FirstHold->bIsComplete);
						*SecondTap = TStrongObjectPtr<UInputToolsetApplyInputResult>(
							Tool->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadTwo) }, 0.0f)));
					}
					if (!FirstHold->bIsComplete || !SecondTap->IsValid() || !(*SecondTap)->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* First = GetCompletedValue(FirstHold.Get());
					const FInputToolsetApplyResult* Second = GetCompletedValue(SecondTap->Get());
					if (First && Second && TestEqual(TEXT("One result for the first key"), First->Entries.Num(), 1)
						&& TestEqual(TEXT("One result for the second key"), Second->Entries.Num(), 1))
					{
						TestEqual(TEXT("The held key counts only its own press"), First->Entries[0].HandledTicks, 1);
						TestEqual(TEXT("The second key counts its press"), Second->Entries[0].HandledTicks, 1);
					}
					return true;
				};
			});
		});

		It(TEXT("does not report a legacy binding with no delegate as a handler"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				// A raw binding on the key with nothing bound to it, which cannot run.
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				InputComponent->KeyBindings.Emplace(FInputChord(EKeys::NumPadSix), IE_Pressed);
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadSix) }, 0.1f)));
				return [this, Result]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestFalse(TEXT("An unbound binding is not a handler"), Value->Entries[0].bHasHandler);
					}
					return true;
				};
			});
		});

		It(TEXT("counts a legacy name only through the kind of binding the key maps it as"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UPlayerInput* PlayerInput = PC ? PC->PlayerInput.Get() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !PlayerInput || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Player input"), PlayerInput);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				/**
				 * One name, mapped as an axis on the held key and as an action on another key. Only the action has a handler,
				 * so the other key's press must not count for the held key.
				 */
				const FName SharedName(TEXT("InputToolsetTestNameKinds"));
				PlayerInput->AddAxisMapping(FInputAxisKeyMapping(SharedName, EKeys::NumPadThree, 1.0f));
				PlayerInput->AddActionMapping(FInputActionKeyMapping(SharedName, EKeys::NumPadFour));
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				FInputActionBinding& ActionBinding = InputComponent->AddActionBinding(FInputActionBinding(SharedName, IE_Pressed));
				ActionBinding.ActionDelegate.GetDelegateForManualSet().BindLambda([]() {});
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> AxisHold(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadThree) }, 1.5f)));
				TSharedRef<TStrongObjectPtr<UInputToolsetApplyInputResult>> ActionTap =
					MakeShared<TStrongObjectPtr<UInputToolsetApplyInputResult>>();
				TSharedRef<int32> Polls = MakeShared<int32>(0);

				return [this, AxisHold, ActionTap, Polls, WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)]() -> bool
				{
					UInputToolset* Tool = WeakToolset.Get();
					if (!TestNotNull(TEXT("InputToolset subsystem still alive"), Tool))
					{
						return true;
					}
					if (++*Polls == 5)
					{
						TestFalse(TEXT("The other key is pressed while the held key is still held"), AxisHold->bIsComplete);
						*ActionTap = TStrongObjectPtr<UInputToolsetApplyInputResult>(
							Tool->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadFour) }, 0.0f)));
					}
					if (!AxisHold->bIsComplete || !ActionTap->IsValid() || !(*ActionTap)->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Axis = GetCompletedValue(AxisHold.Get());
					const FInputToolsetApplyResult* Action = GetCompletedValue(ActionTap->Get());
					if (Axis && Action && TestEqual(TEXT("One result for the held key"), Axis->Entries.Num(), 1)
						&& TestEqual(TEXT("One result for the tapped key"), Action->Entries.Num(), 1))
					{
						TestEqual(TEXT("The action handler does not count for the key that maps the name as an axis"), Axis->Entries[0].HandledTicks, 0);
						TestEqual(TEXT("It counts for the key that maps the name as an action"), Action->Entries[0].HandledTicks, 1);
					}
					return true;
				};
			});
		});

		It(TEXT("counts legacy axis and axis key handlers only on ticks where they receive a value"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UPlayerInput* PlayerInput = PC ? PC->PlayerInput.Get() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !PlayerInput || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Player input"), PlayerInput);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				// A legacy axis bound by name runs on every tick, with a value only while its key is held.
				const FName AxisName(TEXT("InputToolsetTestAxis"));
				PlayerInput->AddAxisMapping(FInputAxisKeyMapping(AxisName, EKeys::Multiply, 1.0f));
				TSharedRef<int32> NonZeroCalls = MakeShared<int32>(0);
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				InputComponent->BindAxis(AxisName).AxisDelegate.GetDelegateForManualSet().BindLambda([NonZeroCalls](float Value)
				{
					*NonZeroCalls += FMath::IsNearlyZero(Value) ? 0 : 1;
				});
				// An axis key binding (1D axes only) reports the key it is bound to, and also runs on every tick.
				TSharedRef<int32> AxisKeyNonZeroCalls = MakeShared<int32>(0);
				InputComponent->BindAxisKey(EKeys::Gamepad_Special_Left_X).AxisDelegate.GetDelegateForManualSet().BindLambda([AxisKeyNonZeroCalls](float Value)
				{
					*AxisKeyNonZeroCalls += FMath::IsNearlyZero(Value) ? 0 : 1;
				});
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::Multiply), MakeKeyEntry(EKeys::Gamepad_Special_Left_X) }, 0.3f)));
				return [this, Result, NonZeroCalls, AxisKeyNonZeroCalls]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 2))
					{
						const FInputToolsetEntryResult& Entry = Value->Entries[0];
						TestTrue(TEXT("The axis handler counts while the key is held"), Entry.HandledTicks >= 1);
						TestTrue(TEXT("Not on the tick after the release, where it receives 0"), Entry.HandledTicks <= Entry.HeldTicks);
						TestEqual(TEXT("It counts every tick where the handler received a value"), Entry.HandledTicks, *NonZeroCalls);

						const FInputToolsetEntryResult& AxisKeyEntry = Value->Entries[1];
						TestTrue(TEXT("The axis key binding is a handler"), AxisKeyEntry.bHasHandler);
						TestTrue(TEXT("The axis key handler counts while the key is held"), AxisKeyEntry.HandledTicks >= 1);
						TestTrue(TEXT("Not after the release"), AxisKeyEntry.HandledTicks <= AxisKeyEntry.HeldTicks);
						TestEqual(TEXT("It counts every tick where the axis key handler received a value"), AxisKeyEntry.HandledTicks, *AxisKeyNonZeroCalls);
					}
					return true;
				};
			});
		});

		It(TEXT("does not count a legacy action handler named like the held key"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UPlayerInput* PlayerInput = PC ? PC->PlayerInput.Get() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !PlayerInput || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Player input"), PlayerInput);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				// A legacy action named like the held key, mapped to another key and handled there.
				const FName KeyLikeName = EKeys::Divide.GetFName();
				PlayerInput->AddActionMapping(FInputActionKeyMapping(KeyLikeName, EKeys::Subtract));
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				FInputActionBinding& ActionBinding = InputComponent->AddActionBinding(FInputActionBinding(KeyLikeName, IE_Pressed));
				ActionBinding.ActionDelegate.GetDelegateForManualSet().BindLambda([]() {});
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> KeyHold(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::Divide) }, 1.5f)));
				TSharedRef<TStrongObjectPtr<UInputToolsetApplyInputResult>> ActionTap =
					MakeShared<TStrongObjectPtr<UInputToolsetApplyInputResult>>();
				TSharedRef<int32> Polls = MakeShared<int32>(0);

				return [this, KeyHold, ActionTap, Polls, WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)]() -> bool
				{
					UInputToolset* Tool = WeakToolset.Get();
					if (!TestNotNull(TEXT("InputToolset subsystem still alive"), Tool))
					{
						return true;
					}
					if (++*Polls == 5)
					{
						TestFalse(TEXT("The other key is pressed while the held key is still held"), KeyHold->bIsComplete);
						*ActionTap = TStrongObjectPtr<UInputToolsetApplyInputResult>(
							Tool->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::Subtract) }, 0.0f)));
					}
					if (!KeyHold->bIsComplete || !ActionTap->IsValid() || !(*ActionTap)->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Held = GetCompletedValue(KeyHold.Get());
					const FInputToolsetApplyResult* Tapped = GetCompletedValue(ActionTap->Get());
					if (Held && Tapped && TestEqual(TEXT("One result for the held key"), Held->Entries.Num(), 1)
						&& TestEqual(TEXT("One result for the tapped key"), Tapped->Entries.Num(), 1))
					{
						TestEqual(TEXT("The action named like the held key does not count for it"), Held->Entries[0].HandledTicks, 0);
						TestEqual(TEXT("It counts for the key it is mapped to"), Tapped->Entries[0].HandledTicks, 1);
					}
					return true;
				};
			});
		});

		It(TEXT("does not attribute an unnamed event to a key whose binding on that component has no delegate"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				// One component: a bound raw binding on the first key, an unbound one on the second, both pressed together.
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				FInputKeyBinding& BoundBinding = InputComponent->KeyBindings.Emplace_GetRef(FInputChord(EKeys::NumPadOne), IE_Pressed);
				BoundBinding.KeyDelegate.GetDelegateForManualSet().BindLambda([]() {});
				InputComponent->KeyBindings.Emplace(FInputChord(EKeys::NumPadTwo), IE_Pressed);
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(Toolset->ApplyInput(
					MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadOne), MakeKeyEntry(EKeys::NumPadTwo) }, 0.1f)));
				return [this, Result]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 2))
					{
						TestEqual(TEXT("The bound key counts its press"), Value->Entries[0].HandledTicks, 1);
						TestEqual(TEXT("The key with only an unbound binding counts nothing"), Value->Entries[1].HandledTicks, 0);
					}
					return true;
				};
			});
		});

		It(TEXT("cancels its holds and refuses new ones once the subsystem is shutting down"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> HeldAction(NewObject<UInputAction>(GetTransientPackage()));

			AddLivePIECommands(1, [this, HeldAction](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				/**
				 * Deinitialize as the local player's teardown calls it. A completion callback that called ApplyInput at that
				 * point would start a hold no one cancels, so a call after it must be refused.
				 */
				TStrongObjectPtr<UInputToolsetApplyInputResult> Running(
					Toolset->ApplyInput(MakeApplyRequest({ MakeActionEntry(HeldAction.Get()) }, 5.0f)));
				Toolset->Deinitialize();
				TestTrue(TEXT("The running hold is cancelled"), Running->bIsComplete && Running->Error.Contains(TEXT("shutting down")));
				TStrongObjectPtr<UInputToolsetApplyInputResult> Late(
					Toolset->ApplyInput(MakeApplyRequest({ MakeActionEntry(HeldAction.Get()) }, 0.1f)));
				TestTrue(TEXT("A hold started after that is refused"), Late->bIsComplete && Late->Error.Contains(TEXT("shutting down")));
				TestTrue(TEXT("Nothing stays injected"),
					HasSingleState(Toolset->IsInputApplied(MakeIsAppliedRequest({ MakeActionEntry(HeldAction.Get()) })), false));
				return nullptr;
			});
		});

		It(TEXT("lists an action mapped during the hold even if its handler removes the mapping on the same tick"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> ToggleAction(NewObject<UInputAction>(GetTransientPackage()));
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(ToggleAction.Get(), EKeys::NumPadZero);

			AddLivePIECommands(1, [this, ToggleAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !Subsystem || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				// The handler removes its own context at once, so the mapping is gone again by the end of that tick.
				TSharedRef<int32> HandlerCalls = MakeShared<int32>(0);
				UEnhancedInputComponent* InputComponent = NewObject<UEnhancedInputComponent>(PC);
				InputComponent->BindActionInstanceLambda(ToggleAction.Get(), ETriggerEvent::Triggered,
					[HandlerCalls, MappingContext, WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem)](
						const FInputActionInstance&)
					{
						++*HandlerCalls;
						if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
						{
							FModifyContextOptions RemoveOptions;
							RemoveOptions.bForceImmediately = true;
							EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get(), RemoveOptions);
						}
					});
				PC->PushInputComponent(InputComponent);

				// NumPadZero maps to nothing when the press starts. The context arrives between two ticks of the hold.
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadZero) }, 2.0f)));
				TSharedRef<int32> Polls = MakeShared<int32>(0);

				return [this, Result, ToggleAction, MappingContext, HandlerCalls, Polls,
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem)]() -> bool
				{
					if (++*Polls == 5)
					{
						TestFalse(TEXT("The context arrives while the key is still held"), Result->bIsComplete);
						if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
						{
							FModifyContextOptions Options;
							Options.bForceImmediately = true;
							Options.bIgnoreAllPressedKeysUntilRelease = false;
							EnhancedInputSubsystem->AddMappingContext(MappingContext.Get(), 0, Options);
						}
					}
					if (!Result->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestTrue(TEXT("The handler ran"), *HandlerCalls >= 1);
						TestTrue(TEXT("It counts for the key"), Value->Entries[0].HandledTicks >= 1);
						TestTrue(TEXT("The key lists the action although its mapping was removed on that tick"),
							Value->Entries[0].MappedTo.Contains(ToggleAction->GetPathName()));
					}
					return true;
				};
			});
		});

		It(TEXT("counts a handler that flushes the player's keys"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> MenuAction(NewObject<UInputAction>(GetTransientPackage()));
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(MenuAction.Get(), EKeys::NumPadOne);

			AddLivePIECommands(1, [this, MenuAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !Subsystem || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(MappingContext.Get(), 0, Options);

				// Like opening a menu from a held key: on its third run the handler flushes every pressed key.
				TSharedRef<int32> HandlerCalls = MakeShared<int32>(0);
				UEnhancedInputComponent* InputComponent = NewObject<UEnhancedInputComponent>(PC);
				InputComponent->BindActionInstanceLambda(MenuAction.Get(), ETriggerEvent::Triggered,
					[HandlerCalls, WeakPC = TWeakObjectPtr<APlayerController>(PC)](const FInputActionInstance&)
					{
						APlayerController* Controller = WeakPC.Get();
						if (++*HandlerCalls == 3 && Controller && Controller->PlayerInput)
						{
							Controller->PlayerInput->FlushPressedKeys();
						}
					});
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadOne) }, 1.0f)));
				return [this, Result, HandlerCalls, MappingContext,
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem)]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
					{
						EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get());
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestTrue(TEXT("The handler ran up to the flush"), *HandlerCalls >= 3);
						TestEqual(TEXT("Every run counts, the one that flushed included"), Value->Entries[0].HandledTicks, *HandlerCalls);
					}
					return true;
				};
			});
		});

		It(TEXT("does not count another key's axis events as the held key's legacy action of the same name"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UPlayerInput* PlayerInput = PC ? PC->PlayerInput.Get() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !PlayerInput || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Player input"), PlayerInput);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				// One name: an action on the held key, an axis on another key, both bound on one component.
				const FName SharedName(TEXT("InputToolsetTestSharedName"));
				PlayerInput->AddActionMapping(FInputActionKeyMapping(SharedName, EKeys::NumPadOne));
				PlayerInput->AddAxisMapping(FInputAxisKeyMapping(SharedName, EKeys::NumPadTwo, 1.0f));
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				FInputActionBinding& ActionBinding = InputComponent->AddActionBinding(FInputActionBinding(SharedName, IE_Pressed));
				ActionBinding.ActionDelegate.GetDelegateForManualSet().BindLambda([]() {});
				InputComponent->BindAxis(SharedName).AxisDelegate.GetDelegateForManualSet().BindLambda([](float) {});
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> ActionHold(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadOne) }, 3.0f)));
				TSharedRef<TStrongObjectPtr<UInputToolsetApplyInputResult>> AxisHold =
					MakeShared<TStrongObjectPtr<UInputToolsetApplyInputResult>>();
				TSharedRef<int32> Polls = MakeShared<int32>(0);

				return [this, ActionHold, AxisHold, Polls, WeakPC = TWeakObjectPtr<APlayerController>(PC),
					WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)]() -> bool
				{
					UInputToolset* Tool = WeakToolset.Get();
					APlayerController* Controller = WeakPC.Get();
					if (!TestNotNull(TEXT("InputToolset subsystem still alive"), Tool) || !Controller || !Controller->PlayerInput)
					{
						return true;
					}
					if (++*Polls == 5)
					{
						TestFalse(TEXT("The other key is held while the first is still held"), ActionHold->bIsComplete);
						*AxisHold = TStrongObjectPtr<UInputToolsetApplyInputResult>(
							Tool->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadTwo) }, 0.3f)));
					}
					if (*Polls == 6)
					{
						// A repeat of the action's key while the other key drives the axis: the press binding does not run on it.
						Controller->PlayerInput->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::NumPadOne, IE_Repeat, 1.0f, 0,
							IPlatformInputDeviceMapper::Get().GetPrimaryInputDeviceForUser(Controller->GetPlatformUserId())));
					}
					if (!ActionHold->bIsComplete || !AxisHold->IsValid() || !(*AxisHold)->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Action = GetCompletedValue(ActionHold.Get());
					const FInputToolsetApplyResult* Axis = GetCompletedValue(AxisHold->Get());
					if (Action && Axis && TestEqual(TEXT("One result for the action key"), Action->Entries.Num(), 1)
						&& TestEqual(TEXT("One result for the axis key"), Axis->Entries.Num(), 1))
					{
						TestEqual(TEXT("The action key counts only its press, not the other key's axis events"), Action->Entries[0].HandledTicks, 1);
						TestTrue(TEXT("The axis key counts its axis events"), Axis->Entries[0].HandledTicks >= 1);
					}
					return true;
				};
			});
		});

		It(TEXT("refuses a hold of a key another hold on the player still holds"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				// A second hold's release would lift the key while the first still reports it held.
				TStrongObjectPtr<UInputToolsetApplyInputResult> FirstHold(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadEight) }, 0.5f)));
				TStrongObjectPtr<UInputToolsetApplyInputResult> Overlap(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadEight) }, 0.0f)));
				TestTrue(TEXT("The overlapping hold is refused"), Overlap->bIsComplete && Overlap->Error.Contains(TEXT("already held")));
				TestFalse(TEXT("The first hold goes on"), FirstHold->bIsComplete);

				TSharedRef<TStrongObjectPtr<UInputToolsetApplyInputResult>> LaterHold =
					MakeShared<TStrongObjectPtr<UInputToolsetApplyInputResult>>();
				TSharedRef<int32> AcceptedEarly = MakeShared<int32>(0);
				return [this, FirstHold, LaterHold, AcceptedEarly, WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)]() -> bool
				{
					UInputToolset* Tool = WeakToolset.Get();
					if (!TestNotNull(TEXT("InputToolset subsystem still alive"), Tool))
					{
						return true;
					}
					if (!FirstHold->bIsComplete)
					{
						/**
						 * Tried on every frame, so also between the first hold's release and the tick after it, which that
						 * hold still samples.
						 */
						TStrongObjectPtr<UInputToolsetApplyInputResult> Again(
							Tool->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadEight) }, 0.0f)));
						if (!Again->Error.Contains(TEXT("already held")))
						{
							++*AcceptedEarly;
						}
						return false;
					}
					TestEqual(TEXT("Every hold before the first one completes is refused"), *AcceptedEarly, 0);
					if (!LaterHold->IsValid())
					{
						// Once the first hold completes, the key is free again.
						*LaterHold = TStrongObjectPtr<UInputToolsetApplyInputResult>(
							Tool->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadEight) }, 0.0f)));
						return false;
					}
					if (!(*LaterHold)->bIsComplete)
					{
						return false;
					}
					TestNotNull(TEXT("The first hold completed without error"), GetCompletedValue(FirstHold.Get()));
					TestNotNull(TEXT("A hold after it is accepted and completes"), GetCompletedValue(LaterHold->Get()));
					return true;
				};
			});
		});

		It(TEXT("counts a handler on the tick a hold starts in, when it starts before the controller processes input"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				TSharedRef<int32> HandlerCalls = MakeShared<int32>(0);
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				FInputKeyBinding& KeyBinding = InputComponent->KeyBindings.Emplace_GetRef(FInputChord(EKeys::NumPadSeven), IE_Pressed);
				KeyBinding.KeyDelegate.GetDelegateForManualSet().BindLambda([HandlerCalls]() { ++*HandlerCalls; });
				PC->PushInputComponent(InputComponent);

				// Started from gameplay code that runs before the controller's input pass, which processes the press that tick.
				TSharedRef<TStrongObjectPtr<UInputToolsetApplyInputResult>> Tap =
					MakeShared<TStrongObjectPtr<UInputToolsetApplyInputResult>>();
				TSharedRef<FDeferredCleanup> BeforeActorTick = RunOnceBeforeActorTick(Worlds[0],
					[Tap, WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)]()
					{
						if (UInputToolset* Tool = WeakToolset.Get())
						{
							*Tap = TStrongObjectPtr<UInputToolsetApplyInputResult>(
								Tool->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadSeven) }, 0.0f)));
						}
					});

				return [this, Tap, HandlerCalls, BeforeActorTick]() -> bool
				{
					if (!Tap->IsValid() || !(*Tap)->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Tap->Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestEqual(TEXT("The press handler ran once"), *HandlerCalls, 1);
						TestEqual(TEXT("It counts, though it ran on a tick the hold does not sample"), Value->Entries[0].HandledTicks, 1);
					}
					return true;
				};
			});
		});

		It(TEXT("counts the press of a tap started before the controller processes input, right after a tap of the same key"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				TSharedRef<int32> HandlerCalls = MakeShared<int32>(0);
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				FInputKeyBinding& KeyBinding = InputComponent->KeyBindings.Emplace_GetRef(FInputChord(EKeys::Subtract), IE_Pressed);
				KeyBinding.KeyDelegate.GetDelegateForManualSet().BindLambda([HandlerCalls]() { ++*HandlerCalls; });
				PC->PushInputComponent(InputComponent);

				/**
				 * The second tap starts on the tick right after the first completes, before the controller processes input:
				 * the key still shows the first tap's release from the previous input pass, which is not this tick's.
				 */
				TStrongObjectPtr<UInputToolsetApplyInputResult> FirstTap(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::Subtract) }, 0.0f)));
				TSharedRef<TStrongObjectPtr<UInputToolsetApplyInputResult>> SecondTap =
					MakeShared<TStrongObjectPtr<UInputToolsetApplyInputResult>>();
				const FDelegateHandle Handle = FWorldDelegates::OnWorldPreActorTick.AddLambda(
					[FirstTap, SecondTap, WeakWorld = TWeakObjectPtr<UWorld>(Worlds[0]), WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)](
						UWorld* TickedWorld, ELevelTick, float)
					{
						UInputToolset* Tool = WeakToolset.Get();
						if (Tool && TickedWorld == WeakWorld.Get() && FirstTap->bIsComplete && !SecondTap->IsValid())
						{
							*SecondTap = TStrongObjectPtr<UInputToolsetApplyInputResult>(
								Tool->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::Subtract) }, 0.0f)));
						}
					});
				TSharedRef<FDeferredCleanup> RemoveDelegate =
					MakeShared<FDeferredCleanup>([Handle]() { FWorldDelegates::OnWorldPreActorTick.Remove(Handle); });

				return [this, SecondTap, HandlerCalls, RemoveDelegate]() -> bool
				{
					if (!SecondTap->IsValid() || !(*SecondTap)->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(SecondTap->Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestEqual(TEXT("The press handler ran for each tap"), *HandlerCalls, 2);
						TestEqual(TEXT("The second tap counts its press"), Value->Entries[0].HandledTicks, 1);
					}
					return true;
				};
			});
		});

		It(TEXT("does not count the handler that starts a hold of a key something else already pressed"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> TappedAction(NewObject<UInputAction>(GetTransientPackage()));
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(TappedAction.Get(), EKeys::NumPadFive);

			AddLivePIECommands(1, [this, TappedAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UPlayerInput* PlayerInput = PC ? PC->PlayerInput.Get() : nullptr;
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !PlayerInput || !Subsystem || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Player input"), PlayerInput);
					TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(MappingContext.Get(), 0, Options);

				/**
				 * The key is pressed as a device would, not by a hold. The action's handler then holds that key itself:
				 * Enhanced Input reports that run only after it returns, when the key's hold already listens and the key
				 * reads pressed, though the hold's own press is not processed yet.
				 */
				TSharedRef<int32> HandlerCalls = MakeShared<int32>(0);
				TSharedRef<TStrongObjectPtr<UInputToolsetApplyInputResult>> KeyHold =
					MakeShared<TStrongObjectPtr<UInputToolsetApplyInputResult>>();
				UEnhancedInputComponent* InputComponent = NewObject<UEnhancedInputComponent>(PC);
				InputComponent->BindActionInstanceLambda(TappedAction.Get(), ETriggerEvent::Started,
					[this, HandlerCalls, KeyHold, WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)](const FInputActionInstance&)
					{
						UInputToolset* Tool = WeakToolset.Get();
						if (++*HandlerCalls == 1 && Tool)
						{
							*KeyHold = TStrongObjectPtr<UInputToolsetApplyInputResult>(
								Tool->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadFive) }, 0.0f)));
						}
					});
				PC->PushInputComponent(InputComponent);

				PlayerInput->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::NumPadFive, IE_Pressed, 1.0f, 0,
					IPlatformInputDeviceMapper::Get().GetPrimaryInputDeviceForUser(PC->GetPlatformUserId())));

				return [this, KeyHold, HandlerCalls, MappingContext,
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem)]() -> bool
				{
					if (!KeyHold->IsValid() || !(*KeyHold)->bIsComplete)
					{
						return false;
					}
					if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
					{
						EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get());
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(KeyHold->Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestTrue(TEXT("The device press started the action"), *HandlerCalls >= 1);
						TestEqual(TEXT("Every run counts but the one that started the hold"), Value->Entries[0].HandledTicks, *HandlerCalls - 1);
					}
					return true;
				};
			});
		});

		It(TEXT("counts a key binding that runs on a repeat of the held key"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !PC->PlayerInput || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				TSharedRef<int32> RepeatCalls = MakeShared<int32>(0);
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				FInputKeyBinding& RepeatBinding = InputComponent->KeyBindings.Emplace_GetRef(FInputChord(EKeys::NumPadTwo), IE_Repeat);
				RepeatBinding.KeyDelegate.GetDelegateForManualSet().BindLambda([RepeatCalls]() { ++*RepeatCalls; });
				PC->PushInputComponent(InputComponent);

				// The hold sends a press and a release. The repeat comes as a device's key repeat would, while it is held.
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadTwo) }, 4.0f)));
				TSharedRef<int32> Polls = MakeShared<int32>(0);
				return [this, Result, RepeatCalls, Polls, WeakPC = TWeakObjectPtr<APlayerController>(PC)]() -> bool
				{
					APlayerController* Controller = WeakPC.Get();
					if (!Controller || !Controller->PlayerInput)
					{
						AddError(TEXT("The player went away during the test."));
						return true;
					}
					if (++*Polls == 5)
					{
						TestFalse(TEXT("The repeat comes while the key is still held"), Result->bIsComplete);
						Controller->PlayerInput->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::NumPadTwo, IE_Repeat, 1.0f, 0,
							IPlatformInputDeviceMapper::Get().GetPrimaryInputDeviceForUser(Controller->GetPlatformUserId())));
					}
					if (!Result->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestEqual(TEXT("The repeat handler ran once"), *RepeatCalls, 1);
						TestEqual(TEXT("Its run counts"), Value->Entries[0].HandledTicks, 1);
					}
					return true;
				};
			});
		});

		It(TEXT("does not count the handler that starts a hold of its own action"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> TappedAction(NewObject<UInputAction>(GetTransientPackage()));
			TStrongObjectPtr<UInputMappingContext> MappingContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			MappingContext->MapKey(TappedAction.Get(), EKeys::NumPadFive);

			AddLivePIECommands(1, [this, TappedAction, MappingContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !Subsystem || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(MappingContext.Get(), 0, Options);

				/**
				 * A tap of the key starts the action, whose handler then holds the action itself. Enhanced Input reports
				 * that run only after it returns, when the action's hold already listens, and the hold's input could not
				 * have caused it. The held action keeps it triggered, so Started runs again only if it ended first.
				 */
				TSharedRef<int32> HandlerCalls = MakeShared<int32>(0);
				TSharedRef<TStrongObjectPtr<UInputToolsetApplyInputResult>> ActionHold =
					MakeShared<TStrongObjectPtr<UInputToolsetApplyInputResult>>();
				UEnhancedInputComponent* InputComponent = NewObject<UEnhancedInputComponent>(PC);
				InputComponent->BindActionInstanceLambda(TappedAction.Get(), ETriggerEvent::Started,
					[this, HandlerCalls, ActionHold, TappedAction, WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)](const FInputActionInstance&)
					{
						UInputToolset* Tool = WeakToolset.Get();
						if (++*HandlerCalls == 1 && Tool)
						{
							*ActionHold = TStrongObjectPtr<UInputToolsetApplyInputResult>(
								Tool->ApplyInput(MakeApplyRequest({ MakeActionEntry(TappedAction.Get()) }, 0.0f)));
						}
					});
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> KeyTap(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadFive) }, 0.0f)));
				return [this, KeyTap, ActionHold, HandlerCalls, MappingContext,
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem)]() -> bool
				{
					if (!KeyTap->bIsComplete || !ActionHold->IsValid() || !(*ActionHold)->bIsComplete)
					{
						return false;
					}
					if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get())
					{
						EnhancedInputSubsystem->RemoveMappingContext(MappingContext.Get());
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(ActionHold->Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestTrue(TEXT("The tap started the action"), *HandlerCalls >= 1);
						TestEqual(TEXT("Every run counts but the one that started the hold"), Value->Entries[0].HandledTicks, *HandlerCalls - 1);
					}
					return true;
				};
			});
		});

		It(TEXT("counts a legacy action named Unknown, the name raw key events report"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UPlayerInput* PlayerInput = PC ? PC->PlayerInput.Get() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !PlayerInput || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("Player input"), PlayerInput);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				const FName UnknownName(TEXT("Unknown"));
				PlayerInput->AddActionMapping(FInputActionKeyMapping(UnknownName, EKeys::NumPadThree));
				TSharedRef<int32> HandlerCalls = MakeShared<int32>(0);
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				FInputActionBinding& ActionBinding = InputComponent->AddActionBinding(FInputActionBinding(UnknownName, IE_Pressed));
				ActionBinding.ActionDelegate.GetDelegateForManualSet().BindLambda([HandlerCalls]() { ++*HandlerCalls; });
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadThree) }, 0.0f)));
				return [this, Result, HandlerCalls]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestEqual(TEXT("The press handler ran once"), *HandlerCalls, 1);
						TestEqual(TEXT("Its run counts"), Value->Entries[0].HandledTicks, 1);
					}
					return true;
				};
			});
		});

		It(TEXT("keeps holding while the target world does not tick, and holds for its duration of that world's time"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> HeldAction(NewObject<UInputAction>(GetTransientPackage()));

			AddLivePIECommands(1, [this, HeldAction](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				// A world that stops ticking right after the press for longer than the hold, as when PIE is paused.
				TWeakObjectPtr<UWorld> WeakWorld(Worlds[0]);
				TSharedRef<FDeferredCleanup> Restore = MakeShared<FDeferredCleanup>([WeakWorld]()
				{
					if (UWorld* World = WeakWorld.Get())
					{
						World->SetShouldTick(true);
					}
				});
				const double StartRealTime = Worlds[0]->GetRealTimeSeconds();
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeActionEntry(HeldAction.Get()) }, 0.5f)));
				Worlds[0]->SetShouldTick(false);
				TSharedRef<double> PausedUntil = MakeShared<double>(FPlatformTime::Seconds() + 1.0);

				return [this, Result, Restore, HeldAction, WeakWorld, StartRealTime, PausedUntil,
					WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)]() -> bool
				{
					UWorld* World = WeakWorld.Get();
					UInputToolset* Tool = WeakToolset.Get();
					if (!World || !Tool)
					{
						AddError(TEXT("The player went away during the test."));
						return true;
					}
					if (*PausedUntil > 0.0)
					{
						if (FPlatformTime::Seconds() < *PausedUntil)
						{
							if (Result->bIsComplete)
							{
								AddError(TEXT("The hold ended while its world did not tick."));
								return true;
							}
							return false;
						}
						TestTrue(TEXT("The action is still held after the pause"),
							HasSingleState(Tool->IsInputApplied(MakeIsAppliedRequest({ MakeActionEntry(HeldAction.Get()) })), true));
						*PausedUntil = 0.0;
						World->SetShouldTick(true);
						return false;
					}
					if (!Result->bIsComplete)
					{
						return false;
					}
					TestNotNull(TEXT("The hold completed without error"), GetCompletedValue(Result.Get()));
					TestTrue(TEXT("It held for its duration of the world's time, which the pause did not use up"),
						World->GetRealTimeSeconds() - StartRealTime >= 0.5);
					return true;
				};
			});
		});

		It(TEXT("keeps holding while PIE is paused from the editor, and holds for its duration of play after it resumes"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> HeldAction(NewObject<UInputAction>(GetTransientPackage()));

			AddLivePIECommands(1, [this, HeldAction](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!TestNotNull(TEXT("InputToolset subsystem"), Toolset))
				{
					return nullptr;
				}

				// The editor's Pause button: the world goes on ticking, with its play paused, for longer than the hold.
				TWeakObjectPtr<UWorld> WeakWorld(Worlds[0]);
				TSharedRef<FDeferredCleanup> Restore = MakeShared<FDeferredCleanup>([WeakWorld]()
				{
					if (UWorld* World = WeakWorld.Get())
					{
						World->bDebugPauseExecution = false;
					}
				});
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeActionEntry(HeldAction.Get()) }, 0.5f)));
				Worlds[0]->bDebugPauseExecution = true;
				TSharedRef<double> PausedUntil = MakeShared<double>(FPlatformTime::Seconds() + 1.0);
				TSharedRef<double> ResumeRealTime = MakeShared<double>(0.0);

				return [this, Result, Restore, HeldAction, WeakWorld, PausedUntil, ResumeRealTime,
					WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)]() -> bool
				{
					UWorld* World = WeakWorld.Get();
					UInputToolset* Tool = WeakToolset.Get();
					if (!World || !Tool)
					{
						AddError(TEXT("The player went away during the test."));
						return true;
					}
					if (*PausedUntil > 0.0)
					{
						if (FPlatformTime::Seconds() < *PausedUntil)
						{
							if (Result->bIsComplete)
							{
								AddError(TEXT("The hold ended while PIE was paused from the editor."));
								return true;
							}
							return false;
						}
						TestTrue(TEXT("The action is still held after the pause"),
							HasSingleState(Tool->IsInputApplied(MakeIsAppliedRequest({ MakeActionEntry(HeldAction.Get()) })), true));
						*PausedUntil = 0.0;
						*ResumeRealTime = World->GetRealTimeSeconds();
						World->bDebugPauseExecution = false;
						return false;
					}
					if (!Result->bIsComplete)
					{
						return false;
					}
					TestNotNull(TEXT("The hold completed without error"), GetCompletedValue(Result.Get()));
					TestTrue(TEXT("It held for its whole duration of play after the pause"),
						World->GetRealTimeSeconds() - *ResumeRealTime >= 0.5);
					return true;
				};
			});
		});

		It(TEXT("does not count another key's trigger of an action whose mapping to the held key is ignored until release"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TStrongObjectPtr<UInputAction> SharedAction(NewObject<UInputAction>(GetTransientPackage()));
			TStrongObjectPtr<UInputMappingContext> OtherKeyContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			OtherKeyContext->MapKey(SharedAction.Get(), EKeys::NumPadSix);
			TStrongObjectPtr<UInputMappingContext> LateContext(NewObject<UInputMappingContext>(GetTransientPackage()));
			LateContext->MapKey(SharedAction.Get(), EKeys::NumPadFour);

			AddLivePIECommands(1, [this, SharedAction, OtherKeyContext, LateContext](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!Subsystem || !Toolset)
				{
					TestNotNull(TEXT("Enhanced Input subsystem"), Subsystem);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Subsystem->AddMappingContext(OtherKeyContext.Get(), 0, Options);
				BindCountingHandler(Worlds[0], SharedAction.Get());

				/**
				 * The held key gets a mapping to the action while it is down, which Enhanced Input ignores until the key is
				 * released. Another key then triggers the action: that is not the held key's.
				 */
				TStrongObjectPtr<UInputToolsetApplyInputResult> HeldKey(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadFour) }, 4.0f)));
				TSharedRef<TStrongObjectPtr<UInputToolsetApplyInputResult>> OtherKey =
					MakeShared<TStrongObjectPtr<UInputToolsetApplyInputResult>>();
				TSharedRef<int32> Polls = MakeShared<int32>(0);

				return [this, HeldKey, OtherKey, Polls, OtherKeyContext, LateContext,
					WeakSubsystem = TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem>(Subsystem),
					WeakToolset = TWeakObjectPtr<UInputToolset>(Toolset)]() -> bool
				{
					UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = WeakSubsystem.Get();
					UInputToolset* Tool = WeakToolset.Get();
					if (!EnhancedInputSubsystem || !Tool)
					{
						AddError(TEXT("The player went away during the test."));
						return true;
					}
					if (++*Polls == 5)
					{
						TestFalse(TEXT("The held key is still down when its mapping arrives"), HeldKey->bIsComplete);
						FModifyContextOptions LateOptions;
						LateOptions.bForceImmediately = true;
						LateOptions.bIgnoreAllPressedKeysUntilRelease = true;
						EnhancedInputSubsystem->AddMappingContext(LateContext.Get(), 0, LateOptions);
						*OtherKey = TStrongObjectPtr<UInputToolsetApplyInputResult>(
							Tool->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::NumPadSix) }, 0.5f)));
					}
					if (!HeldKey->bIsComplete || !OtherKey->IsValid() || !(*OtherKey)->bIsComplete)
					{
						return false;
					}
					EnhancedInputSubsystem->RemoveMappingContext(OtherKeyContext.Get());
					EnhancedInputSubsystem->RemoveMappingContext(LateContext.Get());

					const FInputToolsetApplyResult* Held = GetCompletedValue(HeldKey.Get());
					const FInputToolsetApplyResult* Other = GetCompletedValue(OtherKey->Get());
					if (Held && Other && TestEqual(TEXT("One result for the held key"), Held->Entries.Num(), 1)
						&& TestEqual(TEXT("One result for the other key"), Other->Entries.Num(), 1))
					{
						TestTrue(TEXT("The other key triggered the action"), Other->Entries[0].HandledTicks >= 1);
						TestEqual(TEXT("None of it counts for the held key, whose mapping is ignored"), Held->Entries[0].HandledTicks, 0);
					}
					return true;
				};
			});
		});

		It(TEXT("counts a touch only for a touch binding of what the touch did"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			AddLivePIECommands(1, [this](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				ULocalPlayer* LocalPlayer = Worlds[0]->GetFirstLocalPlayerFromController();
				APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(nullptr) : nullptr;
				UInputToolset* Toolset = GetToolset(Worlds[0]);
				if (!PC || !Toolset)
				{
					TestNotNull(TEXT("Player controller"), PC);
					TestNotNull(TEXT("InputToolset subsystem"), Toolset);
					return nullptr;
				}

				// A press binding without a delegate, which the engine still reports, and a release binding with one.
				TSharedRef<int32> ReleaseCalls = MakeShared<int32>(0);
				UInputComponent* InputComponent = NewObject<UInputComponent>(PC);
				InputComponent->TouchBindings.Emplace(IE_Pressed);
				FInputTouchBinding& ReleaseBinding = InputComponent->TouchBindings.Emplace_GetRef(IE_Released);
				ReleaseBinding.TouchDelegate.GetDelegateForManualSet().BindLambda([ReleaseCalls](ETouchIndex::Type, FVector) { ++*ReleaseCalls; });
				PC->PushInputComponent(InputComponent);

				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					Toolset->ApplyInput(MakeApplyRequest({ MakeKeyEntry(EKeys::TouchKeys[ETouchIndex::Touch1]) }, 0.0f)));
				return [this, Result, ReleaseCalls]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get());
					if (Value && TestEqual(TEXT("One result per entry"), Value->Entries.Num(), 1))
					{
						TestEqual(TEXT("The release handler ran once"), *ReleaseCalls, 1);
						TestEqual(TEXT("Only the release counts"), Value->Entries[0].HandledTicks, 1);
					}
					return true;
				};
			});
		});

		It(TEXT("sends input to the player of the World it is given, and to the listen server's host by default"), [this]()
		{
			if (!CanRunLivePIE())
			{
				return;
			}

			TSharedRef<FScopedListenServerPlaySettings> PlaySettings =
				MakeShared<FScopedListenServerPlaySettings>();
			TStrongObjectPtr<UInputAction> TestAction(NewObject<UInputAction>(GetTransientPackage()));

			AddLivePIECommands(2, [this, PlaySettings, TestAction](const TArray<UWorld*>& Worlds) -> TFunction<bool()>
			{
				using namespace UE::InputToolset::Test;

				UWorld* HostWorld = nullptr;
				UWorld* ClientWorld = nullptr;
				for (UWorld* World : Worlds)
				{
					if (World->GetNetMode() == NM_ListenServer)
					{
						HostWorld = World;
					}
					else if (World->GetNetMode() == NM_Client)
					{
						ClientWorld = World;
					}
				}
				if (!TestNotNull(TEXT("Listen server host world"), HostWorld) || !TestNotNull(TEXT("Client world"), ClientWorld))
				{
					return nullptr;
				}

				// The object a tool call is dispatched on when the caller names no world.
				UInputToolset* AnyToolset = GetToolset(Worlds[0]);
				UInputToolset* DispatchTarget = AnyToolset ? Cast<UInputToolset>(AnyToolset->ResolveToolDispatchTarget()) : nullptr;
				if (!TestNotNull(TEXT("Dispatch target"), DispatchTarget))
				{
					return nullptr;
				}
				TestTrue(TEXT("Without a World, calls go to the host"), DispatchTarget == GetToolset(HostWorld));

				const TSharedRef<int32> ClientCalls = BindCountingHandler(ClientWorld, TestAction.Get());
				const TSharedRef<int32> HostCalls = BindCountingHandler(HostWorld, TestAction.Get());
				TStrongObjectPtr<UInputToolsetApplyInputResult> Result(
					DispatchTarget->ApplyInput(MakeApplyRequest({ MakeActionEntry(TestAction.Get()) }, 0.2f, ClientWorld)));
				const FInputToolsetIsInputAppliedResult ClientHeld = DispatchTarget->IsInputApplied(MakeIsAppliedRequest({ MakeActionEntry(TestAction.Get()) }, ClientWorld));
				const FInputToolsetIsInputAppliedResult HostHeld = DispatchTarget->IsInputApplied(MakeIsAppliedRequest({ MakeActionEntry(TestAction.Get()) }));
				TestTrue(TEXT("The client's player holds the action"), HasSingleState(ClientHeld, true));
				TestTrue(TEXT("The host's player does not"), HasSingleState(HostHeld, false));
				TestTrue(TEXT("Reports the client world it queried"), ClientHeld.World == ClientWorld);

				const FWorldContext* ClientContext = GEngine->GetWorldContextFromWorld(ClientWorld);
				const int32 ClientPIEInstance = ClientContext ? ClientContext->PIEInstance : INDEX_NONE;
				return [this, Result, ClientCalls, HostCalls, WeakClientWorld = TWeakObjectPtr<UWorld>(ClientWorld), ClientPIEInstance]() -> bool
				{
					if (!Result->bIsComplete)
					{
						return false;
					}
					if (const FInputToolsetApplyResult* Value = GetCompletedValue(Result.Get()))
					{
						TestTrue(TEXT("Reports the client world"), Value->World == WeakClientWorld.Get());
						TestEqual(TEXT("Reports the client's PIE instance"), Value->PIEInstance, ClientPIEInstance);
						TestTrue(TEXT("The client's handler ran and counts"), *ClientCalls >= 1 && Value->Entries.Num() == 1 && Value->Entries[0].HandledTicks >= 1);
						TestEqual(TEXT("The host's handler did not run"), *HostCalls, 0);
					}
					return true;
				};
			});
		});
	});
#endif // WITH_EDITOR
}

#endif // WITH_DEV_AUTOMATION_TESTS
