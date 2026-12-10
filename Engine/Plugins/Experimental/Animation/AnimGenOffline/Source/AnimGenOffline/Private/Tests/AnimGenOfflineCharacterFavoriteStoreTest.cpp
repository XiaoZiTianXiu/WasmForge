// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineCharacterFavoriteAsset.h"
#include "AnimGenOfflineCharacterFavoriteThumbnailAsset.h"
#include "AnimGenOfflineCharacterFavoriteStore.h"
#include "AnimGenOfflineRegistry.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "Editor.h"
#include "GameFramework/Actor.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Commands/UICommandList.h"
#include "Misc/ObjectThumbnail.h"
#include "ObjectTools.h"
#include "ScopedTransaction.h"
#include "Widgets/Input/SSearchBox.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "UObject/PackageFileSummary.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/CoreRedirects.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::AnimGenOffline::CharacterFavoriteAssetTests
{
	static FAnimGenOfflineCharacterFavorite MakeFavorite(const TCHAR* FavoriteId, const TCHAR* Name)
	{
		FAnimGenOfflineCharacterFavorite Favorite;
		Favorite.FavoriteId = FName(FavoriteId);
		Favorite.Name = Name;
		Favorite.Settings.PoseGeneratorClass = FSoftClassPath(TEXT("/Script/GeneratorA.PoseGeneratorA"));
		Favorite.Settings.SkeletalMeshPath = FSoftObjectPath(TEXT("/GeneratorA/Mesh.Mesh"));
		Favorite.Settings.ControlRigAssetPath = FSoftObjectPath(TEXT("/GeneratorA/Rig.Rig"));
		return Favorite;
	}
}

// 1. Resolve the legacy preset class, struct, property, enum, and function names through Core Redirects.
// 2. Compare each resolved name with its current character favorite counterpart.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteRedirectsTest,
	"Animation.AnimGenOffline.Core.CharacterFavorites.Assets.LegacyRedirects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCharacterFavoriteRedirectsTest::RunTest(const FString& Parameters)
{
	const auto TestRedirect = [this](
		const TCHAR* Description,
		ECoreRedirectFlags RedirectType,
		const TCHAR* OldName,
		const TCHAR* NewName)
		{
			const FCoreRedirectObjectName RedirectedName = FCoreRedirects::GetRedirectedName(
				RedirectType,
				FCoreRedirectObjectName(OldName),
				ECoreRedirectMatchFlags::None);
			TestEqual(Description, RedirectedName.ToString(), FCoreRedirectObjectName(NewName).ToString());
		};

	TestRedirect(
		TEXT("Character preset assets redirect to character favorite assets"),
		ECoreRedirectFlags::Type_Class,
		TEXT("/Script/AnimGenOffline.AnimGenOfflineCharacterPresetAsset"),
		TEXT("/Script/AnimGenOffline.AnimGenOfflineCharacterFavoriteAsset"));
	TestRedirect(
		TEXT("Character preset thumbnail assets redirect to character favorite thumbnail assets"),
		ECoreRedirectFlags::Type_Class,
		TEXT("/Script/AnimGenOffline.AnimGenOfflineCharacterPresetThumbnailAsset"),
		TEXT("/Script/AnimGenOffline.AnimGenOfflineCharacterFavoriteThumbnailAsset"));
	TestRedirect(
		TEXT("Character preset structs redirect to character favorite structs"),
		ECoreRedirectFlags::Type_Struct,
		TEXT("/Script/AnimGenOffline.AnimGenOfflineCharacterPreset"),
		TEXT("/Script/AnimGenOffline.AnimGenOfflineCharacterFavorite"));
	TestRedirect(
		TEXT("Character preset sort modes redirect to character favorite sort modes"),
		ECoreRedirectFlags::Type_Enum,
		TEXT("/Script/AnimGenOffline.EAnimGenOfflineCharacterPresetSortMode"),
		TEXT("/Script/AnimGenOffline.EAnimGenOfflineCharacterFavoriteSortMode"));
	TestRedirect(
		TEXT("Character preset IDs redirect to character favorite IDs"),
		ECoreRedirectFlags::Type_Property,
		TEXT("/Script/AnimGenOffline.AnimGenOfflineCharacterPreset.PresetId"),
		TEXT("/Script/AnimGenOffline.AnimGenOfflineCharacterFavorite.FavoriteId"));
	TestRedirect(
		TEXT("Character preset asset data redirects to character favorite asset data"),
		ECoreRedirectFlags::Type_Property,
		TEXT("/Script/AnimGenOffline.AnimGenOfflineCharacterPresetAsset.Preset"),
		TEXT("/Script/AnimGenOffline.AnimGenOfflineCharacterFavoriteAsset.Favorite"));
	TestRedirect(
		TEXT("Character preset compatibility filters redirect to character favorite filters"),
		ECoreRedirectFlags::Type_Property,
		TEXT("/Script/AnimGenOffline.AnimGenOfflineEditorUserState.bHideInvalidCharacterPresets"),
		TEXT("/Script/AnimGenOffline.AnimGenOfflineEditorUserState.bHideIncompleteCharacterFavorites"));
	TestRedirect(
		TEXT("Character preset sorting preferences redirect to character favorite sorting"),
		ECoreRedirectFlags::Type_Property,
		TEXT("/Script/AnimGenOffline.AnimGenOfflineEditorUserState.CharacterPresetSortMode"),
		TEXT("/Script/AnimGenOffline.AnimGenOfflineEditorUserState.CharacterFavoriteSortMode"));
	TestRedirect(
		TEXT("Source character preset IDs redirect to source character favorite IDs"),
		ECoreRedirectFlags::Type_Property,
		TEXT("/Script/AnimGenOfflineRuntime.AnimGenOfflineGeneratorSection.SourceCharacterPresetId"),
		TEXT("/Script/AnimGenOfflineRuntime.AnimGenOfflineGeneratorSection.SourceCharacterFavoriteId"));
	return true;
}

// 1. Create a favorite asset and verify its ID, name, and project favorite status.
// 2. Invoke PreSave for the favorite and a plugin thumbnail and verify that both packages become editor only.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteAssetDataTest,
	"Animation.AnimGenOffline.Core.CharacterFavorites.Assets.Data",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCharacterFavoriteAssetDataTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::CharacterFavoriteAssetTests;
	const FString PackageName = TEXT("/Engine/Transient/AnimGenOfflineCharacterFavoriteEditorOnly_") +
		FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*PackageName);
	UAnimGenOfflineCharacterFavoriteAsset* Asset = NewObject<UAnimGenOfflineCharacterFavoriteAsset>(Package);
	Asset->Favorite = MakeFavorite(TEXT("Project.Character"), TEXT("Project Character"));
	Asset->bOverridesPluginDefault = false;
	TestEqual(TEXT("The asset retains its stable ID"), Asset->Favorite.FavoriteId, FName("Project.Character"));
	TestEqual(TEXT("The asset retains its display name"), Asset->Favorite.Name, FString(TEXT("Project Character")));
	TestFalse(TEXT("A regular project favorite is not a plugin override"), Asset->bOverridesPluginDefault);
	Package->ClearPackageFlags(PKG_EditorOnly);
	FObjectSaveContextData SaveContextData(Package, nullptr, TEXT(""), SAVE_None);
	Asset->PreSave(FObjectPreSaveContext(SaveContextData));
	TestTrue(TEXT("Saving a character favorite marks its package editor only"),
		Package->HasAnyPackageFlags(PKG_EditorOnly));

	const FString ThumbnailPackageName = TEXT("/Engine/Transient/AnimGenOfflineCharacterFavoriteThumbnailEditorOnly_") +
		FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* ThumbnailPackage = CreatePackage(*ThumbnailPackageName);
	UAnimGenOfflineCharacterFavoriteThumbnailAsset* ThumbnailAsset =
		NewObject<UAnimGenOfflineCharacterFavoriteThumbnailAsset>(ThumbnailPackage);
	ThumbnailPackage->ClearPackageFlags(PKG_EditorOnly);
	FObjectSaveContextData ThumbnailSaveContextData(ThumbnailPackage, nullptr, TEXT(""), SAVE_None);
	ThumbnailAsset->PreSave(FObjectPreSaveContext(ThumbnailSaveContextData));
	TestTrue(TEXT("Saving a plugin thumbnail marks its package editor only"),
		ThumbnailPackage->HasAnyPackageFlags(PKG_EditorOnly));
	return true;
}

