// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "SAnimGenOfflineAddCharacterDialog.h"

#include "AnimGenOfflineCharacterFavoriteUsageStore.h"
#include "AnimGenOfflineCharacterSource.h"
#include "AnimGenOfflineEditorSettings.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "AssetRegistry/AssetData.h"
#include "Engine/SkeletalMesh.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "ReferenceSkeleton.h"
#include "Tests/AnimGenOfflineCharacterPlaybackFixtures.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/UObjectGlobals.h"

namespace UE::AnimGenOffline
{
	// 1. Open a remembered transient Blueprint asynchronously, then combine source, generator, and rig edits in both orders.
	// 2. Verify default mesh discovery, latest source priority, ready validation, bounded switching, and released world contexts.
	// 3. Cancel preparation, confirm the old world is collectable, destroy the dialog, and restore editor user state.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAsyncBlueprintDialogTest,
		"Animation.AnimGenOffline.Core.Character.Source.AsyncBlueprintDialogInitialization",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineAsyncBlueprintDialogTest::RunTest(const FString& Parameters)
	{
		AddExpectedMessagePlain(TEXT("Skeletal Mesh asset 'CharacterMesh' has no render data"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);

		if (!FSlateApplication::IsInitialized())
		{
			AddError(TEXT("Transient Blueprint initialization requires Slate."));
			return false;
		}
		const TStrongObjectPtr<UBlueprint> BlueprintGuard(FKismetEditorUtilities::CreateBlueprint(
			AAnimGenOfflineCharacterTestActor::StaticClass(), GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), "AsyncCharacterFixture"), BPTYPE_Normal));
		UBlueprint* Blueprint = BlueprintGuard.Get();
		if (!Blueprint)
		{
			AddError(TEXT("Asynchronous Blueprint initialization requires a transient Blueprint fixture."));
			return false;
		}
		Blueprint->ClearFlags(RF_Public | RF_Standalone);
		Blueprint->SetFlags(RF_Transient);
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
		UClass* ActorClass = Blueprint->GeneratedClass.Get();
		AAnimGenOfflineCharacterTestActor* Defaults = ActorClass ? Cast<AAnimGenOfflineCharacterTestActor>(ActorClass->GetDefaultObject()) : nullptr;
		USkeletalMeshComponent* DefaultMainBody = Defaults ? Defaults->MainBody.Get() : nullptr;
		if (!ActorClass || !Defaults || !DefaultMainBody || Blueprint->Status == BS_Error)
		{
			AddError(TEXT("Asynchronous Blueprint initialization requires a valid compiled fixture with MainBody."));
			return false;
		}
		const FString FixturePackageName = TEXT("/AnimGenOffline/Tests/AsyncBlueprintFixture_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const TStrongObjectPtr<UPackage> FixturePackageGuard(CreatePackage(*FixturePackageName));
		UPackage* FixturePackage = FixturePackageGuard.Get();
		if (!FixturePackage)
		{
			AddError(TEXT("Asynchronous Blueprint initialization requires an unsaved fixture package."));
			return false;
		}
		const TStrongObjectPtr<USkeletalMesh> MeshGuard(NewObject<USkeletalMesh>(FixturePackage, "CharacterMesh", RF_Public));
		const TStrongObjectPtr<USkeleton> SkeletonGuard(NewObject<USkeleton>(FixturePackage, "CharacterSkeleton", RF_Public));
		USkeletalMesh* Mesh = MeshGuard.Get();
		USkeleton* Skeleton = SkeletonGuard.Get();
		if (!Mesh || !Skeleton)
		{
			AddError(TEXT("Asynchronous Blueprint initialization requires transient skeletal fixtures."));
			return false;
		}
		Mesh->SetSkeleton(Skeleton);
		{
			FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), Skeleton);
			Modifier.Add(FMeshBoneInfo("RootJoint", TEXT("RootJoint"), INDEX_NONE), FTransform::Identity);
		}
		DefaultMainBody->SetSkeletalMeshAsset(Mesh);
		const FSoftClassPath ActorClassPath(ActorClass);
		const TSharedRef<TArray<TStrongObjectPtr<UObject>>> FixtureObjects = MakeShared<TArray<TStrongObjectPtr<UObject>>>();
		FixtureObjects->Reserve(4);
		FixtureObjects->Emplace(Blueprint);
		FixtureObjects->Emplace(FixturePackage);
		FixtureObjects->Emplace(Mesh);
		FixtureObjects->Emplace(Skeleton);
		UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
		if (!UserState)
		{
			AddError(TEXT("Transient Blueprint initialization requires editor user state."));
			return false;
		}
		TArray<uint8> OriginalUserState;
		FObjectWriter Writer(UserState, OriginalUserState, false, false, false);
		bool bUserStateRestored = false;
		ON_SCOPE_EXIT
		{
			if (!bUserStateRestored)
			{
				FObjectReader Reader(UserState, OriginalUserState);
				UserState->SaveConfig();
			}
		};
		FAnimGenOfflineCharacterSettings Settings;
		Settings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		Settings.ActorClassPath = ActorClassPath;
		Settings.MainMesh.ComponentPath.Add("MainBody");
		const FSoftObjectPath DeletedDefaultMeshPath(TEXT("/AnimGenOffline/Tests/DeletedPreviousDefaultMesh.DeletedPreviousDefaultMesh"));
		const FSoftObjectPath CurrentDefaultMeshPath(Mesh);
		Settings.SkeletalMeshPath = DeletedDefaultMeshPath;
		Settings.RigSelection = EAnimGenOfflineRigSelection::FK;
		Settings.bSetupLayeredControlRig = false;
		UserState->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::Blueprint);
		UserState->SetLastCharacterSettings(Settings, NAME_None);
		const FString UsageFilename = FPaths::ProjectSavedDir() / TEXT("Automation") /
			(TEXT("AsyncBlueprintUsage_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".json"));
		const TSharedRef<FAnimGenOfflineCharacterFavoriteUsageStore> Usage = MakeShared<FAnimGenOfflineCharacterFavoriteUsageStore>(UsageFilename);
		int32 NumSynchronousAssetLoads = 0;
		const FDelegateHandle LoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddLambda([&NumSynchronousAssetLoads](UObject* Asset)
			{
				++NumSynchronousAssetLoads;
			});
		const double ShellStart = FPlatformTime::Seconds();
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.AsyncInitialize(true)
			.FavoriteUsageStore(Usage);
		FSlateApplication::Get().AddWindow(Dialog);
		const double ShellSeconds = FPlatformTime::Seconds() - ShellStart;
		FCoreUObjectDelegates::OnAssetLoaded.Remove(LoadedHandle);
		FObjectReader Reader(UserState, OriginalUserState);
		UserState->SaveConfig();
		bUserStateRestored = true;
		TestEqual(TEXT("Transient Blueprint shell construction does not load assets"), NumSynchronousAssetLoads, 0);
		TestFalse(TEXT("Shell construction does not prepare the character"), Dialog->Options.PreparedCharacter.IsValid());
		TestTrue(TEXT("Saved Blueprint options enable Add while initialization is pending"), Dialog->IsOkEnabled());
		TestTrue(TEXT("Transient Blueprint shell constructs in less than two seconds"), ShellSeconds < 2.0);
		TestTrue(TEXT("The Blueprint dialog has a real native window"), Dialog->GetNativeWindow().IsValid());
		AddInfo(FString::Printf(TEXT("Transient Blueprint shell constructed in %.3f ms."), ShellSeconds * 1000.0));
		if (!Dialog->ListView)
		{
			AddError(TEXT("Transient Blueprint initialization requires a generator list."));
			FSlateApplication::Get().RequestDestroyWindow(Dialog);
			return false;
		}
		// Installed generator plugins must not add retargeter validation to the procedural fixture.
		Dialog->Items.Reset();
		{
			TGuardValue<bool> ApplyingGuard(Dialog->bApplyingCharacterSettings, true);
			Dialog->ListView->ClearSelection();
		}
		Dialog->SelectedClass.Reset();
		Dialog->ConfiguredGeneratorClass.Reset();
		Dialog->StartInitialization();
		TestTrue(TEXT("Blueprint initialization registers the normal core ticker"), Dialog->InitializationTimer.IsValid());
		const double InitializationStart = FPlatformTime::Seconds();
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Dialog, ActorClassPath, FixtureObjects, UsageFilename, InitializationStart, DeletedDefaultMeshPath, CurrentDefaultMeshPath]()
			{
				if (Dialog->bInitializing && FPlatformTime::Seconds() - InitializationStart < 90.0)
				{
					return false;
				}
				ON_SCOPE_EXIT
				{
					Dialog->CancelInitialization();
					FSlateApplication::Get().RequestDestroyWindow(Dialog);
					IFileManager::Get().Delete(*UsageFilename, false, true);
				};
				if (Dialog->bInitializing)
				{
					AddError(TEXT("Transient Blueprint initialization timed out after 90 seconds."));
					return true;
				}
				UClass* LoadedActorClass = ActorClassPath.ResolveClass();
				if (!LoadedActorClass)
				{
					AddError(TEXT("The transient Blueprint generated class did not finish loading."));
					return true;
				}
				const TSharedPtr<FAnimGenOfflinePreparedCharacter> Prepared = Dialog->Options.PreparedCharacter;
				if (!Prepared)
				{
					AddError(Dialog->GetCharacterSourceStatusText().ToString());
					return true;
				}
				TestTrue(TEXT("Transient Blueprint preparation is ready"), Prepared->GetState() == EAnimGenOfflinePreparationState::Ready);
				TestTrue(TEXT("The remembered Blueprint source is restored"), Dialog->Options.ActorClassPath == ActorClassPath);
				TestEqual(TEXT("Current Blueprint defaults replace a deleted cached mesh path"), Dialog->Options.SkeletalMeshPath, CurrentDefaultMeshPath);
				TestFalse(TEXT("The deleted cached Blueprint mesh is never a required initialization asset"), Dialog->RequiredInitializationPaths.Contains(DeletedDefaultMeshPath));
				TestNull(TEXT("The deleted cached mesh remains unloaded"), DeletedDefaultMeshPath.ResolveObject());
				TestFalse(TEXT("Transient Blueprint initialization preserves disabled Control Rig setup"), Dialog->Options.bSetupLayeredControlRig);
				TestTrue(TEXT("Transient Blueprint initialization preserves FK selection"), Dialog->Options.RigSelection == EAnimGenOfflineRigSelection::FK);
				TestEqual(TEXT("The transient Blueprint exposes its skeletal mesh"), Dialog->CharacterMeshChoices.Num(), 1);
				int32 NumSupportedTargets = 0;
				TSharedPtr<FAnimGenOfflineCharacterMeshChoice> SupportedTarget;
				for (const TSharedPtr<FAnimGenOfflineCharacterMeshChoice>& Choice : Dialog->CharacterMeshChoices)
				{
					if (!Choice)
					{
						AddError(TEXT("Transient Blueprint initialization requires valid animation target choices."));
						return true;
					}
					if (Choice->bCanGenerate)
					{
						++NumSupportedTargets;
						SupportedTarget = Choice;
					}
				}
				TestEqual(TEXT("The Blueprint has one supported mesh target"), NumSupportedTargets, 1);
				if (!SupportedTarget)
				{
					AddError(TEXT("Transient Blueprint initialization did not find the supported mesh target."));
					return true;
				}
				TestTrue(TEXT("Initialization selects the supported mesh automatically"), Dialog->Options.MainMesh == SupportedTarget->Locator);
				TestTrue(TEXT("The initialized Blueprint has a ready animation source"), Dialog->IsCharacterSourceReady());
				AActor* PreparedActor = Prepared->GetActor();
				if (!PreparedActor)
				{
					AddError(TEXT("Blueprint initialization requires a prepared source actor."));
					return true;
				}
				TestTrue(TEXT("The Blueprint preview uses the generated class defaults"), PreparedActor->GetClass() == LoadedActorClass);
				if (!Dialog->IsOkEnabled())
				{
					AddInfo(FString::Printf(TEXT("Blueprint Add readiness: options=%d environment=%d source=%d retargetValidated=%d rigResolved=%d initializing=%d closing=%d sourceError=%s validationError=%s retargetError=%s rigStatus=%s"),
						Dialog->Options.IsValid(), Dialog->FavoriteEnvironment.IsValid(), Dialog->IsCharacterSourceReady(),
						Dialog->bRetargetersValidated, Dialog->bCharacterRigResolved, Dialog->bInitializing, Dialog->bClosing,
						*Dialog->GetCharacterSourceStatusText().ToString(), *Dialog->GetCharacterValidationError().ToString(), *Dialog->RetargeterValidationError.ToString(), *Dialog->CharacterRigStatus.ToString()));
				}
				TestTrue(TEXT("Add becomes enabled for the initialized Blueprint"), Dialog->IsOkEnabled());
				TestTrue(TEXT("A validated Blueprint shows the success checkmark"), Dialog->GetValidationSuccessVisibility() == EVisibility::Visible);
				for (int32 RequestOrder = 0; RequestOrder < 2; ++RequestOrder)
				{
					const SAnimGenOfflineAddCharacterDialog::EInitializationStage FirstStage = RequestOrder == 0 ?
						SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadRigs : SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadMeshRecommendation;
					const SAnimGenOfflineAddCharacterDialog::EInitializationStage SecondStage = RequestOrder == 0 ?
						SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadMeshRecommendation : SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadRigs;
					Dialog->QueueCharacterInitialization(FirstStage);
					Dialog->QueueCharacterInitialization(SecondStage);
					TestTrue(TEXT("Combined rig and generator changes preserve animation target recommendation in either order"),
						Dialog->QueuedInitializationStage == SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadMeshRecommendation);
					Dialog->ApplyQueuedInitialization();
					TestTrue(TEXT("Combined edits resume at animation target recommendation"),
						Dialog->InitializationStage == SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadMeshRecommendation);
					TestTrue(TEXT("Rig and generator changes preserve the prepared Blueprint"), Dialog->Options.PreparedCharacter == Prepared);
					for (int32 TickIndex = 0; TickIndex < 32 && Dialog->bInitializing; ++TickIndex)
					{
						Dialog->TickInitialization(0.0f);
					}
					TestFalse(TEXT("Combined rig and generator edits finish initialization"), Dialog->bInitializing);
					TestTrue(TEXT("Combined edits keep the Blueprint ready to add"), Dialog->IsOkEnabled());
				}
				const TWeakObjectPtr<UWorld> PreviousWorld(PreparedActor->GetWorld());
				UWorld* StagedWorld = PreviousWorld.Get();
				if (!StagedWorld || !GEngine)
				{
					AddError(TEXT("Source switching requires an engine and staged world."));
					return true;
				}
				TestTrue(TEXT("Preparation isolates cleanup from the shared transient package"), StagedWorld->GetOutermost() != GetTransientPackage());
				TestTrue(TEXT("The staged world has an engine context"), GEngine->GetWorldContextFromWorld(StagedWorld) != nullptr);
				const FAssetData MeshAsset(Dialog->Options.SkeletalMeshPath.ResolveObject());
				const double SwitchStart = FPlatformTime::Seconds();
				Dialog->QueueCharacterInitialization(SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadMeshRecommendation);
				Dialog->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::SkeletalMesh);
				Dialog->SelectCharacterAsset(MeshAsset);
				Dialog->Options.bSetupLayeredControlRig = false;
				Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::FK;
				Dialog->RefreshCharacterRigSelection();
				Dialog->QueueCharacterInitialization(SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadMeshRecommendation);
				TestTrue(TEXT("A source replacement takes priority over recommendation and rig edits in either order"),
					Dialog->QueuedInitializationStage == SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadCharacter);
				TestTrue(TEXT("Changing the source immediately hides the success checkmark"), Dialog->GetValidationSuccessVisibility() == EVisibility::Collapsed);
				for (int32 TickIndex = 0; TickIndex < 32 && Dialog->bInitializing; ++TickIndex)
				{
					Dialog->TickInitialization(0.0f);
				}
				const double SwitchSeconds = FPlatformTime::Seconds() - SwitchStart;
				TestFalse(TEXT("Switching to a loaded skeletal fixture completes validation"), Dialog->bInitializing);
				TestTrue(TEXT("The latest validated mesh shows the success checkmark"), Dialog->GetValidationSuccessVisibility() == EVisibility::Visible);
				TestTrue(TEXT("Source switching stays below two seconds"), SwitchSeconds < 2.0);
				TestNull(TEXT("Source switching releases the old world context"), GEngine->GetWorldContextFromWorld(StagedWorld));
				TestNull(TEXT("Source switching cancels the old preparation actor"), Prepared->GetActor());
				Dialog->Options.SkeletalMeshPath.Reset();
				TestTrue(TEXT("Invalid settings hide the success checkmark"), Dialog->GetValidationSuccessVisibility() == EVisibility::Collapsed);
				AddInfo(FString::Printf(TEXT("Blueprint to Skeletal Mesh switch completed in %.3f ms."), SwitchSeconds * 1000.0));
				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
				TestFalse(TEXT("The released preparation world is collectable"), PreviousWorld.IsValid());
				TestEqual(TEXT("Initialization load handles release after preparation"), Dialog->InitializationLoadHandles.Num(), 0);
				AddInfo(FString::Printf(TEXT("Transient Blueprint initialization completed in %.3f seconds with target %s."),
					FPlatformTime::Seconds() - InitializationStart, *SupportedTarget->Label.ToString()));
				Dialog->CancelInitialization();
				TestFalse(TEXT("Closing releases the dialog preparation"), Dialog->Options.PreparedCharacter.IsValid());
				TestNull(TEXT("Closing cancels the staged Blueprint actor"), Prepared->GetActor());
				TestTrue(TEXT("Closing removes the initialization timer"), !Dialog->InitializationTimer.IsValid());
				TestFalse(TEXT("A closed Blueprint dialog cannot add characters"), Dialog->IsOkEnabled());
				return true;
			}));
		return true;
	}

}

#endif
