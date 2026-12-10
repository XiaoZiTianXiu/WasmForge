// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineCharacterFavorite.h"
#include "AnimGenOfflineFavoriteThumbnailLoader.h"
#include "HAL/PlatformProcess.h"
#include "Serialization/Archive.h"
#include "ThumbnailExternalCache.h"
#include "AnimGenOfflineCharacterRigSelection.h"
#include "AnimGenOfflineMenuActions.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRegistry.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "Tests/AnimGenOfflineDrawSplineTest.h"
#include "ControlRigAssetReference.h"
#include "ControlRigRuntimeAsset.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "SkinnedAssetCompiler.h"
#include "Engine/Texture2D.h"
#include "Modules/ModuleManager.h"
#include "ISequencer.h"
#include "AnimGenOfflineCharacterFavoriteAsset.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetDataTagMap.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericWindow.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Layout/SlateRect.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "AnimGenOfflineCharacterFavoriteStore.h"
#include "AnimGenOfflineCharacterFavoriteUsageStore.h"
#include "Misc/FileHelper.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "Containers/Set.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "HAL/IConsoleManager.h"
#include "Input/HittestGrid.h"
#include "Layout/Children.h"
#include "Rendering/DrawElements.h"
#include "Rendering/DrawElementTypes.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "Types/PaintArgs.h"
#include "Widgets/Images/SImage.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AutomationTest.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "Misc/ObjectThumbnail.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SWindow.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Text/STextBlock.h"
#include "ObjectTools.h"

namespace UE::AnimGenOffline::CharacterFavoriteTests
{
	class FScopedCharacterFavoriteUserState
	{
	public:
		FScopedCharacterFavoriteUserState()
		{
			FObjectWriter Snapshot(GetMutableDefault<UAnimGenOfflineEditorUserState>(), SavedState, false, false, false);
		}

		~FScopedCharacterFavoriteUserState()
		{
			UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
			FObjectReader Restore(UserState, SavedState);
			UserState->SaveConfig();
		}

	private:
		TArray<uint8> SavedState;
	};

	class FScopedCharacterFavoriteUsageStore
	{
	public:
		FScopedCharacterFavoriteUsageStore()
			: Filename(FPaths::CreateTempFilename(*(FPaths::ProjectIntermediateDir() / TEXT("AnimGenOffline/Tests")), TEXT("FavoriteUsage"), TEXT(".json")))
			, Store(MakeShared<FAnimGenOfflineCharacterFavoriteUsageStore>(Filename))
		{
		}

		~FScopedCharacterFavoriteUsageStore()
		{
			IFileManager::Get().Delete(*Filename, false);
			TArray<FString> MigratedFiles;
			IFileManager::Get().FindFiles(MigratedFiles, *(Filename + TEXT(".*.migrated")), true, false);
			for (const FString& MigratedFile : MigratedFiles)
			{
				IFileManager::Get().Delete(*(FPaths::GetPath(Filename) / MigratedFile));
			}
		}

		FString Filename;
		TSharedRef<FAnimGenOfflineCharacterFavoriteUsageStore> Store;
	};

	static FAnimGenOfflineCharacterFavorite MakeFavorite(const TCHAR* Name)
	{
		FAnimGenOfflineCharacterFavorite Favorite;
		Favorite.FavoriteId = FName(*FGuid::NewGuid().ToString(EGuidFormats::Digits));
		Favorite.Name = Name;
		Favorite.Settings.PoseGeneratorClass = FSoftClassPath(TEXT("/Script/AnimGenOfflineRuntime.AnimGenOfflinePoseGenerator"));
		Favorite.Settings.SkeletalMeshPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/FirstMesh.FirstMesh"));
		Favorite.Settings.ControlRigAssetPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/FirstRig.FirstRig"));
		return Favorite;
	}

}

// 1. Save last-used character settings with each completeness filter state and sort mode.
// 2. Read the config from disk and reload editor state to verify that every setting survives reopening.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteConfigTest, "Animation.AnimGenOffline.Core.CharacterFavorites.LastUsedConfigRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCharacterFavoriteConfigTest::RunTest(const FString& Parameters)
{
	FAnimGenOfflineCharacterSettings LastSettings = UE::AnimGenOffline::CharacterFavoriteTests::MakeFavorite(TEXT("Last Used Values")).Settings;
	LastSettings.PoseGeneratorClass.Reset();
	LastSettings.bCreateSpline = false;
	LastSettings.bAddTransformTrack = false;
	LastSettings.bSetupLayeredControlRig = true;
	const TStrongObjectPtr<UAnimGenOfflineEditorUserState> State(NewObject<UAnimGenOfflineEditorUserState>());
	State->SetLastCharacterSettings(LastSettings);
	const FString ConfigFilename = FConfigCacheIni::NormalizeConfigIniPath(FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("CharacterFavoriteTest"), TEXT(".ini")));
	ON_SCOPE_EXIT
	{
		IFileManager::Get().Delete(*ConfigFilename);
	};
	const bool FilterStates[] = {true, false};
	const EAnimGenOfflineCharacterFavoriteSortMode SortModes[] =
	{
		EAnimGenOfflineCharacterFavoriteSortMode::Name,
		EAnimGenOfflineCharacterFavoriteSortMode::PoseGenerator,
		EAnimGenOfflineCharacterFavoriteSortMode::MostRecentlyUsed
	};
	for (EAnimGenOfflineCharacterFavoriteSortMode SortMode : SortModes)
	{
		State->SetCharacterFavoriteSortMode(SortMode);
		for (bool bHideIncomplete : FilterStates)
		{
			State->SetHideIncompleteCharacterFavorites(bHideIncomplete);
			FConfigCacheIni WriteCache(EConfigCacheType::DiskBacked);
			State->SaveConfig(CPF_Config, *ConfigFilename, &WriteCache, false);
			WriteCache.Flush(true, *ConfigFilename);
			FConfigFile DiskFile;
			DiskFile.Read(ConfigFilename);
			bool bSavedFilter = !bHideIncomplete;
			if (!TestTrue(TEXT("The saved filter exists on disk"), DiskFile.GetBool(*State->GetClass()->GetPathName(), TEXT("bHideIncompleteCharacterFavorites"), bSavedFilter)))
			{
				return false;
			}
			TestEqual(TEXT("The on-disk filter matches the chosen value"), bSavedFilter, bHideIncomplete);
			const TStrongObjectPtr<UAnimGenOfflineEditorUserState> ReloadedState(NewObject<UAnimGenOfflineEditorUserState>());
			UObject::FLoadConfigParams LoadParams;
			LoadParams.OverrideFile_NoThreadSafety = &DiskFile;
			ReloadedState->LoadConfig(LoadParams);
			TestTrue(TEXT("Last used values survive reload"), ReloadedState->GetLastCharacterSettings() == LastSettings);
			TestEqual(TEXT("Both incomplete-favorite filter states survive reopening"),
				ReloadedState->ShouldHideIncompleteCharacterFavorites(), bHideIncomplete);
			TestTrue(TEXT("The selected sort mode survives reopening"), ReloadedState->GetCharacterFavoriteSortMode() == SortMode);
		}
	}
	return true;
}