// 1. Register a plugin favorite and thumbnail, then load the favorite store.
// 2. Verify that the default remains immutable and exposes its thumbnail, while project content cannot register as a plugin thumbnail.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineDefaultFavoriteThumbnailTest,
	"Animation.AnimGenOffline.Core.CharacterFavorites.Assets.PluginDefaultThumbnail",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineDefaultFavoriteThumbnailTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace CharacterFavoriteAssetTests;
	FAnimGenOfflineRegistry Registry;
	const FAnimGenOfflineCharacterFavorite Favorite = MakeFavorite(TEXT("Plugin.Default"), TEXT("Plugin Default"));
	const FSoftObjectPath PluginThumbnail(TEXT("/PluginName/Editor/Thumbnail.Thumbnail"));
	Registry.RegisterDefaultCharacterFavorite(Favorite, PluginThumbnail);
	TestEqual(TEXT("A plugin thumbnail is registered"), Registry.GetDefaultCharacterFavoriteThumbnail(Favorite.FavoriteId), PluginThumbnail);
	FAnimGenOfflineCharacterFavoriteStore Store(Registry);
	FText LoadError;
	TestTrue(TEXT("The asset store loads registered defaults"), Store.Load(LoadError));
	const FAnimGenOfflineStoredCharacterFavorite* StoredDefault = Store.GetFavorites().FindByPredicate(
		[FavoriteId = Favorite.FavoriteId](const FAnimGenOfflineStoredCharacterFavorite& Candidate)
		{
			return Candidate.Favorite.FavoriteId == FavoriteId;
		});
	if (!TestNotNull(TEXT("The registered default is exposed"), StoredDefault) || !StoredDefault)
	{
		return false;
	}
	TestTrue(TEXT("The registered default remains immutable"), StoredDefault->bIsPluginDefault);
	TestEqual(TEXT("The store exposes the plugin thumbnail"), StoredDefault->DefaultThumbnailAssetPath, PluginThumbnail);

	const FAnimGenOfflineCharacterFavorite ProjectThumbnailFavorite = MakeFavorite(TEXT("Plugin.ProjectThumbnail"), TEXT("Rejected Thumbnail"));
	Registry.RegisterDefaultCharacterFavorite(ProjectThumbnailFavorite,
		FSoftObjectPath(FAnimGenOfflineCharacterFavoriteStore::GetProjectFavoritePackagePath().ToString() / TEXT("Thumbnail.Thumbnail")));
	TestTrue(TEXT("Project content cannot become an immutable plugin thumbnail"),
		Registry.GetDefaultCharacterFavoriteThumbnail(ProjectThumbnailFavorite.FavoriteId).IsNull());
	return true;
}

// 1. Make the generator, mesh, rig, and both retargeters unavailable and check that diagnostics name every missing dependency.
// 2. Provide valid dependencies with an FK fallback and verify that availability succeeds with no diagnostic.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteValidationReasonsTest,
	"Animation.AnimGenOffline.Core.CharacterFavorites.Assets.ValidationReasons",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCharacterFavoriteValidationReasonsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace CharacterFavoriteAssetTests;
	FAnimGenOfflineCharacterFavoriteEnvironment Environment;
	FAnimGenOfflineCharacterFavorite Favorite = MakeFavorite(TEXT("Repair"), TEXT("Repairable Character"));
	Favorite.Settings.ForwardRetargeterPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Retarget/RTG_Forward.RTG_Forward"));
	Favorite.Settings.ReverseRetargeterPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Retarget/RTG_Reverse.RTG_Reverse"));
	Environment.IsAssetAvailable = [](const FSoftObjectPath& AssetPath, bool bSkeletalMesh)
		{
			return false;
		};
	Environment.IsRetargeterAvailable = [](const FSoftObjectPath&)
		{
			return false;
		};
	FString Error = Environment.GetIncompleteReason(Favorite.Settings).ToString();
	TestTrue(TEXT("Diagnostics identify the unavailable generator"), Error.Contains(Favorite.Settings.PoseGeneratorClass.ToString()));
	TestTrue(TEXT("Diagnostics identify the missing mesh"), Error.Contains(Favorite.Settings.SkeletalMeshPath.ToString()));
	TestTrue(TEXT("Diagnostics identify the missing rig"), Error.Contains(Favorite.Settings.ControlRigAssetPath.ToString()));
	TestTrue(TEXT("Diagnostics identify the missing forward retargeter"),
		Error.Contains(Favorite.Settings.ForwardRetargeterPath.ToString()));
	TestTrue(TEXT("Diagnostics identify the missing reverse retargeter"),
		Error.Contains(Favorite.Settings.ReverseRetargeterPath.ToString()));

	Environment.GeneratorMeshes.Add(Favorite.Settings.PoseGeneratorClass, Favorite.Settings.SkeletalMeshPath);
	Environment.IsAssetAvailable = [](const FSoftObjectPath& AssetPath, bool bSkeletalMesh)
		{
			return bSkeletalMesh;
		};
	Environment.IsRetargeterAvailable = [](const FSoftObjectPath&)
		{
			return true;
		};
	Favorite.Settings.ControlRigAssetPath.Reset();
	TestTrue(TEXT("An available mesh, FK rig, and retargeters are valid"), Environment.IsAvailable(Favorite));
	TestTrue(TEXT("Complete settings have no diagnostic"), Environment.GetIncompleteReason(Favorite.Settings).IsEmpty());
	return true;
}

namespace UE::AnimGenOffline::CharacterFavoriteAssetTests
{
	static TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> MakeFavoriteAsset(
		const FString& PackageName, const FAnimGenOfflineCharacterFavorite& Favorite)
	{
		UPackage* Package = CreatePackage(*PackageName);
		Package->MarkAsFullyLoaded();
		TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> Asset(NewObject<UAnimGenOfflineCharacterFavoriteAsset>(
			Package, FName(*FPackageName::GetShortName(PackageName)), RF_Public));
		Asset->Favorite = Favorite;
		return Asset;
	}
}

