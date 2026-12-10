// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimGenOfflineAddCharacterDialog.h"

#include "AnimGenOfflineCharacterFavoriteUsageStore.h"
#include "AnimGenOfflineEditorSettings.h"
#include "GameFramework/Actor.h"
#include "Tests/AnimGenOfflineCharacterPlaybackFixtures.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/ScopeExit.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/AssetData.h"
#include "AnimGenOfflineCharacterSource.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "Rendering/DrawElements.h"
#include "Math/TransformCalculus2D.h"
#include "Debugging/SlateDebugging.h"
#include "Misc/App.h"
#include "Widgets/SWidget.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "InputCoreTypes.h"
#include "Input/Events.h"
#include "Animation/Skeleton.h"
#include "ReferenceSkeleton.h"
#include "UObject/Package.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AnimGenOffline
{
	// 1. Open a cold asynchronous mesh dialog from saved settings and edit rig options during bootstrap.
	// 2. Verify an unloaded shell, restored source, completed validation, success visibility, and released load handles.
	// 3. Cancel another dialog with a pending request and verify cancellation blocks stale ticks and confirmation.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAsyncCharacterDialogTest,
		"Animation.AnimGenOffline.Core.Character.Source.AsyncDialogInitialization",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineAsyncCharacterDialogTest::RunTest(const FString& Parameters)
	{
		UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
		if (!UserState)
		{
			AddError(TEXT("Editor user state is unavailable"));
			return false;
		}
		TArray<uint8> OriginalUserState;
		FObjectWriter Writer(UserState, OriginalUserState);
		UserState->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::SkeletalMesh);
		UserState->SetLastCharacterSettings(FAnimGenOfflineCharacterSettings(), NAME_None);
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		const FSoftObjectPath MeshPath(Tests::TestAssetPaths::UE4MannequinMesh);
		if (MeshPath.ResolveObject())
		{
			FObjectReader Reader(UserState, OriginalUserState);
			AddError(TEXT("The cold-opening regression requires a fresh editor process"));
			return false;
		}
		FAnimGenOfflineCharacterSettings Settings;
		Settings.SkeletalMeshPath = MeshPath;
		Settings.RigSelection = EAnimGenOfflineRigSelection::FK;
		Settings.bSetupLayeredControlRig = false;
		UserState->SetLastCharacterSettings(Settings, NAME_None);
		const FString UsageFilename = FPaths::ProjectSavedDir() / TEXT("Automation") /
			(TEXT("AsyncCharacterUsage_") + FGuid::NewGuid().ToString() + TEXT(".json"));
		const TSharedRef<FAnimGenOfflineCharacterFavoriteUsageStore> Usage = MakeShared<FAnimGenOfflineCharacterFavoriteUsageStore>(UsageFilename);
		int32 NumLoadedAssets = 0;
		const FDelegateHandle LoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddLambda([&NumLoadedAssets](UObject* Asset)
		{
			++NumLoadedAssets;
		});
		const double ShellStartTime = FPlatformTime::Seconds();
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.AsyncInitialize(true).FavoriteUsageStore(Usage);
		const double ShellSeconds = FPlatformTime::Seconds() - ShellStartTime;
		FCoreUObjectDelegates::OnAssetLoaded.Remove(LoadedHandle);
		FObjectReader Reader(UserState, OriginalUserState);
		TestEqual(TEXT("Constructing the cold shell loads no assets"), NumLoadedAssets, 0);
		TestNull(TEXT("Selected mesh remains unloaded after constructing shell"), MeshPath.ResolveObject());
		TestTrue(TEXT("Shell construction avoids multi-second loading"), ShellSeconds < 2.0);
		AddInfo(FString::Printf(TEXT("Cold dialog shell %.3f ms, selected mesh %s"), ShellSeconds * 1000.0, *MeshPath.ToString()));
		TestEqual(TEXT("Saved mesh options are present before asynchronous bootstrap"), Dialog->Options.SkeletalMeshPath, MeshPath);
		Dialog->RefreshCharacterRigSelection();
		TestEqual(TEXT("A rig edit during bootstrap retains the saved source"), Dialog->RememberedCharacterSettings.SkeletalMeshPath, MeshPath);
		TestTrue(TEXT("Saved source options enable Add before initialization"), Dialog->IsOkEnabled());
		TestTrue(TEXT("Pending configuration hides the success checkmark"), Dialog->GetValidationSuccessVisibility() == EVisibility::Collapsed);
		TestFalse(TEXT("Save is disabled before initialization"), Dialog->CanSaveNewFavorite());
		Dialog->StartInitialization();
		TestTrue(TEXT("Fast initialization hides progress"), Dialog->GetInitializationProgressVisibility() == EVisibility::Collapsed);
		const double InitializationStart = FPlatformTime::Seconds();
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Dialog, MeshPath, InitializationStart]()
		{
			if (Dialog->bInitializing && FPlatformTime::Seconds() - InitializationStart < 60.0)
			{
				return false;
			}
			TestFalse(TEXT("Asynchronous initialization completes"), Dialog->bInitializing);
			TestNotNull(TEXT("Selected cold mesh finishes loading"), MeshPath.ResolveObject());
			TestTrue(TEXT("Saved source restored"), Dialog->Options.SkeletalMeshPath == MeshPath);
			TestTrue(TEXT("Add becomes available after preparation"), Dialog->IsOkEnabled());
			TestTrue(TEXT("Validated settings show the success checkmark"), Dialog->GetValidationSuccessVisibility() == EVisibility::Visible);
			Dialog->RefreshRetargeterValidation();
			TestTrue(TEXT("Restarting validation hides the success checkmark immediately"), Dialog->GetValidationSuccessVisibility() == EVisibility::Collapsed);
			TestTrue(TEXT("Progress hides after completion"), Dialog->GetInitializationProgressVisibility() == EVisibility::Collapsed);
			TestEqual(TEXT("Load handles release after consumption"), Dialog->InitializationLoadHandles.Num(), 0);
			AddInfo(FString::Printf(TEXT("Async dialog ready in %.3f seconds"), FPlatformTime::Seconds() - InitializationStart));
			Dialog->CancelInitialization();
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Usage, MeshPath]()
		{
			const TSharedRef<SAnimGenOfflineAddCharacterDialog> CanceledDialog = SNew(SAnimGenOfflineAddCharacterDialog)
				.AsyncInitialize(true).FavoriteUsageStore(Usage);
			CanceledDialog->StartInitialization();
			const TSharedPtr<FStreamableHandle> PendingHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
				TArray<FSoftObjectPath>{MeshPath}, FStreamableDelegate(), FStreamableManager::DefaultAsyncLoadPriority, false, true);
			if (!PendingHandle)
			{
				AddError(TEXT("Cancellation requires a pending streamable handle"));
				CanceledDialog->CancelInitialization();
				return true;
			}
			CanceledDialog->InitializationLoadHandles.Add(PendingHandle);
			CanceledDialog->CancelInitialization();
			TestTrue(TEXT("Close cancels the actual pending request"), PendingHandle->WasCanceled());
			TestTrue(TEXT("Close unregisters initialization timer"), !CanceledDialog->InitializationTimer.IsValid());
			TestEqual(TEXT("Close cancels owned load handles"), CanceledDialog->InitializationLoadHandles.Num(), 0);
			TestTrue(TEXT("Stale tick cannot initialize closed dialog"),
				CanceledDialog->InitializeOnTick(FPlatformTime::Seconds(), 0.0f) == EActiveTimerReturnType::Stop);
			TestFalse(TEXT("Closed dialog cannot add characters"), CanceledDialog->IsOkEnabled());
			TestTrue(TEXT("Closed dialog hides progress"), CanceledDialog->GetInitializationProgressVisibility() == EVisibility::Collapsed);
			TestTrue(TEXT("A closed dialog hides the success checkmark"), CanceledDialog->GetValidationSuccessVisibility() == EVisibility::Collapsed);
			return true;
		}));
		return true;
	}

	static bool FindInheritedEnabledState(const SWidget& Widget, const SWidget& Target, bool bParentEnabled, bool& OutEnabled);

	struct FCharacterProgressRenderObservation
	{
		FDelegateHandle RenderHandle;
		FDelegateHandle BeginPaintHandle;
		FDelegateHandle EndPaintHandle;
		FVector2D FirstSpinnerDirection = FVector2D::ZeroVector;
		int32 NumSpinnerBoxesBeforePaint = 0;
		int32 NumSpinnerPaints = 0;
		int32 NumSpinnerPaintsAtLastRender = 0;
		int32 NumRenderedSpinnerFrames = 0;
		bool bSpinnerMoved = false;
		bool bFavoritesDimmed = false;
		bool bSourceDimmed = false;
		double StartTime = 0.0;
		double FirstProgressRenderTime = 0.0;
		bool bRenderedBeforeThreshold = false;
		bool bRenderedShell = false;
		bool bModalProgress = false;

		~FCharacterProgressRenderObservation()
		{
#if WITH_SLATE_DEBUGGING
			FSlateDebugging::BeginWidgetPaint.Remove(BeginPaintHandle);
			FSlateDebugging::EndWidgetPaint.Remove(EndPaintHandle);
#endif
			if (FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().GetRenderer()->OnSlateWindowRendered().Remove(RenderHandle);
			}
		}
	};

	// 1. Open an asynchronous dialog with a stalled load request and observe spinner paint and rendered window frames.
	// 2. Verify delayed animated inline progress, enabled controls, pending status, and absence of modal progress.
	// 3. Cancel initialization and verify the request, ticker, and handles are released, then remove render observers.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterLoadingProgressTest,
		"Animation.AnimGenOffline.Core.Character.Source.LoadingProgress",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

	bool FAnimGenOfflineCharacterLoadingProgressTest::RunTest(const FString& Parameters)
	{
		if (!FApp::CanEverRender() || !FSlateApplication::IsInitialized() || !FSlateApplication::Get().CanDisplayWindows())
		{
			AddError(TEXT("The rendered progress test requires an interactive Slate renderer"));
			return false;
		}
		UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
		if (!UserState)
		{
			AddError(TEXT("Editor user state is unavailable"));
			return false;
		}
		TArray<uint8> OriginalUserState;
		FObjectWriter Writer(UserState, OriginalUserState);
		UserState->SetLastCharacterSettings(FAnimGenOfflineCharacterSettings(), NAME_None);
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog).AsyncInitialize(true);
		FObjectReader Reader(UserState, OriginalUserState);
		const TSharedPtr<FStreamableHandle> PendingHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
			TArray<FSoftObjectPath>{FSoftObjectPath(TEXT("/AnimGenOffline/Tests/PendingCharacter.PendingCharacter"))},
			FStreamableDelegate(), FStreamableManager::DefaultAsyncLoadPriority, false, true);
		if (!PendingHandle || PendingHandle->HasLoadCompleted())
		{
			AddError(TEXT("The progress regression requires a stalled streamable request"));
			Dialog->CancelInitialization();
			return false;
		}
		Dialog->InitializationLoadHandles.Add(PendingHandle);
		const TSharedRef<FCharacterProgressRenderObservation> Observation = MakeShared<FCharacterProgressRenderObservation>();
		const TWeakPtr<SAnimGenOfflineAddCharacterDialog> WeakDialog = Dialog;
		const TWeakPtr<FCharacterProgressRenderObservation> WeakObservation = Observation;