namespace UE::AnimGenOffline
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflinePoseGeneratorSelectionTest, "Animation.AnimGenOffline.Core.CharacterFavorites.RequiredPoseGenerator",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflinePoseGeneratorSelectionTest::RunTest(const FString& Parameters)
	{
		FAnimGenOfflineRegistry IsolatedRegistry;
		TestFalse(TEXT("An unregistered generator has no editor factory"),
			IsolatedRegistry.HasPoseGeneratorFactory(UAnimGenOfflineRegressionGenerator::StaticClass()));
		IsolatedRegistry.RegisterPoseGenerator(UAnimGenOfflinePoseGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
		TestTrue(TEXT("A derived generator inherits its registered base factory"),
			IsolatedRegistry.HasPoseGeneratorFactory(UAnimGenOfflineRegressionGenerator::StaticClass()));
		TestFalse(TEXT("Unrelated classes have no generator factory"), IsolatedRegistry.HasPoseGeneratorFactory(UObject::StaticClass()));
		TestFalse(TEXT("A null class has no generator factory"), IsolatedRegistry.HasPoseGeneratorFactory(nullptr));
		FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
		const bool bHadRegressionFactory = Registry.HasPoseGeneratorFactory(UAnimGenOfflineRegressionGenerator::StaticClass());
		const bool bHadSplineFactory = Registry.HasPoseGeneratorFactory(UAnimGenOfflineDrawSplineTestGenerator::StaticClass());
		if (!bHadRegressionFactory)
		{
			Registry.RegisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
		}
		if (!bHadSplineFactory)
		{
			Registry.RegisterPoseGenerator(UAnimGenOfflineDrawSplineTestGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
		}
		ON_SCOPE_EXIT
		{
			if (!bHadRegressionFactory)
			{
				Registry.UnregisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass());
			}
			if (!bHadSplineFactory)
			{
				Registry.UnregisterPoseGenerator(UAnimGenOfflineDrawSplineTestGenerator::StaticClass());
			}
		};
		const TStrongObjectPtr<USkeletalMesh> Mesh(NewObject<USkeletalMesh>(GetTransientPackage()));
		FAnimGenOfflineCharacterSettings Settings;
		Settings.Source = EAnimGenOfflineCharacterSource::SkeletalMesh;
		Settings.SkeletalMeshPath = FSoftObjectPath(Mesh.Get());
		Settings.PoseGeneratorClass = FSoftClassPath(UAnimGenOfflineRegressionGenerator::StaticClass());
		Settings.bSetupLayeredControlRig = false;
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog).AsyncInitialize(true);
		if (!Dialog->ListView)
		{
			AddError(TEXT("The dialog needs a generator list."));
			return false;
		}
		TGuardValue<bool> InitializationGuard(Dialog->bAdvancingInitialization, true);
		Dialog->Items.Reset();
		Dialog->ApplyCharacterSettings(Settings);
		TestTrue(TEXT("No registered generators leaves the picker empty"), Dialog->ListView->GetSelectedItems().IsEmpty());
		TestNull(TEXT("A saved class is not used when no generators are available"), Dialog->GetSelectedClass().Get());
		TestTrue(TEXT("A character can be added with no generators available"), Dialog->IsOkEnabled());
		bool bAddRequested = false;
		Dialog->OnAddCharacter.BindLambda([this, &bAddRequested](const FAnimGenOfflineAddCharacterOptions& Options)
			{
				bAddRequested = true;
				TestNull(TEXT("Adding without registered generators passes no generator"), Options.PoseGeneratorClass.Get());
				return false;
			});
		Dialog->OnOkClicked();
		Dialog->OnAddCharacter.Unbind();
		TestTrue(TEXT("The add action dispatches a character without a generator"), bAddRequested);

		const TSharedRef<FAnimGenOfflineGeneratorPickerItem> FirstGenerator = MakeShared<FAnimGenOfflineGeneratorPickerItem>();
		FirstGenerator->GeneratorClass = UAnimGenOfflineRegressionGenerator::StaticClass();
		FirstGenerator->SkeletalMeshPath = Settings.SkeletalMeshPath;
		FirstGenerator->Priority = 1;
		Dialog->Items.Add(FirstGenerator);
		Settings.PoseGeneratorClass.Reset();
		Dialog->ApplyCharacterSettings(Settings);
		TestTrue(TEXT("A single generator is selected when saved settings have none"), Dialog->ListView->IsItemSelected(FirstGenerator));
		const FGeometry ListGeometry = FGeometry::MakeRoot(FVector2f(300.0f, 100.0f), FSlateLayoutTransform());
		const FPointerEvent BackgroundClick(0, FVector2D(250.0f, 90.0f), FVector2D(250.0f, 90.0f),
			TSet<FKey>{EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		Dialog->ListView->OnMouseButtonDown(ListGeometry, BackgroundClick);
		TestTrue(TEXT("Clicking empty picker space keeps the only generator selected"), Dialog->ListView->IsItemSelected(FirstGenerator));
		Dialog->ListView->ClearSelection();
		TestTrue(TEXT("Clearing the picker restores the only generator"), Dialog->ListView->IsItemSelected(FirstGenerator));
		TestTrue(TEXT("Restoring the generator preserves character settings"), Dialog->Options.SkeletalMeshPath == Settings.SkeletalMeshPath);

		const TSharedRef<FAnimGenOfflineGeneratorPickerItem> SecondGenerator = MakeShared<FAnimGenOfflineGeneratorPickerItem>();
		SecondGenerator->GeneratorClass = UAnimGenOfflineDrawSplineTestGenerator::StaticClass();
		SecondGenerator->SkeletalMeshPath = Settings.SkeletalMeshPath;
		SecondGenerator->Priority = 2;
		Dialog->Items.Add(SecondGenerator);
		Dialog->ApplyCharacterSettings(Settings);
		TestTrue(TEXT("Empty saved selection uses the highest priority generator"), Dialog->ListView->IsItemSelected(SecondGenerator));
		Dialog->ListView->SetSelection(FirstGenerator, ESelectInfo::OnMouseClick);
		Dialog->ListView->ClearSelection();
		TestTrue(TEXT("Multiple generators retain the user's selected generator"), Dialog->ListView->IsItemSelected(FirstGenerator));
		TestEqual(TEXT("Exactly one generator remains selected"), Dialog->ListView->GetNumItemsSelected(), 1);
		Settings.ForwardRetargeterPath = FSoftObjectPath(TEXT("/Script/MissingPlugin.ForwardRetargeter"));
		Settings.ReverseRetargeterPath = FSoftObjectPath(TEXT("/Script/MissingPlugin.ReverseRetargeter"));
		Settings.PoseGeneratorClass = FSoftClassPath(FirstGenerator->GeneratorClass.Get());
		Dialog->ApplyCharacterSettings(Settings);
		TestTrue(TEXT("A saved available generator takes precedence over priority"), Dialog->ListView->IsItemSelected(FirstGenerator));
		TestEqual(TEXT("The saved generator retains its forward override"), Dialog->Options.ForwardRetargeterPath, Settings.ForwardRetargeterPath);
		TestEqual(TEXT("The saved generator retains its reverse override"), Dialog->Options.ReverseRetargeterPath, Settings.ReverseRetargeterPath);
		Dialog->SelectedClass.Reset();
		TestEqual(TEXT("An expired weak selection resolves its configured class"), Dialog->GetSelectedClass().Get(), FirstGenerator->GeneratorClass.Get());
		Settings.PoseGeneratorClass.Reset();
		Dialog->ApplyCharacterSettings(Settings);
		TestTrue(TEXT("A generatorless favorite selects an available generator"), Dialog->ListView->IsItemSelected(SecondGenerator));
		TestTrue(TEXT("A newly assigned generator clears old forward overrides"), Dialog->Options.ForwardRetargeterPath.IsNull());
		TestTrue(TEXT("A newly assigned generator clears old reverse overrides"), Dialog->Options.ReverseRetargeterPath.IsNull());
		Settings.PoseGeneratorClass = FSoftClassPath(TEXT("/Script/MissingPlugin.MissingGenerator"));
		Dialog->ApplyCharacterSettings(Settings);
		TestTrue(TEXT("An unavailable saved generator uses an available replacement"), Dialog->ListView->IsItemSelected(SecondGenerator));
		TestTrue(TEXT("A replacement clears the forward override"), Dialog->Options.ForwardRetargeterPath.IsNull());
		TestTrue(TEXT("A replacement clears the reverse override"), Dialog->Options.ReverseRetargeterPath.IsNull());
		Dialog->RememberedCharacterSettings = Settings;
		Dialog->FavoriteStore.Reset();
		Dialog->bInitializing = true;
		Dialog->InitializationStage = SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadCharacter;
		Dialog->InitializeOnTick(FPlatformTime::Seconds(), 0.0f);
		TestEqual(TEXT("Async loading uses the replacement generator"), Dialog->InitialCharacterSettings.PoseGeneratorClass,
			FSoftClassPath(SecondGenerator->GeneratorClass.Get()));
		TestFalse(TEXT("Async loading does not request the unavailable saved generator"), Dialog->RequiredInitializationPaths.Contains(Settings.PoseGeneratorClass));
		TestTrue(TEXT("Async loading preserves the character source"), Dialog->RequiredInitializationPaths.Contains(Settings.SkeletalMeshPath));
		TestTrue(TEXT("Async loading clears incompatible overrides"), Dialog->InitialCharacterSettings.ForwardRetargeterPath.IsNull() &&
			Dialog->InitialCharacterSettings.ReverseRetargeterPath.IsNull());
		Dialog->Items.Reset();
		Dialog->ApplyCharacterSettings(Settings);
		TestTrue(TEXT("An empty registry clears the previous selection"), Dialog->ListView->GetSelectedItems().IsEmpty());
		TestTrue(TEXT("An empty registry still permits adding a character"), Dialog->IsOkEnabled());
		const FAnimGenOfflineCharacterSettings PreservedSettings = Dialog->CaptureCharacterSettings();
		TestEqual(TEXT("An empty registry preserves the favorite's saved generator"), PreservedSettings.PoseGeneratorClass, Settings.PoseGeneratorClass);
		TestEqual(TEXT("An empty registry preserves the favorite's forward override"), PreservedSettings.ForwardRetargeterPath, Settings.ForwardRetargeterPath);
		TestEqual(TEXT("An empty registry preserves the favorite's reverse override"), PreservedSettings.ReverseRetargeterPath, Settings.ReverseRetargeterPath);
		Dialog->InitializationStage = SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadCharacter;
		Dialog->InitializeOnTick(FPlatformTime::Seconds(), 0.0f);
		TestFalse(TEXT("An empty registry does not load the unavailable saved generator"), Dialog->RequiredInitializationPaths.Contains(Settings.PoseGeneratorClass));
		TestEqual(TEXT("Async initialization preserves the unavailable generator setting"), Dialog->InitialCharacterSettings.PoseGeneratorClass, Settings.PoseGeneratorClass);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineFavoriteThumbnailProgressTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.ThumbnailProgress",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineFavoriteThumbnailProgressTest::RunTest(const FString& Parameters)
	{
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog).AsyncInitialize(true);
		Dialog->bInitializing = false;
		Dialog->FavoriteItems.Reset();
		Dialog->FilteredFavoriteItems.Reset();
		TestTrue(TEXT("An idle favorites pane hides its spinner"), Dialog->GetFavoriteProgressVisibility() == EVisibility::Collapsed);
		Dialog->PendingThumbnailItems.Add(TWeakPtr<FAnimGenOfflineCharacterFavoriteItem>());
		TestTrue(TEXT("Expired thumbnail requests do not show activity"), Dialog->GetFavoriteProgressVisibility() == EVisibility::Collapsed);
		TestTrue(TEXT("Expired pending requests stop the thumbnail timer"), Dialog->LoadFavoriteThumbnailOnTick(0.0, 0.0f) == EActiveTimerReturnType::Stop);

		const TSharedRef<FAnimGenOfflineCharacterFavoriteItem> Item = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
		Dialog->FavoriteItems.Add(Item);
		Dialog->FilteredFavoriteItems.Add(Item);
		Dialog->PendingThumbnailItems.Add(Item);
		TestTrue(TEXT("A visible queued thumbnail shows activity"), Dialog->GetFavoriteProgressVisibility() == EVisibility::HitTestInvisible);
		Item->CapturedThumbnailBrush = MakeShared<FSlateBrush>();
		TestTrue(TEXT("An already displayed thumbnail does not keep the spinner active"), Dialog->GetFavoriteProgressVisibility() == EVisibility::Collapsed);
		TestTrue(TEXT("Completed pending thumbnails stop the timer"), Dialog->LoadFavoriteThumbnailOnTick(0.0, 0.0f) == EActiveTimerReturnType::Stop);
		Item->CapturedThumbnailBrush.Reset();

		const TStrongObjectPtr<USkeletalMesh> Mesh(NewObject<USkeletalMesh>(GetTransientPackage()));
		const FSoftObjectPath MeshPath(Mesh.Get());
		Item->ThumbnailLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
			TArray<FSoftObjectPath>{MeshPath}, FStreamableDelegate(), FStreamableManager::DefaultAsyncLoadPriority, false, true);
		if (!Item->ThumbnailLoadHandle)
		{
			AddError(TEXT("The cancellation check needs a stalled thumbnail handle."));
			return false;
		}
		Dialog->ActiveThumbnailItems.Add(Item);
		TestTrue(TEXT("A pending texture transfer shows activity"), Dialog->GetFavoriteProgressVisibility() == EVisibility::HitTestInvisible);
		Item->ThumbnailLoadHandle->CancelHandle();
		TestTrue(TEXT("A canceled texture transfer hides activity before the next tick"), Dialog->GetFavoriteProgressVisibility() == EVisibility::Collapsed);
		TestTrue(TEXT("Canceled texture handles drain and stop the timer"), Dialog->LoadFavoriteThumbnailOnTick(0.0, 0.0f) == EActiveTimerReturnType::Stop);
		TestFalse(TEXT("Canceled texture handles are released"), Item->ThumbnailLoadHandle.IsValid());

		IConsoleVariable* DelayFrames = IConsoleManager::Get().FindConsoleVariable(TEXT("s.StreamableDelegateDelayFrames"));
		if (!DelayFrames)
		{
			AddError(TEXT("The completion check needs the streamable delegate delay setting."));
			return false;
		}
		const int32 PreviousDelay = DelayFrames->GetInt();
		DelayFrames->SetWithCurrentPriority(2);
		ON_SCOPE_EXIT
		{
			DelayFrames->SetWithCurrentPriority(PreviousDelay);
		};
		const TWeakPtr<FAnimGenOfflineCharacterFavoriteItem> WeakItem = Item;
		Item->ThumbnailLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
			TArray<FSoftObjectPath>{MeshPath}, FStreamableDelegate::CreateLambda([WeakItem]()
			{
				const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> LoadedItem = WeakItem.Pin();
				if (!LoadedItem)
				{
					return;
				}
				LoadedItem->CapturedThumbnailBrush = MakeShared<FSlateBrush>();
				LoadedItem->ThumbnailLoadHandle.Reset();
			}), FStreamableManager::DefaultAsyncLoadPriority, false, true);
		if (!Item->ThumbnailLoadHandle)
		{
			AddError(TEXT("The completion check needs a stalled thumbnail handle."));
			return false;
		}
		Item->ThumbnailLoadHandle->StartStalledHandle();
		if (!Item->ThumbnailLoadHandle)
		{
			AddError(TEXT("The completion callback must be deferred."));
			return false;
		}
		TestTrue(TEXT("The in-memory source is already loaded"), Item->ThumbnailLoadHandle->HasLoadCompleted());
		Dialog->ActiveThumbnailItems.Add(Item);
		TestTrue(TEXT("A completed texture transfer hides activity before the next tick"), Dialog->GetFavoriteProgressVisibility() == EVisibility::Collapsed);
		TestTrue(TEXT("A delayed callback keeps Slate awake"), Dialog->LoadFavoriteThumbnailOnTick(0.0, 0.0f) == EActiveTimerReturnType::Continue);
		TestTrue(TEXT("The completed handle stays tracked until its callback"), Item->ThumbnailLoadHandle.IsValid());
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Dialog, Item, Mesh, Deadline]()
		{
			if (Item->ThumbnailLoadHandle && FPlatformTime::Seconds() < Deadline)
			{
				return false;
			}
			TestFalse(TEXT("The real deferred callback releases the handle"), Item->ThumbnailLoadHandle.IsValid());
			TestTrue(TEXT("The deferred callback assigns the thumbnail"), Item->CapturedThumbnailBrush.IsValid());
			TestTrue(TEXT("Delivered thumbnails stop the timer"), Dialog->LoadFavoriteThumbnailOnTick(0.0, 0.0f) == EActiveTimerReturnType::Stop);
			TestTrue(TEXT("All thumbnail work has drained"), Dialog->PendingThumbnailItems.IsEmpty() && Dialog->ActiveThumbnailItems.IsEmpty());
			return true;
		}));
		return true;
	}

	// 1. Open the dialog, restore last-used settings, and select favorites with custom or stored mesh thumbnails.
	// 2. Change character settings and verify selection, dirty state, update eligibility, thumbnail layers, and default protection.
	// 3. Repair incomplete favorites and verify optional dependencies are retained while Add requires an explicit mesh selection.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteDialogTest, "Animation.AnimGenOffline.Core.CharacterFavorites.DialogState",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterFavoriteDialogTest::RunTest(const FString& Parameters)
	{
		AddExpectedMessagePlain(TEXT("Failed to find object 'Object /AnimGenOffline/Tests/Characters/"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

		using namespace CharacterFavoriteTests;

		// Applying character settings saves the source mode to the editor user state, which belongs to the user.
		const FScopedCharacterFavoriteUserState RestoreUserState;
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog);
		TestFalse(TEXT("Dialog opens without an active favorite"), Dialog->SelectedFavorite.IsValid());
		TestTrue(TEXT("No favorite is highlighted on open"), Dialog->FavoriteTileView->GetSelectedItems().IsEmpty());
		TestFalse(TEXT("Update is disabled with no selected favorite"), Dialog->CanUpdateFavorite());

		FObjectThumbnail CapturedThumbnail;
		CapturedThumbnail.SetImageSize(2, 2);
		TArray<uint8>& CapturedImageData = CapturedThumbnail.AccessImageData();
		CapturedImageData.AddUninitialized(4 * sizeof(FColor));
		const FColor CapturedPixels[] = {FColor::Red, FColor::Green, FColor::Blue, FColor::White};
		FMemory::Memcpy(CapturedImageData.GetData(), CapturedPixels, sizeof(CapturedPixels));
		TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> CapturedThumbnailItem =
			MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
		SAnimGenOfflineAddCharacterDialog::CreateCapturedThumbnailBrush(*CapturedThumbnailItem, CapturedThumbnail);
		TestTrue(TEXT("A stored custom thumbnail creates a direct Slate brush"),
			CapturedThumbnailItem->CapturedThumbnailBrush.IsValid());
		TestTrue(TEXT("The direct thumbnail brush retains its texture"),
			CapturedThumbnailItem->CapturedThumbnailTexture.IsValid());
		TestTrue(TEXT("A custom thumbnail tile does not require an asset thumbnail"),
			Dialog->OnGenerateFavoriteTile(CapturedThumbnailItem, Dialog->FavoriteTileView.ToSharedRef())->GetContent().IsValid());

		FAnimGenOfflineCharacterFavoriteItem MeshThumbnailItem;
		TestTrue(TEXT("The UEFN mesh provides its stored Content Browser thumbnail"),
			SAnimGenOfflineAddCharacterDialog::CreateThumbnailBrushFromAsset(
				MeshThumbnailItem,
				FSoftObjectPath(Tests::TestAssetPaths::UEFNMannequinMesh)));
		TestTrue(TEXT("The stored mesh thumbnail creates a direct Slate brush"),
			MeshThumbnailItem.CapturedThumbnailBrush.IsValid());

		FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
		const bool bRegisterTestFactory = Dialog->Items.IsEmpty() && !Registry.HasPoseGeneratorFactory(UAnimGenOfflineRegressionGenerator::StaticClass());
		if (bRegisterTestFactory)
		{
			Registry.RegisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
		}
		ON_SCOPE_EXIT
		{
			if (bRegisterTestFactory)
			{
				Registry.UnregisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass());
			}
		};
		if (Dialog->Items.IsEmpty())
		{
			TSharedPtr<FAnimGenOfflineGeneratorPickerItem> Generator = MakeShared<FAnimGenOfflineGeneratorPickerItem>();
			Generator->GeneratorClass = UAnimGenOfflineRegressionGenerator::StaticClass();
			Generator->DisplayName = TEXT("Test Generator");
			Dialog->Items.Add(MoveTemp(Generator));
		}
		TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> First = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
		First->Favorite = MakeFavorite(TEXT("First Character"));
		First->Favorite.Settings.PoseGeneratorClass = FSoftClassPath(Dialog->Items[0]->GeneratorClass.Get());
		First->Favorite.Settings.ForwardRetargeterPath =
			FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/RTG_FirstForward.RTG_FirstForward"));
		First->Favorite.Settings.ReverseRetargeterPath =
			FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/RTG_FirstReverse.RTG_FirstReverse"));
		First->bIsPluginDefault = true;
		TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Second = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
		Second->Favorite = MakeFavorite(TEXT("Second Character"));
		Second->Favorite.Settings = First->Favorite.Settings;
		Second->Favorite.Settings.bCreateSpline = false;
		Second->Favorite.Settings.bAddTransformTrack = false;
		Second->Favorite.Settings.bSetupLayeredControlRig = true;
		Second->Favorite.Settings.ControlRigAssetPath.Reset();
		Second->Favorite.Settings.ForwardRetargeterPath.Reset();
		Second->Favorite.Settings.ReverseRetargeterPath.Reset();
		const FAnimGenOfflineCharacterSettings FirstSettings = First->Favorite.Settings;
		const FAnimGenOfflineCharacterSettings SecondSettings = Second->Favorite.Settings;
		First->SearchText = First->Favorite.Name;
		Second->SearchText = Second->Favorite.Name;
		Dialog->bHideIncompleteFavorites = false;
		Dialog->FavoriteEnvironment->GeneratorMeshes.Add(FirstSettings.PoseGeneratorClass, FirstSettings.SkeletalMeshPath);
		const FSoftObjectPath MissingMesh(TEXT("/AnimGenOffline/Tests/Characters/MissingMesh.MissingMesh"));
		Dialog->FavoriteEnvironment->IsAssetAvailable = [MissingMesh](const FSoftObjectPath& Path, bool bSkeletalMesh)
			{
				return Path != MissingMesh;
			};
		Dialog->FavoriteEnvironment->IsRetargeterAvailable = [](const FSoftObjectPath&)
			{
				return true;
			};
		Dialog->FavoriteItems.Add(First);
		Dialog->FavoriteItems.Add(Second);
		Dialog->FilteredFavoriteItems.Add(First);
		Dialog->FilteredFavoriteItems.Add(Second);

		Dialog->ApplyCharacterSettings(SecondSettings);
		TestTrue(TEXT("Last used values can be restored without selecting a favorite"), Dialog->CaptureCharacterSettings() == SecondSettings);
		TestFalse(TEXT("Restoring last used values does not enable Update"), Dialog->CanUpdateFavorite());
		Dialog->Options.bCreateSpline = !SecondSettings.bCreateSpline;
		TestFalse(TEXT("Editing without a selected favorite keeps Update disabled"), Dialog->CanUpdateFavorite());

		Dialog->FavoriteTileView->SetSelection(First);
		TestTrue(TEXT("Selecting a favorite restores its entire configuration"), Dialog->CaptureCharacterSettings() == FirstSettings);
		TestFalse(TEXT("Selecting a favorite starts clean"), Dialog->CanUpdateFavorite());
		const TSharedRef<ITableRow> TileRow = Dialog->OnGenerateFavoriteTile(First, Dialog->FavoriteTileView.ToSharedRef());
		const TSharedPtr<SWidget> TileContent = TileRow->GetContent();
		if (!TestTrue(TEXT("Favorite card uses an overlay"), TileContent.IsValid() && TileContent->GetType() == FName("SOverlay")))
		{
			return false;
		}
		FChildren* Layers = TileContent->GetChildren();
		if (!TestEqual(TEXT("Content and outline occupy separate layers"), Layers->Num(), 2))
		{
			return false;
		}
		const TSharedRef<SWidget> TopLayer = Layers->GetChildAt(Layers->Num() - 1);
		if (!TestEqual(TEXT("The outline is the final card layer"), TopLayer->GetType(), FName("SImage")))
		{
			return false;
		}
		TileContent->SlatePrepass(1.0f);
		const TSharedRef<SImage> Outline = StaticCastSharedRef<SImage>(TopLayer);
		TestTrue(TEXT("The outline cannot intercept favorite clicks"), Outline->GetVisibility() == EVisibility::HitTestInvisible);
		const FSlateBrush* OutlineBrush = Outline->GetImage();
		if (!TestNotNull(TEXT("The outline has a brush"), OutlineBrush) || !OutlineBrush)
		{
			return false;
		}
		TestTrue(TEXT("The outline preserves the rounded corners"), OutlineBrush->DrawAs == ESlateBrushDrawType::RoundedBox);
		TestEqual(TEXT("The outline has a transparent center"), OutlineBrush->GetTint(FWidgetStyle()).A, 0.0f);
		TestEqual(TEXT("The border keeps its three pixel width"), OutlineBrush->OutlineSettings.Width, 3.0f);
		TestTrue(TEXT("The selected outline is green"), OutlineBrush->OutlineSettings.Color.GetSpecifiedColor().Equals(FLinearColor(0.08f, 0.8f, 0.3f)));

		Dialog->Options.bCreateSpline = !FirstSettings.bCreateSpline;
		TestTrue(TEXT("Spline edits enable Update for a plugin default"), Dialog->CanUpdateFavorite());
		Dialog->Options.bCreateSpline = FirstSettings.bCreateSpline;
		TestFalse(TEXT("Restoring the checkbox disables Update"), Dialog->CanUpdateFavorite());
		Dialog->Options.bAddTransformTrack = !FirstSettings.bAddTransformTrack;
		TestTrue(TEXT("Transform track edits enable Update"), Dialog->CanUpdateFavorite());
		Dialog->Options.bAddTransformTrack = FirstSettings.bAddTransformTrack;
		Dialog->Options.bSetupLayeredControlRig = !FirstSettings.bSetupLayeredControlRig;
		TestTrue(TEXT("Control rig checkbox edits enable Update"), Dialog->CanUpdateFavorite());
		Dialog->Options.bSetupLayeredControlRig = FirstSettings.bSetupLayeredControlRig;
		Dialog->Options.SkeletalMeshPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/EditedMesh.EditedMesh"));
		TestTrue(TEXT("Mesh edits enable Update"), Dialog->CanUpdateFavorite());
		Dialog->Options.SkeletalMeshPath = FirstSettings.SkeletalMeshPath;
		Dialog->Options.ControlRigAssetPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/EditedRig.EditedRig"));
		TestTrue(TEXT("Rig asset edits enable Update"), Dialog->CanUpdateFavorite());
		Dialog->Options.ControlRigAssetPath = FirstSettings.ControlRigAssetPath;
		Dialog->Options.ForwardRetargeterPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/EditedForward.EditedForward"));
		TestTrue(TEXT("Forward retargeter edits enable Update"), Dialog->CanUpdateFavorite());
		Dialog->Options.ForwardRetargeterPath = FirstSettings.ForwardRetargeterPath;
		Dialog->Options.ReverseRetargeterPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/EditedReverse.EditedReverse"));
		TestTrue(TEXT("Reverse retargeter edits enable Update"), Dialog->CanUpdateFavorite());
		Dialog->Options.ReverseRetargeterPath = FirstSettings.ReverseRetargeterPath;
		TestFalse(TEXT("Restoring all settings disables Update"), Dialog->CanUpdateFavorite());

		bool bFoundDifferingGenerator = false;
		for (const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& Generator : Dialog->Items)
		{
			if (FSoftClassPath(Generator->GeneratorClass.Get()) != FirstSettings.PoseGeneratorClass)
			{
				Dialog->ListView->SetSelection(Generator, ESelectInfo::OnMouseClick);
				TestTrue(TEXT("Generator edits enable Update"), Dialog->CanUpdateFavorite());
				bFoundDifferingGenerator = true;
				break;
			}
		}
		if (!bFoundDifferingGenerator)
		{
			AddInfo(TEXT("Only the favorite pose generator class is loaded, so no generator edit could be made."));
		}
		Dialog->Options.ControlRigAssetPath.Reset();
		Dialog->FavoriteTileView->SetSelection(Second);
		TestTrue(TEXT("Switching favorites replaces all pending settings"), Dialog->CaptureCharacterSettings() == SecondSettings);
		TestFalse(TEXT("Switching favorites disables Update"), Dialog->CanUpdateFavorite());
		TestTrue(TEXT("Switching favorites leaves the first configuration unchanged"), First->Favorite.Settings == FirstSettings);
		Dialog->FavoriteTileView->SetSelection(First);
		TestTrue(TEXT("Returning to the first favorite restores its saved settings"), Dialog->CaptureCharacterSettings() == FirstSettings);
		TestFalse(TEXT("Returning to a favorite is clean"), Dialog->CanUpdateFavorite());
		const FGeometry GridGeometry = FGeometry::MakeRoot(FVector2f(500.0f, 400.0f), FSlateLayoutTransform());
		const FVector2f ClickPosition(480.0f, 390.0f);
		const TSet<FKey> PressedButtons = { EKeys::LeftMouseButton };
		const FPointerEvent BackgroundClick(0, ClickPosition, ClickPosition, PressedButtons, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		Dialog->ListView->OnMouseButtonDown(GridGeometry, BackgroundClick);
		TestTrue(TEXT("Clicking the generator list does not deselect the favorite"), Dialog->SelectedFavorite == First);
		Dialog->ApplyCharacterSettings(FirstSettings);
		Dialog->Options.ControlRigAssetPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/PendingRig.PendingRig"));
		const FAnimGenOfflineCharacterSettings PendingSettings = Dialog->CaptureCharacterSettings();
		TestTrue(TEXT("Pending changes enable Update before deselection"), Dialog->CanUpdateFavorite());
		const FReply ClickReply = Dialog->FavoriteTileView->OnMouseButtonDown(GridGeometry, BackgroundClick);
		TestTrue(TEXT("Empty grid space handles the click"), ClickReply.IsEventHandled());
		TestTrue(TEXT("The grid clears its selected cells"), Dialog->FavoriteTileView->GetSelectedItems().IsEmpty());
		TestFalse(TEXT("Empty grid clicks clear the active favorite"), Dialog->SelectedFavorite.IsValid());
		TestFalse(TEXT("Deselecting disables Update Favorite"), Dialog->CanUpdateFavorite());
		TestFalse(TEXT("Deselecting disables favorite deletion"), Dialog->CanDeleteFavorite());
		TestTrue(TEXT("Deselecting preserves every pending character setting"), Dialog->CaptureCharacterSettings() == PendingSettings);
		TestTrue(TEXT("The current configuration can still add a character"), Dialog->IsOkEnabled());
		const TSharedRef<ITableRow> UnselectedRow = Dialog->OnGenerateFavoriteTile(First, Dialog->FavoriteTileView.ToSharedRef());
		const TSharedRef<SWidget> UnselectedContent = UnselectedRow->GetContent().ToSharedRef();
		UnselectedContent->SlatePrepass(1.0f);
		FChildren* UnselectedLayers = UnselectedContent->GetChildren();
		if (!TestEqual(TEXT("An unselected card also separates content and outline"), UnselectedLayers->Num(), 2))
		{
			return false;
		}
		const TSharedRef<SWidget> UnselectedTopLayer = UnselectedLayers->GetChildAt(UnselectedLayers->Num() - 1);
		if (!TestEqual(TEXT("The unselected outline is the final card layer"), UnselectedTopLayer->GetType(), FName("SImage")))
		{
			return false;
		}
		const FSlateBrush* UnselectedOutlineBrush = StaticCastSharedRef<SImage>(UnselectedTopLayer)->GetImage();
		if (!TestNotNull(TEXT("The unselected outline has a brush"), UnselectedOutlineBrush) || !UnselectedOutlineBrush)
		{
			return false;
		}
		TestTrue(TEXT("Deselecting removes the green outline"), UnselectedOutlineBrush->OutlineSettings.Color.GetSpecifiedColor().Equals(FLinearColor(0.12f, 0.12f, 0.12f)));
		Dialog->FavoriteTileView->SetSelection(First);
		TestTrue(TEXT("Reselecting reloads the saved configuration"), Dialog->CaptureCharacterSettings() == FirstSettings);
		TestFalse(TEXT("Reselecting starts with Update disabled"), Dialog->CanUpdateFavorite());

		Dialog->OnSelectionChanged(nullptr, ESelectInfo::OnMouseClick);
		TestTrue(TEXT("Attempted generator deselection preserves the saved configuration"), Dialog->CaptureCharacterSettings() == FirstSettings);
		TestFalse(TEXT("Attempted generator deselection leaves the selected favorite unchanged"), Dialog->CanUpdateFavorite());
		Dialog->ApplyCharacterSettings(FirstSettings);
		TestFalse(TEXT("Restoring the generator row leaves nothing to update"), Dialog->CanUpdateFavorite());

		TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Incomplete = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
		Incomplete->Favorite = MakeFavorite(TEXT("Repairable Test Character"));
		Incomplete->Favorite.Settings = FirstSettings;
		Incomplete->Favorite.Settings.SkeletalMeshPath = MissingMesh;
		Incomplete->SearchText = Incomplete->Favorite.Name;
		Incomplete->IncompleteReason = Dialog->FavoriteEnvironment->GetIncompleteReason(Incomplete->Favorite.Settings);
		Incomplete->bIsComplete = false;
		Incomplete->bIsLocalOnly = true;
		Dialog->FavoriteItems.Add(Incomplete);
		const int32 NumStoredItems = Dialog->FavoriteItems.Num();
		Dialog->FilterFavorites(FText::FromString(Incomplete->Favorite.Name));
		TestTrue(TEXT("Incomplete favorites are shown when the filter is off"), Dialog->FilteredFavoriteItems.Contains(Incomplete));
		Dialog->FavoriteTileView->SetSelection(Incomplete);
		TestTrue(TEXT("Incomplete favorite properties can be selected for repair"),
			Dialog->CaptureCharacterSettings() == Incomplete->Favorite.Settings);
		TestFalse(TEXT("Unchanged incomplete favorites do not enable Update"), Dialog->CanUpdateFavorite());
		TestTrue(TEXT("A selected mesh can submit Add before availability is known"), Dialog->IsOkEnabled());
		Dialog->Options.SkeletalMeshPath = FirstSettings.SkeletalMeshPath;
		TestTrue(TEXT("Repairing a missing mesh enables Update"), Dialog->CanUpdateFavorite());
		TestTrue(TEXT("A repaired current configuration can add a character"), Dialog->IsOkEnabled());
		Dialog->bHideIncompleteFavorites = true;
		Dialog->FilterFavorites(FText::FromString(Incomplete->Favorite.Name));
		TestFalse(TEXT("The filter hides incomplete stored favorites"), Dialog->FilteredFavoriteItems.Contains(Incomplete));
		TestFalse(TEXT("Hiding the selected incomplete favorite clears selection"), Dialog->SelectedFavorite.IsValid());
		TestFalse(TEXT("No selected favorite means Update is disabled"), Dialog->CanUpdateFavorite());
		TestEqual(TEXT("Filtering never removes stored entries"), Dialog->FavoriteItems.Num(), NumStoredItems);
		Dialog->bHideIncompleteFavorites = false;
		Dialog->FilterFavorites(FText::FromString(Incomplete->Favorite.Name));
		Dialog->FavoriteTileView->SetSelection(Incomplete);
		Dialog->Options.SkeletalMeshPath = FirstSettings.SkeletalMeshPath;
		Incomplete->Favorite.Settings = Dialog->CaptureCharacterSettings();
		Incomplete->IncompleteReason = Dialog->FavoriteEnvironment->GetIncompleteReason(Incomplete->Favorite.Settings);
		Incomplete->bIsComplete = Incomplete->IncompleteReason.IsEmpty();
		Dialog->bHideIncompleteFavorites = true;
		Dialog->FilterFavorites(FText::FromString(Incomplete->Favorite.Name));
		TestTrue(TEXT("A repaired favorite remains visible with the filter on"), Dialog->FilteredFavoriteItems.Contains(Incomplete));
		TestFalse(TEXT("The updated snapshot clears the dirty state"), Dialog->CanUpdateFavorite());

		TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> MissingGenerator = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
		MissingGenerator->Favorite = MakeFavorite(TEXT("Unavailable Generator"));
		MissingGenerator->Favorite.Settings = FirstSettings;
		MissingGenerator->Favorite.Settings.PoseGeneratorClass = FSoftClassPath(TEXT("/Script/MissingPlugin.MissingGenerator"));
		MissingGenerator->bIsComplete = false;
		Dialog->FavoriteItems.Add(MissingGenerator);
		Dialog->bHideIncompleteFavorites = false;
		Dialog->FilterFavorites(FText::GetEmpty());
		Dialog->FavoriteTileView->SetSelection(MissingGenerator);
		const FSoftClassPath FallbackGeneratorClass(Dialog->GetSelectedClass().Get());
		TestFalse(TEXT("An unavailable generator selects an available replacement"), FallbackGeneratorClass.IsNull());
		Dialog->OnSelectionChanged(nullptr, ESelectInfo::Direct);
		TestTrue(TEXT("A deferred empty list selection retains the replacement generator"), Dialog->CaptureCharacterSettings().PoseGeneratorClass == FallbackGeneratorClass);
		Dialog->Options.SkeletalMeshPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/RepairedMesh.RepairedMesh"));
		TestTrue(TEXT("A mesh repair enables Update after an empty generator callback"), Dialog->CanUpdateFavorite());
		Dialog->Options.ControlRigAssetPath.Reset();
		TestTrue(TEXT("Partial repairs can update a favorite with an unavailable generator"), Dialog->CanUpdateFavorite());
		TestTrue(TEXT("Partial repairs retain the replacement generator"), Dialog->CaptureCharacterSettings().PoseGeneratorClass == FallbackGeneratorClass);
		TestTrue(TEXT("A valid mesh can add a character with the replacement generator"), Dialog->IsOkEnabled());
		const FSoftObjectPath RepairedMesh = Dialog->Options.SkeletalMeshPath;
		Dialog->Options.SkeletalMeshPath.Reset();
		TestFalse(TEXT("Add Character requires an explicitly selected mesh"), Dialog->IsOkEnabled());
		Dialog->Options.SkeletalMeshPath = MissingMesh;
		TestTrue(TEXT("Add Character accepts an unloaded mesh selection"), Dialog->IsOkEnabled());
		Dialog->Options.SkeletalMeshPath = RepairedMesh;
		FAnimGenOfflineAddCharacterOptions NoGeneratorOptions;
		NoGeneratorOptions.SkeletalMeshPath = RepairedMesh;
		TestTrue(TEXT("A confirmed mesh selection is valid without a generator"), NoGeneratorOptions.IsValid());
		TestFalse(TEXT("A canceled dialog result remains invalid"), FAnimGenOfflineAddCharacterOptions().IsValid());
		Dialog->ListView->SetSelection(Dialog->Items[0], ESelectInfo::OnMouseClick);
		TestTrue(TEXT("Selecting an available generator completes the repair"), Dialog->IsOkEnabled());

		const FSoftClassPath ExpectedGeneratorClass = Dialog->CaptureCharacterSettings().PoseGeneratorClass;
		TestFalse(TEXT("The repair has a configured generator before deselection"), ExpectedGeneratorClass.IsNull());
		Dialog->OnSelectionChanged(nullptr, ESelectInfo::OnMouseClick);
		Dialog->Options.SkeletalMeshPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/UpdatedWithoutGenerator.UpdatedWithoutGenerator"));
		const FAnimGenOfflineCharacterSettings UpdatedSettings = Dialog->CaptureCharacterSettings();
		TestEqual(TEXT("Clearing the generator retains its configured class"), UpdatedSettings.PoseGeneratorClass, ExpectedGeneratorClass);
		TestEqual(TEXT("Clearing the generator retains its selected class"), FSoftClassPath(Dialog->GetSelectedClass().Get()), ExpectedGeneratorClass);
		TestTrue(TEXT("A mesh change enables Update while retaining the generator"), Dialog->CanUpdateFavorite());
		TestTrue(TEXT("Add Character remains enabled after attempted deselection"), Dialog->IsOkEnabled());

		return true;
	}
}