namespace UE::AnimGenOffline
{
	// 1. Load, update, and duplicate Blueprint favorites, including a simulated save failure.
	// 2. Verify settings, rollback, source preservation, and cleanup.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteBlueprintDefaultsTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.Assets.BlueprintDefaults",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterFavoriteBlueprintDefaultsTest::RunTest(const FString& Parameters)
	{
		using namespace CharacterFavoriteAssetTests;
		const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		FAnimGenOfflineCharacterFavorite BlueprintFavorite = MakeFavorite(TEXT("CapturedDefaults"), TEXT("Captured Defaults"));
		BlueprintFavorite.FavoriteId = FName(*(TestId + TEXT("Captured")));
		BlueprintFavorite.Settings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		BlueprintFavorite.Settings.ActorClassPath = FSoftClassPath(AActor::StaticClass());
		BlueprintFavorite.Settings.MainMesh.ComponentPath.Add("Body");
		BlueprintFavorite.Settings.ForwardRetargeterPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Forward.Forward"));
		BlueprintFavorite.Settings.ReverseRetargeterPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Reverse.Reverse"));
		const FString PackageName = TEXT("/AnimGenOffline/Tests/FavoriteDefaults_") + TestId;
		const TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> AssetGuard(MakeFavoriteAsset(PackageName, BlueprintFavorite));
		UAnimGenOfflineCharacterFavoriteAsset* Asset = AssetGuard.Get();
		if (!Asset)
		{
			AddError(TEXT("Favorite defaults require a generated asset fixture."));
			return false;
		}
		Asset->GetPackage()->SetDirtyFlag(false);
		FAnimGenOfflineCharacterFavorite ExpectedFavorite = BlueprintFavorite;
		FAnimGenOfflineRegistry Registry;
		FAnimGenOfflineCharacterFavorite PluginFavorite = BlueprintFavorite;
		PluginFavorite.FavoriteId = FName(*(TestId + TEXT("Plugin")));
		PluginFavorite.Name = TEXT("Plugin Defaults");
		Registry.RegisterDefaultCharacterFavorite(PluginFavorite);
		FAnimGenOfflineCharacterFavoriteStore Store(Registry);
		const FAssetData AssetData(Asset);
		Store.LoadAssets(MakeArrayView(&AssetData, 1), false);
		const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = Store.FindFavorite(BlueprintFavorite.FavoriteId);
		const FAnimGenOfflineStoredCharacterFavorite* StoredPlugin = Store.FindFavorite(PluginFavorite.FavoriteId);
		if (!StoredFavorite || !StoredPlugin)
		{
			AddError(TEXT("Favorite defaults require stored project and plugin fixtures."));
			return false;
		}
		TestTrue(TEXT("Stored Blueprint favorites expose Blueprint default settings"), StoredFavorite->Favorite.Settings == ExpectedFavorite.Settings);
		TestTrue(TEXT("Stored plugin favorites expose Blueprint default settings"), StoredPlugin->Favorite.Settings == ExpectedFavorite.Settings);
		TestTrue(TEXT("Reading Blueprint favorites preserves serialized settings"), Asset->Favorite.Settings == BlueprintFavorite.Settings);
		TestFalse(TEXT("Reading Blueprint favorites does not dirty their package"), Asset->GetPackage()->IsDirty());
		Store.PrepareFavoriteFile = [](const FString&, FText&)
		{
			return true;
		};
		Store.SaveFavoriteFile = [](UAnimGenOfflineCharacterFavoriteAsset&)
		{
			return FAnimGenOfflineCharacterFavoriteSaveResult{false, FText::FromString(TEXT("Simulated default save failure"))};
		};
		TestFalse(TEXT("A failed default-settings update reports failure"), Store.SaveFavorite(BlueprintFavorite).bSaved);
		TestTrue(TEXT("A failed update restores the previous settings"), Asset->Favorite.Settings == BlueprintFavorite.Settings);
		TestFalse(TEXT("A failed update restores the package dirty state"), Asset->GetPackage()->IsDirty());
		Store.SaveFavoriteFile = [](UAnimGenOfflineCharacterFavoriteAsset&)
		{
			return FAnimGenOfflineCharacterFavoriteSaveResult{true, FText::GetEmpty()};
		};
		ON_SCOPE_EXIT
		{
			for (const FAnimGenOfflineStoredCharacterFavorite& Favorite : Store.GetFavorites())
			{
				UAnimGenOfflineCharacterFavoriteAsset* SavedAsset = Favorite.Asset.Get();
				if (!SavedAsset || SavedAsset == Asset)
				{
					continue;
				}
				FAssetRegistryModule::AssetDeleted(SavedAsset);
				SavedAsset->GetPackage()->SetDirtyFlag(false);
				SavedAsset->MarkAsGarbage();
			}
			Asset->GetPackage()->SetDirtyFlag(false);
		};
		FAnimGenOfflineCharacterFavorite Duplicate = BlueprintFavorite;
		Duplicate.FavoriteId = FName(*(TestId + TEXT("Duplicate")));
		Duplicate.Name = TEXT("Duplicated Defaults");
		if (!Store.DuplicateFavorite(BlueprintFavorite.FavoriteId, Duplicate).bSaved)
		{
			AddError(TEXT("A Blueprint favorite must duplicate as Blueprint defaults."));
			return false;
		}
		UAnimGenOfflineCharacterFavoriteAsset* DuplicatedAsset = Store.LoadFavoriteAsset(Duplicate.FavoriteId, false);
		if (!DuplicatedAsset)
		{
			AddError(TEXT("The default-settings duplicate must be available."));
			return false;
		}
		TestTrue(TEXT("Duplicated actor favorites store Blueprint defaults"), DuplicatedAsset->Favorite.Settings == ExpectedFavorite.Settings);
		FAnimGenOfflineCharacterFavorite UpdatedFavorite = BlueprintFavorite;
		UpdatedFavorite.Settings.MainMesh.ComponentPath = {"AlternateBody"};
		if (!Store.SaveFavorite(UpdatedFavorite).bSaved)
		{
			AddError(TEXT("Blueprint favorites must save as Blueprint default settings."));
			return false;
		}
		TestTrue(TEXT("Saving updates the selected mesh while preserving other settings"), Asset->Favorite.Settings == UpdatedFavorite.Settings);
		return true;
	}