#if WITH_SLATE_DEBUGGING
		Observation->BeginPaintHandle = FSlateDebugging::BeginWidgetPaint.AddLambda(
			[WeakObservation, WeakDialog](const SWidget* Widget, const FPaintArgs& Args, const FGeometry& Geometry,
				const FSlateRect& CullingRect, const FSlateWindowElementList& Elements, int32 LayerId)
			{
				const TSharedPtr<FCharacterProgressRenderObservation> CurrentObservation = WeakObservation.Pin();
				const TSharedPtr<SAnimGenOfflineAddCharacterDialog> CurrentDialog = WeakDialog.Pin();
				if (!CurrentObservation || !CurrentDialog || !Widget || Elements.GetPaintWindow() != CurrentDialog.Get() ||
					Widget->GetTypeAsString() != TEXT("SSpinningImage") || CurrentDialog->GetInitializationProgressVisibility() != EVisibility::Visible)
				{
					return;
				}
				CurrentObservation->NumSpinnerBoxesBeforePaint = Elements.GetUncachedDrawElements().Get<static_cast<uint8>(EElementType::ET_Box)>().Num();
			});
		Observation->EndPaintHandle = FSlateDebugging::EndWidgetPaint.AddLambda(
			[WeakObservation, WeakDialog](const SWidget* Widget, const FSlateWindowElementList& Elements, int32 LayerId)
			{
				const TSharedPtr<FCharacterProgressRenderObservation> CurrentObservation = WeakObservation.Pin();
				const TSharedPtr<SAnimGenOfflineAddCharacterDialog> CurrentDialog = WeakDialog.Pin();
				if (!CurrentObservation || !CurrentDialog || !Widget || Elements.GetPaintWindow() != CurrentDialog.Get() ||
					Widget->GetTypeAsString() != TEXT("SSpinningImage") || CurrentDialog->GetInitializationProgressVisibility() != EVisibility::Visible)
				{
					return;
				}
				const FSlateDrawElementArray<FSlateBoxElement>& Boxes = Elements.GetUncachedDrawElements().Get<static_cast<uint8>(EElementType::ET_Box)>();
				if (Boxes.Num() <= CurrentObservation->NumSpinnerBoxesBeforePaint)
				{
					return;
				}
				const FVector2D SpinnerDirection = TransformVector(Boxes[CurrentObservation->NumSpinnerBoxesBeforePaint].GetRenderTransform(), FVector2D(1.0, 0.0));
				if (CurrentObservation->NumSpinnerPaints == 0)
				{
					CurrentObservation->FirstSpinnerDirection = SpinnerDirection;
				}
				else
				{
					CurrentObservation->bSpinnerMoved |= !SpinnerDirection.Equals(CurrentObservation->FirstSpinnerDirection, 0.1);
				}
				++CurrentObservation->NumSpinnerPaints;
			});
