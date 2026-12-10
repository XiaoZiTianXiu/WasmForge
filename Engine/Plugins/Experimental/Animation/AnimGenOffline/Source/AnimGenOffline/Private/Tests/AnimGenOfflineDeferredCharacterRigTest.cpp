// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineCharacterRigSelection.h"
#include "AnimGenOfflineMenuActions.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "Tests/AnimGenOfflineTestFixtures.h"

#include "AssetRegistry/AssetData.h"
#include "Containers/Array.h"
#include "ControlRig.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/EditorEngine.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "Rigs/FKControlRig.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Tracks/MovieSceneSpawnTrack.h"
#include "Templates/SharedPointer.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "HAL/PlatformTime.h"
#include "ISequencer.h"
#include "Misc/AutomationTest.h"
#include "SkinnedAssetCompiler.h"
#include "Widgets/Notifications/SNotificationList.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AnimGenOffline::Tests
{
	// 1. Add a character with deferred explicit rig setup and verify creation returns before the rig track is installed.
	// 2. Wait for installation, then add another character and cancel its pending setup twice.
	// 3. Verify tasks are released, cancellation preserves the character, and no rig appears before closing the sequence.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineDeferredCharacterRigTest,
		"Animation.AnimGenOffline.Core.Sequencer.DeferredCharacterRig",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineDeferredCharacterRigTest::RunTest(const FString& Parameters)
	{
		struct FState
		{
			TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence;
			FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
			bool bCreated = false;
			TSharedPtr<FAnimGenOfflineCharacterRigResolver> Resolver;
			TSharedPtr<SNotificationItem> Notification;
			double SetupStart = 0.0;
			int32 NumCleanupTicks = 0;

			~FState()
			{
				FAnimGenOfflineMenuActions::CancelPendingCharacterRigSetups();
			}
		};
		const TSharedRef<FState> State = MakeShared<FState>();
		State->Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_DeferredCharacterRig"));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			const TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence = State->Sequence;
			if (!Sequence || !Sequence->IsOpen())
			{
				AddError(TEXT("Deferred rig setup requires an open test sequence."));
				return true;
			}
			const FSoftObjectPath MeshPath(TestAssetPaths::MannyMesh);
			USkeletalMesh* Mesh = Cast<USkeletalMesh>(MeshPath.TryLoad());
			const TSharedPtr<ISequencer> Sequencer = Sequence->GetSequencer();
			if (!Mesh || !Sequencer)
			{
				AddError(TEXT("Deferred rig setup requires a loaded mesh and Sequencer."));
				return true;
			}
			FSkinnedAssetCompilingManager::Get().FinishCompilation({Mesh});
			FAnimGenOfflineAddCharacterOptions Options;
			Options.SkeletalMeshPath = MeshPath;
			Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
			Options.ControlRigAssetPath = FSoftObjectPath(TestAssetPaths::MannequinBodyControlRig);
			Options.bSetupLayeredControlRig = true;
			Options.bDeferControlRigSetup = true;
			Options.bCreateSpline = false;
			Options.bAddTransformTrack = false;
			FAnimGenOfflineCharacterSettings Settings;
			Settings.SkeletalMeshPath = Options.SkeletalMeshPath;
			Settings.RigSelection = Options.RigSelection;
			Settings.ControlRigAssetPath = Options.ControlRigAssetPath;
			Settings.bSetupLayeredControlRig = true;
			State->Resolver = MakeShared<FAnimGenOfflineCharacterRigResolver>(Settings, nullptr, true);
			Options.ControlRigResolver = State->Resolver;
			const double AddStart = FPlatformTime::Seconds();
			State->bCreated = FAnimGenOfflineMenuActions::AddCharacter(Options, State->Creation);
			AddInfo(FString::Printf(TEXT("Added character before rig setup in %.3f ms"), (FPlatformTime::Seconds() - AddStart) * 1000.0));
			TestTrue(TEXT("The character is created before rig preparation"), State->bCreated && State->Creation.IsValid());
			TestNull(TEXT("Rig setup has not run during the add action"),
				FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, State->Creation.MainActorBinding));
			TestEqual(TEXT("One rig task owns pending setup"), FAnimGenOfflineMenuActions::GetNumPendingCharacterTasks(), 1);
			TArray<TSharedPtr<SNotificationItem>> Notifications;
			FAnimGenOfflineMenuActions::GetPendingCharacterNotifications(Notifications);
			TestEqual(TEXT("One toast reports the pending rig setup"), Notifications.Num(), 1);
			State->Notification = Notifications.IsEmpty() ? nullptr : Notifications[0];
			if (State->Notification)
			{
				TestEqual(TEXT("The toast stays pending while the rig is prepared"), State->Notification->GetCompletionState(), SNotificationItem::CS_Pending);
			}
			else
			{
				AddError(TEXT("Character rig setup did not create a notification."));
			}
			State->SetupStart = FPlatformTime::Seconds();
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			const TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence = State->Sequence;
			const TSharedPtr<ISequencer> Sequencer = Sequence ? Sequence->GetSequencer() : nullptr;
			if (!State->bCreated || !Sequencer)
			{
				return true;
			}
			if (!FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, State->Creation.MainActorBinding) &&
				FPlatformTime::Seconds() - State->SetupStart < 30.0)
			{
				return false;
			}
			TestNotNull(TEXT("Deferred setup eventually installs the requested rig"),
				FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, State->Creation.MainActorBinding));
			TestEqual(TEXT("Completed rig setup releases its task"), FAnimGenOfflineMenuActions::GetNumPendingCharacterTasks(), 0);
			TestTrue(TEXT("Explicit rig setup finishes the transferred resolver before installing the track"), State->Resolver && State->Resolver->IsSuccessful());
			if (State->Notification)
			{
				TestEqual(TEXT("The same toast completes only after rig installation"), State->Notification->GetCompletionState(), SNotificationItem::CS_Success);
			}
			FAnimGenOfflineAddCharacterOptions Options;
			Options.SkeletalMeshPath = FSoftObjectPath(TestAssetPaths::MannyMesh);
			Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
			Options.ControlRigAssetPath = FSoftObjectPath(TestAssetPaths::MannequinBodyControlRig);
			Options.bSetupLayeredControlRig = true;
			Options.bDeferControlRigSetup = true;
			Options.bCreateSpline = false;
			Options.bAddTransformTrack = false;
			State->bCreated = FAnimGenOfflineMenuActions::AddCharacter(Options, State->Creation);
			TestTrue(TEXT("A second character can be added before its rig is ready"), State->bCreated);
			TArray<TSharedPtr<SNotificationItem>> Notifications;
			FAnimGenOfflineMenuActions::GetPendingCharacterNotifications(Notifications);
			State->Notification = Notifications.IsEmpty() ? nullptr : Notifications[0];
			FAnimGenOfflineMenuActions::CancelPendingCharacterRigSetups();
			FAnimGenOfflineMenuActions::CancelPendingCharacterRigSetups();
			TestEqual(TEXT("Canceled rig setup releases its task"), FAnimGenOfflineMenuActions::GetNumPendingCharacterTasks(), 0);
			if (State->Notification)
			{
				TestEqual(TEXT("Cancellation ends the pending toast without reporting success"), State->Notification->GetCompletionState(), SNotificationItem::CS_None);
			}
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			if (++State->NumCleanupTicks < 3)
			{
				return false;
			}
			const TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence = State->Sequence;
			const TSharedPtr<ISequencer> Sequencer = Sequence ? Sequence->GetSequencer() : nullptr;
			if (State->bCreated && Sequencer)
			{
				TestNull(TEXT("Shutdown cancellation prevents deferred rig installation"),
					FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, State->Creation.MainActorBinding));
				TestTrue(TEXT("Canceling rig setup preserves the added character"), State->Creation.MainActor.IsValid());
			}
			State->Sequence.Reset();
			return true;
		}));
		return true;
	}

	// Refuses one Control Rig package, so the deferred fallback does not depend on any project's reference rules.
	class FAnimGenOfflineRefuseRigReferenceFilter final : public IAssetReferenceFilter
	{
	public:
		explicit FAnimGenOfflineRefuseRigReferenceFilter(FName InRefusedPackageName)
			: RefusedPackageName(InRefusedPackageName)
		{
		}

		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
		{
			if (AssetData.PackageName != RefusedPackageName)
			{
				return true;
			}
			if (OutOptionalFailureReason != nullptr)
			{
				*OutOptionalFailureReason = FText::FromString(TEXT("Refused by the test filter"));
			}
			return false;
		}

	private:
		FName RefusedPackageName;
	};

	// 1. Add a character whose Auto rig is already resolved, then make the editor refuse that Control Rig.
	// 2. Wait for the deferred setup and verify it installs FK bone controls instead of failing on the refused rig.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineDeferredRefusedRigFallbackTest,
		"Animation.AnimGenOffline.Core.Sequencer.DeferredRefusedRigFallsBackToFK",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineDeferredRefusedRigFallbackTest::RunTest(const FString& Parameters)
	{
		struct FState
		{
			TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence;
			FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
			UEditorEngine::FOnMakeAssetReferenceFilter PreviousFilter;
			TStrongObjectPtr<UObject> RigGuard;
			TSharedPtr<SNotificationItem> Notification;
			double SetupStart = 0.0;
			bool bCreated = false;
			bool bFilterInstalled = false;

			~FState()
			{
				FAnimGenOfflineMenuActions::CancelPendingCharacterRigSetups();
				if (bFilterInstalled && GEditor != nullptr)
				{
					GEditor->OnMakeAssetReferenceFilter() = PreviousFilter;
				}
			}
		};
		const TSharedRef<FState> State = MakeShared<FState>();
		State->Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_DeferredRefusedRig"));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			const TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence = State->Sequence;
			UEditorEngine* Editor = GEditor;
			if (!Sequence || !Sequence->IsOpen() || Editor == nullptr)
			{
				AddError(TEXT("The refused rig fallback requires the editor and an open test sequence."));
				return true;
			}
			const FSoftObjectPath MeshPath(TestAssetPaths::MannyMesh);
			const FSoftObjectPath RigPath(TestAssetPaths::MannequinBodyControlRig);
			USkeletalMesh* Mesh = Cast<USkeletalMesh>(MeshPath.TryLoad());
			State->RigGuard.Reset(RigPath.TryLoad());
			if (!Mesh || !State->RigGuard.IsValid())
			{
				AddError(TEXT("The refused rig fallback requires a loaded mesh and Control Rig."));
				return true;
			}
			FSkinnedAssetCompilingManager::Get().FinishCompilation({Mesh});
			FAnimGenOfflineAddCharacterOptions Options;
			Options.SkeletalMeshPath = MeshPath;
			Options.RigSelection = EAnimGenOfflineRigSelection::Auto;
			Options.ResolvedControlRigAssetPath = RigPath;
			Options.bSetupLayeredControlRig = true;
			Options.bDeferControlRigSetup = true;
			Options.bCreateSpline = false;
			Options.bAddTransformTrack = false;
			State->bCreated = FAnimGenOfflineMenuActions::AddCharacter(Options, State->Creation);
			if (!TestTrue(TEXT("The character is created before rig setup"), State->bCreated && State->Creation.IsValid()))
			{
				return true;
			}
			TArray<TSharedPtr<SNotificationItem>> Notifications;
			FAnimGenOfflineMenuActions::GetPendingCharacterNotifications(Notifications);
			State->Notification = Notifications.IsEmpty() ? nullptr : Notifications[0];
			if (!State->Notification)
			{
				AddError(TEXT("Character rig setup did not create a notification."));
			}

			// The filter goes in after creation, so it only meets the rig setup that is still pending.
			State->PreviousFilter = Editor->OnMakeAssetReferenceFilter();
			State->bFilterInstalled = true;
			const FName RefusedPackageName = RigPath.GetLongPackageFName();
			Editor->OnMakeAssetReferenceFilter().BindLambda([RefusedPackageName](const FAssetReferenceFilterContext& Context) -> TSharedPtr<IAssetReferenceFilter>
			{
				return MakeShared<FAnimGenOfflineRefuseRigReferenceFilter>(RefusedPackageName);
			});
			State->SetupStart = FPlatformTime::Seconds();
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			const TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence = State->Sequence;
			const TSharedPtr<ISequencer> Sequencer = Sequence ? Sequence->GetSequencer() : nullptr;
			if (!State->bCreated || !Sequencer)
			{
				if (State->bCreated)
				{
					AddError(TEXT("The test Sequencer closed before the FK fallback could be verified."));
				}
				State->Sequence.Reset();
				return true;
			}
			const UMovieSceneControlRigParameterTrack* Track = FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, State->Creation.MainActorBinding);
			if (Track == nullptr && FAnimGenOfflineMenuActions::GetNumPendingCharacterTasks() > 0 &&
				FPlatformTime::Seconds() - State->SetupStart < 30.0)
			{
				return false;
			}
			TestNotNull(TEXT("Deferred setup installs a rig track despite the refused Control Rig"), Track);
			if (Track != nullptr)
			{
				const UControlRig* Rig = Track->GetControlRig();
				TestTrue(TEXT("Auto falls back to FK bone controls"), Rig != nullptr && Rig->IsA<UFKControlRig>());
			}
			if (State->Notification)
			{
				TestEqual(TEXT("The fallback completes the toast as a success"), State->Notification->GetCompletionState(), SNotificationItem::CS_Success);
			}
			State->Sequence.Reset();
			return true;
		}));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterCreationSkipsDefaultRigTest,
		"Animation.AnimGenOffline.Core.Performance.CharacterCreationSkipsDefaultRig",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

	bool FAnimGenOfflineCharacterCreationSkipsDefaultRigTest::RunTest(const FString& Parameters)
	{
		const TSharedRef<FAnimGenOfflineTestLevelSequence> Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_NoDefaultRig"));
		const TSharedPtr<ISequencer> Sequencer = Sequence->GetSequencer();
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TestAssetPaths::MannyMesh);
		IConsoleVariable* AutoRig = IConsoleManager::Get().FindConsoleVariable(TEXT("ControlRig.Sequencer.AutoGenerateTrack"));
		if (!Sequence->IsOpen() || !Sequencer || !Mesh || !AutoRig)
		{
			AddError(TEXT("Default rig loading coverage requires a mesh, Sequencer, and its automatic rig setting."));
			return false;
		}
		FSkinnedAssetCompilingManager::Get().FinishCompilation({Mesh});
		const TStrongObjectPtr<USkeletalMesh> MeshGuard(Mesh);
		const FSoftObjectPath DefaultRigPath(TestAssetPaths::MannequinBodyControlRig);
		const TSoftObjectPtr<UObject> PreviousRig = Mesh->GetDefaultAnimatingRig();
		const int32 PreviousAutoRig = AutoRig->GetInt();
		const EConsoleVariableFlags PreviousFlags = AutoRig->GetFlags();
		Mesh->SetDefaultAnimatingRig(TSoftObjectPtr<UObject>(DefaultRigPath));
		AutoRig->Set(1, ECVF_SetByConsole);
		int32 NumDefaultRigLoads = 0;
		const FDelegateHandle LoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddLambda([&NumDefaultRigLoads, DefaultRigPath](UObject* Asset)
		{
			if (Asset && FSoftObjectPath(Asset).GetLongPackageName() == DefaultRigPath.GetLongPackageName())
			{
				++NumDefaultRigLoads;
			}
		});
		ON_SCOPE_EXIT
		{
			FCoreUObjectDelegates::OnAssetLoaded.Remove(LoadedHandle);
			Mesh->SetDefaultAnimatingRig(PreviousRig);
			AutoRig->Set(PreviousAutoRig, ECVF_SetByConsole);
			AutoRig->SetFlags(PreviousFlags);
			FAnimGenOfflineMenuActions::CancelPendingCharacterRigSetups();
			Sequence->Close();
		};
		for (const bool bRequestFK : {false, true})
		{
			FAnimGenOfflineAddCharacterOptions Options;
			Options.SkeletalMeshPath = FSoftObjectPath(Mesh);
			Options.RigSelection = EAnimGenOfflineRigSelection::FK;
			Options.bSetupLayeredControlRig = bRequestFK;
			Options.bDeferControlRigSetup = true;
			Options.bCreateSpline = false;
			Options.bAddTransformTrack = false;
			FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
			const double AddStart = FPlatformTime::Seconds();
			if (!FAnimGenOfflineMenuActions::AddCharacter(Options, Creation))
			{
				AddError(TEXT("Character creation failed with automatic default rig creation enabled."));
				return false;
			}
			AddInfo(FString::Printf(TEXT("Character creation with FK requested=%d took %.3f ms."), bRequestFK, (FPlatformTime::Seconds() - AddStart) * 1000.0));
			TestTrue(TEXT("The character is spawned before rig setup"), Creation.MainActor.IsValid());
			TArray<UMovieSceneControlRigParameterTrack*> RigTracks;
			FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(*Sequencer, Creation.MainActorBinding, RigTracks);
			TestTrue(TEXT("No default rig track is created for either no rig or a different selected rig"), RigTracks.IsEmpty());
			TestEqual(TEXT("The default Control Rig package was not loaded by character creation"), NumDefaultRigLoads, 0);
			UMovieScene* MovieScene = Sequence->GetMovieScene();
			if (!MovieScene)
			{
				AddError(TEXT("The created character lost its movie scene."));
				return false;
			}
			TestNotNull(TEXT("The explicit spawn track preserves character lifetime"), MovieScene->FindTrack<UMovieSceneSpawnTrack>(Creation.MainActorBinding));
			TestEqual(TEXT("Only the requested rig queues preparation"), FAnimGenOfflineMenuActions::GetNumPendingCharacterTasks(), bRequestFK ? 1 : 0);
			FAnimGenOfflineMenuActions::CancelPendingCharacterRigSetups();
		}
		return true;
	}

}

#endif