	// 1. Load nine valid favorites mixed with a missing asset and verify that the valid entries and plugin default survive.
	// 2. Add invalid data and duplicate IDs or names and verify that the first valid entry wins.
	// 3. Reload with only failed project assets and verify that stale entries clear while plugin defaults remain.
	// 4. Verify the missing asset is reported once across all four loads, since the same skip reason is not repeated on a refresh.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoritePartialLoadTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.Assets.PartialLoad",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterFavoritePartialLoadTest::RunTest(const FString& Parameters)
	{
		using namespace CharacterFavoriteAssetTests;
		const FString PackageRoot = TEXT("/Engine/Transient/CharacterFavoritePartialLoad_") +
			FGuid::NewGuid().ToString(EGuidFormats::Digits);
		TArray<TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset>> Assets;
		TArray<FAssetData> ValidAssetData;
		Assets.Reserve(12);
		ValidAssetData.Reserve(9);
		for (int32 FavoriteIndex = 0; FavoriteIndex < 9; ++FavoriteIndex)
		{
			const FString FavoriteName = FString::Printf(TEXT("Favorite%d"), FavoriteIndex);
			Assets.Add(MakeFavoriteAsset(PackageRoot / FavoriteName, MakeFavorite(*FavoriteName, *FavoriteName)));
			ValidAssetData.Emplace(Assets.Last().Get(), FAssetData::ECreationFlags::SkipAssetRegistryTagsGathering);
		}

		FAssetData MissingAssetData = ValidAssetData[0];
		MissingAssetData.AssetName = FName("MissingFavorite");
		TestNull(TEXT("The missing asset cannot be loaded"), MissingAssetData.GetAsset());
		AddExpectedError(MissingAssetData.GetSoftObjectPath().ToString() + TEXT(": the asset could not be loaded."),
			EAutomationExpectedErrorFlags::Contains, 1);

		FAnimGenOfflineRegistry Registry;
		Registry.RegisterDefaultCharacterFavorite(MakeFavorite(TEXT("Plugin.Default"), TEXT("Plugin Default")));
		FAnimGenOfflineCharacterFavoriteStore Store(Registry);
		TArray<FAssetData> AssetDataList;
		AssetDataList.Reserve(12);
		for (int32 FailureIndex : {0, 4, 9})
		{
			AssetDataList = ValidAssetData;
			AssetDataList.Insert(MissingAssetData, FailureIndex);
			Store.LoadAssets(AssetDataList);
			TestTrue(TEXT("An asset load failure leaves the store usable"), Store.IsLoaded());
			TestEqual(TEXT("All nine valid favorites and the plugin default remain"), Store.GetFavorites().Num(), 10);
			for (const TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset>& Asset : Assets)
			{
				TestTrue(TEXT("Every valid favorite survives a failure before or after it"),
					Store.GetFavorites().ContainsByPredicate([FavoriteId = Asset->Favorite.FavoriteId](const FAnimGenOfflineStoredCharacterFavorite& Favorite)
					{
						return Favorite.Favorite.FavoriteId == FavoriteId;
					}));
			}
			TestTrue(TEXT("Plugin defaults are still merged"), Store.GetFavorites().ContainsByPredicate(
				[](const FAnimGenOfflineStoredCharacterFavorite& Favorite)
				{
					return Favorite.Favorite.FavoriteId == FName("Plugin.Default") && Favorite.bIsPluginDefault;
				}));
		}

		Assets.Add(MakeFavoriteAsset(PackageRoot / TEXT("InvalidFavorite"), MakeFavorite(TEXT("Invalid"), TEXT(" "))));
		Assets.Add(MakeFavoriteAsset(PackageRoot / TEXT("DuplicateFavorite"), Assets[0]->Favorite));
		Assets.Add(MakeFavoriteAsset(
			PackageRoot / TEXT("DuplicateName"),
			MakeFavorite(TEXT("DuplicateNameId"), TEXT("fAvOrItE1"))));
		AssetDataList = ValidAssetData;
		AssetDataList.Insert(FAssetData(Assets[9].Get()), 0);
		AssetDataList.Insert(FAssetData(Assets[10].Get()), 5);
		AssetDataList.Insert(FAssetData(Assets[11].Get()), 8);
		AddExpectedError(Assets[9]->GetPathName() + TEXT(": invalid favorite ID, name, or pose generator path."),
			EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(Assets[10]->GetPathName() + TEXT(": duplicate favorite ID Favorite0."),
			EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(Assets[11]->GetPathName() + TEXT(": duplicate favorite name fAvOrItE1."),
			EAutomationExpectedErrorFlags::Contains, 1);
		Store.LoadAssets(AssetDataList);
		TestEqual(TEXT("Invalid data and duplicate IDs or names do not discard valid favorites"), Store.GetFavorites().Num(), 10);
		const FAnimGenOfflineStoredCharacterFavorite* FirstFavorite = Store.GetFavorites().FindByPredicate(
			[FavoriteId = Assets[0]->Favorite.FavoriteId](const FAnimGenOfflineStoredCharacterFavorite& Favorite)
			{
				return Favorite.Favorite.FavoriteId == FavoriteId;
			});
		if (TestNotNull(TEXT("The duplicated favorite ID still has an entry"), FirstFavorite) && FirstFavorite)
		{
			TestEqual(TEXT("The first valid favorite with a duplicate ID is retained"), FirstFavorite->Asset.Get(), Assets[0].Get());
		}

		AssetDataList.Reset();
		AssetDataList.Add(MissingAssetData);
		Store.LoadAssets(AssetDataList);
		TestTrue(TEXT("The store remains usable when all project assets fail"), Store.IsLoaded());
		TestEqual(TEXT("Reload clears old entries and retains the plugin default"), Store.GetFavorites().Num(), 1);
		return true;
	}
}

namespace UE::AnimGenOffline
{
	// 1. Edit a clean favorite asset while forcing its save operation to fail.
	// 2. Verify that the failure restores both the original favorite data and the package dirty state.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteSaveRollbackRegression337540Test,
		"Animation.AnimGenOffline.Core.CharacterFavorites.Assets.Regression337540SaveRollback",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterFavoriteSaveRollbackRegression337540Test::RunTest(const FString& Parameters)
	{
		using namespace CharacterFavoriteAssetTests;
		const FString PackageName = TEXT("/Engine/Transient/CharacterFavoriteSaveRollback_") +
			FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FAnimGenOfflineCharacterFavorite OriginalFavorite = MakeFavorite(TEXT("Project.SaveRollback"), TEXT("Original Name"));
		TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> Asset = MakeFavoriteAsset(PackageName, OriginalFavorite);
		Asset->GetPackage()->SetDirtyFlag(false);

		FAnimGenOfflineRegistry Registry;
		FAnimGenOfflineCharacterFavoriteStore Store(Registry);
		const FAssetData AssetData(Asset.Get());
		Store.LoadAssets(MakeArrayView(&AssetData, 1));
		Store.PrepareFavoriteFile = [](const FString&, FText&)
			{
				return true;
			};
		Store.SaveFavoriteFile = [](UAnimGenOfflineCharacterFavoriteAsset&)
			{
				return FAnimGenOfflineCharacterFavoriteSaveResult{
					false, FText::FromString(TEXT("Simulated character favorite save failure"))};
			};

		FAnimGenOfflineCharacterFavorite UpdatedFavorite = OriginalFavorite;
		UpdatedFavorite.Name = TEXT("Updated Name");
		const FAnimGenOfflineCharacterFavoriteSaveResult Result = Store.SaveFavorite(UpdatedFavorite);
		TestFalse(TEXT("The simulated character favorite save fails"), Result.bSaved);
		TestEqual(TEXT("A failed save restores the asset favorite"), Asset->Favorite.Name, OriginalFavorite.Name);
		TestFalse(TEXT("A failed save restores the package dirty state"), Asset->GetPackage()->IsDirty());
		return true;
	}

	// 1. Load an asset marked as a plugin override without registering its original plugin default.
	// 2. Verify that it remains available and editable as a project favorite.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteStaleOverrideRegression337541Test,
		"Animation.AnimGenOffline.Core.CharacterFavorites.Assets.Regression337541StaleOverride",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterFavoriteStaleOverrideRegression337541Test::RunTest(const FString& Parameters)
	{
		using namespace CharacterFavoriteAssetTests;
		const FString PackageName = TEXT("/Engine/Transient/CharacterFavoriteStaleOverride_") +
			FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FAnimGenOfflineCharacterFavorite Favorite = MakeFavorite(TEXT("Plugin.StaleOverride"), TEXT("Stale Override"));
		TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> Asset = MakeFavoriteAsset(PackageName, Favorite);
		Asset->bOverridesPluginDefault = true;

		FAnimGenOfflineRegistry Registry;
		FAnimGenOfflineCharacterFavoriteStore Store(Registry);
		const FAssetData AssetData(Asset.Get());
		Store.LoadAssets(MakeArrayView(&AssetData, 1));
		if (!TestEqual(TEXT("The stale override remains available as a project favorite"), Store.GetFavorites().Num(), 1))
		{
			return false;
		}
		TestFalse(TEXT("An override without a registered plugin default remains editable"),
			Store.GetFavorites()[0].bIsPluginDefault);
		return true;
	}

	// 1. Create and duplicate favorites with simulated file writes, checking name uniqueness and thumbnail copying.
	// 2. Verify that source control is requested only when enabled and that an add failure preserves the locally saved favorite.
	// 3. Force a file write failure and verify that creation reports the error and removes the unsaved entry.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteOptionalSourceControlTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.Assets.OptionalSourceControl",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterFavoriteOptionalSourceControlTest::RunTest(const FString& Parameters)
	{
		using namespace CharacterFavoriteAssetTests;
		FAnimGenOfflineRegistry Registry;
		FAnimGenOfflineCharacterFavoriteStore Store(Registry);
		Store.LoadAssets(TConstArrayView<FAssetData>());
		// Creating a favorite builds a package under the live project favorite path, so never leave one registered or dirty.
		ON_SCOPE_EXIT
		{
			for (const FAnimGenOfflineStoredCharacterFavorite& StoredFavorite : Store.GetFavorites())
			{
				UAnimGenOfflineCharacterFavoriteAsset* SavedAsset = StoredFavorite.Asset.Get();
				if (!SavedAsset)
				{
					continue;
				}
				FAssetRegistryModule::AssetDeleted(SavedAsset);
				if (UPackage* SavedPackage = SavedAsset->GetPackage())
				{
					SavedPackage->SetDirtyFlag(false);
				}
				SavedAsset->MarkAsGarbage();
			}
		};
		Store.PrepareFavoriteFile = [](const FString&, FText&)
			{
				return true;
			};
		Store.SaveFavoriteFile = [](UAnimGenOfflineCharacterFavoriteAsset&)
			{
				return FAnimGenOfflineCharacterFavoriteSaveResult{true, FText::GetEmpty()};
			};
		int32 NumAddRequests = 0;
		Store.AddFavoriteFile = [&NumAddRequests](const FString&, FText&)
			{
				++NumAddRequests;
				return true;
			};

		const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		FAnimGenOfflineCharacterFavorite LocalFavorite = MakeFavorite(*(TestId + TEXT("Local")), TEXT("Local Favorite"));
		TestTrue(TEXT("A new favorite can be saved without requesting source control"),
			Store.SaveFavorite(LocalFavorite, false).bSaved);
		TestEqual(TEXT("Local favorite creation does not mark the asset for add"), NumAddRequests, 0);
		TestFalse(TEXT("Favorite names are unique regardless of case or surrounding whitespace"),
			Store.IsFavoriteNameAvailable(TEXT("  LOCAL FAVORITE  ")));
		TestTrue(TEXT("An existing favorite may retain its own name"),
			Store.IsFavoriteNameAvailable(TEXT("Local Favorite"), LocalFavorite.FavoriteId));
		FAnimGenOfflineCharacterFavorite DuplicateNameFavorite =
			MakeFavorite(*(TestId + TEXT("DuplicateName")), TEXT(" local favorite "));
		const FAnimGenOfflineCharacterFavoriteSaveResult DuplicateNameResult = Store.SaveFavorite(DuplicateNameFavorite, false);
		TestFalse(TEXT("The store rejects a duplicate favorite name"), DuplicateNameResult.bSaved);
		TestFalse(TEXT("A duplicate favorite name reports an error"), DuplicateNameResult.Error.IsEmpty());

		const FAnimGenOfflineStoredCharacterFavorite* StoredLocalFavorite = Store.GetFavorites().FindByPredicate(
			[FavoriteId = LocalFavorite.FavoriteId](const FAnimGenOfflineStoredCharacterFavorite& StoredFavorite)
			{
				return StoredFavorite.Favorite.FavoriteId == FavoriteId;
			});
		if (TestNotNull(TEXT("The local favorite is available for duplication"), StoredLocalFavorite) && StoredLocalFavorite)
		{
			UAnimGenOfflineCharacterFavoriteAsset* LocalAsset = StoredLocalFavorite->Asset.Get();
			if (TestNotNull(TEXT("The local favorite has an asset"), LocalAsset) && LocalAsset)
			{
				FObjectThumbnail SourceThumbnail;
				SourceThumbnail.SetImageSize(2, 2);
				const FColor SourcePixels[] = {FColor::Red, FColor::Green, FColor::Blue, FColor::White};
				TArray<uint8>& SourceImageData = SourceThumbnail.AccessImageData();
				SourceImageData.AddUninitialized(sizeof(SourcePixels));
				FMemory::Memcpy(SourceImageData.GetData(), SourcePixels, sizeof(SourcePixels));
				TestTrue(TEXT("The source favorite accepts a thumbnail"),
					FAnimGenOfflineCharacterFavoriteStore::ApplyThumbnail(*LocalAsset, SourceThumbnail));

				FAnimGenOfflineCharacterFavorite DuplicateFavorite = LocalFavorite;
				DuplicateFavorite.FavoriteId = FName(*(TestId + TEXT("Duplicate")));
				DuplicateFavorite.Name = TEXT("Duplicate Favorite");
				TestTrue(TEXT("Duplicating a favorite succeeds"),
					Store.DuplicateFavorite(LocalFavorite.FavoriteId, DuplicateFavorite, false).bSaved);
				const FAnimGenOfflineStoredCharacterFavorite* StoredDuplicate = Store.GetFavorites().FindByPredicate(
					[FavoriteId = DuplicateFavorite.FavoriteId](const FAnimGenOfflineStoredCharacterFavorite& StoredFavorite)
					{
						return StoredFavorite.Favorite.FavoriteId == FavoriteId;
					});
				if (TestNotNull(TEXT("The duplicate favorite is available"), StoredDuplicate) && StoredDuplicate)
				{
					FObjectThumbnail DuplicateThumbnail;
					const UAnimGenOfflineCharacterFavoriteAsset* DuplicateAsset = StoredDuplicate->Asset.Get();
					TestTrue(TEXT("The duplicate retains the source thumbnail"),
						DuplicateAsset &&
						ThumbnailTools::AssetHasCustomThumbnail(DuplicateAsset->GetFullName(), DuplicateThumbnail) &&
						DuplicateThumbnail.GetUncompressedImageData() == SourceThumbnail.GetUncompressedImageData());
				}
			}
		}

		FAnimGenOfflineCharacterFavorite SharedFavorite = MakeFavorite(*(TestId + TEXT("Shared")), TEXT("Shared Favorite"));
		TestTrue(TEXT("A new favorite can request source control"),
			Store.SaveFavorite(SharedFavorite, true).bSaved);
		TestEqual(TEXT("Requested source control marks the new asset for add"), NumAddRequests, 1);

		Store.AddFavoriteFile = [&NumAddRequests](const FString&, FText& OutError)
			{
				++NumAddRequests;
				OutError = FText::FromString(TEXT("Simulated source control failure"));
				return false;
			};
		FAnimGenOfflineCharacterFavorite AddFailureFavorite =
			MakeFavorite(*(TestId + TEXT("AddFailure")), TEXT("Add Failure Favorite"));
		const FAnimGenOfflineCharacterFavoriteSaveResult AddFailureResult = Store.SaveFavorite(AddFailureFavorite, true);
		TestTrue(TEXT("A source control failure does not discard the locally saved favorite"), AddFailureResult.bSaved);
		TestFalse(TEXT("A source control failure is reported"), AddFailureResult.Error.IsEmpty());
		TestEqual(TEXT("The failed source control operation was attempted"), NumAddRequests, 2);
		TestTrue(TEXT("The locally saved favorite remains in the store after a source control failure"),
			Store.GetFavorites().ContainsByPredicate(
				[FavoriteId = AddFailureFavorite.FavoriteId](const FAnimGenOfflineStoredCharacterFavorite& StoredFavorite)
				{
					return StoredFavorite.Favorite.FavoriteId == FavoriteId;
				}));

		Store.SaveFavoriteFile = [](UAnimGenOfflineCharacterFavoriteAsset&)
			{
				return FAnimGenOfflineCharacterFavoriteSaveResult{
					false, FText::FromString(TEXT("Simulated file write failure"))};
			};
		FAnimGenOfflineCharacterFavorite WriteFailureFavorite =
			MakeFavorite(*(TestId + TEXT("WriteFailure")), TEXT("Write Failure Favorite"));
		const FAnimGenOfflineCharacterFavoriteSaveResult WriteFailureResult = Store.SaveFavorite(WriteFailureFavorite, false);
		TestFalse(TEXT("A file write failure fails favorite creation"), WriteFailureResult.bSaved);
		TestFalse(TEXT("A file write failure is reported"), WriteFailureResult.Error.IsEmpty());
		TestFalse(TEXT("A favorite that could not be written is removed from the store"),
			Store.GetFavorites().ContainsByPredicate(
				[FavoriteId = WriteFailureFavorite.FavoriteId](const FAnimGenOfflineStoredCharacterFavorite& StoredFavorite)
				{
					return StoredFavorite.Favorite.FavoriteId == FavoriteId;
				}));

		return true;
	}
}

// 1. Register ten project favorites in nested paths, with one containing invalid data, and reload the store.
// 2. Verify that recursive discovery retains the other nine and leaves the store usable without a blocking load error.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteRegistryPartialLoadTest,
	"Animation.AnimGenOffline.Core.CharacterFavorites.Assets.RegistryPartialLoad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCharacterFavoriteRegistryPartialLoadTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace CharacterFavoriteAssetTests;
	FAnimGenOfflineRegistry Registry;
	FAnimGenOfflineCharacterFavoriteStore Store(Registry);
	FText LoadError;
	// The baseline count is only stable once both discovery paths are fully scanned, otherwise the background scan shifts it.
	const TArray<FString> DiscoveryPaths =
	{
		FAnimGenOfflineCharacterFavoriteStore::GetProjectFavoritePackagePath().ToString(),
		FAnimGenOfflineCharacterFavoriteStore::GetLegacyProjectFavoritePackagePath().ToString()
	};
	FAssetRegistryModule::GetRegistry().ScanPathsSynchronous(DiscoveryPaths, true);
	TestTrue(TEXT("The baseline favorite store loads"), Store.Load(LoadError));
	const int32 NumBaselineFavorites = Store.GetFavorites().Num();
	const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString PackageRoot = FAnimGenOfflineCharacterFavoriteStore::GetProjectFavoritePackagePath().ToString() / TestId;
	TArray<TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset>> Assets;
	Assets.Reserve(10);
	ON_SCOPE_EXIT
	{
		for (const TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset>& Asset : Assets)
		{
			FAssetRegistryModule::AssetDeleted(Asset.Get());
			Asset->MarkAsGarbage();
		}
	};
	for (int32 FavoriteIndex = 0; FavoriteIndex < 10; ++FavoriteIndex)
	{
		const FString FavoriteName = FString::Printf(TEXT("Favorite%d"), FavoriteIndex);
		const FString FavoritePackageRoot = FavoriteIndex == 9
			? FAnimGenOfflineCharacterFavoriteStore::GetLegacyProjectFavoritePackagePath().ToString() / TestId
			: PackageRoot;
		Assets.Add(MakeFavoriteAsset(FavoritePackageRoot / FavoriteName,
			MakeFavorite(*(TestId + FavoriteName), FavoriteIndex == 4 ? TEXT("") : *FavoriteName)));
		FAssetRegistryModule::AssetCreated(Assets.Last().Get());
	}
	AddExpectedError(Assets[4]->GetPathName() + TEXT(": invalid favorite ID, name, or pose generator path."),
		EAutomationExpectedErrorFlags::Contains, 1);
	LoadError = FText::FromString(TEXT("Previous error"));
	TestTrue(TEXT("Registry loading succeeds despite an invalid favorite"), Store.Load(LoadError));
	TestTrue(TEXT("The store remains editable"), Store.IsLoaded());

	// A skipped favorite is reported so the dialog banner can surface it, without failing the load.
	// The invalid favorite carries an empty name, so the store reports it by asset name instead.
	TestFalse(TEXT("A skipped favorite is reported to the caller"), LoadError.IsEmpty());
	TestTrue(TEXT("The reported error names the skipped favorite"),
		LoadError.ToString().Contains(TEXT("Favorite4")));
	TestEqual(TEXT("Recursive discovery keeps the other nine favorites"), Store.GetFavorites().Num(), NumBaselineFavorites + 9);
	for (int32 FavoriteIndex = 0; FavoriteIndex < Assets.Num(); ++FavoriteIndex)
	{
		const bool bFavoriteLoaded = Store.GetFavorites().ContainsByPredicate(
			[FavoriteId = Assets[FavoriteIndex]->Favorite.FavoriteId](const FAnimGenOfflineStoredCharacterFavorite& Favorite)
			{
				return Favorite.Favorite.FavoriteId == FavoriteId;
			});
		TestEqual(TEXT("Only the invalid favorite is skipped"), bFavoriteLoaded, FavoriteIndex != 4);
	}
	return true;
}

namespace UE::AnimGenOffline
{
	// 1. Capture red and green thumbnails on a selected favorite, then undo and redo both captures.
	// 2. Verify thumbnail pixels, card refresh, dirty state, search, selection, and pending character settings.
	// 3. Verify undo and redo retain the file preparation callback and plugin defaults reject capture.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteThumbnailUndoTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.Assets.ThumbnailUndo",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterFavoriteThumbnailUndoTest::RunTest(const FString& Parameters)
	{
		using namespace CharacterFavoriteAssetTests;
		AddExpectedMessagePlain(TEXT("Failed to find object 'Object /AnimGenOffline/Tests/Characters/ThumbnailUndoMesh.ThumbnailUndoMesh'"),
			ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		const FString AssetName = TEXT("ThumbnailUndo_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> Asset = MakeFavoriteAsset(
			FAnimGenOfflineCharacterFavoriteStore::GetProjectFavoritePackagePath().ToString() / AssetName,
			MakeFavorite(*AssetName, *AssetName));
		Asset->Favorite.Settings.SkeletalMeshPath = FSoftObjectPath(TEXT("/AnimGenOffline/Tests/Characters/ThumbnailUndoMesh.ThumbnailUndoMesh"));
		Asset->Favorite.Settings.ControlRigAssetPath.Reset();
		FAssetRegistryModule::AssetCreated(Asset.Get());
		ON_SCOPE_EXIT
		{
			GEditor->ResetTransaction(FText::FromString(TEXT("Character favorite thumbnail undo test teardown")));
			FAssetRegistryModule::AssetDeleted(Asset.Get());
			Asset->GetPackage()->SetDirtyFlag(false);
			Asset->MarkAsGarbage();
		};
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.InitialFavoriteId(Asset->Favorite.FavoriteId);
		if (!TestTrue(TEXT("The initial source favorite is selected while constructing the window"), Dialog->HasSelectedFavorite()))
		{
			return false;
		}
		Dialog->FavoriteSearchBox->SetText(FText::FromString(AssetName));
		Dialog->Options.bCreateSpline = !Asset->Favorite.Settings.bCreateSpline;
		const FAnimGenOfflineCharacterSettings PendingSettings = Dialog->CaptureCharacterSettings();
		const FString ObjectFullName = Asset->GetFullName();
		const auto MakeThumbnail = [](FColor Color)
			{
				FObjectThumbnail Thumbnail;
				Thumbnail.SetImageSize(2, 2);
				const FColor Pixels[] = {Color, Color, Color, Color};
				TArray<uint8>& ImageData = Thumbnail.AccessImageData();
				ImageData.AddUninitialized(sizeof(Pixels));
				FMemory::Memcpy(ImageData.GetData(), Pixels, sizeof(Pixels));
				return Thumbnail;
			};
		const auto HasThumbnailColor = [ObjectFullName](FColor Color)
			{
				FObjectThumbnail Thumbnail;
				if (!ThumbnailTools::AssetHasCustomThumbnail(ObjectFullName, Thumbnail))
				{
					return false;
				}
				const TArray<uint8>& ImageData = Thumbnail.GetUncompressedImageData();
				FColor ActualColor;
				if (ImageData.Num() < sizeof(ActualColor))
				{
					return false;
				}
				FMemory::Memcpy(&ActualColor, ImageData.GetData(), sizeof(ActualColor));
				return ActualColor == Color;
			};
		TestFalse(TEXT("The favorite starts without a custom thumbnail"), ThumbnailTools::AssetHasCustomThumbnail(ObjectFullName));
		FObjectThumbnail RedThumbnail = MakeThumbnail(FColor::Red);
		FObjectThumbnail GreenThumbnail = MakeThumbnail(FColor::Green);
		{
			FScopedTransaction Transaction(TEXT("AnimGenOfflineCharacterFavoriteThumbnail"), FText::FromString(TEXT("Capture Red Thumbnail")), Asset.Get());
			TestTrue(TEXT("The first capture can be applied"), FAnimGenOfflineCharacterFavoriteStore::ApplyThumbnail(*Asset, RedThumbnail));
		}
		{
			FScopedTransaction Transaction(TEXT("AnimGenOfflineCharacterFavoriteThumbnail"), FText::FromString(TEXT("Capture Green Thumbnail")), Asset.Get());
			TestTrue(TEXT("A replacement capture can be applied"), FAnimGenOfflineCharacterFavoriteStore::ApplyThumbnail(*Asset, GreenThumbnail));
		}
		Asset->GetPackage()->SetDirtyFlag(false);
		TestTrue(TEXT("The replacement thumbnail is current"), HasThumbnailColor(FColor::Green));
		TestTrue(TEXT("The dialog executes the editor Undo command"), Dialog->UndoCommands->ExecuteAction(FGenericCommands::Get().Undo.ToSharedRef()));
		TestTrue(TEXT("Undo restores the previous capture"), HasThumbnailColor(FColor::Red));
		TestTrue(TEXT("Undo marks the restored favorite dirty for saving"), Asset->GetPackage()->IsDirty());
		TestTrue(TEXT("Undo refreshes the open favorite card"), Dialog->SelectedFavorite.IsValid() && Dialog->SelectedFavorite->CapturedThumbnailBrush.IsValid());
		TestTrue(TEXT("The first capture can also be undone"), GEditor->UndoTransaction());
		TestFalse(TEXT("Undoing the first capture restores no custom thumbnail"), ThumbnailTools::AssetHasCustomThumbnail(ObjectFullName));
		TestTrue(TEXT("The card returns to its thumbnail fallback"), Dialog->SelectedFavorite.IsValid() && !Dialog->SelectedFavorite->CapturedThumbnailBrush.IsValid());
		TestTrue(TEXT("The dialog executes the editor Redo command"), Dialog->UndoCommands->ExecuteAction(FGenericCommands::Get().Redo.ToSharedRef()));
		TestTrue(TEXT("Redo restores the first capture"), HasThumbnailColor(FColor::Red));
		TestTrue(TEXT("The replacement capture can be redone"), GEditor->RedoTransaction());
		TestTrue(TEXT("Redo restores the replacement capture"), HasThumbnailColor(FColor::Green));
		TestTrue(TEXT("Undo and redo preserve unsaved character settings"), Dialog->CaptureCharacterSettings() == PendingSettings);
		TestEqual(TEXT("Undo and redo preserve the favorite search"), Dialog->FavoriteSearchBox->GetText().ToString(), AssetName);
		TestEqual(TEXT("Undo and redo preserve the selected favorite ID"), Dialog->Options.CharacterFavoriteId, Asset->Favorite.FavoriteId);
		TestTrue(TEXT("Cleanup undoes the replacement capture"), GEditor->UndoTransaction());
		TestTrue(TEXT("Cleanup undoes the first capture"), GEditor->UndoTransaction());

		const TSharedRef<int32> NumRestorePreparations = MakeShared<int32>(0);
		{
			FScopedTransaction Transaction(TEXT("AnimGenOfflineCharacterFavoriteThumbnail"), FText::FromString(TEXT("Capture With File Preparation")), Asset.Get());
			FAnimGenOfflineCharacterFavoriteStore::ApplyThumbnail(*Asset, RedThumbnail,
				[NumRestorePreparations](const FString& Filename, FText& OutError)
				{
					++*NumRestorePreparations;
					OutError = FText::FromString(TEXT("Unit test file preparation failure"));
					return false;
				});
		}
		AddExpectedError(TEXT("Could not save restored character favorite thumbnail"), EAutomationExpectedErrorFlags::Contains, 2);
		TestTrue(TEXT("Undo executes the captured file preparation callback"), GEditor->UndoTransaction());
		TestEqual(TEXT("Undo attempts to prepare the asset file"), *NumRestorePreparations, 1);
		TestTrue(TEXT("Redo retains the file preparation callback"), GEditor->RedoTransaction());
		TestEqual(TEXT("Redo also attempts to prepare the asset file"), *NumRestorePreparations, 2);

		FAnimGenOfflineRegistry Registry;
		Registry.RegisterDefaultCharacterFavorite(Asset->Favorite);
		FAnimGenOfflineCharacterFavoriteStore Store(Registry);
		FText LoadError;
		Store.Load(LoadError);
		TArray<FColor> Bitmap;
		Bitmap.Init(FColor::Black, ThumbnailTools::DefaultThumbnailSize * ThumbnailTools::DefaultThumbnailSize);
		TestFalse(TEXT("Plugin defaults are protected by the store as well as the menu"), Store.SaveThumbnail(Asset->Favorite.FavoriteId, Bitmap).bSaved);
		return true;
	}
}
namespace UE::AnimGenOffline
{
	// 1. Save a favorite and two thumbnail captures into temporary asset files, then destroy the originating store.
	// 2. Undo and redo each capture and verify the on-disk pixels, removal of the first capture, and package dirty state.
	// 3. In PreparationFailure, reject checkout during undo, verify the saved file is unchanged, and recover on redo.
	IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineCharacterFavoriteThumbnailPersistenceTest,
		"Animation.AnimGenOffline.Core.CharacterFavorites.Assets.ThumbnailPersistence",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	void FAnimGenOfflineCharacterFavoriteThumbnailPersistenceTest::GetTests(TArray<FString>& OutNames, TArray<FString>& OutCommands) const
	{
		OutNames.Append({TEXT("UndoRedo"), TEXT("PreparationFailure")});
		OutCommands.Append({TEXT("UndoRedo"), TEXT("PreparationFailure")});
	}

