// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "SAnimGenOfflineAddCharacterDialog.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineMenuActions.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "ControlRigRuntimeAsset.h"
#include "ControlRigAssetReference.h"
#include "Tests/AnimGenOfflineCharacterPlaybackFixtures.h"
#include "Tests/AnimGenOfflineTestFixtures.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "ISequencer.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "SkinnedAssetCompiler.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Text/STextBlock.h"
#include "Layout/Children.h"
#include "Units/Execution/RigUnit_InverseExecution.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::AnimGenOffline
{
	static TSharedPtr<SWidget> FindCharacterNotificationWidget(const TSharedRef<SWidget>& Widget, FName Tag)
	{
		if (Widget->GetTag() == Tag)
		{
			return Widget;
		}
		FChildren* Children = Widget->GetChildren();
		if (!Children)
		{
			return nullptr;
		}
		for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
		{
			const TSharedPtr<SWidget> Child = FindCharacterNotificationWidget(Children->GetChildAt(ChildIndex), Tag);
			if (Child)
			{
				return Child;
			}
		}
		return nullptr;
	}

	// 1. Select an unloaded Blueprint favorite and accept it through Add and a double click.
	// 2. Verify immediate deferred requests preserve settings, perform no synchronous asset loads, and meet the timing limit.
	// 3. Remove the load observer and cancel dialog initialization, checking that timers are unregistered.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineImmediateFavoriteRequestTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.ImmediateRequest",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineImmediateFavoriteRequestTest::RunTest(const FString& Parameters)
	{
		if (!FSlateApplication::IsInitialized())
		{
			AddError(TEXT("Immediate favorite requests require Slate."));
			return false;
		}
		int32 NumRequests = 0;
		FAnimGenOfflineAddCharacterOptions ReceivedOptions;
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.AsyncInitialize(true)
			.OnAddCharacter(SAnimGenOfflineAddCharacterDialog::FOnAddCharacter::CreateLambda(
				[&NumRequests, &ReceivedOptions](const FAnimGenOfflineAddCharacterOptions& Options)
				{
					++NumRequests;
					ReceivedOptions = Options;
					return false;
				}));
		Dialog->bAsyncInitialization = false;
		Dialog->bInitializing = false;
		Dialog->LoadFavoriteStore();
		Dialog->BuildFavoriteItems();
		Dialog->bAsyncInitialization = true;
		const TSharedRef<FAnimGenOfflineCharacterFavoriteItem> Favorite = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
		Favorite->Favorite.FavoriteId = "ImmediateBlueprintFavorite";
		Favorite->Favorite.Settings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		Favorite->Favorite.Settings.ActorClassPath = FSoftClassPath(TEXT("/AnimGenOffline/Tests/UnloadedCharacter.UnloadedCharacter_C"));
		Favorite->Favorite.Settings.MainMesh.ComponentPath.Add("MainBody");
		Favorite->Favorite.Settings.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		Favorite->Favorite.Settings.ControlRigAssetPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/UncheckedRig.UncheckedRig"));
		Favorite->Favorite.Settings.bSetupLayeredControlRig = true;
		Dialog->FavoriteItems.Add(Favorite);
		Dialog->FilteredFavoriteItems.Add(Favorite);
		int32 NumLoadedAssets = 0;
		const FDelegateHandle LoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddLambda([&NumLoadedAssets](UObject* Asset)
		{
			++NumLoadedAssets;
		});
		Dialog->SelectFavorite(Favorite, ESelectInfo::OnMouseClick);
		TestNull(TEXT("The Blueprint favorite remains unloaded"), Favorite->Favorite.Settings.ActorClassPath.ResolveClass());
		TestFalse(TEXT("Selecting the favorite does not prepare its actor"), Dialog->Options.PreparedCharacter.IsValid());
		TestTrue(TEXT("An unloaded Blueprint favorite immediately enables Add"), Dialog->IsOkEnabled());
		const double RequestStart = FPlatformTime::Seconds();
		Dialog->OnOkClicked();
		const double RequestMilliseconds = (FPlatformTime::Seconds() - RequestStart) * 1000.0;
		TestEqual(TEXT("Add immediately submits one request"), NumRequests, 1);
		TestTrue(TEXT("Add requests asynchronous character creation"), ReceivedOptions.bDeferCharacterCreation);
		TestTrue(TEXT("Add preserves the selected unloaded class"), ReceivedOptions.ActorClassPath == Favorite->Favorite.Settings.ActorClassPath);
		Dialog->OnFavoriteDoubleClicked(Favorite);
		TestEqual(TEXT("Double clicking immediately submits the selected favorite"), NumRequests, 2);
		TestEqual(TEXT("Selecting and accepting the favorite do not load assets synchronously"), NumLoadedAssets, 0);
		TestTrue(TEXT("Accepting an unloaded favorite takes less than 100 ms"), RequestMilliseconds < 100.0);
		AddInfo(FString::Printf(TEXT("Unloaded favorite request accepted in %.3f ms."), RequestMilliseconds));
		FCoreUObjectDelegates::OnAssetLoaded.Remove(LoadedHandle);
		Dialog->CancelInitialization();
		Dialog->OnAddCharacter.Unbind();
		TestFalse(TEXT("Cancellation unregisters initialization"), Dialog->InitializationTimer.IsValid());
		TestFalse(TEXT("Cancellation unregisters validation"), Dialog->ValidationTimer.IsValid());
		return true;
	}

	// 1. Request deferred creation from an unprepared Blueprint with a chosen runtime rig that fails advisory validation.
	// 2. Verify prompt request acceptance, later creation of one character, preserved settings, and reuse of the chosen rig.
	// 3. Cancel a second request twice and verify that no additional character appears before closing the sequence.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineDeferredCharacterSourceTest,
		"Animation.AnimGenOffline.Core.Sequencer.DeferredCharacterSource",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineDeferredCharacterSourceTest::RunTest(const FString& Parameters)
	{
		AddExpectedMessagePlain(TEXT("URigVMEditorAsset::PostRename called without pre-rename paths set. Function identifiers will not be updated. This is expected only if the rename was not initiated through URigVMRuntimeAsset."), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		struct FState
		{
			TSharedPtr<Tests::FAnimGenOfflineTestLevelSequence> Sequence;
			TStrongObjectPtr<UBlueprint> Blueprint;
			TStrongObjectPtr<USkeletalMesh> Mesh;
			TStrongObjectPtr<UControlRigRuntimeAsset> Rig;
			FAnimGenOfflineAddCharacterOptions Options;
			double StartTime = FPlatformTime::Seconds();
			int32 Phase = 0;
			TSharedPtr<SNotificationItem> Notification;

			~FState()
			{
				FAnimGenOfflineMenuActions::CancelPendingCharacterRigSetups();
			}
		};
		const TSharedRef<FState> State = MakeShared<FState>();
		State->Sequence = MakeShared<Tests::FAnimGenOfflineTestLevelSequence>(TEXT("LS_DeferredCharacterSource"));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			const TSharedPtr<Tests::FAnimGenOfflineTestLevelSequence> Sequence = State->Sequence;
			const TSharedPtr<ISequencer> Sequencer = Sequence ? Sequence->GetSequencer() : nullptr;
			if (!Sequence || !Sequence->IsOpen() || !Sequencer)
			{
				AddError(TEXT("Deferred character creation requires an open test sequence."));
				return true;
			}
			if (State->Phase == 0)
			{
				State->Mesh.Reset(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::MannyMesh));
				State->Blueprint.Reset(FKismetEditorUtilities::CreateBlueprint(AAnimGenOfflineCharacterTestActor::StaticClass(),
					GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), "DeferredCharacterBlueprint"), BPTYPE_Normal));
				UBlueprint* Blueprint = State->Blueprint.Get();
				USkeletalMesh* Mesh = State->Mesh.Get();
				if (!Blueprint || !Mesh)
				{
					AddError(TEXT("Deferred Blueprint creation requires loaded fixtures."));
					return true;
				}
				FSkinnedAssetCompilingManager::Get().FinishCompilation({Mesh});
				FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
				UClass* ActorClass = Blueprint->GeneratedClass.Get();
				AAnimGenOfflineCharacterTestActor* Defaults = ActorClass ? Cast<AAnimGenOfflineCharacterTestActor>(ActorClass->GetDefaultObject()) : nullptr;
				USkeletalMeshComponent* MainBody = Defaults ? Defaults->MainBody.Get() : nullptr;
				if (!ActorClass || !MainBody || Blueprint->Status == BS_Error)
				{
					AddError(TEXT("Deferred Blueprint creation requires compiled actor defaults."));
					return true;
				}
				MainBody->SetSkeletalMeshAsset(Mesh);
				const TStrongObjectPtr<UControlRigRuntimeAsset> SourceRigGuard(Tests::CreateRuntimeRigFixture(*Mesh, GetTransientPackage()));
				const FControlRigAssetStrongReference SourceReference(SourceRigGuard.Get());
				UControlRigRuntimeAsset* SourceRig = SourceReference.GetControlRigAsset();
				if (!SourceRig)
				{
					AddError(TEXT("Deferred rig setup requires a runtime rig fixture."));
					return true;
				}
				State->Rig.Reset(DuplicateObject<UControlRigRuntimeAsset>(SourceRig, GetTransientPackage(),
					MakeUniqueObjectName(GetTransientPackage(), SourceRig->GetClass(), "UncheckedCharacterRig")));
				UControlRigRuntimeAsset* Rig = State->Rig.Get();
				if (!Rig)
				{
					AddError(TEXT("Deferred rig setup requires an isolated rig fixture."));
					return true;
				}
				Rig->GetSupportedEventNames().Remove(FRigUnit_InverseExecution::EventName);
				FAnimGenOfflineControlRigCompatibilityValidator Validator(*Rig, *Mesh);
				for (int32 TickIndex = 0; TickIndex < 256 && !Validator.IsComplete(); ++TickIndex)
				{
					Validator.Tick(1024);
				}
				TestTrue(TEXT("The fixture has a completed advisory validation result"), Validator.IsComplete());
				TestFalse(TEXT("The chosen rig fails advisory backwards solve validation"), Validator.IsSuccessful());
				State->Options.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
				State->Options.ActorClassPath = FSoftClassPath(ActorClass);
				State->Options.MainMesh.ComponentPath.Add("MainBody");
				State->Options.bCreateSpline = false;
				State->Options.bAddTransformTrack = false;
				State->Options.bSetupLayeredControlRig = true;
				State->Options.RigSelection = EAnimGenOfflineRigSelection::Auto;
				State->Options.ResolvedControlRigAssetPath = FSoftObjectPath(Rig);
				State->Options.bDeferControlRigSetup = true;
				State->Options.bDeferCharacterCreation = true;
				FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
				const double RequestStart = FPlatformTime::Seconds();
				TestTrue(TEXT("Add accepts an unprepared Blueprint"), FAnimGenOfflineMenuActions::AddCharacter(State->Options, Creation));
				TestTrue(TEXT("Accepting the request takes less than 100 ms"), FPlatformTime::Seconds() - RequestStart < 0.1);
				TestFalse(TEXT("Accepting the request does not synchronously create an actor"), Creation.IsValid());
				TestEqual(TEXT("One creation task owns the accepted request"), FAnimGenOfflineMenuActions::GetNumPendingCharacterTasks(), 1);
				TestEqual(TEXT("The sequence has no character before deferred creation"), FAnimGenOfflineEditorHelpers::CalcNumGeneratorSections(*Sequencer), 0);
				TArray<TSharedPtr<SNotificationItem>> Notifications;
				FAnimGenOfflineMenuActions::GetPendingCharacterNotifications(Notifications);
				TestEqual(TEXT("Accepting a character immediately shows one toast"), Notifications.Num(), 1);
				State->Notification = Notifications.IsEmpty() ? nullptr : Notifications[0];
				if (!State->Notification)
				{
					AddError(TEXT("Character creation did not create a notification."));
					return true;
				}
				TestEqual(TEXT("The creation toast begins pending"), State->Notification->GetCompletionState(), SNotificationItem::CS_Pending);
				const TSharedPtr<SWidget> ProgressArea = FindCharacterNotificationWidget(State->Notification.ToSharedRef(), "AnimGenOffline.CharacterProgress");
				const TSharedPtr<SWidget> Activity = FindCharacterNotificationWidget(State->Notification.ToSharedRef(), "AnimGenOffline.CharacterActivity");
				const TSharedPtr<SWidget> Status = FindCharacterNotificationWidget(State->Notification.ToSharedRef(), "AnimGenOffline.CharacterStatus");
				if (!ProgressArea || !Activity || !Status || Status->GetType() != FName("STextBlock"))
				{
					AddError(TEXT("The character toast is missing its status widgets."));
					return true;
				}
				TestTrue(TEXT("Unknown loading progress has no visible bar"), ProgressArea->GetVisibility() == EVisibility::Collapsed);
				TestTrue(TEXT("The activity indicator shows work is pending"), Activity->GetVisibility().IsVisible());
				const TSharedRef<STextBlock> StatusText = StaticCastSharedRef<STextBlock>(Status.ToSharedRef());
				TestTrue(TEXT("The toast names the requested Blueprint"), StatusText->GetText().ToString().Contains(State->Options.ActorClassPath.GetAssetName()));
				State->StartTime = FPlatformTime::Seconds();
				State->Phase = 1;
				return false;
			}
			if (State->Phase == 1)
			{
				if (FAnimGenOfflineMenuActions::GetNumPendingCharacterTasks() > 0 && FPlatformTime::Seconds() - State->StartTime < 30.0)
				{
					TArray<TSharedPtr<SNotificationItem>> Notifications;
					FAnimGenOfflineMenuActions::GetPendingCharacterNotifications(Notifications);
					TestEqual(TEXT("Creation and rig setup share a single toast"), Notifications.Num(), 1);
					if (!Notifications.IsEmpty())
					{
						TestTrue(TEXT("The toast survives the handoff to rig setup"), Notifications[0] == State->Notification);
					}
					if (State->Notification)
					{
						TestEqual(TEXT("The toast stays pending until all character work finishes"), State->Notification->GetCompletionState(), SNotificationItem::CS_Pending);
					}
					return false;
				}
				TestEqual(TEXT("Deferred Blueprint creation adds exactly one character"), FAnimGenOfflineEditorHelpers::CalcNumGeneratorSections(*Sequencer), 1);
				TestEqual(TEXT("Completed creation releases its task"), FAnimGenOfflineMenuActions::GetNumPendingCharacterTasks(), 0);
				if (State->Notification)
				{
					TestEqual(TEXT("The character toast finishes successfully"), State->Notification->GetCompletionState(), SNotificationItem::CS_Success);
					const TSharedPtr<SWidget> ProgressArea = FindCharacterNotificationWidget(State->Notification.ToSharedRef(), "AnimGenOffline.CharacterProgress");
					const TSharedPtr<SWidget> Activity = FindCharacterNotificationWidget(State->Notification.ToSharedRef(), "AnimGenOffline.CharacterActivity");
					if (ProgressArea && Activity)
					{
						TestTrue(TEXT("Completion does not introduce a full progress bar"), ProgressArea->GetVisibility() == EVisibility::Collapsed);
						TestTrue(TEXT("Completion stops the activity indicator"), Activity->GetVisibility() == EVisibility::Collapsed);
					}
					else
					{
						AddError(TEXT("The completed notification lost its progress widgets."));
					}
				}
				TArray<UAnimGenOfflineGeneratorSection*> Sections;
				FAnimGenOfflineEditorHelpers::CollectAllGeneratorSections(*Sequencer, Sections);
				UAnimGenOfflineGeneratorSection* Section = Sections.IsEmpty() ? nullptr : Sections[0];
				if (!Section)
				{
					AddError(TEXT("The deferred character has no generator section."));
					return true;
				}
				const FAnimGenOfflineCharacterSettings* CharacterSettings = Section->CharacterSettings.GetPtr<FAnimGenOfflineCharacterSettings>();
				if (!CharacterSettings)
				{
					AddError(TEXT("The deferred character has no captured settings."));
					return true;
				}
				TestTrue(TEXT("Deferred creation preserves the selected class"), CharacterSettings->ActorClassPath == State->Options.ActorClassPath);
				FString RigError;
				TestTrue(TEXT("Deferred setup reuses the chosen rig without repeating advisory validation"),
					Tests::FAnimGenOfflineCharacterChecks::CheckControlRig(*Sequencer, Section->GetBindingGuid(), true,
						State->Options.ResolvedControlRigAssetPath.GetValue(), RigError));
				if (!RigError.IsEmpty())
				{
					AddInfo(RigError);
				}
				FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
				TestTrue(TEXT("Another unprepared Blueprint request is accepted"), FAnimGenOfflineMenuActions::AddCharacter(State->Options, Creation));
				TArray<TSharedPtr<SNotificationItem>> Notifications;
				FAnimGenOfflineMenuActions::GetPendingCharacterNotifications(Notifications);
				State->Notification = Notifications.IsEmpty() ? nullptr : Notifications[0];
				FAnimGenOfflineMenuActions::CancelPendingCharacterRigSetups();
				FAnimGenOfflineMenuActions::CancelPendingCharacterRigSetups();
				TestEqual(TEXT("Repeated cancellation releases pending creation"), FAnimGenOfflineMenuActions::GetNumPendingCharacterTasks(), 0);
				if (State->Notification)
				{
					TestEqual(TEXT("Canceling creation ends its toast"), State->Notification->GetCompletionState(), SNotificationItem::CS_None);
				}
				State->Phase = 2;
				return false;
			}
			TestEqual(TEXT("Canceled requests cannot create another character"), FAnimGenOfflineEditorHelpers::CalcNumGeneratorSections(*Sequencer), 1);
			State->Sequence.Reset();
			return true;
		}));
		return true;
	}
}

#endif
