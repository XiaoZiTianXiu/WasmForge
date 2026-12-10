// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCharacterCandidateFilter.h"
#include "SAnimGenOfflineAddCharacterDialog.h"

#include "AnimGenOfflineCharacterFavoriteUsageStore.h"
#include "AnimGenOfflineCharacterSource.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/Ticker.h"
#include "Animation/SkeletalMeshActor.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "ReferenceSkeleton.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "Rendering/SlateRenderer.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/SWidget.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AnimGenOffline
{
	static bool ContainsPerformanceProgressText(const SWidget& Widget, const FText& ExpectedText)
	{
		static const FName TextBlockType("STextBlock");
		if (Widget.GetType() == TextBlockType && static_cast<const STextBlock&>(Widget).GetText().EqualTo(ExpectedText))
		{
			return true;
		}
		FChildren* Children = const_cast<SWidget&>(Widget).GetChildren();
		if (!Children)
		{
			return false;
		}
		for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
		{
			if (ContainsPerformanceProgressText(Children->GetChildAt(ChildIndex).Get(), ExpectedText))
			{
				return true;
			}
		}
		return false;
	}


	struct FCharacterDialogPhaseObservation
	{
		double StartTime = 0.0;
		double LastTickTime = 0.0;
		double MaximumTickGap = 0.0;
		double LastFrameTime = 0.0;
		double MaximumFrameGap = 0.0;
		double FirstShellRenderTime = 0.0;
		double LastShellRenderTime = 0.0;
		double MaximumShellRenderGap = 0.0;
		double FirstProgressRenderTime = 0.0;
		double LastProgressRenderTime = 0.0;
		double MaximumProgressRenderGap = 0.0;
		int32 NumTicks = 0;
		int32 NumFrames = 0;
		int32 NumShellRenders = 0;
		int32 NumProgressRenders = 0;
		bool bProgressRenderedBeforeThreshold = false;
	};

	static void ObserveCharacterDialogGap(double CurrentTime, double StartTime, double& LastTime, double& MaximumGap, int32& NumObservations)
	{
		MaximumGap = FMath::Max(MaximumGap, CurrentTime - (LastTime > 0.0 ? LastTime : StartTime));
		LastTime = CurrentTime;
		++NumObservations;
	}

	struct FCharacterDialogPerformanceState
	{
		TSharedPtr<SAnimGenOfflineAddCharacterDialog> ColdDialog;
		TSharedPtr<SAnimGenOfflineAddCharacterDialog> WarmDialog;
		TArray<uint8> SavedUserState;
		TStrongObjectPtr<UPackage> FixturePackage;
		TStrongObjectPtr<UBlueprint> FixtureBlueprint;
		TStrongObjectPtr<USkeletalMesh> FixtureMesh;
		TStrongObjectPtr<USkeleton> FixtureSkeleton;
		FString UsageFilename;
		double PhaseStartTime = 0.0;
		double ColdConstructionSeconds = 0.0;
		double ColdInitializationSeconds = 0.0;
		double ColdSelectionSchedulingSeconds = 0.0;
		double ColdSelectionSeconds = 0.0;
		double WarmConstructionSeconds = 0.0;
		double WarmInitializationSeconds = 0.0;
		double WarmSelectionSchedulingSeconds = 0.0;
		double RegistryBuildSeconds = 0.0;
		double CachedRegistryBuildSeconds = 0.0;
		int32 Phase = 0;
		int32 NumRegistryAssetLoads = 0;
		bool bSavedSetupRig = false;
		bool bBudgetFailureRecorded = false;
		FCharacterDialogPhaseObservation Observations[4];
		FTSTicker::FDelegateHandle TickObservationHandle;
		FDelegateHandle FrameObservationHandle;
		FDelegateHandle RenderObservationHandle;

		void StopObservations()
		{
			FTSTicker::GetCoreTicker().RemoveTicker(TickObservationHandle);
			TickObservationHandle.Reset();
			FCoreDelegates::OnBeginFrame.Remove(FrameObservationHandle);
			FrameObservationHandle.Reset();
			if (FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().GetRenderer()->OnSlateWindowRendered().Remove(RenderObservationHandle);
			}
			RenderObservationHandle.Reset();
		}

		~FCharacterDialogPerformanceState()
		{
			StopObservations();
		}
	};

	// 1. Open real cold and warm dialogs and select transient Blueprint sources through the normal core ticker.
	// 2. Verify scheduling and initialization budgets, rendered responsiveness, delayed progress, and candidate cache reuse.
	// 3. Stop frame, tick, and render observers, close dialogs, restore editor settings, and remove temporary usage data.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterSourcePerformanceTest,
		"Animation.AnimGenOffline.Core.Character.Source.DialogPerformance",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter | EAutomationTestFlags::NonNullRHI)

	bool FAnimGenOfflineCharacterSourcePerformanceTest::RunTest(const FString& Parameters)
	{
		AddExpectedMessagePlain(TEXT("Skeletal Mesh asset 'Mesh' has no render data"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 6);

		if (!FApp::CanEverRender() || !FSlateApplication::IsInitialized() || !FSlateApplication::Get().CanDisplayWindows())
		{
			AddError(TEXT("Character source performance requires an interactive Slate renderer and an RHI run."));
			return false;
		}
		UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
		UAnimGenOfflineEditorSettings* EditorSettings = GetMutableDefault<UAnimGenOfflineEditorSettings>();
		if (!UserState || !EditorSettings)
		{
			AddError(TEXT("Character source performance requires editor settings."));
			return false;
		}
		FBoolProperty* SetupRigProperty = FindFProperty<FBoolProperty>(EditorSettings->GetClass(), "bSetupLayeredControlRigForNewCharacter");
		if (!SetupRigProperty)
		{
			AddError(TEXT("Character source performance requires the Control Rig setup default."));
			return false;
		}
		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		if (AssetRegistry.IsLoadingAssets())
		{
			AddError(TEXT("Character source performance requires completed Asset Registry discovery."));
			return false;
		}
		const TSharedRef<FCharacterDialogPerformanceState> State = MakeShared<FCharacterDialogPerformanceState>();
		State->FixtureBlueprint.Reset(FKismetEditorUtilities::CreateBlueprint(ASkeletalMeshActor::StaticClass(), GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), "CharacterPerformanceFixture"), BPTYPE_Normal));
		UBlueprint* Blueprint = State->FixtureBlueprint.Get();
		if (!Blueprint)
		{
			AddError(TEXT("Character source performance requires a transient Blueprint fixture."));
			return false;
		}
		Blueprint->ClearFlags(RF_Public | RF_Standalone);
		Blueprint->SetFlags(RF_Transient);
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
		UClass* ActorClass = Blueprint->GeneratedClass.Get();
		if (!ActorClass || Blueprint->Status == BS_Error)
		{
			AddError(TEXT("Character source performance requires a compiled fixture class."));
			return false;
		}
		ASkeletalMeshActor* Defaults = Cast<ASkeletalMeshActor>(ActorClass->GetDefaultObject());
		if (!Defaults)
		{
			AddError(TEXT("Character source performance requires skeletal actor defaults."));
			return false;
		}
		USkeletalMeshComponent* DefaultMeshComponent = Defaults->GetSkeletalMeshComponent();
		const FString FixturePackageName = TEXT("/AnimGenOffline/Tests/CharacterPerformance_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		State->FixturePackage.Reset(CreatePackage(*FixturePackageName));
		UPackage* FixturePackage = State->FixturePackage.Get();
		if (!FixturePackage)
		{
			AddError(TEXT("Character source performance requires an asset package fixture."));
			return false;
		}
		State->FixtureMesh.Reset(NewObject<USkeletalMesh>(FixturePackage, "Mesh", RF_Public));
		State->FixtureSkeleton.Reset(NewObject<USkeleton>(FixturePackage, "Skeleton", RF_Public));
		USkeletalMesh* Mesh = State->FixtureMesh.Get();
		USkeleton* Skeleton = State->FixtureSkeleton.Get();
		if (!DefaultMeshComponent || !Mesh || !Skeleton)
		{
			AddError(TEXT("Character source performance requires transient skeletal fixtures."));
			return false;
		}
		Mesh->SetSkeleton(Skeleton);
		{
			FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), Skeleton);
			Modifier.Add(FMeshBoneInfo("RootJoint", TEXT("RootJoint"), INDEX_NONE), FTransform::Identity);
		}
		DefaultMeshComponent->SetSkeletalMeshAsset(Mesh);
		const FAssetData BlueprintAsset(Blueprint);
		const FSoftClassPath ActorClassPath(ActorClass);

		FObjectWriter Snapshot(UserState, State->SavedUserState, false, false, false);
		State->bSavedSetupRig = SetupRigProperty->GetPropertyValue_InContainer(EditorSettings);
		bool bCleanupDeferred = false;
		ON_SCOPE_EXIT
		{
			if (!bCleanupDeferred)
			{
				State->StopObservations();
				SetupRigProperty->SetPropertyValue_InContainer(EditorSettings, State->bSavedSetupRig);
				FObjectReader Restore(UserState, State->SavedUserState);
				UserState->SaveConfig();
				if (State->ColdDialog)
				{
					State->ColdDialog->CancelInitialization();
					FSlateApplication::Get().RequestDestroyWindow(State->ColdDialog.ToSharedRef());
				}
				IFileManager::Get().Delete(*State->UsageFilename, false, true);
			}
		};
		SetupRigProperty->SetPropertyValue_InContainer(EditorSettings, false);
		UserState->SetLastCharacterSettings(FAnimGenOfflineCharacterSettings());
		UserState->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::Blueprint);
		State->UsageFilename = FPaths::ProjectSavedDir() / TEXT("Automation") /
			(TEXT("CharacterPerformanceUsage_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".json"));
		const TSharedRef<FAnimGenOfflineCharacterFavoriteUsageStore> Usage = MakeShared<FAnimGenOfflineCharacterFavoriteUsageStore>(State->UsageFilename);
		int32 NumShellLoads = 0;
		const FDelegateHandle ShellLoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddLambda([&NumShellLoads](UObject* Asset)
		{
			++NumShellLoads;
		});
		const TWeakPtr<FCharacterDialogPerformanceState> WeakState = State;
		State->TickObservationHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakState](float DeltaTime)
		{
			const TSharedPtr<FCharacterDialogPerformanceState> CurrentState = WeakState.Pin();
			if (!CurrentState)
			{
				return false;
			}
			FCharacterDialogPhaseObservation& Observation = CurrentState->Observations[CurrentState->Phase];
			ObserveCharacterDialogGap(FPlatformTime::Seconds(), Observation.StartTime,
				Observation.LastTickTime, Observation.MaximumTickGap, Observation.NumTicks);
			return true;
		}));
		State->FrameObservationHandle = FCoreDelegates::OnBeginFrame.AddLambda([WeakState]()
		{
			const TSharedPtr<FCharacterDialogPerformanceState> CurrentState = WeakState.Pin();
			if (!CurrentState)
			{
				return;
			}
			FCharacterDialogPhaseObservation& Observation = CurrentState->Observations[CurrentState->Phase];
			ObserveCharacterDialogGap(FPlatformTime::Seconds(), Observation.StartTime,
				Observation.LastFrameTime, Observation.MaximumFrameGap, Observation.NumFrames);
		});
		State->RenderObservationHandle = FSlateApplication::Get().GetRenderer()->OnSlateWindowRendered().AddLambda([WeakState](SWindow& Window)
		{
			const TSharedPtr<FCharacterDialogPerformanceState> CurrentState = WeakState.Pin();
			if (!CurrentState)
			{
				return;
			}
			const TSharedPtr<SAnimGenOfflineAddCharacterDialog> CurrentDialog = CurrentState->Phase < 2 ? CurrentState->ColdDialog : CurrentState->WarmDialog;
			if (!CurrentDialog)
			{
				return;
			}
			FCharacterDialogPhaseObservation& Observation = CurrentState->Observations[CurrentState->Phase];
			const double RenderTime = FPlatformTime::Seconds();
			if (&Window == CurrentDialog.Get())
			{
				if (Observation.FirstShellRenderTime == 0.0)
				{
					Observation.FirstShellRenderTime = RenderTime;
				}
				ObserveCharacterDialogGap(RenderTime, Observation.StartTime,
					Observation.LastShellRenderTime, Observation.MaximumShellRenderGap, Observation.NumShellRenders);
			}
			if (&Window != CurrentDialog.Get() || CurrentDialog->GetInitializationProgressVisibility() != EVisibility::Visible ||
				!ContainsPerformanceProgressText(Window.GetContent().Get(), CurrentDialog->GetInitializationStageText()))
			{
				return;
			}
			if (Observation.FirstProgressRenderTime == 0.0)
			{
				Observation.FirstProgressRenderTime = RenderTime;
				Observation.LastProgressRenderTime = RenderTime;
			}
			Observation.bProgressRenderedBeforeThreshold |= RenderTime - CurrentDialog->InitializationStartTime < 2.0;
			ObserveCharacterDialogGap(RenderTime, Observation.StartTime,
				Observation.LastProgressRenderTime, Observation.MaximumProgressRenderGap, Observation.NumProgressRenders);
		});
		const double ColdConstructionStart = FPlatformTime::Seconds();
		State->PhaseStartTime = ColdConstructionStart;
		State->Observations[0].StartTime = ColdConstructionStart;
		State->ColdDialog = SNew(SAnimGenOfflineAddCharacterDialog).AsyncInitialize(true).FavoriteUsageStore(Usage);
		FSlateApplication::Get().AddWindow(State->ColdDialog.ToSharedRef());
		State->ColdConstructionSeconds = FPlatformTime::Seconds() - ColdConstructionStart;
		FCoreUObjectDelegates::OnAssetLoaded.Remove(ShellLoadedHandle);
		const TSharedPtr<SAnimGenOfflineAddCharacterDialog> ColdDialog = State->ColdDialog;
		if (!ColdDialog || !ColdDialog->CharacterCandidateFilter)
		{
			AddError(TEXT("The cold dialog requires a shared character candidate cache."));
			return false;
		}
		TestTrue(TEXT("Cold production dialog opens in less than 500 ms"), State->ColdConstructionSeconds < 0.5);
		TestEqual(TEXT("Cold production shell construction loads no assets"), NumShellLoads, 0);
		TestTrue(TEXT("Cold production dialog has a real native window"), ColdDialog->GetNativeWindow().IsValid());
		TestFalse(TEXT("The cold dialog starts with Control Rig setup disabled"), ColdDialog->Options.bSetupLayeredControlRig);
		TestTrue(TEXT("The cold dialog defers initialization until after shell construction"), ColdDialog->bInitializing);

		const FDelegateHandle RegistryLoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddLambda([State](UObject* Asset)
		{
			++State->NumRegistryAssetLoads;
		});
		FAnimGenOfflineCharacterCandidateFilter IsolatedCandidateFilter;
		const double RegistryBuildStart = FPlatformTime::Seconds();
		IsolatedCandidateFilter.RebuildIfNeeded(AssetRegistry);
		State->RegistryBuildSeconds = FPlatformTime::Seconds() - RegistryBuildStart;
		const double CachedRegistryBuildStart = FPlatformTime::Seconds();
		IsolatedCandidateFilter.RebuildIfNeeded(AssetRegistry);
		State->CachedRegistryBuildSeconds = FPlatformTime::Seconds() - CachedRegistryBuildStart;
		TestTrue(TEXT("The compiled fixture is accepted as an actor Blueprint"), IsolatedCandidateFilter.IsActorBlueprint(BlueprintAsset));
		ColdDialog->CharacterCandidateFilter->RebuildIfNeeded(AssetRegistry);
		ColdDialog->CharacterCandidateFilter->RebuildIfNeeded(AssetRegistry);
		FCoreUObjectDelegates::OnAssetLoaded.Remove(RegistryLoadedHandle);
		TestEqual(TEXT("Native candidate cache construction and reuse never load assets"), State->NumRegistryAssetLoads, 0);
		TestTrue(TEXT("Reusing the native candidate cache takes less than 20 ms"), State->CachedRegistryBuildSeconds < 0.02);
		State->PhaseStartTime = FPlatformTime::Seconds();
		ColdDialog->StartInitialization();
		TestTrue(TEXT("Cold production initialization uses the normal core ticker"), ColdDialog->InitializationTimer.IsValid());
		bCleanupDeferred = true;
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, UserState, EditorSettings, SetupRigProperty,
			BlueprintAsset, ActorClassPath, Usage]()
		{
			const auto Cleanup = [State, UserState, EditorSettings, SetupRigProperty]()
			{
				State->StopObservations();
				if (State->ColdDialog)
				{
					State->ColdDialog->CancelInitialization();
					FSlateApplication::Get().RequestDestroyWindow(State->ColdDialog.ToSharedRef());
				}
				if (State->WarmDialog)
				{
					State->WarmDialog->CancelInitialization();
					FSlateApplication::Get().RequestDestroyWindow(State->WarmDialog.ToSharedRef());
				}
				SetupRigProperty->SetPropertyValue_InContainer(EditorSettings, State->bSavedSetupRig);
				FObjectReader Restore(UserState, State->SavedUserState);
				UserState->SaveConfig();
				IFileManager::Get().Delete(*State->UsageFilename, false, true);
			};
			const TSharedPtr<SAnimGenOfflineAddCharacterDialog> Dialog = State->Phase < 2 ? State->ColdDialog : State->WarmDialog;
			if (!Dialog)
			{
				AddError(TEXT("Character source performance lost its real dialog."));
				Cleanup();
				return true;
			}
			const double PhaseSeconds = FPlatformTime::Seconds() - State->PhaseStartTime;
			const auto ReportPhase = [this, State, Dialog, PhaseSeconds]()
			{
				const FCharacterDialogPhaseObservation& Observation = State->Observations[State->Phase];
				const double FirstShellSeconds = Observation.FirstShellRenderTime > 0.0 ? Observation.FirstShellRenderTime - Observation.StartTime : -1.0;
				const double FirstProgressSeconds = Observation.FirstProgressRenderTime > 0.0 ? Observation.FirstProgressRenderTime - Observation.StartTime : -1.0;
				AddInfo(FString::Printf(TEXT("Production phase %d: %.3f seconds, initializing %d, stage %s, source %s, owned handles %d."),
					State->Phase, PhaseSeconds, Dialog->bInitializing, *Dialog->GetInitializationStageText().ToString(),
					*Dialog->GetCharacterSourceStatusText().ToString(), Dialog->InitializationLoadHandles.Num()));
				AddInfo(FString::Printf(TEXT("Production phase %d RHI: shell first %.3f seconds, %d renders, maximum gap %.3f seconds. Native progress first %.3f seconds, %d renders, maximum gap %.3f seconds."),
					State->Phase, FirstShellSeconds, Observation.NumShellRenders, Observation.MaximumShellRenderGap,
					FirstProgressSeconds, Observation.NumProgressRenders, Observation.MaximumProgressRenderGap));
				const double ObservationEndTime = State->PhaseStartTime + PhaseSeconds;
				const double MaximumTickGap = FMath::Max(Observation.MaximumTickGap, ObservationEndTime - (Observation.LastTickTime > 0.0 ? Observation.LastTickTime : Observation.StartTime));
				const double MaximumFrameGap = FMath::Max(Observation.MaximumFrameGap, ObservationEndTime - (Observation.LastFrameTime > 0.0 ? Observation.LastFrameTime : Observation.StartTime));
				AddInfo(FString::Printf(TEXT("Production phase %d normal scheduling: %d core ticks, maximum gap %.3f seconds. %d engine frames, maximum gap %.3f seconds."),
					State->Phase, Observation.NumTicks, MaximumTickGap, Observation.NumFrames, MaximumFrameGap));
			};
			const auto ValidateRenderedPreparation = [this, State, PhaseSeconds]()
			{
				const FCharacterDialogPhaseObservation& Observation = State->Observations[State->Phase];
				TestTrue(TEXT("The real production dialog shell renders during preparation"), Observation.NumShellRenders > 0);
				if (State->Phase == 1 && PhaseSeconds > 2.0)
				{
					TestTrue(TEXT("First transient Blueprint preparation renders actual native progress after two seconds"), Observation.NumProgressRenders > 0);
					TestFalse(TEXT("First transient Blueprint progress does not render before two seconds"), Observation.bProgressRenderedBeforeThreshold);
				}
			};
			if (Dialog->bInitializing)
			{
				if (PhaseSeconds >= 5.0 && !State->bBudgetFailureRecorded)
				{
					State->bBudgetFailureRecorded = true;
					AddError(FString::Printf(TEXT("Production character initialization phase %d exceeded its five-second budget. Continuing diagnostics for at most 60 seconds."), State->Phase));
					ReportPhase();
				}
				if (PhaseSeconds < 60.0)
				{
					return false;
				}
				AddError(FString::Printf(TEXT("Production character initialization phase %d exceeded the 60-second diagnostic ceiling."), State->Phase));
				ReportPhase();
				ValidateRenderedPreparation();
				Cleanup();
				return true;
			}
			if (!State->bBudgetFailureRecorded)
			{
				TestTrue(TEXT("Production character initialization finishes within five seconds"), PhaseSeconds < 5.0);
			}
			ReportPhase();
			ValidateRenderedPreparation();
			TestFalse(TEXT("Finished production initialization unregisters its core ticker"), Dialog->InitializationTimer.IsValid());
			TestTrue(TEXT("Finished production initialization releases source load handles"), Dialog->InitializationLoadHandles.IsEmpty());
			if (State->Phase == 0)
			{
				State->ColdInitializationSeconds = PhaseSeconds;
				TestFalse(TEXT("Opening an empty Blueprint source does not prepare the fixture actor"), Dialog->Options.PreparedCharacter.IsValid());
				const double SelectionStart = FPlatformTime::Seconds();
				++State->Phase;
				State->PhaseStartTime = SelectionStart;
				State->Observations[State->Phase].StartTime = SelectionStart;
				State->bBudgetFailureRecorded = false;
				Dialog->SelectCharacterAsset(BlueprintAsset);
				State->ColdSelectionSchedulingSeconds = FPlatformTime::Seconds() - SelectionStart;
				TestTrue(TEXT("First Blueprint selection returns within 200 ms"), State->ColdSelectionSchedulingSeconds < 0.2);
				TestTrue(TEXT("First Blueprint selection is prepared by the normal core ticker"), Dialog->bInitializing && Dialog->InitializationTimer.IsValid());
				return false;
			}
			if (!Dialog->IsCharacterSourceReady())
			{
				AddError(Dialog->GetCharacterSourceStatusText().ToString());
				Cleanup();
				return true;
			}
			TestTrue(TEXT("Transient Blueprint preparation retains its selected actor class"), Dialog->Options.ActorClassPath == ActorClassPath);
			TestTrue(TEXT("Transient Blueprint preparation enables Add"), Dialog->IsOkEnabled());
			TestTrue(TEXT("Disabled Control Rig setup performs no rig resolution"), Dialog->CharacterRigStatus.IsEmpty() &&
				Dialog->CompatibleControlRigAssets.IsEmpty() && Dialog->ResolvedControlRigAssetPath.IsNull() && !Dialog->bCharacterRigResolved);
			if (State->Phase == 1)
			{
				State->ColdSelectionSeconds = PhaseSeconds;
				UserState->SetLastCharacterSettings(Dialog->CaptureCharacterSettings(), NAME_None);
				UserState->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::Blueprint);
				int32 NumWarmShellLoads = 0;
				const FDelegateHandle LoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddLambda([&NumWarmShellLoads](UObject* Asset)
				{
					++NumWarmShellLoads;
				});
				const double ConstructionStart = FPlatformTime::Seconds();
				State->Phase = 2;
				State->PhaseStartTime = ConstructionStart;
				State->Observations[State->Phase].StartTime = ConstructionStart;
				State->bBudgetFailureRecorded = false;
				State->WarmDialog = SNew(SAnimGenOfflineAddCharacterDialog).AsyncInitialize(true).FavoriteUsageStore(Usage);
				FSlateApplication::Get().AddWindow(State->WarmDialog.ToSharedRef());
				State->WarmConstructionSeconds = FPlatformTime::Seconds() - ConstructionStart;
				FCoreUObjectDelegates::OnAssetLoaded.Remove(LoadedHandle);
				const TSharedPtr<SAnimGenOfflineAddCharacterDialog> WarmDialog = State->WarmDialog;
				if (!WarmDialog)
				{
					AddError(TEXT("Character source performance requires a warm dialog."));
					Cleanup();
					return true;
				}
				TestTrue(TEXT("Warm remembered character dialog opens in less than 500 ms"), State->WarmConstructionSeconds < 0.5);
				TestEqual(TEXT("Warm remembered character shell loads no assets"), NumWarmShellLoads, 0);
				TestTrue(TEXT("Repeated production dialogs reuse the same candidate cache"), Dialog->CharacterCandidateFilter == WarmDialog->CharacterCandidateFilter);
				TestTrue(TEXT("Warm production dialog has a real native window"), WarmDialog->GetNativeWindow().IsValid());
				WarmDialog->StartInitialization();
				TestTrue(TEXT("Warm remembered character uses the normal core ticker"), WarmDialog->InitializationTimer.IsValid());
				return false;
			}
			if (State->Phase == 2)
			{
				State->WarmInitializationSeconds = PhaseSeconds;
				const double SelectionStart = FPlatformTime::Seconds();
				++State->Phase;
				State->PhaseStartTime = SelectionStart;
				State->Observations[State->Phase].StartTime = SelectionStart;
				State->bBudgetFailureRecorded = false;
				Dialog->SelectCharacterAsset(BlueprintAsset);
				State->WarmSelectionSchedulingSeconds = FPlatformTime::Seconds() - SelectionStart;
				TestTrue(TEXT("Warm Blueprint selection returns within 200 ms"), State->WarmSelectionSchedulingSeconds < 0.2);
				TestTrue(TEXT("Warm Blueprint selection uses the normal core ticker"), Dialog->bInitializing && Dialog->InitializationTimer.IsValid());
				return false;
			}
			AddInfo(FString::Printf(TEXT("Production dialog shell: cold %.3f ms, warm %.3f ms. Initial preparation: cold %.3f seconds, warm remembered %.3f seconds."),
				State->ColdConstructionSeconds * 1000.0, State->WarmConstructionSeconds * 1000.0,
				State->ColdInitializationSeconds, State->WarmInitializationSeconds));
			AddInfo(FString::Printf(TEXT("Transient Blueprint selection: first callback %.3f ms, total %.3f seconds. Warm callback %.3f ms, total %.3f seconds."),
				State->ColdSelectionSchedulingSeconds * 1000.0, State->ColdSelectionSeconds,
				State->WarmSelectionSchedulingSeconds * 1000.0, PhaseSeconds));
			AddInfo(FString::Printf(TEXT("Native candidate cache: initial %.3f ms, cached %.3f ms, asset loads %d."),
				State->RegistryBuildSeconds * 1000.0, State->CachedRegistryBuildSeconds * 1000.0, State->NumRegistryAssetLoads));
			Cleanup();
			return true;
		}));
		return true;
	}
}

#endif