namespace UE::AnimGenOffline
{
	// 1. Build and paint a selected favorite card with a name, generator label, and thumbnail fallback.
	// 2. Inspect draw elements to verify a transparent centered outline above the card content and within its reserved paint layers.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteOutlineTest, "Animation.AnimGenOffline.Core.CharacterFavorites.OutlineLayers",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterFavoriteOutlineTest::RunTest(const FString& Parameters)
	{
		const double StartTime = FPlatformTime::Seconds();
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog);
		TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
		Item->Favorite = CharacterFavoriteTests::MakeFavorite(TEXT("mannequin"));
		Item->GeneratorDisplayName = TEXT("Test Generator");
		Item->bIsPluginDefault = true;
		Dialog->SelectedFavorite = Item;
		const TSharedRef<ITableRow> TileRow = Dialog->OnGenerateFavoriteTile(Item, Dialog->FavoriteTileView.ToSharedRef());
		const TSharedRef<SWidget> Card = TileRow->GetContent().ToSharedRef();
		const FVector2f CardSize(152.0f, 176.0f);
		const FGeometry Geometry = FGeometry::MakeRoot(CardSize, FSlateLayoutTransform());
		FHittestGrid HitTestGrid;
		HitTestGrid.SetHittestArea(FVector2f::ZeroVector, CardSize);
		const FPaintArgs PaintArgs(nullptr, HitTestGrid, FVector2f::ZeroVector, 0.0, 0.0f);
		FSlateWindowElementList DrawElements(Dialog);
		Card->SlatePrepass(1.0f);
		const int32 ReservedLayer = Card->Paint(PaintArgs, Geometry, FSlateRect(0.0f, 0.0f, CardSize.X, CardSize.Y),
			DrawElements, 0, FWidgetStyle(), true);

		const FSlateDrawElementMap& Elements = DrawElements.GetUncachedDrawElements();
		int32 OutlineLayer = INDEX_NONE;
		int32 HighestContentLayer = INDEX_NONE;
		for (const FSlateRoundedBoxElement& Element : Elements.Get<(uint8)EElementType::ET_RoundedBox>())
		{
			if (Element.GetOutlineWeight() == 3.0f && Element.GetOutlineColor().Equals(FLinearColor(0.08f, 0.8f, 0.3f)))
			{
				TestEqual(TEXT("Selection outline does not cover the thumbnail center"), Element.GetTint().A, 0.0f);
				OutlineLayer = Element.GetLayer();
			}
			else
			{
				HighestContentLayer = FMath::Max(HighestContentLayer, Element.GetLayer());
			}
		}
		bool bPaintedNameBackground = false;
		bool bPaintedGeneratorBackground = false;
		bool bPaintedThumbnailFallback = false;
		for (const FSlateBoxElement& Element : Elements.Get<(uint8)EElementType::ET_Box>())
		{
			bPaintedNameBackground |= Element.GetTint().Equals(FLinearColor(0.015f, 0.015f, 0.015f, 0.88f));
			bPaintedGeneratorBackground |= Element.GetTint().Equals(FLinearColor(0.035f, 0.035f, 0.035f));
			bPaintedThumbnailFallback |= Element.GetTint().Equals(FLinearColor(0.055f, 0.055f, 0.055f));
			HighestContentLayer = FMath::Max(HighestContentLayer, Element.GetLayer());
		}
		for (const FSlateTextElement& Element : Elements.Get<(uint8)EElementType::ET_Text>())
		{
			HighestContentLayer = FMath::Max(HighestContentLayer, Element.GetLayer());
		}
		for (const FSlateShapedTextElement& Element : Elements.Get<(uint8)EElementType::ET_ShapedText>())
		{
			HighestContentLayer = FMath::Max(HighestContentLayer, Element.GetLayer());
		}
		for (const FSlateViewportElement& Element : Elements.Get<(uint8)EElementType::ET_Viewport>())
		{
			HighestContentLayer = FMath::Max(HighestContentLayer, Element.GetLayer());
		}
		TestTrue(TEXT("mannequin name background participates in the paint"), bPaintedNameBackground);
		TestTrue(TEXT("Test generator background participates in the paint"), bPaintedGeneratorBackground);
		TestTrue(TEXT("A favorite without an image paints the named thumbnail fallback"), bPaintedThumbnailFallback);
		TestTrue(TEXT("The green rounded outline is painted"), OutlineLayer != INDEX_NONE);
		TestTrue(TEXT("The outline paints above all card content"), OutlineLayer > HighestContentLayer);
		TestTrue(TEXT("The outline stays within the reserved paint layers"), OutlineLayer <= ReservedLayer);
		AddInfo(FString::Printf(TEXT("Favorite outline integration completed in %.3f seconds."), FPlatformTime::Seconds() - StartTime));
		return true;
	}
}

namespace UE::AnimGenOffline::CharacterFavoriteTests
{
	static bool ContainsWidgetText(const TSharedRef<SWidget>& Widget, const FString& Text)
	{
		if (Widget->GetType() == FName("STextBlock") && StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString() == Text)
		{
			return true;
		}
		FChildren* Children = Widget->GetChildren();
		for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
		{
			if (ContainsWidgetText(Children->GetChildAt(ChildIndex), Text))
			{
				return true;
			}
		}
		return false;
	}
}