	bool FAnimGenOfflineCharacterFavoriteThumbnailPersistenceTest::RunTest(const FString& Parameters)
	{
		using namespace CharacterFavoriteAssetTests;
		const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString MountRoot = TEXT("/FavoriteThumbnailTest_") + TestId + TEXT("/");
		const FString TestDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/ThumbnailPersistence") / TestId) + TEXT("/");
		if (!IFileManager::Get().MakeDirectory(*TestDirectory, true))
		{
			AddError(TEXT("Could not create the thumbnail persistence test directory"));
			return false;
		}
		FPackageName::RegisterMountPoint(MountRoot, TestDirectory);
		const FString PackageName = MountRoot + TEXT("Favorite");
		const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
		ON_SCOPE_EXIT
		{
			CollectGarbage(RF_NoFlags);
			IFileManager::Get().Delete(*Filename, false, true);
			FPackageName::UnRegisterMountPoint(MountRoot, TestDirectory);
			IFileManager::Get().DeleteDirectory(*TestDirectory, false, false);
		};
		const TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> Asset = MakeFavoriteAsset(PackageName, MakeFavorite(*TestId, TEXT("Disk Thumbnail")));
		ON_SCOPE_EXIT
		{
			GEditor->ResetTransaction(FText::FromString(TEXT("Character favorite thumbnail persistence test teardown")));
			FAssetRegistryModule::AssetDeleted(Asset.Get());
			Asset->GetPackage()->SetDirtyFlag(false);
			Asset->MarkAsGarbage();
		};
		struct FPreparationState
		{
			bool bAllowSave = true;
			int32 NumCalls = 0;
		};
		const TSharedRef<FPreparationState> PreparationState = MakeShared<FPreparationState>();
		FAnimGenOfflineRegistry Registry;
		TUniquePtr<FAnimGenOfflineCharacterFavoriteStore> Store = MakeUnique<FAnimGenOfflineCharacterFavoriteStore>(Registry);
		Store->PrepareThumbnailFile = [PreparationState](const FString& PreparedFilename, FText& OutError)
			{
				++PreparationState->NumCalls;
				if (!PreparationState->bAllowSave)
				{
					OutError = FText::FromString(TEXT("Simulated checkout failure"));
					return false;
				}
				return true;
			};
		const FAssetData AssetData(Asset.Get());
		Store->LoadAssets(MakeArrayView(&AssetData, 1));
		ThumbnailTools::CacheEmptyThumbnail(Asset->GetFullName(), Asset->GetPackage());
		if (!TestTrue(TEXT("The baseline favorite is saved to a temporary asset file"), Store->SaveAsset(*Asset, false).bSaved))
		{
			return false;
		}
		const FName ObjectFullName(*Asset->GetFullName());
		const auto ReadDiskThumbnail = [Filename, ObjectFullName](FObjectThumbnail& OutThumbnail)
			{
				OutThumbnail = FObjectThumbnail();
				TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Filename));
				if (!Reader)
				{
					return false;
				}
				FPackageFileSummary Summary;
				*Reader << Summary;
				if (Reader->IsError() || Summary.Tag != PACKAGE_FILE_TAG)
				{
					return false;
				}
				if (Summary.ThumbnailTableOffset == 0)
				{
					return true;
				}
				Reader.Reset();
				FThumbnailMap DiskThumbnails;
				if (!ThumbnailTools::LoadThumbnailsFromPackageDirectly(Filename, TSet<FName>{ObjectFullName}, DiskThumbnails, Filename))
				{
					return false;
				}
				if (const FObjectThumbnail* Thumbnail = DiskThumbnails.Find(ObjectFullName))
				{
					OutThumbnail = *Thumbnail;
				}
				return true;
			};
		const auto DiskHasColor = [ReadDiskThumbnail](FColor ExpectedColor)
			{
				FObjectThumbnail Thumbnail;
				if (!ReadDiskThumbnail(Thumbnail) || Thumbnail.IsEmpty())
				{
					return false;
				}
				const TArray<uint8>& ImageData = Thumbnail.GetUncompressedImageData();
				if (ImageData.Num() != ThumbnailTools::DefaultThumbnailSize * ThumbnailTools::DefaultThumbnailSize * sizeof(FColor))
				{
					return false;
				}
				FColor ActualColor;
				FMemory::Memcpy(&ActualColor, ImageData.GetData(), sizeof(ActualColor));
				return FMath::Abs(static_cast<int32>(ActualColor.R) - ExpectedColor.R) <= 3 &&
					FMath::Abs(static_cast<int32>(ActualColor.G) - ExpectedColor.G) <= 3 &&
					FMath::Abs(static_cast<int32>(ActualColor.B) - ExpectedColor.B) <= 3;
			};
		FObjectThumbnail DiskThumbnail;
		TestTrue(TEXT("The baseline package is readable"), ReadDiskThumbnail(DiskThumbnail));
		TestTrue(TEXT("The baseline package has no captured image"), DiskThumbnail.IsEmpty());
		TArray<FColor> Bitmap;
		Bitmap.Init(FColor::Red, ThumbnailTools::DefaultThumbnailSize * ThumbnailTools::DefaultThumbnailSize);
		if (!TestTrue(TEXT("Capture saves the red thumbnail"), Store->SaveThumbnail(Asset->Favorite.FavoriteId, Bitmap).bSaved))
		{
			return false;
		}
		TestTrue(TEXT("The first capture is present on disk"), DiskHasColor(FColor::Red));
		Bitmap.Init(FColor::Green, Bitmap.Num());
		if (!TestTrue(TEXT("Capture saves the green thumbnail"), Store->SaveThumbnail(Asset->Favorite.FavoriteId, Bitmap).bSaved))
		{
			return false;
		}
		TestTrue(TEXT("The second capture is present on disk"), DiskHasColor(FColor::Green));
		Store.Reset();