#else
		AddError(TEXT("Spinner animation evidence requires Slate debugging callbacks."));
		Dialog->CancelInitialization();
		return false;
#endif
		Observation->RenderHandle = FSlateApplication::Get().GetRenderer()->OnSlateWindowRendered().AddLambda(
			[WeakObservation, WeakDialog](SWindow& Window)
			{
				const TSharedPtr<FCharacterProgressRenderObservation> CurrentObservation = WeakObservation.Pin();
				const TSharedPtr<SAnimGenOfflineAddCharacterDialog> CurrentDialog = WeakDialog.Pin();
				if (!CurrentObservation || !CurrentDialog || &Window != CurrentDialog.Get())
				{
					return;
				}
				CurrentObservation->bRenderedShell = true;
				if (CurrentObservation->NumSpinnerPaints > CurrentObservation->NumSpinnerPaintsAtLastRender)
				{
					++CurrentObservation->NumRenderedSpinnerFrames;
					CurrentObservation->NumSpinnerPaintsAtLastRender = CurrentObservation->NumSpinnerPaints;
				}
				CurrentObservation->bModalProgress |= FSlateApplication::Get().GetActiveModalWindow().IsValid();
				if (CurrentDialog->GetInitializationProgressVisibility() == EVisibility::Visible)
				{
					const double RenderTime = FPlatformTime::Seconds();
					if (CurrentObservation->FirstProgressRenderTime == 0.0)
					{
						CurrentObservation->FirstProgressRenderTime = RenderTime;
					}
					CurrentObservation->bRenderedBeforeThreshold |= RenderTime - CurrentObservation->StartTime < 2.0;
					if (CurrentDialog->FavoriteTileView)
					{
						bool bFavoritesEnabled = false;
						FindInheritedEnabledState(Window, *CurrentDialog->FavoriteTileView, true, bFavoritesEnabled);
						CurrentObservation->bFavoritesDimmed |= !bFavoritesEnabled;
					}
					if (CurrentDialog->CharacterPanelSplitter)
					{
						FChildren* Panels = CurrentDialog->CharacterPanelSplitter->GetChildren();
						if (Panels && Panels->Num() > 0)
						{
							bool bSourceEnabled = false;
							FindInheritedEnabledState(Window, Panels->GetChildAt(0).Get(), true, bSourceEnabled);
							CurrentObservation->bSourceDimmed |= !bSourceEnabled;
						}
					}
				}
			});
		FSlateApplication::Get().AddWindow(Dialog);
		Dialog->StartInitialization();
		Observation->StartTime = Dialog->InitializationStartTime;
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Dialog, PendingHandle, Observation]()
		{
			if ((Observation->FirstProgressRenderTime == 0.0 || Observation->NumRenderedSpinnerFrames < 3 || !Observation->bSpinnerMoved) && FPlatformTime::Seconds() - Observation->StartTime < 12.0)
			{
				return false;
			}
			TestTrue(TEXT("The dialog renders while its request is pending"), Observation->bRenderedShell);
			TestTrue(TEXT("Inline progress appears after the delay"), Observation->FirstProgressRenderTime > 0.0);
			TestFalse(TEXT("Progress does not render before two seconds"), Observation->bRenderedBeforeThreshold);
			TestTrue(TEXT("The inline spinner produces draw elements on multiple rendered frames"), Observation->NumRenderedSpinnerFrames >= 3);
			TestTrue(TEXT("The inline spinner draw rotation animates between rendered frames"), Observation->bSpinnerMoved);
			TestFalse(TEXT("Favorites remain enabled on rendered spinner frames"), Observation->bFavoritesDimmed);
			TestFalse(TEXT("Source controls remain enabled on rendered spinner frames"), Observation->bSourceDimmed);
			AddInfo(FString::Printf(TEXT("Inline spinner painted %d times on %d rendered frames with changing rotation."), Observation->NumSpinnerPaints, Observation->NumRenderedSpinnerFrames));
			TestFalse(TEXT("Character validation never opens a modal progress window"), Observation->bModalProgress);
			TestTrue(TEXT("Pending status appears beside the progress indicator"), !Dialog->GetInitializationStageText().IsEmpty());
			TestTrue(TEXT("Normal ticker keeps initialization pending until its request completes"), Dialog->bInitializing);
			Dialog->OnCancelClicked();
			TestFalse(TEXT("Cancel finishes initialization"), Dialog->bInitializing);
			TestTrue(TEXT("Cancel cancels the owned pending request"), PendingHandle->WasCanceled());
			TestFalse(TEXT("Cancel removes the core ticker"), Dialog->InitializationTimer.IsValid());
			TestEqual(TEXT("Cancel releases initialization handles"), Dialog->InitializationLoadHandles.Num(), 0);
			FSlateApplication::Get().GetRenderer()->OnSlateWindowRendered().Remove(Observation->RenderHandle);
			Observation->RenderHandle.Reset();
			Dialog->RequestDestroyWindow();
			return true;
		}));
		return true;
	}

	static bool FindInheritedEnabledState(const SWidget& Widget, const SWidget& Target, bool bParentEnabled, bool& OutEnabled)
	{
		const bool bEnabled = bParentEnabled && Widget.IsEnabled();
		if (&Widget == &Target)
		{
			OutEnabled = bEnabled;
			return true;
		}
		FChildren* Children = const_cast<SWidget&>(Widget).GetChildren();
		if (!Children)
		{
			return false;
		}
		for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
		{
			if (FindInheritedEnabledState(Children->GetChildAt(ChildIndex).Get(), Target, bEnabled, OutEnabled))
			{
				return true;
			}
		}
		return false;
	}

	struct FCharacterRefreshObservation
	{
		TStrongObjectPtr<USkeletalMesh> Mesh;
		FDelegateHandle RenderHandle;
		TSharedPtr<FStreamableHandle> PendingHandle;
		TSharedPtr<ITableRow> OriginalRow;
		TArray<TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>> OriginalItems;
		FAnimGenOfflineCharacterSettings OriginalSettings;
		float OriginalScrollOffset = 0.0f;
		double StartTime = 0.0;
		double RefreshStartTime = 0.0;
		int32 Phase = 0;
		int32 NumBusyFrames = 0;
		bool bFavoritesDimmed = false;
		bool bConfigurationDimmed = false;
		bool bCardsRebuilt = false;

		~FCharacterRefreshObservation()
		{
			if (FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().GetRenderer()->OnSlateWindowRendered().Remove(RenderHandle);
			}
			if (PendingHandle)
			{
				PendingHandle->CancelHandle();
			}
			USkeletalMesh* FixtureMesh = Mesh.Get();
			if (FixtureMesh)
			{
				FAssetRegistryModule::AssetDeleted(FixtureMesh);
			}
		}
	};

	// 1. Refresh rig settings during a stalled request while interacting with favorites, focus, menus, and search.
	// 2. Replace sources during validation and bootstrap, then verify the latest settings win and stale work is canceled.
	// 3. Verify card, selection, and scroll preservation during validation and cancel all test dialogs.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterRefreshIsolationTest,
		"Animation.AnimGenOffline.Core.Character.Source.RefreshIsolation",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

	bool FAnimGenOfflineCharacterRefreshIsolationTest::RunTest(const FString& Parameters)
	{
		AddExpectedMessage(TEXT("Skeletal Mesh asset 'SkeletalMesh_[0-9]+' has no render data"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);

		if (!FApp::CanEverRender() || !FSlateApplication::IsInitialized() || !FSlateApplication::Get().CanDisplayWindows())
		{
			AddError(TEXT("Refresh isolation requires an interactive Slate renderer."));
			return false;
		}
		UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
		if (!UserState)
		{
			AddError(TEXT("Refresh isolation requires editor user state."));
			return false;
		}
		const TSharedRef<FCharacterRefreshObservation> Observation = MakeShared<FCharacterRefreshObservation>();
		Observation->Mesh.Reset(NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Public));
		USkeletalMesh* Mesh = Observation->Mesh.Get();
		if (!Mesh)
		{
			AddError(TEXT("Refresh isolation requires a transient mesh fixture."));
			return false;
		}
		USkeleton* Skeleton = NewObject<USkeleton>(Mesh);
		if (!Skeleton)
		{
			AddError(TEXT("Refresh isolation requires a transient skeleton fixture."));
			return false;
		}
		Mesh->SetSkeleton(Skeleton);
		{
			FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), Skeleton);
			Modifier.Add(FMeshBoneInfo("RootJoint", TEXT("RootJoint"), INDEX_NONE), FTransform::Identity);
		}
		FAssetRegistryModule::AssetCreated(Mesh);
		TArray<uint8> OriginalUserState;
		FObjectWriter Writer(UserState, OriginalUserState);
		FAnimGenOfflineCharacterSettings Settings;
		Settings.SkeletalMeshPath = FSoftObjectPath(Mesh);
		Settings.RigSelection = EAnimGenOfflineRigSelection::FK;
		Settings.bSetupLayeredControlRig = false;
		UserState->SetLastCharacterSettings(Settings, NAME_None);
		UserState->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::SkeletalMesh);
		const FString UsageFilename = FPaths::ProjectSavedDir() / TEXT("Automation") /
			(TEXT("RefreshIsolation_") + FGuid::NewGuid().ToString() + TEXT(".json"));
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.AsyncInitialize(true)
			.FavoriteUsageStore(MakeShared<FAnimGenOfflineCharacterFavoriteUsageStore>(UsageFilename));
		FObjectReader Reader(UserState, OriginalUserState);
		// Installed generator plugins must not add retargeter validation to the procedural fixtures.
		const auto IsolateFromInstalledGenerators = [this](SAnimGenOfflineAddCharacterDialog& TargetDialog)
		{
			if (!TargetDialog.ListView)
			{
				AddError(TEXT("Refresh isolation requires a generator list."));
				return false;
			}
			TargetDialog.Items.Reset();
			{
				TGuardValue<bool> ApplyingGuard(TargetDialog.bApplyingCharacterSettings, true);
				TargetDialog.ListView->ClearSelection();
			}
			TargetDialog.SelectedClass.Reset();
			TargetDialog.ConfiguredGeneratorClass.Reset();
			return true;
		};
		if (!IsolateFromInstalledGenerators(*Dialog))
		{
			return false;
		}
		FSlateApplication::Get().AddWindow(Dialog);
		Dialog->StartInitialization();
		Observation->StartTime = FPlatformTime::Seconds();
		const TWeakPtr<SAnimGenOfflineAddCharacterDialog> WeakDialog = Dialog;
		const TWeakPtr<FCharacterRefreshObservation> WeakObservation = Observation;
		Observation->RenderHandle = FSlateApplication::Get().GetRenderer()->OnSlateWindowRendered().AddLambda(
			[WeakDialog, WeakObservation](SWindow& Window)
			{
				const TSharedPtr<SAnimGenOfflineAddCharacterDialog> CurrentDialog = WeakDialog.Pin();
				const TSharedPtr<FCharacterRefreshObservation> CurrentObservation = WeakObservation.Pin();
				if (!CurrentDialog || !CurrentObservation || &Window != CurrentDialog.Get() ||
					CurrentObservation->Phase != 2 || !CurrentDialog->bInitializing)
				{
					return;
				}
				++CurrentObservation->NumBusyFrames;
				bool bFavoritesEnabled = false;
				bool bConfigurationEnabled = true;
				if (!CurrentDialog->FavoriteTileView || !CurrentDialog->ListView || CurrentObservation->OriginalItems.IsEmpty())
				{
					return;
				}
				FindInheritedEnabledState(Window, *CurrentDialog->FavoriteTileView, true, bFavoritesEnabled);
				FindInheritedEnabledState(Window, *CurrentDialog->ListView, true, bConfigurationEnabled);
				CurrentObservation->bFavoritesDimmed |= !bFavoritesEnabled;
				CurrentObservation->bConfigurationDimmed |= !bConfigurationEnabled;
				CurrentObservation->bCardsRebuilt |= CurrentDialog->FavoriteTileView->WidgetFromItem(CurrentObservation->OriginalItems[0]) != CurrentObservation->OriginalRow;
			});
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Dialog, Observation, Settings, IsolateFromInstalledGenerators]()
		{
			const double CurrentTime = FPlatformTime::Seconds();
			if (CurrentTime - Observation->StartTime >= 30.0)
			{
				AddError(TEXT("Refresh isolation timed out."));
				Dialog->CancelInitialization();
				Dialog->RequestDestroyWindow();
				return true;
			}
			if (Observation->Phase == 0)
			{
				if (Dialog->bInitializing)
				{
					return false;
				}
				TestTrue(TEXT("A valid transient mesh can be added before refresh"), Dialog->IsOkEnabled());
				Dialog->FavoriteItems.Reset();
				for (int32 FavoriteIndex = 0; FavoriteIndex < 2; ++FavoriteIndex)
				{
					const TSharedRef<FAnimGenOfflineCharacterFavoriteItem> Favorite = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
					Favorite->Favorite.FavoriteId = FName(*FString::Printf(TEXT("RefreshFavorite%d"), FavoriteIndex));
					Favorite->Favorite.Name = FString::Printf(TEXT("Refresh Favorite %d"), FavoriteIndex);
					Favorite->Favorite.Settings = Settings;
					Favorite->SearchText = Favorite->Favorite.Name;
					Favorite->bUseCachedThumbnailsOnly = true;
					Dialog->FavoriteItems.Add(Favorite);
				}
				Dialog->FilterFavorites(FText::GetEmpty());
				Dialog->SelectedFavorite = Dialog->FavoriteItems[0];
				Dialog->Options.CharacterFavoriteId = Dialog->SelectedFavorite->Favorite.FavoriteId;
				Dialog->FavoriteTileView->SetSelection(Dialog->SelectedFavorite, ESelectInfo::Direct);
				Observation->Phase = 1;
				return false;
			}
			if (Observation->Phase == 1)
			{
				Observation->OriginalRow = Dialog->FavoriteTileView->WidgetFromItem(Dialog->FavoriteItems[0]);
				if (!Observation->OriginalRow)
				{
					return false;
				}
				Observation->OriginalItems = Dialog->FavoriteItems;
				Observation->OriginalScrollOffset = Dialog->FavoriteTileView->GetScrollOffset();
				FSlateApplication::Get().SetKeyboardFocus(Dialog->FavoriteSearchBox);
				TestTrue(TEXT("Search has focus before starting refresh"), Dialog->FavoriteSearchBox->HasKeyboardFocus() || Dialog->FavoriteSearchBox->HasFocusedDescendants());
				Dialog->Options.bSetupLayeredControlRig = true;
				Dialog->RefreshCharacterRigSelection();
				TestTrue(TEXT("Changing Control Rig setup starts validation"), Dialog->bInitializing);
				TestTrue(TEXT("Add stays enabled during validation"), Dialog->IsOkEnabled());
				TestTrue(TEXT("Search retains keyboard focus during validation"), Dialog->FavoriteSearchBox->HasKeyboardFocus() || Dialog->FavoriteSearchBox->HasFocusedDescendants());
				TestFalse(TEXT("Validation permits normal keyboard traversal"), Dialog->OnPreviewKeyDown(FGeometry(),
					FKeyEvent(EKeys::Tab, FModifierKeysState(), 0, false, 0, 0)).IsEventHandled());
				Observation->OriginalSettings = Dialog->CaptureCharacterSettings();
				Dialog->ApplyQueuedInitialization();
				const EAnimGenOfflineCharacterFavoriteSortMode OriginalSort = Dialog->FavoriteSortMode;
				Dialog->SetFavoriteSortMode(EAnimGenOfflineCharacterFavoriteSortMode::MostRecentlyUsed);
				TestTrue(TEXT("An open sort menu cannot mutate favorites during validation"), Dialog->FavoriteSortMode == OriginalSort);
				Observation->PendingHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
					TArray<FSoftObjectPath>{FSoftObjectPath(TEXT("/AnimGenOffline/Tests/PendingRefresh.PendingRefresh"))},
					FStreamableDelegate(), FStreamableManager::DefaultAsyncLoadPriority, false, true);
				if (!Observation->PendingHandle || Observation->PendingHandle->HasLoadCompleted() || Observation->PendingHandle->WasCanceled())
				{
					AddError(TEXT("Refresh observation requires a stalled request."));
					Dialog->CancelInitialization();
					Dialog->RequestDestroyWindow();
					return true;
				}
				Dialog->InitializationLoadHandles.Add(Observation->PendingHandle);
				Observation->RefreshStartTime = CurrentTime;
				Observation->Phase = 2;
				return false;
			}
			if (Observation->Phase == 2)
			{
				if (Observation->NumBusyFrames < 2)
				{
					return false;
				}
				TestFalse(TEXT("Favorites retain their enabled appearance on rendered busy frames"), Observation->bFavoritesDimmed);
				TestFalse(TEXT("Configuration remains interactive during validation"), Observation->bConfigurationDimmed);
				TestFalse(TEXT("Favorite cards are not regenerated while validating"), Observation->bCardsRebuilt);
				TestTrue(TEXT("Favorite mouse input stays usable"), Dialog->CharacterPanelSplitter->GetChildren()->GetChildAt(1)->GetVisibility() == EVisibility::Visible);
				Observation->PendingHandle->CancelHandle();
				Observation->Phase = 3;
				return false;
			}
			if (Dialog->bInitializing)
			{
				return false;
			}
			TestTrue(TEXT("Add becomes available after the refreshed FK validation"), Dialog->IsOkEnabled());
			TestTrue(TEXT("Refreshing settings retains every favorite item"), Dialog->FavoriteItems == Observation->OriginalItems);
			TestTrue(TEXT("Refreshing settings preserves the generated card"), Dialog->FavoriteTileView->WidgetFromItem(Observation->OriginalItems[0]) == Observation->OriginalRow);
			TestEqual(TEXT("Refreshing settings preserves favorite scrolling"), Dialog->FavoriteTileView->GetScrollOffset(), Observation->OriginalScrollOffset);
			TestTrue(TEXT("Refreshing settings preserves selected settings"), Dialog->CaptureCharacterSettings() == Observation->OriginalSettings);
			Dialog->Options.bSetupLayeredControlRig = false;
			Dialog->RefreshCharacterRigSelection();
			const double WarmStartTime = FPlatformTime::Seconds();
			TestFalse(TEXT("A warm disabled-rig refresh finishes in one core tick"), Dialog->TickInitialization(0.0f));
			const double WarmSeconds = FPlatformTime::Seconds() - WarmStartTime;
			TestTrue(TEXT("A warm disabled-rig refresh avoids a progress dialog"), WarmSeconds < 2.0);
			AddInfo(FString::Printf(TEXT("Warm disabled-rig refresh %.3f ms, %d unchanged busy frames"), WarmSeconds * 1000.0, Observation->NumBusyFrames));
			Dialog->CharacterSourceMode = EAnimGenOfflineCharacterSourceMode::Blueprint;
			Dialog->Options.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
			Dialog->Options.ActorClassPath.Reset();
			Dialog->Options.SkeletalMeshPath.Reset();
			Dialog->Options.ControlRigAssetPath.Reset();
			Dialog->Options.bSetupLayeredControlRig = true;
			Dialog->RefreshCharacterRigSelection();
			Dialog->TickInitialization(0.0f);
			TestFalse(TEXT("A blank Blueprint source completes without loading controls"), Dialog->bInitializing);
			TestFalse(TEXT("A blank Blueprint source cannot be added"), Dialog->IsOkEnabled());
			UAnimGenOfflineEditorUserState* MutableUserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
			if (!MutableUserState)
			{
				AddError(TEXT("Source switch coverage requires editor user state."));
				Dialog->CancelInitialization();
				Dialog->RequestDestroyWindow();
				return true;
			}
			TArray<uint8> SavedUserState;
			FObjectWriter UserStateWriter(MutableUserState, SavedUserState);
			const auto RestoreSourceSwitchUserState = ::ScopeExitSupport::FScopeGuardSyntaxSupport() + [MutableUserState, &SavedUserState]()
			{
				FObjectReader UserStateReader(MutableUserState, SavedUserState);
				MutableUserState->SaveConfig();
			};
			const uint64 PreviousRevision = Dialog->InitializationRevision;
			const TSharedPtr<FStreamableHandle> SupersededHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
				TArray<FSoftObjectPath>{FSoftObjectPath(TEXT("/AnimGenOffline/Tests/PendingSuperseded.PendingSuperseded"))},
				FStreamableDelegate(), FStreamableManager::DefaultAsyncLoadPriority, false, true);
			if (!SupersededHandle || SupersededHandle->HasLoadCompleted() || SupersededHandle->WasCanceled())
			{
				AddError(TEXT("Source switching requires a fresh stalled request."));
				Dialog->CancelInitialization();
				Dialog->RequestDestroyWindow();
				return true;
			}
			Dialog->InitializationLoadHandles.Add(SupersededHandle);
			Dialog->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::SkeletalMesh);
			Dialog->SelectCharacterAsset(FAssetData(Observation->Mesh.Get()));
			Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::FK;
			Dialog->Options.ControlRigAssetPath.Reset();
			Dialog->RefreshCharacterRigSelection();
			Dialog->RefreshRetargeterValidation();
			TestTrue(TEXT("Every changed selection invalidates the previous revision"), Dialog->InitializationRevision > PreviousRevision);
			TestTrue(TEXT("The latest selected source can submit Add immediately"), Dialog->IsOkEnabled());
			Dialog->ApplyQueuedInitialization();
			TestTrue(TEXT("Selecting a new source cancels the fresh stalled request"), SupersededHandle->WasCanceled());
			TestTrue(TEXT("Queued source work survives subsequent rig and retargeter edits"), Dialog->InitializationStage == SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadCharacter);
			for (int32 TickIndex = 0; TickIndex < 20 && Dialog->bInitializing; ++TickIndex)
			{
				Dialog->TickInitialization(0.0f);
			}
			TestFalse(TEXT("Latest source validation finishes"), Dialog->bInitializing);
			TestEqual(TEXT("Latest mesh selection wins"), Dialog->Options.SkeletalMeshPath, FSoftObjectPath(Observation->Mesh.Get()));
			TestTrue(TEXT("Latest compatible settings can be added"), Dialog->IsOkEnabled());
			TestFalse(TEXT("Background validation never closes the dialog on source switch"), Dialog->bClosing);
			const TStrongObjectPtr<UBlueprint> BlueprintGuard(FKismetEditorUtilities::CreateBlueprint(
				AAnimGenOfflineCharacterTestActor::StaticClass(), GetTransientPackage(),
				MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), "RefreshDefaultCharacter"), BPTYPE_Normal));
			UBlueprint* Blueprint = BlueprintGuard.Get();
			if (!Blueprint)
			{
				AddError(TEXT("Blueprint defaults source switches require a Blueprint fixture."));
				Dialog->CancelInitialization();
				Dialog->RequestDestroyWindow();
				return true;
			}
			Blueprint->ClearFlags(RF_Public | RF_Standalone);
			Blueprint->SetFlags(RF_Transient);
			FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
			UClass* ActorClass = Blueprint->GeneratedClass.Get();
			AAnimGenOfflineCharacterTestActor* Defaults = ActorClass ? Cast<AAnimGenOfflineCharacterTestActor>(ActorClass->GetDefaultObject()) : nullptr;
			USkeletalMeshComponent* DefaultMainBody = Defaults ? Defaults->MainBody.Get() : nullptr;
			if (!ActorClass || !DefaultMainBody || Blueprint->Status == BS_Error)
			{
				AddError(TEXT("Blueprint defaults source switches require a compiled fixture with MainBody."));
				Dialog->CancelInitialization();
				Dialog->RequestDestroyWindow();
				return true;
			}
			DefaultMainBody->SetSkeletalMeshAsset(Observation->Mesh.Get());
			const TSharedRef<SAnimGenOfflineAddCharacterDialog> SearchDialog = SNew(SAnimGenOfflineAddCharacterDialog)
				.AsyncInitialize(true).FavoriteUsageStore(Dialog->FavoriteUsageStore);
			if (!IsolateFromInstalledGenerators(*SearchDialog))
			{
				Dialog->CancelInitialization();
				Dialog->RequestDestroyWindow();
				return true;
			}
			SearchDialog->FavoriteStore = Dialog->FavoriteStore;
			SearchDialog->BuildFavoriteEnvironment();
			SearchDialog->InitializationStage = SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadCharacter;
			const TSharedRef<FAnimGenOfflineCharacterFavoriteItem> BlueprintFavorite = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
			BlueprintFavorite->Favorite.FavoriteId = "PendingBlueprintFavorite";
			BlueprintFavorite->Favorite.Name = TEXT("Pending Blueprint Character");
			BlueprintFavorite->Favorite.Settings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
			BlueprintFavorite->Favorite.Settings.ActorClassPath = FSoftClassPath(ActorClass);
			BlueprintFavorite->Favorite.Settings.MainMesh.ComponentPath.Add("MainBody");
			BlueprintFavorite->Favorite.Settings.SkeletalMeshPath = FSoftObjectPath(Observation->Mesh.Get());
			BlueprintFavorite->Favorite.Settings.bSetupLayeredControlRig = false;
			BlueprintFavorite->Favorite.Settings.RigSelection = EAnimGenOfflineRigSelection::FK;
			BlueprintFavorite->SearchText = BlueprintFavorite->Favorite.Name;
			SearchDialog->FavoriteItems = {BlueprintFavorite};
			SearchDialog->FilterFavorites(FText::GetEmpty());
			SearchDialog->SelectedFavorite = BlueprintFavorite;
			SearchDialog->Options.CharacterFavoriteId = BlueprintFavorite->Favorite.FavoriteId;
			SearchDialog->ApplyCharacterSettings(BlueprintFavorite->Favorite.Settings);
			SearchDialog->QueueCharacterInitialization(SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadCharacter);
			SearchDialog->ApplyQueuedInitialization();
			SearchDialog->TickInitialization(0.0f);
			const TSharedPtr<FStreamableHandle> PendingFavoriteHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
				TArray<FSoftObjectPath>{FSoftObjectPath(TEXT("/AnimGenOffline/Tests/PendingBlueprintFavorite.PendingBlueprintFavorite"))},
				FStreamableDelegate(), FStreamableManager::DefaultAsyncLoadPriority, false, true);
			if (!PendingFavoriteHandle || PendingFavoriteHandle->HasLoadCompleted() || PendingFavoriteHandle->WasCanceled())
			{
				AddError(TEXT("Pending Blueprint favorite search requires a fresh stalled request."));
				SearchDialog->CancelInitialization();
				Dialog->CancelInitialization();
				Dialog->RequestDestroyWindow();
				return true;
			}
			SearchDialog->InitializationLoadHandles.Add(PendingFavoriteHandle);
			SearchDialog->FavoriteSearchBox->SetText(FText::FromString(TEXT("No Matching Character")));
			SearchDialog->FilterFavorites(SearchDialog->FavoriteSearchBox->GetText());
			TestTrue(TEXT("Favorite search updates while Blueprint initialization is pending"), SearchDialog->FilteredFavoriteItems.IsEmpty());
			SearchDialog->SelectFavorite(nullptr, ESelectInfo::Direct);
			TestFalse(TEXT("The Blueprint card can be deselected while its source job remains pending"), SearchDialog->SelectedFavorite.IsValid());
			SearchDialog->RefreshCharacterRigSelection();
			SearchDialog->RefreshRetargeterValidation();
			TestTrue(TEXT("Settings edits before source application restart the source job"), SearchDialog->QueuedInitializationStage == SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadCharacter);
			TestEqual(TEXT("Search preserves the active Blueprint favorite identity"), SearchDialog->InitialSettingsFavoriteId, BlueprintFavorite->Favorite.FavoriteId);
			TestEqual(TEXT("Search preserves the queued Blueprint favorite identity"), SearchDialog->RememberedFavoriteId, BlueprintFavorite->Favorite.FavoriteId);
			TestFalse(TEXT("Search does not cancel the current Blueprint request"), PendingFavoriteHandle->WasCanceled());
			SearchDialog->ApplyQueuedInitialization();
			TestTrue(TEXT("Settings edits cancel the fresh Blueprint favorite pending request"), PendingFavoriteHandle->WasCanceled());
			for (int32 TickIndex = 0; TickIndex < 32 && SearchDialog->bInitializing; ++TickIndex)
			{
				SearchDialog->TickInitialization(0.0f);
			}
			TestFalse(TEXT("Blueprint initialization completes after search and settings edits"), SearchDialog->bInitializing);
			const TSharedPtr<FAnimGenOfflinePreparedCharacter> SearchPrepared = SearchDialog->Options.PreparedCharacter;
			if (!SearchPrepared)
			{
				AddError(TEXT("Search and settings edits must preserve Blueprint defaults inspection."));
			}
			else
			{
				TestNotNull(TEXT("The Blueprint defaults actor is constructed after search and settings edits"), SearchPrepared->GetActor());
			}
			if (!SearchDialog->IsOkEnabled())
			{
				AddInfo(FString::Printf(TEXT("Searched Blueprint readiness: options=%d environment=%d source=%d initializing=%d closing=%d status=%s validation=%s"),
					SearchDialog->Options.IsValid(), SearchDialog->FavoriteEnvironment.IsValid(), SearchDialog->IsCharacterSourceReady(),
					SearchDialog->bInitializing, SearchDialog->bClosing, *SearchDialog->GetCharacterSourceStatusText().ToString(),
					*SearchDialog->GetCharacterValidationError().ToString()));
			}
			TestTrue(TEXT("The searched Blueprint defaults are ready to add"), SearchDialog->IsOkEnabled());
			SearchDialog->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::SkeletalMesh);
			SearchDialog->SelectCharacterAsset(FAssetData(Observation->Mesh.Get()));
			SearchDialog->Options.bSetupLayeredControlRig = false;
			SearchDialog->Options.RigSelection = EAnimGenOfflineRigSelection::FK;
			SearchDialog->RefreshCharacterRigSelection();
			SearchDialog->ApplyQueuedInitialization();
			if (SearchPrepared)
			{
				TestNull(TEXT("A source switch cancels the old Blueprint defaults actor"), SearchPrepared->GetActor());
			}
			TestTrue(TEXT("A stale preparation tick stops after the Blueprint source switch"),
				SearchDialog->PollCharacterPreparation(FPlatformTime::Seconds(), 0.0f) == EActiveTimerReturnType::Stop);
			for (int32 TickIndex = 0; TickIndex < 32 && SearchDialog->bInitializing; ++TickIndex)
			{
				SearchDialog->TickInitialization(0.0f);
			}
			TestEqual(TEXT("The latest source survives stale preparation callbacks"), SearchDialog->Options.SkeletalMeshPath, FSoftObjectPath(Observation->Mesh.Get()));
			TestTrue(TEXT("The latest source remains ready to add"), SearchDialog->IsOkEnabled());
			SearchDialog->CancelInitialization();
			TestTrue(TEXT("Stale initialization ticks stop after cancel"), SearchDialog->InitializeOnTick(FPlatformTime::Seconds(), 0.0f) == EActiveTimerReturnType::Stop);
			TestTrue(TEXT("Stale preparation callbacks stop after cancel"), SearchDialog->PollCharacterPreparation(FPlatformTime::Seconds(), 0.0f) == EActiveTimerReturnType::Stop);
			TestFalse(TEXT("Cancel disables Add after source replacement"), SearchDialog->IsOkEnabled());
			for (int32 StageIndex = 0; StageIndex < 2; ++StageIndex)
			{
				const TSharedRef<SAnimGenOfflineAddCharacterDialog> BootstrapDialog = SNew(SAnimGenOfflineAddCharacterDialog)
					.AsyncInitialize(true)
					.FavoriteUsageStore(Dialog->FavoriteUsageStore);
				if (!IsolateFromInstalledGenerators(*BootstrapDialog))
				{
					break;
				}
				BootstrapDialog->InitializationStage = StageIndex == 0 ?
					SAnimGenOfflineAddCharacterDialog::EInitializationStage::DiscoverFavorites : SAnimGenOfflineAddCharacterDialog::EInitializationStage::BuildFavorites;
				BootstrapDialog->RememberedCharacterSettings = FAnimGenOfflineCharacterSettings();
				BootstrapDialog->RememberedCharacterSettings.SkeletalMeshPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/StaleBootstrap.StaleBootstrap"));
				BootstrapDialog->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::Blueprint);
				BootstrapDialog->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::SkeletalMesh);
				BootstrapDialog->SelectCharacterAsset(FAssetData(Observation->Mesh.Get()));
				BootstrapDialog->Options.bSetupLayeredControlRig = false;
				BootstrapDialog->Options.RigSelection = EAnimGenOfflineRigSelection::FK;
				BootstrapDialog->RefreshCharacterRigSelection();
				TestTrue(TEXT("The latest bootstrap source can submit Add immediately"), BootstrapDialog->IsOkEnabled());
				for (int32 TickIndex = 0; TickIndex < 32 && BootstrapDialog->bInitializing; ++TickIndex)
				{
					BootstrapDialog->TickInitialization(0.0f);
				}
				TestFalse(TEXT("Bootstrap finishes after a source switch"), BootstrapDialog->bInitializing);
				TestEqual(TEXT("The latest source selection survives favorite discovery and construction"), BootstrapDialog->Options.SkeletalMeshPath, FSoftObjectPath(Observation->Mesh.Get()));
				TestTrue(TEXT("The latest bootstrap source is ready to add"), BootstrapDialog->IsOkEnabled());
				BootstrapDialog->CancelInitialization();
			}

			Dialog->CancelInitialization();
			Dialog->RequestDestroyWindow();
			return true;
		}));
		return true;
	}

}

#endif