namespace UE::AnimGenOffline
{
	// 1. Record favorite uses and window placement, reload the JSON store, and verify ordering, deduplication, timestamps, and placement.
	// 2. Load legacy preset history and verify that the next use upgrades its schema.
	// 3. Reject malformed or unsupported history without overwriting it, then verify recovery after deletion and failure on an unwritable path.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteUsageJsonTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.UsageJsonPersistence",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterFavoriteUsageJsonTest::RunTest(const FString& Parameters)
	{
		const CharacterFavoriteTests::FScopedCharacterFavoriteUsageStore Usage;
		const FName FirstFavoriteId("FirstFavorite");
		const FName SecondFavoriteId("SecondFavorite");
		TestTrue(TEXT("The default editor state file is under Saved"),
			FAnimGenOfflineCharacterFavoriteUsageStore::GetDefaultFilename() ==
			FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / TEXT("AnimGenOffline/AnimGenOfflineEditorState.json")));
		TestTrue(TEXT("A missing history file loads successfully"), Usage.Store->Load());
		TestTrue(TEXT("Missing history starts empty"), Usage.Store->GetEntries().IsEmpty());
		TestFalse(TEXT("Missing history has no saved window placement"),
			Usage.Store->GetAddCharacterWindowPlacement().IsSet());
		TestTrue(TEXT("A character without a favorite needs no history"), Usage.Store->RecordUse(NAME_None));
		TestFalse(TEXT("No favorite does not create a file"), IFileManager::Get().FileExists(*Usage.Filename));
		const FString BeforeUseUtc = FDateTime::UtcNow().ToIso8601();
		if (!TestTrue(TEXT("The first use creates the JSON file"), Usage.Store->RecordUse(FirstFavoriteId)))
		{
			return false;
		}
		FAnimGenOfflineCharacterFavoriteUsageStore ReloadedStore(Usage.Filename);
		if (!TestTrue(TEXT("A new store reads the persisted JSON"), ReloadedStore.Load()) ||
			!TestEqual(TEXT("One favorite was persisted"), ReloadedStore.GetEntries().Num(), 1))
		{
			return false;
		}
		TestEqual(TEXT("The favorite ID survives reload"), ReloadedStore.GetEntries()[0].FavoriteId, FirstFavoriteId);
		TestTrue(TEXT("The persisted timestamp is the actual UTC use time"),
			ReloadedStore.GetEntries()[0].LastUsedUtc.ToIso8601().Compare(BeforeUseUtc) >= 0 &&
			ReloadedStore.GetEntries()[0].LastUsedUtc <= FDateTime::UtcNow());
		TestTrue(TEXT("A second store can add another favorite"), ReloadedStore.RecordUse(SecondFavoriteId));
		TestTrue(TEXT("Recording again reloads other persisted uses"), Usage.Store->RecordUse(FirstFavoriteId));
		if (!TestTrue(TEXT("The newest history reloads"), ReloadedStore.Load()) ||
			!TestEqual(TEXT("Repeated use does not duplicate a favorite"), ReloadedStore.GetEntries().Num(), 2))
		{
			return false;
		}
		TestEqual(TEXT("The most recently used favorite comes first"), ReloadedStore.GetEntries()[0].FavoriteId, FirstFavoriteId);
		TestEqual(TEXT("The other favorite remains in history"), ReloadedStore.GetEntries()[1].FavoriteId, SecondFavoriteId);
		FAnimGenOfflineAddCharacterWindowPlacement Placement;
		Placement.ScreenPosition = FVector2D(240.0f, 160.0f);
		Placement.ClientSize = FVector2D(1120.0f, 720.0f);
		Placement.bIsMaximized = true;
		Placement.ConfigurationPanelFraction = 0.6234567f;
		TestTrue(TEXT("The Add Character window placement is saved"),
			ReloadedStore.SetAddCharacterWindowPlacement(Placement));
		TestTrue(TEXT("The Add Character window placement reloads"),
			Usage.Store->Load() && Usage.Store->GetAddCharacterWindowPlacement().IsSet());
		TestTrue(TEXT("The reloaded Add Character window placement matches"),
			Usage.Store->GetAddCharacterWindowPlacement().IsSet() &&
			Usage.Store->GetAddCharacterWindowPlacement().GetValue() == Placement);
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> RestoredDialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.FavoriteUsageStore(Usage.Store);
		const FVector2f InitialDialogSize = RestoredDialog->GetInitialDesiredSizeInScreen();
		const FSlateRect RequestedWindowRect(static_cast<float>(Placement.ScreenPosition.X), static_cast<float>(Placement.ScreenPosition.Y),
			static_cast<float>(Placement.ScreenPosition.X + Placement.ClientSize.X), static_cast<float>(Placement.ScreenPosition.Y + Placement.ClientSize.Y));
		const FSlateRect WorkArea = FSlateApplication::Get().GetWorkArea(RequestedWindowRect);
		const double WorkAreaLeft = WorkArea.Left;
		const double WorkAreaTop = WorkArea.Top;
		const FVector2D ExpectedPosition(
			FMath::Clamp(Placement.ScreenPosition.X, WorkAreaLeft, FMath::Max(WorkAreaLeft, WorkArea.Right - Placement.ClientSize.X)),
			FMath::Clamp(Placement.ScreenPosition.Y, WorkAreaTop, FMath::Max(WorkAreaTop, WorkArea.Bottom - Placement.ClientSize.Y)));
		const TSharedRef<SWindow> ReferenceWindow = SNew(SWindow)
			.ClientSize(Placement.ClientSize)
			.ScreenPosition(ExpectedPosition)
			.AutoCenter(EAutoCenter::None)
			.AdjustInitialSizeAndPositionForDPIScale(false);
		const FVector2f ExpectedInitialDialogSize = ReferenceWindow->GetInitialDesiredSizeInScreen();
		const FVector2f InitialDialogPosition = RestoredDialog->GetInitialDesiredPositionInScreen();
		TestEqual(TEXT("A dialog uses the saved Add Character window width"),
			InitialDialogSize.X, ExpectedInitialDialogSize.X);
		TestEqual(TEXT("A dialog uses the saved Add Character window height"),
			InitialDialogSize.Y, ExpectedInitialDialogSize.Y);
		TestEqual(TEXT("A dialog uses the saved Add Character window X position"),
			InitialDialogPosition.X, static_cast<float>(ExpectedPosition.X));
		TestEqual(TEXT("A dialog uses the saved Add Character window Y position"),
			InitialDialogPosition.Y, static_cast<float>(ExpectedPosition.Y));
		Placement.bIsMaximized = false;
		Placement.ConfigurationPanelFraction = FAnimGenOfflineAddCharacterWindowPlacement().ConfigurationPanelFraction;
		const FString LegacyHistory = FString::Printf(
			TEXT("{\"Version\":1,\"CharacterPresets\":{\"RecentlyUsed\":[{\"PresetId\":\"LegacyFavorite\",")
			TEXT("\"LastUsedUtc\":\"2026-01-02T03:04:05Z\"}]},\"AddCharacterWindow\":{\"ScreenPosition\":")
			TEXT("{\"X\":%.0f,\"Y\":%.0f},\"ClientSize\":{\"X\":%.0f,\"Y\":%.0f}}}"),
			Placement.ScreenPosition.X,
			Placement.ScreenPosition.Y,
			Placement.ClientSize.X,
			Placement.ClientSize.Y);
		TestTrue(TEXT("The legacy character preset history is written"),
			FFileHelper::SaveStringToFile(LegacyHistory, *Usage.Filename));
		TestTrue(TEXT("Character favorite history loads the previous character preset schema"),
			ReloadedStore.Load());
		if (!TestEqual(TEXT("The legacy history retains its entry"), ReloadedStore.GetEntries().Num(), 1))
		{
			return false;
		}
		TestEqual(TEXT("The legacy preset ID becomes a favorite ID"),
			ReloadedStore.GetEntries()[0].FavoriteId, FName("LegacyFavorite"));
		TestTrue(TEXT("The legacy history retains window placement"),
			ReloadedStore.GetAddCharacterWindowPlacement().IsSet() &&
			ReloadedStore.GetAddCharacterWindowPlacement().GetValue() == Placement);
		TestTrue(TEXT("Recording a favorite upgrades the legacy history"),
			ReloadedStore.RecordUse(SecondFavoriteId));
		FString UpgradedHistory;
		TestTrue(TEXT("The upgraded history can be read"),
			FFileHelper::LoadFileToString(UpgradedHistory, *Usage.Filename));
		TestTrue(TEXT("The upgraded history uses the character favorite schema"),
			UpgradedHistory.Contains(TEXT("\"CharacterFavorites\"")) &&
			UpgradedHistory.Contains(TEXT("\"FavoriteId\"")) &&
			!UpgradedHistory.Contains(TEXT("\"CharacterPresets\"")) &&
			!UpgradedHistory.Contains(TEXT("\"PresetId\"")));
		const TCHAR* InvalidHistories[] =
		{
			TEXT("{"),
			TEXT("{\"Version\":2,\"CharacterFavorites\":{\"RecentlyUsed\":[]}}"),
			TEXT("{\"Version\":1,\"Favorites\":[]}"),
			TEXT("{\"Version\":1,\"CharacterFavorites\":5}"),
			TEXT("{\"Version\":1,\"CharacterFavorites\":{\"RecentlyUsed\":[{}]}}"),
			TEXT("{\"Version\":1,\"AddCharacterWindow\":{\"ScreenPosition\":{\"X\":0,\"Y\":0}}}"),
			TEXT("{\"Version\":1,\"AddCharacterWindow\":{\"ScreenPosition\":{\"X\":0,\"Y\":0},")
			TEXT("\"ClientSize\":{\"X\":1000,\"Y\":620},\"IsMaximized\":\"invalid\"}}"),
			TEXT("{\"Version\":1,\"AddCharacterWindow\":{\"ScreenPosition\":{\"X\":0,\"Y\":0},")
			TEXT("\"ClientSize\":{\"X\":1000,\"Y\":620},\"ConfigurationPanelFraction\":0}}"),
			TEXT("{\"Version\":1,\"AddCharacterWindow\":{\"ScreenPosition\":{\"X\":0,\"Y\":0},")
			TEXT("\"ClientSize\":{\"X\":1000,\"Y\":620},\"ConfigurationPanelFraction\":1}}"),
			TEXT("{\"Version\":1,\"AddCharacterWindow\":{\"ScreenPosition\":{\"X\":0,\"Y\":0},")
			TEXT("\"ClientSize\":{\"X\":1000,\"Y\":620},\"ConfigurationPanelFraction\":\"0.5\"}}")
		};
		AddExpectedMessagePlain(TEXT("Could not read AnimGenOffline editor state"), ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains, UE_ARRAY_COUNT(InvalidHistories) * 2 + 2);
		for (const TCHAR* InvalidHistory : InvalidHistories)
		{
			TestTrue(TEXT("The malformed test cache is written"), FFileHelper::SaveStringToFile(InvalidHistory, *Usage.Filename));
			TestFalse(TEXT("Malformed or unsupported history is rejected"), ReloadedStore.Load());
			TestTrue(TEXT("Invalid history does not leave stale entries"), ReloadedStore.GetEntries().IsEmpty());
			TestFalse(TEXT("Recording does not overwrite invalid history"), ReloadedStore.RecordUse(FirstFavoriteId));
			FString UnchangedContents;
			FFileHelper::LoadFileToString(UnchangedContents, *Usage.Filename);
			TestEqual(TEXT("The invalid file is preserved"), UnchangedContents, FString(InvalidHistory));
		}
		TestTrue(TEXT("Deleting the cache succeeds"), IFileManager::Get().Delete(*Usage.Filename));
		TestTrue(TEXT("Cleared Intermediate history loads as empty"), ReloadedStore.Load() && ReloadedStore.GetEntries().IsEmpty());
		TestTrue(TEXT("Recording recreates cleared history"), ReloadedStore.RecordUse(SecondFavoriteId));
		const CharacterFavoriteTests::FScopedCharacterFavoriteUsageStore LegacyUsage;
		FAnimGenOfflineCharacterFavoriteUsageStore MigratingStore(Usage.Filename, LegacyUsage.Filename);
		for (const TCHAR* InvalidLegacyState : {TEXT("{invalid"), TEXT("{\"Version\":999}")})
		{
			TestTrue(TEXT("The new state file is removed before migration"), IFileManager::Get().Delete(*Usage.Filename));
			TestTrue(TEXT("The legacy state fixture is written"), FFileHelper::SaveStringToFile(InvalidLegacyState, *LegacyUsage.Filename));
			TestTrue(TEXT("Corrupt legacy state does not block recording"), MigratingStore.RecordUse(FirstFavoriteId));
			TestTrue(TEXT("Migration writes readable state to the new path"), ReloadedStore.Load());
			TestEqual(TEXT("Migration keeps the new favorite"), ReloadedStore.GetEntries().Num(), 1);
			FString LegacyContents;
			TestTrue(TEXT("The legacy file remains readable"), FFileHelper::LoadFileToString(LegacyContents, *LegacyUsage.Filename));
			TestEqual(TEXT("Migration leaves corrupt legacy data untouched"), LegacyContents, FString(InvalidLegacyState));
		}
		TestTrue(TEXT("The new state file is removed before valid migration"), IFileManager::Get().Delete(*Usage.Filename));
		TestTrue(TEXT("Valid legacy history is written"), FFileHelper::SaveStringToFile(LegacyHistory, *LegacyUsage.Filename));
		TestTrue(TEXT("Valid legacy history migrates on save"), MigratingStore.RecordUse(FirstFavoriteId));
		TestFalse(TEXT("Successful migration retires the legacy path"), IFileManager::Get().FileExists(*LegacyUsage.Filename));
		TestTrue(TEXT("The migrated Saved state can be cleared"), IFileManager::Get().Delete(*Usage.Filename));
		TestTrue(TEXT("Clearing Saved state does not resurrect legacy history"), MigratingStore.Load() && MigratingStore.GetEntries().IsEmpty());
		TestFalse(TEXT("Clearing Saved state does not resurrect window placement"), MigratingStore.GetAddCharacterWindowPlacement().IsSet());
		const FString BlockedSavedFilename = Usage.Filename + TEXT(".blocked");
		TestTrue(TEXT("A directory blocks committing the migrated Saved file"), IFileManager::Get().MakeDirectory(*BlockedSavedFilename));
		ON_SCOPE_EXIT
		{
			IFileManager::Get().DeleteDirectory(*BlockedSavedFilename);
		};
		TestTrue(TEXT("Valid legacy state is restored for failed migration"), FFileHelper::SaveStringToFile(LegacyHistory, *LegacyUsage.Filename));
		FAnimGenOfflineCharacterFavoriteUsageStore FailedMigrationStore(BlockedSavedFilename, LegacyUsage.Filename);
		AddExpectedMessagePlain(TEXT("Could not save AnimGenOffline editor state"), ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains, 1);
		TestFalse(TEXT("Failed Saved commit reports failure"), FailedMigrationStore.RecordUse(FirstFavoriteId));
		FString PreservedLegacy;
		TestTrue(TEXT("Failed Saved commit restores the legacy source"), FFileHelper::LoadFileToString(PreservedLegacy, *LegacyUsage.Filename));
		TestEqual(TEXT("Failed migration preserves the legacy contents"), PreservedLegacy, LegacyHistory);
		TestTrue(TEXT("The state is recreated for the unwritable path check"), MigratingStore.RecordUse(FirstFavoriteId));
		FAnimGenOfflineCharacterFavoriteUsageStore UnwritableStore(Usage.Filename / TEXT("Blocked.json"));
		AddExpectedMessagePlain(TEXT("Could not save AnimGenOffline editor state"), ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains, 1);
		TestFalse(TEXT("An unwritable history path reports failure"), UnwritableStore.RecordUse(FirstFavoriteId));
		return true;
	}

	// 1. Drag the splitter and repeatedly close and reopen windows at differing DPI scales, including a maximized window.
	// 2. Verify pane proportions, normal position, client size, and maximized state persist without layout drift.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAddCharacterWindowPlacementTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.WindowPlacementReopen",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

	bool FAnimGenOfflineAddCharacterWindowPlacementTest::RunTest(const FString& Parameters)
	{
		if (!FApp::CanEverRender())
		{
			AddError(TEXT("Window placement regression requires a real RHI, run the focused test with --rhi."));
			return false;
		}
		const CharacterFavoriteTests::FScopedCharacterFavoriteUsageStore Usage;
		FSlateApplication& SlateApplication = FSlateApplication::Get();
		const FSlateRect WorkArea = SlateApplication.GetPreferredWorkArea();
		const FVector2D RequestedPosition(WorkArea.Left + 40.0f, WorkArea.Top + 40.0f);
		const FVector2D RequestedClientSize(1000.0f, 620.0f);
		FAnimGenOfflineAddCharacterWindowPlacement ExpectedPlacement;
		for (int32 ReopenIndex = 0; ReopenIndex < 3; ++ReopenIndex)
		{
			const TSharedRef<FAnimGenOfflineCharacterFavoriteUsageStore> ReloadedStore =
				MakeShared<FAnimGenOfflineCharacterFavoriteUsageStore>(Usage.Filename);
			const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
				.AsyncInitialize(true)
				.FavoriteUsageStore(ReloadedStore);
			SlateApplication.AddWindow(Dialog, false);
			const TSharedPtr<SSplitter> Splitter = Dialog->CharacterPanelSplitter;
			if (!Splitter.IsValid())
			{
				SlateApplication.RequestDestroyWindow(Dialog);
				AddError(TEXT("The Add Character pane splitter must exist."));
				return false;
			}
			if (ReopenIndex == 0)
			{
				Dialog->MoveWindowTo(RequestedPosition);
				Dialog->Resize(RequestedClientSize);
				ExpectedPlacement.ScreenPosition = Dialog->GetPositionInScreen();
				ExpectedPlacement.ClientSize = Dialog->GetClientSizeInScreen();
				TestEqual(TEXT("A new layout uses the default split"), Splitter->SlotAt(0).GetSizeValue(),
					ExpectedPlacement.ConfigurationPanelFraction);
				const FGeometry SplitterGeometry = FGeometry::MakeRoot(FVector2f(900.0f, 400.0f), FSlateLayoutTransform());
				const FVector2f HandlePosition(Splitter->SlotAt(0).GetSizeValue() * 896.0f + 2.0f, 200.0f);
				const TSet<FKey> PressedButtons = { EKeys::LeftMouseButton };
				const FPointerEvent PressEvent(0, HandlePosition, HandlePosition, PressedButtons,
					EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
				Splitter->OnMouseMove(SplitterGeometry, PressEvent);
				TestTrue(TEXT("The splitter accepts a divider drag"),
					Splitter->OnMouseButtonDown(SplitterGeometry, PressEvent).IsEventHandled());
				const FVector2f DragPosition = HandlePosition + FVector2f(90.0f, 0.0f);
				const FPointerEvent DragEvent(0, DragPosition, HandlePosition, PressedButtons,
					EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
				Splitter->OnMouseMove(SplitterGeometry, DragEvent);
				Splitter->OnMouseButtonUp(SplitterGeometry, DragEvent);
				TestTrue(TEXT("Dragging changes the configuration pane proportion"),
					Splitter->SlotAt(0).GetSizeValue() > ExpectedPlacement.ConfigurationPanelFraction);
				if (!TestTrue(TEXT("Finishing a splitter drag persists the layout before closing"),
					Usage.Store->Load() && Usage.Store->GetAddCharacterWindowPlacement().IsSet()))
				{
					SlateApplication.RequestDestroyWindow(Dialog);
					return false;
				}
				TestEqual(TEXT("The completed drag saves its pane proportion without precision loss"),
					Usage.Store->GetAddCharacterWindowPlacement()->ConfigurationPanelFraction,
					Splitter->SlotAt(0).GetSizeValue() /
						(Splitter->SlotAt(0).GetSizeValue() + Splitter->SlotAt(1).GetSizeValue()));
				Splitter->SlotAt(0).SetSizeValue(1.2f);
				Splitter->SlotAt(1).SetSizeValue(0.8f);
				ExpectedPlacement.ConfigurationPanelFraction = 0.6f;
			}
			else
			{
				TestTrue(TEXT("Reopening restores the configuration pane proportion"),
					FMath::IsNearlyEqual(Splitter->SlotAt(0).GetSizeValue(), ExpectedPlacement.ConfigurationPanelFraction));
				TestTrue(TEXT("Reopening restores the favorites pane proportion"),
					FMath::IsNearlyEqual(Splitter->SlotAt(1).GetSizeValue(), 1.0f - ExpectedPlacement.ConfigurationPanelFraction));
				TestTrue(TEXT("Reopening restores screen position without DPI drift"),
					FVector2D(Dialog->GetPositionInScreen()).Equals(ExpectedPlacement.ScreenPosition, 1.0f));
				TestTrue(TEXT("Reopening restores client size without DPI or border growth"),
					FVector2D(Dialog->GetClientSizeInScreen()).Equals(ExpectedPlacement.ClientSize, 1.0f));
			}
			SlateApplication.RequestDestroyWindow(Dialog);
			if (!TestTrue(TEXT("Closing the window persists its placement"),
				Usage.Store->Load() && Usage.Store->GetAddCharacterWindowPlacement().IsSet()))
			{
				return false;
			}
			const FAnimGenOfflineAddCharacterWindowPlacement& SavedPlacement = Usage.Store->GetAddCharacterWindowPlacement().GetValue();
			TestTrue(TEXT("Closing saves a normalized splitter proportion without drift"),
				FMath::IsNearlyEqual(SavedPlacement.ConfigurationPanelFraction, ExpectedPlacement.ConfigurationPanelFraction));
			TestTrue(TEXT("The saved position remains stable after repeated closes"),
				SavedPlacement.ScreenPosition.Equals(ExpectedPlacement.ScreenPosition, 1.0f));
			TestTrue(TEXT("The saved client size remains stable after repeated closes"),
				SavedPlacement.ClientSize.Equals(ExpectedPlacement.ClientSize, 1.0f));
		}

		class FRestoredPlacementWindow : public FGenericWindow
		{
		public:
			FSlateRect RestoredRect;
			bool bIsMaximized = false;
			float DPIScaleFactor = 1.0f;

			virtual float GetDPIScaleFactor() const override
			{
				return DPIScaleFactor;
			}

			virtual void SetDPIScaleFactor(float Factor) override
			{
				DPIScaleFactor = Factor;
			}

			virtual bool IsMaximized() const override
			{
				return bIsMaximized;
			}

			virtual void Maximize() override
			{
				bIsMaximized = true;
			}

			virtual bool GetRestoredDimensions(int32& OutX, int32& OutY, int32& OutWidth, int32& OutHeight) override
			{
				OutX = FMath::RoundToInt(RestoredRect.Left);
				OutY = FMath::RoundToInt(RestoredRect.Top);
				OutWidth = FMath::RoundToInt(RestoredRect.GetSize().X);
				OutHeight = FMath::RoundToInt(RestoredRect.GetSize().Y);
				return true;
			}
		};
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> MaximizedDialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.AsyncInitialize(true)
			.FavoriteUsageStore(Usage.Store);
		const TSharedRef<FRestoredPlacementWindow> NativeWindow = MakeShared<FRestoredPlacementWindow>();
		constexpr float ExpectedDPIScale = 1.5f;
		NativeWindow->SetDPIScaleFactor(ExpectedDPIScale);
		MaximizedDialog->SetNativeWindow(NativeWindow);
		TestEqual(TEXT("The native window preserves the test DPI scale"), MaximizedDialog->GetDPIScaleFactor(), ExpectedDPIScale);
		const FVector2f RestoredWindowSize = MaximizedDialog->GetWindowSizeFromClientSize(ExpectedPlacement.ClientSize, ExpectedDPIScale);
		NativeWindow->RestoredRect = FSlateRect(FVector2f(ExpectedPlacement.ScreenPosition),
			FVector2f(ExpectedPlacement.ScreenPosition) + RestoredWindowSize);
		MaximizedDialog->Maximize();
		MaximizedDialog->NotifyWindowBeingDestroyed();
		if (!TestTrue(TEXT("Closing a maximized window saves its state"),
			Usage.Store->Load() && Usage.Store->GetAddCharacterWindowPlacement().IsSet()))
		{
			return false;
		}
		const FAnimGenOfflineAddCharacterWindowPlacement& MaximizedPlacement = Usage.Store->GetAddCharacterWindowPlacement().GetValue();
		TestTrue(TEXT("The maximized state is persisted"), MaximizedPlacement.bIsMaximized);
		TestTrue(TEXT("A maximized window retains its splitter proportion"),
			FMath::IsNearlyEqual(MaximizedPlacement.ConfigurationPanelFraction, ExpectedPlacement.ConfigurationPanelFraction));
		TestTrue(TEXT("A maximized window retains its normal position"),
			MaximizedPlacement.ScreenPosition.Equals(ExpectedPlacement.ScreenPosition, 1.0f));
		TestTrue(TEXT("A maximized window retains its normal client size"),
			MaximizedPlacement.ClientSize.Equals(ExpectedPlacement.ClientSize, 1.0f));
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> ReopenedMaximizedDialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.AsyncInitialize(true)
			.FavoriteUsageStore(MakeShared<FAnimGenOfflineCharacterFavoriteUsageStore>(Usage.Filename));
		const TSharedRef<FRestoredPlacementWindow> ReopenedNativeWindow = MakeShared<FRestoredPlacementWindow>();
		ReopenedMaximizedDialog->SetNativeWindow(ReopenedNativeWindow);
		ReopenedMaximizedDialog->InitialMaximize();
		TestTrue(TEXT("Reopening restores maximized state"), ReopenedMaximizedDialog->IsWindowMaximized());
		return true;
	}

	// 1. Populate complete and incomplete favorites and verify their badges, filter menu, and three sorting choices.
	// 2. Exercise search, name, generator, and recent sorting while checking selection and pending settings.
	// 3. Hide incomplete favorites and reopen the dialog to verify filter and sort persistence without recording browsing as use.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteBrowserTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.SortingAndCompatibility",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterFavoriteBrowserTest::RunTest(const FString& Parameters)
	{
		AddExpectedMessagePlain(TEXT("Failed to find object 'Object /AnimGenOffline/Tests/Characters/"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

		using namespace CharacterFavoriteTests;
		const FScopedCharacterFavoriteUserState RestoreUserState;
		const FScopedCharacterFavoriteUsageStore Usage;
		UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
		UserState->SetCharacterFavoriteSortMode(EAnimGenOfflineCharacterFavoriteSortMode::Name);
		UserState->SetHideIncompleteCharacterFavorites(false);
		const TArray<FAnimGenOfflineCharacterFavoriteUsage> OriginalRecentFavorites = Usage.Store->GetEntries();
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.FavoriteUsageStore(Usage.Store);
		Dialog->FavoriteItems.Reset(8);
		Dialog->FavoriteEnvironment->GeneratorMeshes.Reset();
		const FAnimGenOfflineCharacterSettings ValidSettings = MakeFavorite(TEXT("Valid")).Settings;
		Dialog->FavoriteEnvironment->GeneratorMeshes.Add(ValidSettings.PoseGeneratorClass, ValidSettings.SkeletalMeshPath);
		Dialog->FavoriteEnvironment->IsAssetAvailable = [ValidSettings](const FSoftObjectPath& AssetPath, bool bSkeletalMesh)
			{
				return AssetPath == (bSkeletalMesh ? ValidSettings.SkeletalMeshPath : ValidSettings.ControlRigAssetPath);
			};
		const auto AddFavorite = [Dialog](const TCHAR* Name, const TCHAR* GeneratorName, const FAnimGenOfflineCharacterSettings& Settings)
			{
				TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
				Item->Favorite = MakeFavorite(Name);
				Item->Favorite.Settings = Settings;
				Item->GeneratorDisplayName = GeneratorName;
				Item->SearchText = Item->Favorite.Name + TEXT(" ") + Item->GeneratorDisplayName;
				Item->IncompleteReason = Dialog->FavoriteEnvironment->GetIncompleteReason(Settings);
				Item->bIsComplete = Item->IncompleteReason.IsEmpty();
				Dialog->FavoriteItems.Add(Item);
				return Item;
			};
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> First = AddFavorite(TEXT("alpha"), TEXT("Zulu"), ValidSettings);
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Second = AddFavorite(TEXT("Bravo"), TEXT("alpha"), ValidSettings);
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Third = AddFavorite(TEXT("charlie"), TEXT("ALPHA"), ValidSettings);
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> DuplicateName = AddFavorite(TEXT("ALPHA"), TEXT("Zulu"), ValidSettings);
		First->Favorite.FavoriteId = FName("BrowserAlphaFirst");
		DuplicateName->Favorite.FavoriteId = FName("BrowserAlphaLast");

		FAnimGenOfflineCharacterSettings IncompleteSettings = ValidSettings;
		IncompleteSettings.PoseGeneratorClass.Reset();
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> UnsetGenerator =
			AddFavorite(TEXT("Unset Generator"), TEXT("None"), IncompleteSettings);
		IncompleteSettings.PoseGeneratorClass = FSoftClassPath(TEXT("/Script/MissingPlugin.MissingGenerator"));
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> MissingGenerator =
			AddFavorite(TEXT("Missing Generator"), TEXT("Missing"), IncompleteSettings);
		IncompleteSettings = ValidSettings;
		IncompleteSettings.SkeletalMeshPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/MissingMesh.MissingMesh"));
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> MissingMesh =
			AddFavorite(TEXT("Missing Mesh"), TEXT("Zulu"), IncompleteSettings);
		IncompleteSettings = ValidSettings;
		IncompleteSettings.ControlRigAssetPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/MissingRig.MissingRig"));
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> MissingRig =
			AddFavorite(TEXT("Missing Rig"), TEXT("Zulu"), IncompleteSettings);
		IncompleteSettings = ValidSettings;
		IncompleteSettings.ForwardRetargeterPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/MissingForward.MissingForward"));
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> MissingForwardRetargeter =
			AddFavorite(TEXT("Missing Forward Retargeter"), TEXT("Zulu"), IncompleteSettings);
		IncompleteSettings = ValidSettings;
		IncompleteSettings.ReverseRetargeterPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/MissingReverse.MissingReverse"));
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> MissingReverseRetargeter =
			AddFavorite(TEXT("Missing Reverse Retargeter"), TEXT("Zulu"), IncompleteSettings);
		TestTrue(TEXT("The available generator and assets are complete"), First->bIsComplete);
		TestFalse(TEXT("An unset generator is incomplete"), UnsetGenerator->bIsComplete);
		TestFalse(TEXT("An unavailable generator is incomplete"), MissingGenerator->bIsComplete);
		TestFalse(TEXT("A missing mesh is incomplete"), MissingMesh->bIsComplete);
		TestFalse(TEXT("A missing referenced rig is incomplete"), MissingRig->bIsComplete);
		TestFalse(TEXT("A missing forward retargeter is incomplete"), MissingForwardRetargeter->bIsComplete);
		TestFalse(TEXT("A missing reverse retargeter is incomplete"), MissingReverseRetargeter->bIsComplete);
		MissingMesh->bIsLocalOnly = true;
		const TSharedRef<ITableRow> IncompleteLocalRow =
			Dialog->OnGenerateFavoriteTile(MissingMesh, Dialog->FavoriteTileView.ToSharedRef());
		TestTrue(TEXT("Incomplete favorites display the Incomplete badge"),
			ContainsWidgetText(IncompleteLocalRow->GetContent().ToSharedRef(), TEXT("INCOMPLETE")));
		TestTrue(TEXT("Local favorites display the Local badge"),
			ContainsWidgetText(IncompleteLocalRow->GetContent().ToSharedRef(), TEXT("LOCAL")));

		FMenuBuilder SortMenu(true, nullptr);
		Dialog->PopulateFavoriteSortMenu(SortMenu);
		const TArray<TSharedRef<const FMultiBlock>> SortOptions = SortMenu.GetMultiBox()->GetBlocks();
		if (!TestEqual(TEXT("The sort submenu has three choices"), SortOptions.Num(), 3))
		{
			return false;
		}
		const TSharedRef<SWidget> FilterWidget = Dialog->MakeFavoriteFilterMenu();
		TestTrue(TEXT("The Filter menu contains the sort submenu"), ContainsWidgetText(FilterWidget, TEXT("Sort By")));
		TestTrue(TEXT("The Filter menu contains the completeness toggle"),
			ContainsWidgetText(FilterWidget, TEXT("Show Incomplete Favorites")));
		const TSharedRef<SWidget> SortWidget = SortMenu.MakeWidget();
		TestTrue(TEXT("Name sorting is exposed"), ContainsWidgetText(SortWidget, TEXT("Name")));
		TestTrue(TEXT("Generator sorting is exposed"), ContainsWidgetText(SortWidget, TEXT("Pose Generator")));
		TestTrue(TEXT("Recent sorting is exposed"), ContainsWidgetText(SortWidget, TEXT("Most Recently Used")));

		SortOptions[0]->GetDirectActions().Execute();
		TestTrue(TEXT("Name sorting ignores case and resolves ties by ID"), Dialog->FilteredFavoriteItems[0] == First && Dialog->FilteredFavoriteItems[1] == DuplicateName);
		TestTrue(TEXT("Name sorting places Bravo before charlie"), Dialog->FilteredFavoriteItems[2] == Second && Dialog->FilteredFavoriteItems[3] == Third);
		TestEqual(TEXT("Incomplete favorites are initially shown"), Dialog->FilteredFavoriteItems.Num(), 10);
		SortOptions[1]->GetDirectActions().Execute();
		TestTrue(TEXT("Generator sorting ignores case and breaks ties by favorite name"), Dialog->FilteredFavoriteItems[0] == Second && Dialog->FilteredFavoriteItems[1] == Third);
		TestTrue(TEXT("The generator sort action is checked"), SortOptions[1]->GetDirectActions().GetCheckState() == ECheckBoxState::Checked);
		TestTrue(TEXT("The other sort action is unchecked"), SortOptions[0]->GetDirectActions().GetCheckState() == ECheckBoxState::Unchecked);

		Dialog->FavoriteSearchBox->SetText(FText::FromString(TEXT(" BRAVO ")));
		TestEqual(TEXT("Search still trims whitespace and ignores case"), Dialog->FilteredFavoriteItems.Num(), 1);
		Dialog->FavoriteTileView->SetSelection(Second);
		Dialog->Options.bCreateSpline = !Dialog->Options.bCreateSpline;
		const FAnimGenOfflineCharacterSettings PendingSettings = Dialog->CaptureCharacterSettings();
		SortOptions[0]->GetDirectActions().Execute();
		TestEqual(TEXT("Sorting preserves the search"), Dialog->FilteredFavoriteItems.Num(), 1);
		TestTrue(TEXT("Sorting preserves selection"), Dialog->SelectedFavorite == Second);
		TestTrue(TEXT("Sorting preserves pending configuration"), Dialog->CaptureCharacterSettings() == PendingSettings);
		TestTrue(TEXT("Browsing and sorting do not update recency"), Usage.Store->GetEntries() == OriginalRecentFavorites);

		Dialog->FavoriteSearchBox->SetText(FText::GetEmpty());
		Dialog->FavoriteTileView->SetSelection(MissingMesh);
		const FAnimGenOfflineCharacterSettings MissingMeshSettings = Dialog->CaptureCharacterSettings();
		Dialog->ToggleIncompleteFavorites();
		TestEqual(TEXT("Hiding incomplete favorites removes all six incomplete cases"), Dialog->FilteredFavoriteItems.Num(), 4);
		TestFalse(TEXT("Hiding the selected favorite clears selection"), Dialog->HasSelectedFavorite());
		TestTrue(TEXT("Hiding a favorite preserves pending settings"), Dialog->CaptureCharacterSettings() == MissingMeshSettings);
		TestTrue(TEXT("The hidden state is remembered"), UserState->ShouldHideIncompleteCharacterFavorites());
		Dialog->ToggleIncompleteFavorites();
		TestEqual(TEXT("The toggle restores incomplete favorites"), Dialog->FilteredFavoriteItems.Num(), 10);
		TestFalse(TEXT("The shown state is remembered"), UserState->ShouldHideIncompleteCharacterFavorites());

		Usage.Store->RecordUse(FName(*FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		Usage.Store->RecordUse(Third->Favorite.FavoriteId);
		Usage.Store->RecordUse(First->Favorite.FavoriteId);
		SortOptions[2]->GetDirectActions().Execute();
		TestTrue(TEXT("Recent sorting uses successful-use order"), Dialog->FilteredFavoriteItems[0] == First && Dialog->FilteredFavoriteItems[1] == Third);
		TestTrue(TEXT("Unused favorites follow alphabetically"), Dialog->FilteredFavoriteItems[2] == DuplicateName && Dialog->FilteredFavoriteItems[3] == Second);
		Usage.Store->RecordUse(Third->Favorite.FavoriteId);
		Dialog->SortFavorites();
		Dialog->FilterFavorites(FText::GetEmpty());
		TestTrue(TEXT("Using a favorite again moves it to the front"), Dialog->FilteredFavoriteItems[0] == Third && Dialog->FilteredFavoriteItems[1] == First);
		Dialog->ToggleIncompleteFavorites();
		TestEqual(TEXT("Completeness filtering also works with recent sorting"), Dialog->FilteredFavoriteItems.Num(), 4);
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> ReopenedDialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.FavoriteUsageStore(Usage.Store);
		TestTrue(TEXT("A reopened dialog restores recent sorting"), ReopenedDialog->FavoriteSortMode == EAnimGenOfflineCharacterFavoriteSortMode::MostRecentlyUsed);
		TestTrue(TEXT("A reopened dialog restores completeness filtering"), ReopenedDialog->bHideIncompleteFavorites);
		return true;
	}

	// 1. Open Add Character twice and verify that it reuses a modeless window without disabling the editor.
	// 2. Exercise confirmation and double clicks with reentrant, failing, incomplete, and successful creation callbacks.
	// 3. Verify one creation per action, preservation of pending edits, cancellation cleanup, and history updates only after success.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineNonModalCharacterDialogTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.NonModalDialog",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineNonModalCharacterDialogTest::RunTest(const FString& Parameters)
	{
		const CharacterFavoriteTests::FScopedCharacterFavoriteUserState RestoreUserState;
		const CharacterFavoriteTests::FScopedCharacterFavoriteUsageStore Usage;
		const TArray<FAnimGenOfflineCharacterFavoriteUsage> OriginalRecentFavorites = Usage.Store->GetEntries();
		struct FDialogTestState
		{
			int32 NumAddRequests = 0;
			bool bDisabledDuringCreation = false;
			bool bClosed = false;
			FAnimGenOfflineAddCharacterOptions ReceivedOptions;
			TWeakPtr<SAnimGenOfflineAddCharacterDialog> Dialog;
		};
		const TSharedRef<FDialogTestState> State = MakeShared<FDialogTestState>();
		const SAnimGenOfflineAddCharacterDialog::FOnAddCharacter Handler =
			SAnimGenOfflineAddCharacterDialog::FOnAddCharacter::CreateLambda([State](const FAnimGenOfflineAddCharacterOptions& Options)
				{
					++State->NumAddRequests;
					State->ReceivedOptions = Options;
					const TSharedPtr<SAnimGenOfflineAddCharacterDialog> Dialog = State->Dialog.Pin();
					State->bDisabledDuringCreation = Dialog.IsValid() && !Dialog->IsOkEnabled();
					if (Dialog.IsValid())
					{
						Dialog->OnOkClicked();
						Dialog->FavoriteTileView->Private_OnItemDoubleClicked(Dialog->SelectedFavorite);
					}
					return false;
				});
		FSlateApplication& SlateApplication = FSlateApplication::Get();
		const TSharedPtr<SWindow> PreviousModalWindow = SlateApplication.GetActiveModalWindow();
		const TSharedPtr<SWindow> RootWindow = FGlobalTabmanager::Get()->GetRootWindow();
		const bool bRootWasEnabled = RootWindow.IsValid() && RootWindow->IsEnabled();
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SAnimGenOfflineAddCharacterDialog::ShowAddCharacterDialog(Handler);
		State->Dialog = Dialog;
		Dialog->FavoriteUsageStore = Usage.Store;
		Dialog->GetOnWindowClosedEvent().AddLambda([State](const TSharedRef<SWindow>& ClosedWindow)
			{
				State->bClosed = true;
			});
		ON_SCOPE_EXIT
		{
			Dialog->OnAddCharacter.Unbind();
			if (!State->bClosed)
			{
				SlateApplication.RequestDestroyWindow(Dialog);
			}
		};
		TestFalse(TEXT("The Add Character window is not modal"), Dialog->IsModalWindow());
		TestTrue(TEXT("Opening the window leaves the modal stack unchanged"), SlateApplication.GetActiveModalWindow() == PreviousModalWindow);
		if (bRootWasEnabled)
		{
			TestTrue(TEXT("The editor remains enabled while Add Character is open"), RootWindow->IsEnabled());
		}
		TestEqual(TEXT("Opening the window does not add a character"), State->NumAddRequests, 0);
		TestTrue(TEXT("Opening Add Character again focuses the existing window"),
			SAnimGenOfflineAddCharacterDialog::ShowAddCharacterDialog(Handler) == Dialog);
		TestEqual(TEXT("Production dialog accepts selected sources during initialization"), Dialog->IsOkEnabled(),
			Dialog->Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh
				? !Dialog->Options.SkeletalMeshPath.IsNull() : !Dialog->Options.ActorClassPath.IsNull());
		FTSTicker::RemoveTicker(Dialog->InitializationTimer);
		Dialog->InitializationTimer.Reset();
		Dialog->bInitializing = false;
		Dialog->bAsyncInitialization = false;
		Dialog->LoadFavoriteStore();
		Dialog->BuildFavoriteItems();
		Dialog->FavoriteEnvironment->IsAssetAvailable = [](const FSoftObjectPath& AssetPath, bool bSkeletalMesh)
			{
				return true;
			};
		TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> FirstFavorite = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
		FirstFavorite->Favorite = CharacterFavoriteTests::MakeFavorite(TEXT("First Character"));
		TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> SecondFavorite = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
		SecondFavorite->Favorite = CharacterFavoriteTests::MakeFavorite(TEXT("Second Character"));
		const FSoftObjectPath MeshPath(Tests::TestAssetPaths::UEFNMannequinMesh);
		USkeletalMesh* Mesh = Cast<USkeletalMesh>(MeshPath.TryLoad());
		if (!Mesh)
		{
			AddError(TEXT("Favorite confirmation requires a loaded mesh fixture."));
			return false;
		}
		FSkinnedAssetCompilingManager::Get().FinishCompilation({Mesh});
		FirstFavorite->Favorite.Settings.SkeletalMeshPath = MeshPath;
		SecondFavorite->Favorite.Settings.SkeletalMeshPath = MeshPath;
		Dialog->FavoriteItems.Append({FirstFavorite, SecondFavorite});
		Dialog->FilteredFavoriteItems.Append({FirstFavorite, SecondFavorite});
		Dialog->FavoriteTileView->SetSelection(FirstFavorite);
		Dialog->FavoriteTileView->SetSelection(SecondFavorite);
		const FAnimGenOfflineCharacterFavorite Favorite = SecondFavorite->Favorite;
		Dialog->bAsyncInitialization = true;
		Dialog->bInitializing = true;
		Dialog->InitializationStage = SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadRigs;
		Dialog->bCharacterRigResolved = false;
		Dialog->bRetargetersValidated = false;
		TestTrue(TEXT("A ready source enables Add while rig checks are pending"), Dialog->IsOkEnabled());
		Dialog->OnOkClicked();
		TestTrue(TEXT("Confirmation requests deferred rig setup"), State->ReceivedOptions.bDeferControlRigSetup);
		TestTrue(TEXT("Confirmation requests deferred source creation"), State->ReceivedOptions.bDeferCharacterCreation);
		TestEqual(TEXT("Confirmation invokes creation once, even during reentry"), State->NumAddRequests, 1);
		TestTrue(TEXT("Creation disables the Add Character button"), State->bDisabledDuringCreation);
		TestEqual(TEXT("The callback receives the chosen favorite ID"), State->ReceivedOptions.CharacterFavoriteId, Favorite.FavoriteId);
		TestTrue(TEXT("The callback receives the chosen mesh"), State->ReceivedOptions.SkeletalMeshPath == Favorite.Settings.SkeletalMeshPath);
		TestFalse(TEXT("Failed creation does not confirm the dialog"), Dialog->WasConfirmed());
		TestTrue(TEXT("Selection and failed creation leave recent history unchanged"), Usage.Store->GetEntries() == OriginalRecentFavorites);
		TestFalse(TEXT("Failed creation leaves the window open"), State->bClosed);
		TestTrue(TEXT("Failed creation permits another attempt"), Dialog->IsOkEnabled());
		TestTrue(TEXT("The favorite grid handles double clicks"), Dialog->FavoriteTileView->Private_OnItemDoubleClicked(FirstFavorite));
		TestEqual(TEXT("A double click invokes creation once despite reentry"), State->NumAddRequests, 2);
		TestTrue(TEXT("Double clicking selects the clicked favorite"), Dialog->SelectedFavorite == FirstFavorite);
		TestEqual(TEXT("Double clicking passes the clicked favorite ID"), State->ReceivedOptions.CharacterFavoriteId, FirstFavorite->Favorite.FavoriteId);
		Dialog->Options.bCreateSpline = !FirstFavorite->Favorite.Settings.bCreateSpline;
		Dialog->FavoriteTileView->Private_OnItemDoubleClicked(FirstFavorite);
		TestEqual(TEXT("Double clicking the selected favorite invokes creation once"), State->NumAddRequests, 3);
		TestEqual(TEXT("Double clicking the selected favorite preserves pending edits"), State->ReceivedOptions.bCreateSpline, Dialog->Options.bCreateSpline);
		TestFalse(TEXT("Failed double-click creation leaves the window open"), State->bClosed);
		TestTrue(TEXT("Failed double-click creation does not update history"), Usage.Store->GetEntries() == OriginalRecentFavorites);
		TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> IncompleteFavorite = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
		IncompleteFavorite->Favorite = CharacterFavoriteTests::MakeFavorite(TEXT("Missing Mesh"));
		IncompleteFavorite->Favorite.Settings.SkeletalMeshPath.Reset();
		Dialog->FavoriteItems.Add(IncompleteFavorite);
		Dialog->FilteredFavoriteItems.Add(IncompleteFavorite);
		Dialog->FavoriteTileView->Private_OnItemDoubleClicked(IncompleteFavorite);
		TestEqual(TEXT("Double clicking with no mesh does not invoke creation"), State->NumAddRequests, 3);
		TestTrue(TEXT("An incomplete double-click selection remains available for repair"),
			Dialog->SelectedFavorite == IncompleteFavorite && !State->bClosed);
		Dialog->FavoriteTileView->SetSelection(SecondFavorite);
		const FAnimGenOfflineCharacterSettings PendingSettings = Dialog->CaptureCharacterSettings();
		SAnimGenOfflineAddCharacterDialog::ShowAddCharacterDialog(Handler, NAME_None);
		TestFalse(TEXT("Reopening without a match clears the previous favorite highlight"), Dialog->HasSelectedFavorite());
		TestTrue(TEXT("Clearing a stale match preserves the pending configuration"), Dialog->CaptureCharacterSettings() == PendingSettings);
		TestTrue(TEXT("A stale favorite ID cannot be applied to the next character"), Dialog->Options.CharacterFavoriteId.IsNone());
		Dialog->OnCancelClicked();
		TestEqual(TEXT("Cancel does not invoke character creation"), State->NumAddRequests, 3);
		TestFalse(TEXT("Cancel releases the creation callback"), Dialog->OnAddCharacter.IsBound());
		TestTrue(TEXT("Cancel closes the modeless window"), State->bClosed);
		TestTrue(TEXT("Cancel leaves recent history unchanged"), Usage.Store->GetEntries() == OriginalRecentFavorites);

		const TSharedRef<SAnimGenOfflineAddCharacterDialog> SuccessDialog = SAnimGenOfflineAddCharacterDialog::ShowAddCharacterDialog(
			SAnimGenOfflineAddCharacterDialog::FOnAddCharacter::CreateLambda([State](const FAnimGenOfflineAddCharacterOptions& Options)
				{
					++State->NumAddRequests;
					State->ReceivedOptions = Options;
					return true;
				}));
		const TSharedRef<bool> SuccessWindowClosed = MakeShared<bool>(false);
		SuccessDialog->GetOnWindowClosedEvent().AddLambda([SuccessWindowClosed](const TSharedRef<SWindow>& ClosedWindow)
			{
				*SuccessWindowClosed = true;
			});
		// ShowAddCharacterDialog caches the live window in a process-global, so a window left open here returns from the next run.
		ON_SCOPE_EXIT
		{
			SuccessDialog->OnAddCharacter.Unbind();
			if (!*SuccessWindowClosed)
			{
				SlateApplication.RequestDestroyWindow(SuccessDialog);
			}
		};
		SuccessDialog->FavoriteUsageStore = Usage.Store;
		FTSTicker::RemoveTicker(SuccessDialog->InitializationTimer);
		SuccessDialog->InitializationTimer.Reset();
		SuccessDialog->bInitializing = false;
		SuccessDialog->bAsyncInitialization = false;
		SuccessDialog->LoadFavoriteStore();
		SuccessDialog->BuildFavoriteItems();
		SuccessDialog->FavoriteEnvironment->IsAssetAvailable = [](const FSoftObjectPath& AssetPath, bool bSkeletalMesh)
			{
				return true;
			};
		SuccessDialog->FavoriteItems.Append({FirstFavorite, SecondFavorite});
		SuccessDialog->FilteredFavoriteItems.Append({FirstFavorite, SecondFavorite});
		SuccessDialog->FavoriteTileView->SetSelection(FirstFavorite);
		SuccessDialog->bAsyncInitialization = true;
		SuccessDialog->bInitializing = true;
		SuccessDialog->InitializationStage = SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadRigs;
		SuccessDialog->StartInitialization();
		const TSharedPtr<FStreamableHandle> PendingLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(
			FirstFavorite->Favorite.Settings.SkeletalMeshPath, FStreamableDelegate(),
			FStreamableManager::DefaultAsyncLoadPriority, false, true);
		if (!PendingLoad)
		{
			AddError(TEXT("The double click cleanup test requires a pending load handle."));
			return false;
		}
		SuccessDialog->InitializationLoadHandles.Add(PendingLoad);
		const double AddStartTime = FPlatformTime::Seconds();
		SuccessDialog->FavoriteTileView->Private_OnItemDoubleClicked(SecondFavorite);
		TestTrue(TEXT("A ready favorite adds without waiting for pending loads"), FPlatformTime::Seconds() - AddStartTime < 0.5);
		TestTrue(TEXT("Adding cancels the dialog's pending load"), PendingLoad->WasCanceled());
		TestFalse(TEXT("Adding unregisters initialization"), SuccessDialog->InitializationTimer.IsValid());
		TestFalse(TEXT("Adding unregisters validation"), SuccessDialog->ValidationTimer.IsValid());
		TestFalse(TEXT("Adding releases the rig resolver"), SuccessDialog->InitializationRigResolver.IsValid());
		TestTrue(TEXT("Adding releases owned loads"), SuccessDialog->InitializationLoadHandles.IsEmpty());
		TestEqual(TEXT("Successful double-click creation runs once"), State->NumAddRequests, 4);
		TestEqual(TEXT("Successful double-click creation uses the clicked favorite"), State->ReceivedOptions.CharacterFavoriteId, Favorite.FavoriteId);
		TestTrue(TEXT("Successful double-click creation closes the window"), *SuccessWindowClosed);
		TestTrue(TEXT("Successful creation confirms the dialog"), SuccessDialog->WasConfirmed());
		if (TestTrue(TEXT("Successful creation records the favorite"), !Usage.Store->GetEntries().IsEmpty()))
		{
			TestEqual(TEXT("The successfully added favorite is most recent"), Usage.Store->GetEntries()[0].FavoriteId, Favorite.FavoriteId);
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterRigHandoffTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.RigHandoff",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterRigHandoffTest::RunTest(const FString& Parameters)
	{
		const CharacterFavoriteTests::FScopedCharacterFavoriteUserState RestoreUserState;
		const CharacterFavoriteTests::FScopedCharacterFavoriteUsageStore Usage;
		bool bAccept = false;
		FAnimGenOfflineAddCharacterOptions ReceivedOptions;
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.AsyncInitialize(true)
			.FavoriteUsageStore(Usage.Store)
			.OnAddCharacter(SAnimGenOfflineAddCharacterDialog::FOnAddCharacter::CreateLambda(
				[&ReceivedOptions, &bAccept](const FAnimGenOfflineAddCharacterOptions& Options)
				{
					ReceivedOptions = Options;
					return bAccept;
				}));
		ON_SCOPE_EXIT
		{
			Dialog->OnAddCharacter.Unbind();
			Dialog->CancelInitialization();
		};
		Dialog->Options.Source = EAnimGenOfflineCharacterSource::SkeletalMesh;
		Dialog->Options.SkeletalMeshPath = FSoftObjectPath(Tests::TestAssetPaths::MannyMesh);
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		Dialog->Options.ControlRigAssetPath = FSoftObjectPath(Tests::TestAssetPaths::MannequinBodyControlRig);
		Dialog->Options.bSetupLayeredControlRig = true;
		Dialog->Options.PreparedCharacter.Reset();
		Dialog->RigPreparedCharacter.Reset();
		Dialog->bCharacterRigResolved = false;
		Dialog->bValidationRefreshQueued = false;
		Dialog->bValidationSourceRefreshQueued = false;
		const TSharedRef<FAnimGenOfflineCharacterRigResolver> Resolver = MakeShared<FAnimGenOfflineCharacterRigResolver>(Dialog->CaptureCharacterSettings(), nullptr, true);
		Resolver->Tick();
		Dialog->InitializationRigResolver = Resolver;
		Dialog->bInitializationRestartQueued = true;
		Dialog->OnOkClicked();
		TestFalse(TEXT("A queued selection change does not transfer the previous resolver"), ReceivedOptions.ControlRigResolver.IsValid());
		Dialog->bInitializationRestartQueued = false;
		Dialog->OnOkClicked();
		TestTrue(TEXT("The current in-progress resolver is passed to creation"), ReceivedOptions.ControlRigResolver == Resolver);
		TestTrue(TEXT("Rejected creation leaves preparation with the dialog"), Dialog->InitializationRigResolver == Resolver);
		TestFalse(TEXT("Rejected creation does not cancel the existing rig load"), Resolver->IsComplete());
		TStrongObjectPtr<UObject> LoadedRig(NewObject<UControlRigRuntimeAsset>(GetTransientPackage()));
		UObject* Rig = LoadedRig.Get();
		if (!Rig)
		{
			AddError(TEXT("Rig handoff requires a loaded asset fixture."));
			return false;
		}
		const TWeakObjectPtr<UObject> WeakRig(Rig);
		Dialog->ResolvedControlRigAssetPath = FSoftObjectPath(Rig);
		Dialog->bCharacterRigResolved = true;
		bAccept = true;
		Dialog->OnOkClicked();
		TestTrue(TEXT("Accepted creation receives the same resolver"), ReceivedOptions.ControlRigResolver == Resolver);
		TestFalse(TEXT("Accepted creation detaches the resolver before dialog cancellation"), Dialog->InitializationRigResolver.IsValid());
		TestFalse(TEXT("Closing the dialog does not cancel transferred preparation"), Resolver->IsComplete());
		TestTrue(TEXT("Accepted creation retains the resolved rig asset"), ReceivedOptions.PreparedControlRigAsset.Get() == Rig);
		LoadedRig.Reset();
		CollectGarbage(RF_NoFlags, true);
		TestTrue(TEXT("The transferred rig survives garbage collection after dialog closure"), WeakRig.IsValid());
		ReceivedOptions.PreparedControlRigAsset.Reset();
		CollectGarbage(RF_NoFlags, true);
		TestFalse(TEXT("Releasing the transferred rig permits collection"), WeakRig.IsValid());
		Resolver->Cancel();
		return true;
	}

	// 1. Select a project favorite, make unsaved character edits, and cache a captured thumbnail.
	// 2. Refresh the card and verify the new image while preserving search, selection, provenance, and pending edits.
	// 3. Verify that plugin defaults and an empty selection cannot capture thumbnails.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteThumbnailRefreshTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.ThumbnailRefresh",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterFavoriteThumbnailRefreshTest::RunTest(const FString& Parameters)
	{
		const CharacterFavoriteTests::FScopedCharacterFavoriteUserState UserState;
		const CharacterFavoriteTests::FScopedCharacterFavoriteUsageStore Usage;
		const FString AssetName = TEXT("ThumbnailRefresh_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		UPackage* Package = CreatePackage(*(FAnimGenOfflineCharacterFavoriteStore::GetProjectFavoritePackagePath().ToString() / AssetName));
		if (!Package)
		{
			AddError(TEXT("The favorite package was not created."));
			return false;
		}
		Package->MarkAsFullyLoaded();
		const TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> Asset(NewObject<UAnimGenOfflineCharacterFavoriteAsset>(
			Package, FName(*AssetName), RF_Public));
		Asset->Favorite = CharacterFavoriteTests::MakeFavorite(*AssetName);
		FAssetRegistryModule::AssetCreated(Asset.Get());
		// The dialog store only discovers favorites under the project favorite path, so leave nothing dirty behind there.
		ON_SCOPE_EXIT
		{
			FAssetRegistryModule::AssetDeleted(Asset.Get());
			ThumbnailTools::CacheThumbnail(FAssetData(Asset.Get()).GetFullName(), nullptr, Package);
			Package->SetDirtyFlag(false);
			Asset->MarkAsGarbage();
		};
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.AsyncInitialize(true)
			.FavoriteUsageStore(Usage.Store);
		ON_SCOPE_EXIT
		{
			Dialog->CancelInitialization();
		};
		Dialog->bInitializing = false;
		Dialog->LoadFavoriteStore();
		Dialog->BuildFavoriteItems();
		if (!Dialog->FavoriteSearchBox || !Dialog->FavoriteTileView)
		{
			AddError(TEXT("Thumbnail refresh requires the favorite search and tile view."));
			return false;
		}
		Dialog->bHideIncompleteFavorites = false;
		TestFalse(TEXT("No selected favorite means no thumbnail update"), Dialog->CanCaptureThumbnail());
		Dialog->bAsyncInitialization = false;
		Dialog->RefreshFavoriteSelection(Asset->Favorite.FavoriteId, true);
		Dialog->bAsyncInitialization = true;
		Dialog->FavoriteSearchBox->SetText(FText::FromString(AssetName));
		if (!TestTrue(TEXT("The project favorite can be selected"), Dialog->HasSelectedFavorite()))
		{
			return false;
		}
		TestTrue(TEXT("Custom favorites can update thumbnails even with unavailable mesh references"), Dialog->CanCaptureThumbnail());
		const TSharedPtr<SWidget> Menu = Dialog->MakeFavoriteContextMenu();
		if (TestTrue(TEXT("A selected favorite has a context menu"), Menu.IsValid()))
		{
			TestTrue(TEXT("The context menu exposes Capture Thumbnail"), CharacterFavoriteTests::ContainsWidgetText(Menu.ToSharedRef(), TEXT("Capture Thumbnail")));
		}
		Dialog->Options.bCreateSpline = !Asset->Favorite.Settings.bCreateSpline;
		const FAnimGenOfflineCharacterSettings PendingSettings = Dialog->CaptureCharacterSettings();
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> PreviousItem = Dialog->SelectedFavorite;
		FObjectThumbnail Thumbnail;
		Thumbnail.SetImageSize(2, 2);
		TArray<uint8>& ImageData = Thumbnail.AccessImageData();
		const FColor Pixels[] = {FColor::Red, FColor::Green, FColor::Blue, FColor::White};
		ImageData.AddUninitialized(sizeof(Pixels));
		FMemory::Memcpy(ImageData.GetData(), Pixels, sizeof(Pixels));
		FObjectThumbnail* CachedThumbnail = ThumbnailTools::CacheThumbnail(FAssetData(Asset.Get()).GetFullName(), &Thumbnail, Package);
		if (!CachedThumbnail)
		{
			AddError(TEXT("The captured thumbnail was not cached."));
			return false;
		}
		CachedThumbnail->MarkAsDirty();
		CachedThumbnail->SetCreatedAfterCustomThumbsEnabled();
		Dialog->RefreshFavoriteSelection(Asset->Favorite.FavoriteId, false, false);
		if (!TestTrue(TEXT("Thumbnail refresh retains the selected favorite"), Dialog->HasSelectedFavorite()))
		{
			return false;
		}
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> RefreshedItem = Dialog->SelectedFavorite;
		if (!RefreshedItem)
		{
			AddError(TEXT("Thumbnail refresh did not retain a selected card."));
			return false;
		}
		TestTrue(TEXT("Thumbnail refresh rebuilds the card"), RefreshedItem != PreviousItem);
		TestFalse(TEXT("Refreshing production cards defers captured thumbnail creation"), RefreshedItem->CapturedThumbnailBrush.IsValid());
		TestFalse(TEXT("Refreshing production cards defers the visible thumbnail request"), RefreshedItem->bThumbnailLoadRequested);
		Dialog->OnGenerateFavoriteTile(RefreshedItem, Dialog->FavoriteTileView.ToSharedRef());
		Dialog->OnGenerateFavoriteTile(RefreshedItem, Dialog->FavoriteTileView.ToSharedRef());
		TestFalse(TEXT("Generating visible cards performs no thumbnail work"), RefreshedItem->bThumbnailLoadRequested);
		TestFalse(TEXT("Generating visible cards does not create a thumbnail texture"), RefreshedItem->CapturedThumbnailTexture.IsValid());
		TestEqual(TEXT("Repeated card generation queues one thumbnail"), Dialog->PendingThumbnailItems.Num(), 1);
		Dialog->bInitializing = true;
		Dialog->InitializationStage = SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadRigs;
		TestTrue(TEXT("Pending thumbnails show progress beside Character Favorites"),
			Dialog->GetFavoriteProgressVisibility() == EVisibility::HitTestInvisible);
		const double ThumbnailRequestStart = FPlatformTime::Seconds();
		Dialog->LoadFavoriteThumbnailOnTick(ThumbnailRequestStart, 0.0f);
		TestTrue(TEXT("Thumbnail submission returns within a UI frame budget"), FPlatformTime::Seconds() - ThumbnailRequestStart < 0.05);
		TestTrue(TEXT("The queued consumer requests the visible thumbnail during validation"), RefreshedItem->bThumbnailLoadRequested);
		TestTrue(TEXT("Submitted thumbnail work keeps the Favorites progress visible"),
			Dialog->GetFavoriteProgressVisibility() == EVisibility::HitTestInvisible);
		const double ThumbnailDeadline = FPlatformTime::Seconds() + 5.0;
		while (RefreshedItem->ThumbnailRequest && !RefreshedItem->ThumbnailRequest->bComplete.Load() && FPlatformTime::Seconds() < ThumbnailDeadline)
		{
			FPlatformProcess::Sleep(0.001f);
		}
		Dialog->LoadFavoriteThumbnailOnTick(FPlatformTime::Seconds(), 0.0f);
		TestTrue(TEXT("Thumbnail completion keeps character validation pending"), Dialog->bInitializing);
		TestTrue(TEXT("Finished thumbnails hide Favorites progress independently of validation"),
			Dialog->GetFavoriteProgressVisibility() == EVisibility::Collapsed);
		Dialog->bInitializing = false;
		TestEqual(TEXT("The consumer drains the visible thumbnail queue"), Dialog->PendingThumbnailItems.Num(), 0);
		TestTrue(TEXT("The visible card displays the cached captured thumbnail"), RefreshedItem->CapturedThumbnailBrush.IsValid());
		TestTrue(TEXT("The visible cached thumbnail retains its texture"), RefreshedItem->CapturedThumbnailTexture.IsValid());
		TestFalse(TEXT("Cached captured thumbnails need no asset load request"), RefreshedItem->ThumbnailLoadHandle.IsValid());
		Dialog->RequestFavoriteThumbnail(RefreshedItem);
		TestTrue(TEXT("Repeated visible thumbnail requests preserve pending character edits"), Dialog->CaptureCharacterSettings() == PendingSettings);
		TestEqual(TEXT("Thumbnail refresh retains the search"), Dialog->FavoriteSearchBox->GetText().ToString(), AssetName);
		TestTrue(TEXT("Thumbnail refresh preserves pending character edits"), Dialog->CaptureCharacterSettings() == PendingSettings);
		TestTrue(TEXT("Pending settings still enable Update Favorite"), Dialog->CanUpdateFavorite());
		TestEqual(TEXT("Thumbnail refresh preserves character favorite provenance"), Dialog->Options.CharacterFavoriteId, Asset->Favorite.FavoriteId);
		RefreshedItem->bIsPluginDefault = true;
		TestFalse(TEXT("Plugin-default thumbnails remain protected"), Dialog->CanCaptureThumbnail());
		const TSharedPtr<SWidget> DefaultMenu = Dialog->MakeFavoriteContextMenu();
		if (TestTrue(TEXT("Plugin defaults retain their other context actions"), DefaultMenu.IsValid()))
		{
			TestFalse(TEXT("Plugin defaults do not show Capture Thumbnail"), CharacterFavoriteTests::ContainsWidgetText(DefaultMenu.ToSharedRef(), TEXT("Capture Thumbnail")));
		}
		RefreshedItem->bIsPluginDefault = false;
		TestTrue(TEXT("Releasing plugin-default protection restores thumbnail updates"), Dialog->CanCaptureThumbnail());
		const TStrongObjectPtr<UTexture2D> ExplicitTexture(UTexture2D::CreateTransient(2, 2));
		if (!ExplicitTexture.Get())
		{
			AddError(TEXT("Could not create the explicit thumbnail texture"));
			return false;
		}
		RefreshedItem->ThumbnailTexturePath = FSoftObjectPath(ExplicitTexture.Get());
		RefreshedItem->ThumbnailRequest = MakeShared<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe>();
		RefreshedItem->ThumbnailRequest->Thumbnail = Thumbnail;
		RefreshedItem->ThumbnailRequest->SourceIndex = 1;
		RefreshedItem->ThumbnailRequest->bComplete.Store(true);
		Dialog->ActiveThumbnailItems.Add(RefreshedItem);
		Dialog->LoadFavoriteThumbnailOnTick(FPlatformTime::Seconds(), 0.0f);
		TestFalse(TEXT("An already loaded explicit texture needs no load handle"), RefreshedItem->ThumbnailLoadHandle.IsValid());
		TestTrue(TEXT("The explicit texture replaces a fallback mesh thumbnail"),
			RefreshedItem->CapturedThumbnailTexture.Get() == ExplicitTexture.Get());
		RefreshedItem->ThumbnailRequest = MakeShared<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe>();
		const TSharedPtr<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe> ObsoleteRequest = RefreshedItem->ThumbnailRequest;
		Dialog->BuildFavoriteItems();
		TestTrue(TEXT("Rebuilding favorites cancels obsolete thumbnail requests"), ObsoleteRequest->bCanceled.Load());
		TestFalse(TEXT("Rebuilding favorites removes obsolete item membership"), Dialog->FavoriteItems.Contains(RefreshedItem));
		Dialog->FavoriteTileView->ClearSelection();
		TestFalse(TEXT("Clearing selection disables thumbnail updates"), Dialog->CanCaptureThumbnail());
		return true;
	}
}
namespace UE::AnimGenOffline
{
	// 1. Initialize one mesh favorite, switch asynchronously to another, then refocus a live dialog during preparation.
	// 2. Verify the newest source, controls, provenance, and card selection replace stale rig errors and release initialization.
	// 3. Close the dialog and restore scoped editor user state.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAsyncFavoriteSwitchTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.AsyncSelection",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineAsyncFavoriteSwitchTest::RunTest(const FString& Parameters)
	{
		if (!FSlateApplication::IsInitialized())
		{
			AddError(TEXT("Asynchronous favorite selection requires Slate"));
			return false;
		}
		const TSharedRef<CharacterFavoriteTests::FScopedCharacterFavoriteUserState> RestoreUserState =
			MakeShared<CharacterFavoriteTests::FScopedCharacterFavoriteUserState>();
		const TSharedRef<CharacterFavoriteTests::FScopedCharacterFavoriteUsageStore> Usage =
			MakeShared<CharacterFavoriteTests::FScopedCharacterFavoriteUsageStore>();
		const TStrongObjectPtr<USkeletalMesh> FirstMesh(NewObject<USkeletalMesh>(GetTransientPackage()));
		const TStrongObjectPtr<USkeletalMesh> SecondMesh(NewObject<USkeletalMesh>(GetTransientPackage()));
		FAnimGenOfflineCharacterSettings FirstSettings;
		FirstSettings.SkeletalMeshPath = FSoftObjectPath(FirstMesh.Get());
		FirstSettings.RigSelection = EAnimGenOfflineRigSelection::FK;
		FirstSettings.bSetupLayeredControlRig = false;
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SAnimGenOfflineAddCharacterDialog::ShowAddCharacterDialog(
			SAnimGenOfflineAddCharacterDialog::FOnAddCharacter());
		Dialog->FavoriteUsageStore = Usage->Store;
		Dialog->RememberedCharacterSettings = FirstSettings;
		Dialog->RememberedFavoriteId = NAME_None;
		Dialog->RememberedCharacterSourceMode = EAnimGenOfflineCharacterSourceMode::SkeletalMesh;
		const TSharedRef<int32> SelectionPhase = MakeShared<int32>(0);
		const TSharedRef<double> StageStartTime = MakeShared<double>(FPlatformTime::Seconds());
		const TSharedRef<FAnimGenOfflineCharacterFavoriteItem> FavoriteItem = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
		FavoriteItem->Favorite.FavoriteId = FName(*FGuid::NewGuid().ToString(EGuidFormats::Digits));
		FavoriteItem->Favorite.Name = TEXT("Second Character");
		FavoriteItem->Favorite.Settings = FirstSettings;
		FavoriteItem->Favorite.Settings.SkeletalMeshPath = FSoftObjectPath(SecondMesh.Get());
		FavoriteItem->Favorite.Settings.bCreateSpline = !FirstSettings.bCreateSpline;
		FavoriteItem->bIsComplete = true;
		const TSharedRef<FAnimGenOfflineCharacterFavoriteItem> RefocusedFavorite = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
		RefocusedFavorite->Favorite.FavoriteId = FName(*FGuid::NewGuid().ToString(EGuidFormats::Digits));
		RefocusedFavorite->Favorite.Name = TEXT("Refocused Character");
		RefocusedFavorite->Favorite.Settings = FirstSettings;
		RefocusedFavorite->Favorite.Settings.bSetupLayeredControlRig = true;
		RefocusedFavorite->bIsComplete = true;
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Dialog, RestoreUserState, Usage, FirstMesh, SecondMesh,
			FirstSettings, FavoriteItem, RefocusedFavorite, SelectionPhase, StageStartTime]()
		{
			const double CurrentTime = FPlatformTime::Seconds();
			if (Dialog->bInitializing && CurrentTime - *StageStartTime < 15.0)
			{
				return false;
			}
			if (Dialog->bInitializing)
			{
				AddError(TEXT("Favorite selection did not finish through its normal core ticker"));
				Dialog->CloseWindow();
				return true;
			}
			if (*SelectionPhase == 0)
			{
				TestTrue(TEXT("The first character settings finish initialization"), Dialog->Options.SkeletalMeshPath == FirstSettings.SkeletalMeshPath);
				if (!Dialog->FavoriteTileView)
				{
					AddError(TEXT("Favorite selection requires a tile view"));
					Dialog->CloseWindow();
					return true;
				}
				Dialog->FavoriteItems.Add(FavoriteItem);
				Dialog->FilteredFavoriteItems.Add(FavoriteItem);
				Dialog->FavoriteTileView->SetSelection(FavoriteItem, ESelectInfo::OnMouseClick);
				TestTrue(TEXT("Selecting a new favorite schedules asynchronous character preparation"), Dialog->bInitializing);
				TestTrue(TEXT("The new favorite remains selected while loading"), Dialog->SelectedFavorite == FavoriteItem);
				*SelectionPhase = 1;
				*StageStartTime = CurrentTime;
				return false;
			}
			if (*SelectionPhase == 1)
			{
				TestTrue(TEXT("Asynchronous selection applies the new favorite mesh"), Dialog->Options.SkeletalMeshPath == FSoftObjectPath(SecondMesh.Get()));
				TestTrue(TEXT("Asynchronous selection applies the new favorite options"),
					Dialog->Options.bCreateSpline == FavoriteItem->Favorite.Settings.bCreateSpline);
				TestTrue(TEXT("Asynchronous selection retains favorite provenance"), Dialog->Options.CharacterFavoriteId == FavoriteItem->Favorite.FavoriteId);
				TestTrue(TEXT("Asynchronous selection retains its tile selection"), Dialog->SelectedFavorite == FavoriteItem);
				TestFalse(TEXT("Asynchronous selection releases its core ticker"), Dialog->InitializationTimer.IsValid());
				TestFalse(TEXT("Asynchronous selection hides its progress indicator"), Dialog->GetInitializationProgressVisibility() == EVisibility::Visible);
				Dialog->FavoriteItems.Add(RefocusedFavorite);
				Dialog->FilteredFavoriteItems.Add(RefocusedFavorite);
				FAnimGenOfflineCharacterSettings ObsoleteSettings;
				ObsoleteSettings.RigSelection = EAnimGenOfflineRigSelection::Explicit;
				ObsoleteSettings.bSetupLayeredControlRig = true;
				Dialog->InitializationRigResolver = MakeShared<FAnimGenOfflineCharacterRigResolver>(ObsoleteSettings, nullptr);
				Dialog->InitializationRigResolver->Tick();
				TestTrue(TEXT("The obsolete resolver has a completed failure"), Dialog->InitializationRigResolver->IsComplete());
				TestFalse(TEXT("The obsolete resolver cannot resolve controls"), Dialog->InitializationRigResolver->IsSuccessful());
				Dialog->InitializationStage = SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadRigs;
				Dialog->bInitializing = true;
				Dialog->StartInitialization();
				{
					TGuardValue<bool> AdvanceGuard(Dialog->bAdvancingInitialization, true);
					TestTrue(TEXT("Refocusing during preparation reuses the live window"),
						SAnimGenOfflineAddCharacterDialog::ShowAddCharacterDialog(
							SAnimGenOfflineAddCharacterDialog::FOnAddCharacter(), RefocusedFavorite->Favorite.FavoriteId) == Dialog);
					Dialog->InitializationStage = SAnimGenOfflineAddCharacterDialog::EInitializationStage::Finish;
				}
				*SelectionPhase = 2;
				*StageStartTime = CurrentTime;
				return false;
			}
			TestTrue(TEXT("A deferred refocus applies its character mesh"), Dialog->Options.SkeletalMeshPath == FSoftObjectPath(FirstMesh.Get()));
			TestTrue(TEXT("A deferred refocus applies its character controls"), Dialog->Options.bSetupLayeredControlRig);
			TestTrue(TEXT("A deferred refocus resolves fresh FK controls"), Dialog->bCharacterRigResolved);
			TestTrue(TEXT("A deferred refocus replaces obsolete rig errors"), Dialog->CharacterRigStatus.ToString().Contains(TEXT("FK")));
			TestTrue(TEXT("A deferred refocus retains its favorite provenance"), Dialog->Options.CharacterFavoriteId == RefocusedFavorite->Favorite.FavoriteId);
			TestTrue(TEXT("A deferred refocus selects its favorite card"), Dialog->SelectedFavorite == RefocusedFavorite);
			TestFalse(TEXT("A deferred refocus releases its core ticker"), Dialog->InitializationTimer.IsValid());
			TestFalse(TEXT("A deferred refocus hides its progress indicator"), Dialog->GetInitializationProgressVisibility() == EVisibility::Visible);
			Dialog->CloseWindow();
			return true;
		}));
		return true;
	}
}
namespace UE::AnimGenOffline
{
	// 1. Populate 32 favorites and hide the final, incomplete favorite behind search and completeness filters.
	// 2. Select that favorite by source ID and verify that it is revealed, scrolled into view, and applied.
	// 3. Refocus it after editing settings, then try unknown and empty IDs and verify that selection and pending edits survive.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteInitialSelectionTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.InitialSelection",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterFavoriteInitialSelectionTest::RunTest(const FString& Parameters)
	{
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog).AsyncInitialize(true);
		Dialog->bInitializing = false;
		Dialog->LoadFavoriteStore();
		Dialog->BuildFavoriteItems();
		Dialog->FavoriteItems.Reset(32);
		for (int32 FavoriteIndex = 0; FavoriteIndex < 32; ++FavoriteIndex)
		{
			TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
			Item->Favorite = CharacterFavoriteTests::MakeFavorite(*FString::Printf(TEXT("Character %02d"), FavoriteIndex));
			Item->SearchText = Item->Favorite.Name;
			Item->bIsComplete = FavoriteIndex != 31;
			Dialog->FavoriteItems.Add(MoveTemp(Item));
		}
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Target = Dialog->FavoriteItems.Last();
		if (!Target)
		{
			AddError(TEXT("The initial selection test needs a target favorite."));
			return false;
		}
		if (!Dialog->Items.IsEmpty() && Dialog->Items[0].IsValid())
		{
			Target->Favorite.Settings.PoseGeneratorClass = FSoftClassPath(Dialog->Items[0]->GeneratorClass.Get());
		}
		Dialog->bHideIncompleteFavorites = true;
		Dialog->FavoriteSearchBox->SetText(FText::FromString(TEXT("Unmatched search")));
		TestTrue(TEXT("The starting filters hide the matching favorite"), Dialog->FilteredFavoriteItems.IsEmpty());
		TestTrue(TEXT("A source favorite can be selected"), Dialog->SelectInitialFavorite(Target->Favorite.FavoriteId));
		TestTrue(TEXT("Automatic selection reveals an incomplete source favorite"), Dialog->HasSelectedFavorite());
		TestTrue(TEXT("The matching card is selected"), Dialog->SelectedFavorite == Target);
		TestTrue(TEXT("Search no longer hides the source favorite"), Dialog->FavoriteSearchBox->GetText().IsEmpty());
		TestFalse(TEXT("The incomplete-favorite filter no longer hides the source favorite"), Dialog->bHideIncompleteFavorites);
		TestTrue(TEXT("Automatic selection applies the saved configuration"), Dialog->CaptureCharacterSettings() == Target->Favorite.Settings);

		const FGeometry GridGeometry = FGeometry::MakeRoot(FVector2f(350.0f, 200.0f), FSlateLayoutTransform());
		Dialog->FavoriteTileView->SlatePrepass(1.0f);
		for (int32 TickIndex = 0; TickIndex < 3; ++TickIndex)
		{
			Dialog->FavoriteTileView->Tick(GridGeometry, FPlatformTime::Seconds(), 0.0f);
		}
		TestTrue(TEXT("The list scrolls away from the first row to reveal the match"), Dialog->FavoriteTileView->GetScrollOffset() > 0.0f);
		TestTrue(TEXT("The matched favorite has a visible generated row"), Dialog->FavoriteTileView->WidgetFromItem(Target).IsValid());
		Dialog->Options.bCreateSpline = !Target->Favorite.Settings.bCreateSpline;
		const FAnimGenOfflineCharacterSettings PendingSettings = Dialog->CaptureCharacterSettings();
		Dialog->SelectInitialFavorite(Target->Favorite.FavoriteId);
		TestTrue(TEXT("Focusing the same source favorite preserves pending edits"), Dialog->CaptureCharacterSettings() == PendingSettings);
		TestFalse(TEXT("An unknown source favorite is ignored"), Dialog->SelectInitialFavorite(FName("UnknownFavorite")));
		TestFalse(TEXT("No source favorite leaves the current selection alone"), Dialog->SelectInitialFavorite(NAME_None));
		TestTrue(TEXT("Unmatched source IDs do not change the selection"), Dialog->SelectedFavorite == Target);
		return true;
	}
}
namespace UE::AnimGenOffline
{
	// Empty event metadata must not prevent favorite character creation or binding the requested runtime rig.
	// Scoped cleanup restores the fixture and editor user state.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineRuntimeRigFavoriteCreationTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.RuntimeRigCreation",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineRuntimeRigFavoriteCreationTest::RunTest(const FString& Parameters)
	{
		const CharacterFavoriteTests::FScopedCharacterFavoriteUserState RestoreUserState;
		const CharacterFavoriteTests::FScopedCharacterFavoriteUsageStore Usage;
		FAnimGenOfflineRegistry& Registry = FModuleManager::LoadModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
		FAnimGenOfflineCharacterFavorite TestFavorite;
		TestFavorite.FavoriteId = FName("AnimGenOffline.TestCharacter");
		TestFavorite.Name = TEXT("Test Character");
		TestFavorite.Settings.PoseGeneratorClass = FSoftClassPath(UAnimGenOfflineRegressionGenerator::StaticClass());
		TestFavorite.Settings.SkeletalMeshPath = FSoftObjectPath(Tests::TestAssetPaths::MannyMesh);
		TestFavorite.Settings.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		TestFavorite.Settings.ControlRigAssetPath = FSoftObjectPath(Tests::TestAssetPaths::MannequinBodyControlRig);
		TestFavorite.Settings.bSetupLayeredControlRig = true;
		Registry.RegisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
		Registry.RegisterDefaultCharacterFavorite(TestFavorite);
		ON_SCOPE_EXIT
		{
			Registry.UnregisterDefaultCharacterFavorite(TestFavorite.FavoriteId);
			Registry.UnregisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass());
		};
		const FAnimGenOfflineCharacterFavorite* Favorite = Registry.FindDefaultCharacterFavorite(TestFavorite.FavoriteId);
		if (!Favorite)
		{
			AddError(TEXT("The registered test favorite is unavailable"));
			return false;
		}
		const TStrongObjectPtr<USkeletalMesh> MeshGuard(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::MannyMesh));
		USkeletalMesh* Mesh = MeshGuard.Get();
		if (!Mesh)
		{
			return false;
		}
		const TStrongObjectPtr<UControlRigRuntimeAsset> RigGuard(Tests::CreateRuntimeRigFixture(*Mesh, GetTransientPackage()));
		UControlRigRuntimeAsset* Rig = RigGuard.Get();
		if (!Rig)
		{
			AddError(TEXT("Favorite creation requires the runtime rig fixture"));
			return false;
		}
		TestFavorite.Settings.ControlRigAssetPath = FSoftObjectPath(Rig);
		Registry.UnregisterDefaultCharacterFavorite(TestFavorite.FavoriteId);
		Registry.RegisterDefaultCharacterFavorite(TestFavorite);
		Favorite = Registry.FindDefaultCharacterFavorite(TestFavorite.FavoriteId);
		if (!Favorite)
		{
			return false;
		}
		const FSoftObjectPath RigPath = Favorite->Settings.ControlRigAssetPath;
		const FControlRigAssetStrongReference Reference(RigPath.TryLoad());
		UControlRigRuntimeAsset* RuntimeAsset = Reference.GetControlRigAsset();
		if (!RuntimeAsset)
		{
			AddError(TEXT("The mannequin favorite requires its runtime rig asset"));
			return false;
		}
		const TArray<FName> OriginalEvents = RuntimeAsset->GetSupportedEventNames();
		ON_SCOPE_EXIT
		{
			RuntimeAsset->GetSupportedEventNames() = OriginalEvents;
		};
		RuntimeAsset->GetSupportedEventNames().Reset();
		Tests::FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_RuntimeRigFavoriteCharacter"));
		if (!Sequence.IsOpen())
		{
			AddError(TEXT("The mannequin favorite requires a live sequence"));
			return false;
		}
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
		int32 NumAddRequests = 0;
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.InitialFavoriteId(Favorite->FavoriteId)
			.FavoriteUsageStore(Usage.Store)
			.OnAddCharacter(SAnimGenOfflineAddCharacterDialog::FOnAddCharacter::CreateLambda(
				[&Creation, &NumAddRequests](const FAnimGenOfflineAddCharacterOptions& Options)
				{
					++NumAddRequests;
					FAnimGenOfflineAddCharacterOptions CreationOptions = Options;
					CreationOptions.bDeferCharacterCreation = false;
					CreationOptions.bDeferControlRigSetup = false;
					return FAnimGenOfflineMenuActions::AddCharacter(CreationOptions, Creation);
				}));
		ON_SCOPE_EXIT
		{
			Dialog->OnAddCharacter.Unbind();
			FSlateApplication::Get().RequestDestroyWindow(Dialog);
		};
		if (!TestTrue(TEXT("The dialog selects the mannequin favorite"), Dialog->HasSelectedFavorite()) ||
			!TestTrue(TEXT("The mannequin favorite enables Add Character"), Dialog->IsOkEnabled()))
		{
			return false;
		}
		Dialog->OnOkClicked();
		TestEqual(TEXT("The mannequin favorite creates one character"), NumAddRequests, 1);
		if (!TestTrue(TEXT("The mannequin favorite confirms successful creation"), Dialog->WasConfirmed()))
		{
			return false;
		}
		const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
		if (!Sequencer)
		{
			AddError(TEXT("The created mannequin favorite requires a live Sequencer"));
			return false;
		}
		FString Error;
		TestTrue(TEXT("The mannequin favorite binds its requested Control Rig"),
			Tests::FAnimGenOfflineCharacterChecks::CheckControlRig(*Sequencer, Creation.MainActorBinding, true, RigPath, Error));
		if (!Error.IsEmpty())
		{
			AddError(Error);
		}
		return true;
	}
}

namespace UE::AnimGenOffline
{
	// 1. Write a thumbnail external cache fixture under Saved/Automation and load it asynchronously.
	// 2. Verify fast submission, preserved dimensions and pixel order, and one source fingerprint per examined source.
	// 3. Store the loaded image in the session thumbnail cache and verify that a lookup with the same sources returns the same texture quickly.
	// 4. Move the fixture file's time stamp and verify that the lookup misses, so a resaved package is never served from the cache.
	// 5. Load sources that have no thumbnail and verify that the cache remembers that answer.
	// 6. Cancel a request for an in-memory thumbnail, verify that it finishes without a UI callback, and verify that it is never cached.
	// 7. Remove the temporary thumbnail cache file and clear the session thumbnail cache.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineFavoriteThumbnailWorkerTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.ThumbnailWorker",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineFavoriteThumbnailWorkerTest::RunTest(const FString& Parameters)
	{
		const FString CacheFilename = FPaths::CreateTempFilename(*FPaths::AutomationTransientDir(), TEXT("FavoriteThumbnail"), TEXT(".bin"));
		ON_SCOPE_EXIT
		{
			IFileManager::Get().Delete(*CacheFilename);
			ResetFavoriteThumbnailCache();
		};
		TUniquePtr<FArchive> Writer(IFileManager::Get().CreateFileWriter(*CacheFilename));
		if (!Writer)
		{
			AddError(TEXT("Could not create the generated thumbnail fixture"));
			return false;
		}
		FObjectThumbnail Thumbnail;
		Thumbnail.SetImageSize(2, 2);
		const FColor Pixels[] = { FColor::Red, FColor::Green, FColor::Blue, FColor::White };
		Thumbnail.AccessImageData().Append(reinterpret_cast<const uint8*>(Pixels), sizeof(Pixels));
		FThumbnailExternalCache::FThumbnailExternalCacheHeader Header;
		Header.HeaderId = 0x424d5548545f4555;
		Header.Version = 1;
		Header.Serialize(*Writer);
		int64 ThumbnailOffset = Writer->Tell();
		Thumbnail.Serialize(*Writer);
		Header.ThumbnailTableOffset = Writer->Tell();
		int64 NumEntries = 1;
		FString FullName = TEXT("AnimGenOfflineCharacterFavoriteAsset /AnimGenOffline/Tests/GeneratedThumbnail.GeneratedThumbnail");
		*Writer << NumEntries << FullName << ThumbnailOffset;
		Writer->Seek(0);
		Header.Serialize(*Writer);
		Writer.Reset();
		TArray<FAnimGenOfflineFavoriteThumbnailSource> Sources;
		FAnimGenOfflineFavoriteThumbnailSource& Source = Sources.AddDefaulted_GetRef();
		Source.AssetFullName = FName(*FullName);
		Source.ExternalCacheFilenames.Add(CacheFilename);
		TArray<FAnimGenOfflineFavoriteThumbnailSource> LookupSources = Sources;
		const double RequestStart = FPlatformTime::Seconds();
		const TSharedPtr<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe> Request = LoadFavoriteThumbnailAsync(MoveTemp(Sources));
		TestTrue(TEXT("Disk thumbnail submission does not wait for disk reads or decompression"), FPlatformTime::Seconds() - RequestStart < 0.05);
		if (!Request)
		{
			AddError(TEXT("Could not start the thumbnail worker"));
			return false;
		}
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		while (!Request->bComplete.Load() && FPlatformTime::Seconds() < Deadline)
		{
			FPlatformProcess::Sleep(0.001f);
		}
		if (!Request->bComplete.Load())
		{
			Request->bCanceled.Store(true);
			AddError(TEXT("Thumbnail worker did not finish"));
			return false;
		}
		TestEqual(TEXT("The external cache worker preserves thumbnail dimensions"), Request->Thumbnail.GetImageWidth(), 2);
		TestTrue(TEXT("The external cache worker preserves legacy pixel channel order"),
			Request->Thumbnail.GetUncompressedImageData() == Thumbnail.GetUncompressedImageData());
		TestEqual(TEXT("The worker fingerprints the source that supplied the image"), Request->SourceSignatures.Num(), 1);
		AddInfo(FString::Printf(TEXT("Thumbnail worker queue latency %.2f ms, work %.2f ms"),
			(Request->StartedSeconds - Request->QueuedSeconds) * 1000.0, (Request->FinishedSeconds - Request->StartedSeconds) * 1000.0));

		const TStrongObjectPtr<UTexture2D> CachedTexture(UTexture2D::CreateTransient(2, 2));
		if (!CachedTexture)
		{
			AddError(TEXT("Could not create the cached thumbnail texture"));
			return false;
		}
		AddCachedFavoriteThumbnail(*Request, CachedTexture.Get());
		const double LookupStart = FPlatformTime::Seconds();
		const FAnimGenOfflineCachedFavoriteThumbnail CachedHit = FindCachedFavoriteThumbnail(LookupSources);
		const double LookupSeconds = FPlatformTime::Seconds() - LookupStart;
		TestTrue(TEXT("Unchanged sources are answered by the session cache"), CachedHit.bResolved);
		TestTrue(TEXT("The session cache returns the texture of the earlier load"), CachedHit.Texture == CachedTexture.Get());
		TestEqual(TEXT("The session cache remembers which source supplied the image"), CachedHit.SourceIndex, 0);
		TestTrue(TEXT("A cache lookup costs far less than a frame"), LookupSeconds < 0.005);

		IFileManager::Get().SetTimeStamp(*CacheFilename, IFileManager::Get().GetTimeStamp(*CacheFilename) + FTimespan::FromMinutes(5.0));
		TestFalse(TEXT("A changed thumbnail file is never served from the session cache"), FindCachedFavoriteThumbnail(LookupSources).bResolved);

		TArray<FAnimGenOfflineFavoriteThumbnailSource> EmptySources;
		FAnimGenOfflineFavoriteThumbnailSource& EmptySource = EmptySources.AddDefaulted_GetRef();
		EmptySource.AssetFullName = FName(*(TEXT("AnimGenOfflineCharacterFavoriteAsset /AnimGenOffline/Tests/NoThumbnail_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		TArray<FAnimGenOfflineFavoriteThumbnailSource> EmptyLookupSources = EmptySources;
		// A finished worker frees its slot shortly after it reports completion, which matters when the pool allows only one load.
		const auto WaitForFreeLoadSlot = []()
		{
			const double SlotDeadline = FPlatformTime::Seconds() + 5.0;
			while (!CanStartFavoriteThumbnailLoad() && FPlatformTime::Seconds() < SlotDeadline)
			{
				FPlatformProcess::Sleep(0.001f);
			}
		};
		WaitForFreeLoadSlot();
		const TSharedPtr<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe> EmptyRequest = LoadFavoriteThumbnailAsync(MoveTemp(EmptySources));
		if (!EmptyRequest)
		{
			AddError(TEXT("Could not start the request for sources without a thumbnail"));
			return false;
		}
		const double EmptyDeadline = FPlatformTime::Seconds() + 5.0;
		while (!EmptyRequest->bComplete.Load() && FPlatformTime::Seconds() < EmptyDeadline)
		{
			FPlatformProcess::Sleep(0.001f);
		}
		TestTrue(TEXT("A request for sources without a thumbnail finishes"), EmptyRequest->bComplete.Load());
		TestEqual(TEXT("No source supplies an image"), EmptyRequest->SourceIndex, static_cast<int32>(INDEX_NONE));
		AddCachedFavoriteThumbnail(*EmptyRequest, nullptr);
		const FAnimGenOfflineCachedFavoriteThumbnail CachedMiss = FindCachedFavoriteThumbnail(EmptyLookupSources);
		TestTrue(TEXT("The session cache remembers that the sources have no thumbnail"), CachedMiss.bResolved && !CachedMiss.Texture);
		TArray<FAnimGenOfflineFavoriteThumbnailSource> CanceledSources;
		FAnimGenOfflineFavoriteThumbnailSource& CanceledSource = CanceledSources.AddDefaulted_GetRef();
		CanceledSource.CachedThumbnail = Thumbnail;
		CanceledSource.AssetFullName = FName(*(TEXT("AnimGenOfflineCharacterFavoriteAsset /AnimGenOffline/Tests/Canceled_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		TArray<FAnimGenOfflineFavoriteThumbnailSource> CanceledLookupSources = CanceledSources;
		WaitForFreeLoadSlot();
		const TSharedPtr<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe> CanceledRequest = LoadFavoriteThumbnailAsync(MoveTemp(CanceledSources));
		if (!CanceledRequest)
		{
			AddError(TEXT("Could not start the cancellation fixture"));
			return false;
		}
		CanceledRequest->bCanceled.Store(true);
		const double CancellationDeadline = FPlatformTime::Seconds() + 5.0;
		while (!CanceledRequest->bComplete.Load() && FPlatformTime::Seconds() < CancellationDeadline)
		{
			FPlatformProcess::Sleep(0.001f);
		}
		TestTrue(TEXT("Canceled requests safely finish without a UI callback"), CanceledRequest->bComplete.Load());
		TestTrue(TEXT("Cancellation remains set after worker completion"), CanceledRequest->bCanceled.Load());
		AddCachedFavoriteThumbnail(*CanceledRequest, CachedTexture.Get());
		TestFalse(TEXT("A canceled request is never cached"), FindCachedFavoriteThumbnail(CanceledLookupSources).bResolved);
		return true;
	}
}

namespace UE::AnimGenOffline
{
	namespace CharacterFavoriteTests
	{
		constexpr int32 LatencyThumbnailSize = 64;

		static bool CacheFixtureThumbnail(const FString& FullName, UPackage& Package, uint8 Shade)
		{
			FObjectThumbnail Thumbnail;
			Thumbnail.SetImageSize(LatencyThumbnailSize, LatencyThumbnailSize);
			Thumbnail.AccessImageData().Init(Shade, LatencyThumbnailSize * LatencyThumbnailSize * sizeof(FColor));
			return ThumbnailTools::CacheThumbnail(FullName, &Thumbnail, &Package) != nullptr;
		}
	}

	// 1. Create eight in-memory favorite assets under the plugin mount point, each with its own cached custom thumbnail, and give an
	//    asynchronous Add Character dialog one card per favorite. Nothing is written to disk.
	// 2. Filter the cards and run the thumbnail consumer once, then verify that it started as many worker requests as the loader allows.
	// 3. Alternate waiting for the workers and running the consumer. Verify that every finished request shows its image after a single tick,
	//    that all cards finish in the fewest ticks the worker limit allows instead of one card per tick, and within half a second.
	// 4. Rebuild the cards as a reopened window would and verify that every image appears synchronously from the session cache, reusing the
	//    same textures with no worker request and no consumer tick, well within a frame.
	// 5. Recapture one favorite's thumbnail, rebuild the cards, and verify that only that card misses the cache and then shows the new image.
	// 6. Remove the cached thumbnails, release the fixture assets, clear the session thumbnail cache, and close the dialog.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineFavoriteThumbnailLatencyTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.ThumbnailLatency",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineFavoriteThumbnailLatencyTest::RunTest(const FString& Parameters)
	{
		constexpr int32 NumFavorites = 8;
		const CharacterFavoriteTests::FScopedCharacterFavoriteUserState UserState;
		const CharacterFavoriteTests::FScopedCharacterFavoriteUsageStore Usage;
		const FString PackageRoot = TEXT("/AnimGenOffline/Tests/ThumbnailLatency_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		TArray<TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset>> Assets;
		TArray<FString> FullNames;
		Assets.Reserve(NumFavorites);
		FullNames.Reserve(NumFavorites);
		ON_SCOPE_EXIT
		{
			for (int32 FavoriteIndex = 0; FavoriteIndex < Assets.Num(); ++FavoriteIndex)
			{
				UAnimGenOfflineCharacterFavoriteAsset* Asset = Assets[FavoriteIndex].Get();
				if (!Asset)
				{
					continue;
				}
				FAssetRegistryModule::AssetDeleted(Asset);
				UPackage* Package = Asset->GetPackage();
				if (Package)
				{
					ThumbnailTools::CacheThumbnail(FullNames[FavoriteIndex], nullptr, Package);
					Package->SetDirtyFlag(false);
				}
				Asset->MarkAsGarbage();
			}
			ResetFavoriteThumbnailCache();
		};
		for (int32 FavoriteIndex = 0; FavoriteIndex < NumFavorites; ++FavoriteIndex)
		{
			const FString AssetName = FString::Printf(TEXT("Favorite%d"), FavoriteIndex);
			UPackage* Package = CreatePackage(*(PackageRoot / AssetName));
			if (!Package)
			{
				AddError(TEXT("The favorite fixture package was not created."));
				return false;
			}
			Package->MarkAsFullyLoaded();
			UAnimGenOfflineCharacterFavoriteAsset* Asset = NewObject<UAnimGenOfflineCharacterFavoriteAsset>(Package, FName(*AssetName), RF_Public);
			if (!Asset)
			{
				AddError(TEXT("The favorite fixture asset was not created."));
				return false;
			}
			Asset->Favorite = CharacterFavoriteTests::MakeFavorite(*AssetName);
			FAssetRegistryModule::AssetCreated(Asset);
			Assets.Emplace(Asset);
			FullNames.Add(FAssetData(Asset).GetFullName());
			if (!CharacterFavoriteTests::CacheFixtureThumbnail(FullNames.Last(), *Package, static_cast<uint8>(40 + FavoriteIndex * 20)))
			{
				AddError(TEXT("The favorite fixture thumbnail was not cached."));
				return false;
			}
		}
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.AsyncInitialize(true)
			.FavoriteUsageStore(Usage.Store);
		ON_SCOPE_EXIT
		{
			Dialog->CancelInitialization();
		};
		if (!Dialog->FavoriteTileView)
		{
			AddError(TEXT("Thumbnail latency requires the favorite tile view."));
			return false;
		}
		Dialog->bInitializing = false;
		Dialog->bHideIncompleteFavorites = false;
		const auto BuildCards = [&Assets, &Dialog]()
		{
			Dialog->CancelFavoriteThumbnails();
			Dialog->FavoriteItems.Reset(Assets.Num());
			for (const TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset>& Asset : Assets)
			{
				const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
				Item->Favorite = Asset->Favorite;
				Item->FavoriteAssetPath = FSoftObjectPath(Asset.Get());
				Item->SearchText = Asset->Favorite.Name;
				Dialog->FavoriteItems.Add(Item);
			}
			Dialog->FilterFavorites(FText::GetEmpty());
		};
		const auto CountCards = [&Dialog](TFunctionRef<bool(const FAnimGenOfflineCharacterFavoriteItem&)> Predicate)
		{
			int32 NumMatching = 0;
			for (const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item : Dialog->FavoriteItems)
			{
				NumMatching += Item && Predicate(*Item) ? 1 : 0;
			}
			return NumMatching;
		};
		const auto WaitForRequests = [&Dialog]()
		{
			const double Deadline = FPlatformTime::Seconds() + 5.0;
			bool bAllComplete = false;
			while (!bAllComplete && FPlatformTime::Seconds() < Deadline)
			{
				bAllComplete = true;
				for (const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item : Dialog->FavoriteItems)
				{
					bAllComplete &= !Item || !Item->ThumbnailRequest || Item->ThumbnailRequest->bComplete.Load();
				}
				if (!bAllComplete)
				{
					FPlatformProcess::Sleep(0.001f);
				}
			}
			return bAllComplete;
		};

		const auto HasImage = [](const FAnimGenOfflineCharacterFavoriteItem& Item)
		{
			return Item.CapturedThumbnailBrush.IsValid() && Item.CapturedThumbnailTexture.IsValid();
		};
		const int32 MaxLoads = GetMaxConcurrentFavoriteThumbnailLoads();
		// One tick of slack, since a finished worker only frees its slot shortly after it reports completion.
		const int32 MaxConsumerTicks = FMath::DivideAndRoundUp(NumFavorites, MaxLoads) + 2;
		const double ColdStart = FPlatformTime::Seconds();
		BuildCards();
		TestEqual(TEXT("Every visible card without a cached image is queued"), Dialog->PendingThumbnailItems.Num(), NumFavorites);
		Dialog->LoadFavoriteThumbnailOnTick(FPlatformTime::Seconds(), 0.0f);
		int32 NumConsumerTicks = 1;
		TestTrue(TEXT("One consumer tick starts as many workers as the loader allows"), CountCards([](const FAnimGenOfflineCharacterFavoriteItem& Item)
			{
				return Item.ThumbnailRequest.IsValid();
			}) >= FMath::Min(NumFavorites, MaxLoads));
		bool bEveryFinishedImageShownInOneTick = true;
		TArray<TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>> FinishedItems;
		FinishedItems.Reserve(NumFavorites);
		while (CountCards(HasImage) < NumFavorites && NumConsumerTicks < 2 * MaxConsumerTicks)
		{
			if (!TestTrue(TEXT("The thumbnail workers finish"), WaitForRequests()))
			{
				break;
			}
			FinishedItems.Reset();
			for (const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item : Dialog->FavoriteItems)
			{
				if (Item && Item->ThumbnailRequest && Item->ThumbnailRequest->bComplete.Load())
				{
					FinishedItems.Add(Item);
				}
			}
			Dialog->LoadFavoriteThumbnailOnTick(FPlatformTime::Seconds(), 0.0f);
			++NumConsumerTicks;
			for (const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item : FinishedItems)
			{
				bEveryFinishedImageShownInOneTick &= Item && HasImage(*Item);
			}
		}
		const double ColdSeconds = FPlatformTime::Seconds() - ColdStart;
		TestEqual(TEXT("Every card shows its thumbnail"), CountCards(HasImage), NumFavorites);
		TestTrue(TEXT("One consumer tick shows every finished thumbnail"), bEveryFinishedImageShownInOneTick);
		TestTrue(TEXT("Thumbnails are not shown one card per tick"), NumConsumerTicks <= MaxConsumerTicks);
		TestTrue(TEXT("Thumbnails loaded from scratch appear within half a second"), ColdSeconds < 0.5);
		TestFalse(TEXT("The consumer stops once every thumbnail is shown"), Dialog->ThumbnailTimer.IsValid());
		TArray<UObject*> ColdTextures;
		ColdTextures.Reserve(NumFavorites);
		for (const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item : Dialog->FavoriteItems)
		{
			ColdTextures.Add(Item ? Item->CapturedThumbnailTexture.Get() : nullptr);
		}

		const double WarmStart = FPlatformTime::Seconds();
		BuildCards();
		const double WarmSeconds = FPlatformTime::Seconds() - WarmStart;
		TestEqual(TEXT("A reopened window shows every cached thumbnail while building its cards"), CountCards([](const FAnimGenOfflineCharacterFavoriteItem& Item)
			{
				return Item.CapturedThumbnailBrush.IsValid() && !Item.ThumbnailRequest.IsValid();
			}), NumFavorites);
		bool bReusedTextures = Dialog->FavoriteItems.Num() == ColdTextures.Num();
		for (int32 ItemIndex = 0; ItemIndex < Dialog->FavoriteItems.Num() && bReusedTextures; ++ItemIndex)
		{
			const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item = Dialog->FavoriteItems[ItemIndex];
			bReusedTextures = Item && Item->CapturedThumbnailTexture.Get() == ColdTextures[ItemIndex];
		}
		TestTrue(TEXT("Cached thumbnails reuse the textures of the earlier window"), bReusedTextures);
		TestTrue(TEXT("Cached thumbnails need no queued work"), Dialog->PendingThumbnailItems.IsEmpty() && Dialog->ActiveThumbnailItems.IsEmpty());
		TestFalse(TEXT("Cached thumbnails need no consumer tick"), Dialog->ThumbnailTimer.IsValid());
		TestTrue(TEXT("Cached thumbnails appear well within a frame"), WarmSeconds < 0.02);
		AddInfo(FString::Printf(TEXT("Favorite thumbnails: %.2f ms from scratch, %.2f ms from the session cache for %d cards"),
			ColdSeconds * 1000.0, WarmSeconds * 1000.0, NumFavorites));

		UAnimGenOfflineCharacterFavoriteAsset* RecapturedAsset = Assets[0].Get();
		UPackage* RecapturedPackage = RecapturedAsset ? RecapturedAsset->GetPackage() : nullptr;
		if (!RecapturedPackage || !CharacterFavoriteTests::CacheFixtureThumbnail(FullNames[0], *RecapturedPackage, 250))
		{
			AddError(TEXT("The recaptured thumbnail was not cached."));
			return false;
		}
		BuildCards();
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> RecapturedItem = Dialog->FavoriteItems.IsEmpty() ? nullptr : Dialog->FavoriteItems[0];
		if (!RecapturedItem)
		{
			AddError(TEXT("The recaptured favorite has no card."));
			return false;
		}
		TestFalse(TEXT("A recaptured thumbnail is not served from the session cache"), RecapturedItem->CapturedThumbnailBrush.IsValid());
		TestEqual(TEXT("Only the recaptured card is loaded again"), Dialog->PendingThumbnailItems.Num(), 1);
		TestEqual(TEXT("Unchanged cards still show their cached thumbnails"), CountCards([](const FAnimGenOfflineCharacterFavoriteItem& Item)
			{
				return Item.CapturedThumbnailBrush.IsValid();
			}), NumFavorites - 1);
		Dialog->LoadFavoriteThumbnailOnTick(FPlatformTime::Seconds(), 0.0f);
		TestTrue(TEXT("The recaptured thumbnail worker finishes"), WaitForRequests());
		Dialog->LoadFavoriteThumbnailOnTick(FPlatformTime::Seconds(), 0.0f);
		TestTrue(TEXT("The recaptured card shows its new image"), RecapturedItem->CapturedThumbnailBrush.IsValid() &&
			RecapturedItem->CapturedThumbnailTexture.Get() != ColdTextures[0]);
		return true;
	}

	// 1. Give an asynchronous dialog a provisional card, as favorite discovery shows while a legacy favorite loads, and mark it selected by a
	//    user request with its settings applied and its preparation already queued.
	// 2. Rebuild the cards with one of the same favorite ID and settings, and verify that it takes over the selection without queuing the
	//    character again.
	// 3. Clear the user request, as a reopen with an initial favorite does, rebuild with other settings for that ID, and verify that only the
	//    highlight moves and nothing is applied or queued.
	// 4. Restore the user request and rebuild with a card of the same favorite ID but other settings, as a loaded project override would, and
	//    verify that it is selected and that its settings are applied and queued for preparation.
	// 5. Rebuild without that favorite and verify that the selection and its favorite provenance are cleared.
	// 6. Cancel initialization, which also removes the ticker the restart registered.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineFavoriteSelectionRestoreTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.ProvisionalSelectionRestore",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineFavoriteSelectionRestoreTest::RunTest(const FString& Parameters)
	{
		const CharacterFavoriteTests::FScopedCharacterFavoriteUserState UserState;
		const CharacterFavoriteTests::FScopedCharacterFavoriteUsageStore Usage;
		const TStrongObjectPtr<USkeletalMesh> FirstMesh(NewObject<USkeletalMesh>(GetTransientPackage()));
		const TStrongObjectPtr<USkeletalMesh> SecondMesh(NewObject<USkeletalMesh>(GetTransientPackage()));
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.AsyncInitialize(true)
			.FavoriteUsageStore(Usage.Store);
		ON_SCOPE_EXIT
		{
			Dialog->CancelInitialization();
		};
		if (!Dialog->FavoriteTileView)
		{
			AddError(TEXT("Selection restore requires the favorite tile view."));
			return false;
		}
		TGuardValue<bool> AdvanceGuard(Dialog->bAdvancingInitialization, true);
		FAnimGenOfflineCharacterSettings Settings;
		Settings.SkeletalMeshPath = FSoftObjectPath(FirstMesh.Get());
		Settings.RigSelection = EAnimGenOfflineRigSelection::FK;
		Settings.bSetupLayeredControlRig = false;
		FAnimGenOfflineCharacterSettings OverrideSettings = Settings;
		OverrideSettings.SkeletalMeshPath = FSoftObjectPath(SecondMesh.Get());
		OverrideSettings.bCreateSpline = !Settings.bCreateSpline;
		const FName FavoriteId(*FGuid::NewGuid().ToString(EGuidFormats::Digits));
		const auto ShowCard = [&Dialog](FName CardFavoriteId, const FAnimGenOfflineCharacterSettings& CardSettings)
		{
			const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
			Item->Favorite.FavoriteId = CardFavoriteId;
			Item->Favorite.Name = CardFavoriteId.ToString();
			Item->Favorite.Settings = CardSettings;
			Item->bThumbnailCacheChecked = true;
			Item->bThumbnailLoadRequested = true;
			Dialog->FavoriteItems.Reset(1);
			Dialog->FavoriteItems.Add(Item);
			Dialog->FilteredFavoriteItems = Dialog->FavoriteItems;
			return Item;
		};

		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> ProvisionalCard = ShowCard(FavoriteId, Settings);
		Dialog->SelectedFavorite = ProvisionalCard;
		Dialog->Options.CharacterFavoriteId = FavoriteId;
		Dialog->Options.SkeletalMeshPath = Settings.SkeletalMeshPath;
		Dialog->bUserRequestedInitialization = true;
		Dialog->bInitializationRestartQueued = false;
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> SameCard = ShowCard(FavoriteId, Settings);
		Dialog->RestoreFavoriteTileSelection(ProvisionalCard);
		TestTrue(TEXT("The rebuilt card takes over the selection"), Dialog->SelectedFavorite == SameCard);
		TestTrue(TEXT("The rebuilt card is selected in the grid"), Dialog->FavoriteTileView->IsItemSelected(SameCard));
		TestFalse(TEXT("Unchanged settings keep the character the click already queued"), Dialog->bInitializationRestartQueued);

		Dialog->bUserRequestedInitialization = false;
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> ReopenedCard = ShowCard(FavoriteId, OverrideSettings);
		Dialog->RestoreFavoriteTileSelection(SameCard);
		TestTrue(TEXT("Without a user request the rebuilt card only takes over the highlight"), Dialog->SelectedFavorite == ReopenedCard);
		TestFalse(TEXT("Without a user request the reopen's initial favorite keeps deciding the character"), Dialog->bInitializationRestartQueued);
		TestEqual(TEXT("Without a user request no settings are applied"), Dialog->Options.SkeletalMeshPath, Settings.SkeletalMeshPath);

		Dialog->bUserRequestedInitialization = true;
		ShowCard(FavoriteId, Settings);
		Dialog->SelectedFavorite = Dialog->FavoriteItems[0];
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> ClickedCard = Dialog->SelectedFavorite;
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> OverrideCard = ShowCard(FavoriteId, OverrideSettings);
		Dialog->RestoreFavoriteTileSelection(ClickedCard);
		TestTrue(TEXT("The override card takes over the selection"), Dialog->SelectedFavorite == OverrideCard);
		TestTrue(TEXT("The override card is selected in the grid"), Dialog->FavoriteTileView->IsItemSelected(OverrideCard));
		TestTrue(TEXT("Changed settings queue the character again"), Dialog->bInitializationRestartQueued);
		TestEqual(TEXT("The override's mesh is applied"), Dialog->Options.SkeletalMeshPath, OverrideSettings.SkeletalMeshPath);
		TestEqual(TEXT("The override's options are applied"), Dialog->Options.bCreateSpline, OverrideSettings.bCreateSpline);
		TestEqual(TEXT("The override keeps the favorite provenance"), Dialog->Options.CharacterFavoriteId, FavoriteId);

		ShowCard(FName(*FGuid::NewGuid().ToString(EGuidFormats::Digits)), Settings);
		Dialog->RestoreFavoriteTileSelection(OverrideCard);
		TestFalse(TEXT("A favorite the rebuild dropped is no longer selected"), Dialog->SelectedFavorite.IsValid());
		TestEqual(TEXT("A favorite the rebuild dropped no longer names the character"), Dialog->Options.CharacterFavoriteId, FName(NAME_None));
		TestEqual(TEXT("The grid has no selection"), Dialog->FavoriteTileView->GetNumItemsSelected(), 0);
		return true;
	}

	// 1. Build registry data for a loaded favorite with current metadata and for an unloaded favorite that only has legacy metadata.
	// 2. Load the store without synchronous loads while the legacy favorite is deferred, as Add Character does while that favorite streams in.
	// 3. Verify that the current favorite is listed at once and the deferred one is neither listed nor reported as skipped.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteDeferredLoadTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.Assets.DeferredLegacyLoad",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterFavoriteDeferredLoadTest::RunTest(const FString& Parameters)
	{
		const FString PackageRoot = TEXT("/Engine/Transient/DeferredLegacyFavorite_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		UPackage* Package = CreatePackage(*(PackageRoot / TEXT("Current")));
		if (!Package)
		{
			AddError(TEXT("The favorite fixture package was not created."));
			return false;
		}
		const TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> CurrentAsset(
			NewObject<UAnimGenOfflineCharacterFavoriteAsset>(Package, FName("Current"), RF_Public));
		if (!CurrentAsset)
		{
			AddError(TEXT("The favorite fixture asset was not created."));
			return false;
		}
		ON_SCOPE_EXIT
		{
			Package->SetDirtyFlag(false);
		};
		CurrentAsset->Favorite = CharacterFavoriteTests::MakeFavorite(TEXT("Current Favorite"));
		const FAssetData CurrentData(CurrentAsset.Get());
		const FAssetData LegacyData(FName(*(PackageRoot / TEXT("Legacy"))), FName(*PackageRoot), FName("Legacy"),
			UAnimGenOfflineCharacterFavoriteAsset::StaticClass()->GetClassPathName());
		TestNull(TEXT("The legacy favorite is not loaded"), LegacyData.GetSoftObjectPath().ResolveObject());
		const FAssetData AssetDataList[] = { CurrentData, LegacyData };
		const FSoftObjectPath DeferredAssets[] = { LegacyData.GetSoftObjectPath() };
		FAnimGenOfflineRegistry Registry;
		FAnimGenOfflineCharacterFavoriteStore Store(Registry);
		Store.LoadAssets(AssetDataList, false, DeferredAssets);
		TestTrue(TEXT("The store is usable while a legacy favorite loads"), Store.IsLoaded());
		TestEqual(TEXT("Only the favorite readable from metadata is listed"), Store.GetFavorites().Num(), 1);
		TestTrue(TEXT("The listed favorite is the current one"),
			Store.GetFavorites().Num() == 1 && Store.GetFavorites()[0].Favorite.FavoriteId == CurrentAsset->Favorite.FavoriteId);
		TestTrue(TEXT("A deferred favorite is not reported as skipped"), Store.SkippedFavoriteNames.IsEmpty());
		return true;
	}
}

namespace UE::AnimGenOffline
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflinePluginDefaultFavoriteUpdateTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.PluginDefaultUpdate",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflinePluginDefaultFavoriteUpdateTest::RunTest(const FString& Parameters)
	{
		FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
		const bool bRegisterTestFactory = !Registry.HasPoseGeneratorFactory(UAnimGenOfflineRegressionGenerator::StaticClass());
		if (bRegisterTestFactory)
		{
			Registry.RegisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
		}
		FAnimGenOfflineCharacterFavorite DefaultFavorite;
		DefaultFavorite.FavoriteId = FName(*FGuid::NewGuid().ToString(EGuidFormats::Digits));
		DefaultFavorite.Name = TEXT("Plugin Default Update Test");
		DefaultFavorite.Settings.PoseGeneratorClass = FSoftClassPath(UAnimGenOfflineRegressionGenerator::StaticClass());
		DefaultFavorite.Settings.SkeletalMeshPath = FSoftObjectPath(Tests::TestAssetPaths::UEFNMannequinMesh);
		FAnimGenOfflineRegistry FavoriteRegistry;
		FavoriteRegistry.RegisterDefaultCharacterFavorite(DefaultFavorite);
		ON_SCOPE_EXIT
		{
			if (bRegisterTestFactory)
			{
				Registry.UnregisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass());
			}
		};
		const FString PackageName = TEXT("/Engine/Transient/PluginDefaultFavoriteUpdate_") + DefaultFavorite.FavoriteId.ToString();
		UPackage* Package = CreatePackage(*PackageName);
		if (!Package)
		{
			AddError(TEXT("The favorite fixture package must be available"));
			return false;
		}
		const TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> Asset(
			NewObject<UAnimGenOfflineCharacterFavoriteAsset>(Package, FName("Favorite"), RF_Public));
		if (!Asset)
		{
			AddError(TEXT("The favorite fixture must be available"));
			return false;
		}
		Asset->Favorite = DefaultFavorite;
		Asset->bOverridesPluginDefault = true;
		ON_SCOPE_EXIT
		{
			Package->SetDirtyFlag(false);
		};
		for (int32 FeatureMask = 0; FeatureMask < 8; ++FeatureMask)
		{
			Asset->Favorite.Settings.bCreateSpline = (FeatureMask & 1) != 0;
			Asset->Favorite.Settings.bAddTransformTrack = (FeatureMask & 2) != 0;
			Asset->Favorite.Settings.bSetupLayeredControlRig = (FeatureMask & 4) != 0;
			FAnimGenOfflineCharacterFavorite Parsed;
			const bool bParsed = UAnimGenOfflineCharacterFavoriteAsset::ReadRegistryFavorite(FAssetData(Asset.Get()), Parsed);
			TestTrue(TEXT("Every feature combination exports readable metadata"), bParsed);
			TestTrue(TEXT("Metadata preserves every feature combination"), bParsed && Parsed.Settings == Asset->Favorite.Settings);
		}
		Asset->Favorite = DefaultFavorite;
		const TSharedRef<FAnimGenOfflineCharacterFavoriteStore> Store = MakeShared<FAnimGenOfflineCharacterFavoriteStore>(FavoriteRegistry);
		const FAssetData InitialData(Asset.Get());
		Store->LoadAssets(MakeArrayView(&InitialData, 1), false);
		Store->PrepareFavoriteFile = [](const FString&, FText&)
		{
			return true;
		};
		Store->SaveFavoriteFile = [](UAnimGenOfflineCharacterFavoriteAsset&)
		{
			return FAnimGenOfflineCharacterFavoriteSaveResult{true, FText::GetEmpty()};
		};
		{
			const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog);
			TGuardValue<bool> AdvanceGuard(Dialog->bAdvancingInitialization, true);
			Dialog->FavoriteStore = Store;
			Dialog->RefreshFavoriteSelection(DefaultFavorite.FavoriteId, true);
			if (!Dialog->SelectedFavorite)
			{
				AddError(TEXT("The plugin default must be selected before updating"));
				return false;
			}
			TestTrue(TEXT("The selected favorite is a plugin default"), Dialog->SelectedFavorite->bIsPluginDefault);
			Dialog->Options.bCreateSpline = false;
			Dialog->Options.bAddTransformTrack = false;
			TestTrue(TEXT("Disabled features enable Update Favorite"), Dialog->CanUpdateFavorite());
			Dialog->OnUpdateFavoriteClicked();
			TestFalse(TEXT("Update Favorite saves Spline disabled"), Asset->Favorite.Settings.bCreateSpline);
			TestFalse(TEXT("Update Favorite saves Transform Track disabled"), Asset->Favorite.Settings.bAddTransformTrack);
			TestFalse(TEXT("The updated favorite has no pending edits"), Dialog->CanUpdateFavorite());
		}
		const FAssetData UpdatedData(Asset.Get());
		const TSharedRef<FAnimGenOfflineCharacterFavoriteStore> ReloadedStore = MakeShared<FAnimGenOfflineCharacterFavoriteStore>(FavoriteRegistry);
		ReloadedStore->LoadAssets(MakeArrayView(&UpdatedData, 1), false);
		{
			const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog);
			TGuardValue<bool> AdvanceGuard(Dialog->bAdvancingInitialization, true);
			Dialog->FavoriteStore = ReloadedStore;
			Dialog->RefreshFavoriteSelection(DefaultFavorite.FavoriteId, true);
			TestFalse(TEXT("Reopening the dialog retains Spline disabled"), Dialog->Options.bCreateSpline);
			TestFalse(TEXT("Reopening the dialog retains Transform Track disabled"), Dialog->Options.bAddTransformTrack);
		}
		FString LegacyMetadata;
		FAnimGenOfflineCharacterFavorite::StaticStruct()->ExportText(LegacyMetadata, &Asset->Favorite, nullptr, nullptr, PPF_None, nullptr);
		FAssetDataTagMap LegacyTags;
		LegacyTags.Add(FName("AnimGenFavoriteV1"), MoveTemp(LegacyMetadata));
		FAssetData LegacyData(Asset.Get(), FAssetData::ECreationFlags::SkipAssetRegistryTagsGathering);
		LegacyData.TagsAndValues = FAssetDataTagMapSharedView(MoveTemp(LegacyTags));
		FAnimGenOfflineCharacterFavorite ParsedLegacy;
		TestFalse(TEXT("Legacy metadata requests loading the actual saved asset"),
			UAnimGenOfflineCharacterFavoriteAsset::ReadRegistryFavorite(LegacyData, ParsedLegacy));
		ReloadedStore->LoadAssets(MakeArrayView(&LegacyData, 1), false);
		const FAnimGenOfflineStoredCharacterFavorite* Restored = ReloadedStore->FindFavorite(DefaultFavorite.FavoriteId);
		if (!Restored)
		{
			AddError(TEXT("The legacy override must remain available"));
			return false;
		}
		TestTrue(TEXT("Legacy overrides recover their saved settings"), Restored->Favorite.Settings == Asset->Favorite.Settings);
		TestTrue(TEXT("Recovering legacy settings retains plugin default protection"), Restored->bIsPluginDefault);
		const FAnimGenOfflineCharacterFavorite* RegisteredDefault = FavoriteRegistry.FindDefaultCharacterFavorite(DefaultFavorite.FavoriteId);
		if (!RegisteredDefault)
		{
			AddError(TEXT("The registered plugin default must remain available"));
			return false;
		}
		TestTrue(TEXT("The registry default itself remains unchanged"), RegisteredDefault->Settings == DefaultFavorite.Settings);
		return true;
	}
}

#endif