		if (Parameters == TEXT("PreparationFailure"))
		{
			PreparationState->bAllowSave = false;
			AddExpectedError(TEXT("Could not save restored character favorite thumbnail"), EAutomationExpectedErrorFlags::Contains, 1);
			TestTrue(TEXT("Undo still restores the in-memory thumbnail when checkout fails"), GEditor->UndoTransaction());
			TestTrue(TEXT("A failed checkout leaves the saved file unchanged"), DiskHasColor(FColor::Green));
			TestTrue(TEXT("A failed undo save leaves the favorite dirty"), Asset->GetPackage()->IsDirty());
			PreparationState->bAllowSave = true;
			TestTrue(TEXT("Redo can save again once file preparation succeeds"), GEditor->RedoTransaction());
			TestTrue(TEXT("Redo persists the green image after recovery"), DiskHasColor(FColor::Green));
		}

		const int32 NumPreparationsBeforeUndo = PreparationState->NumCalls;
		TestTrue(TEXT("Undo succeeds after the originating store is destroyed"), GEditor->UndoTransaction());
		TestEqual(TEXT("Undo checks file editability again"), PreparationState->NumCalls, NumPreparationsBeforeUndo + 1);
		TestTrue(TEXT("Undo writes the red thumbnail back to the asset file"), DiskHasColor(FColor::Red));
		TestFalse(TEXT("A successful undo save leaves no unsaved thumbnail"), Asset->GetPackage()->IsDirty());
		TestTrue(TEXT("Undo can remove the first capture"), GEditor->UndoTransaction());
		TestTrue(TEXT("The asset remains readable after removing its first capture"), ReadDiskThumbnail(DiskThumbnail));
		TestTrue(TEXT("Undo persists the absence of a captured thumbnail"), DiskThumbnail.IsEmpty());
		TestTrue(TEXT("Redo restores the first capture"), GEditor->RedoTransaction());
		TestTrue(TEXT("Redo writes the red thumbnail to disk"), DiskHasColor(FColor::Red));
		TestTrue(TEXT("Redo restores the replacement capture"), GEditor->RedoTransaction());
		TestTrue(TEXT("Redo writes the green thumbnail to disk"), DiskHasColor(FColor::Green));
		TestFalse(TEXT("A successful redo save leaves no unsaved thumbnail"), Asset->GetPackage()->IsDirty());
		return true;
	}
}
#endif
