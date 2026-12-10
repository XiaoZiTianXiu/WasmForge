// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineCharacterFavorite.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Internationalization/Text.h"
#include "ISourceControlProvider.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"

struct FAssetData;
class FObjectThumbnail;
class UAnimGenOfflineCharacterFavoriteAsset;

namespace UE::AnimGenOffline
{
	class FAnimGenOfflineRegistry;

	struct FAnimGenOfflineStoredCharacterFavorite
	{
		FAnimGenOfflineCharacterFavorite Favorite;
		TSoftObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> Asset;
		FSoftObjectPath DefaultThumbnailAssetPath;
		bool bIsPluginDefault = false;
		bool bHasRegistryMetadata = false;
	};

	// Runtime assets and legacy editor blueprints expose different Control Rig interfaces.
	// Resolves only the class so filtering does not load each asset.
	bool IsControlRigAsset(const FAssetData& AssetData);

	struct FAnimGenOfflineCharacterFavoriteEnvironment
	{
		// Answers availability from the asset registry without loading assets, for the given generator class to
		// generation mesh map. Lookups are cached per environment, and NumExpectedFavorites sizes that cache.
		static TSharedRef<FAnimGenOfflineCharacterFavoriteEnvironment> MakeFromAssetRegistry(
			TMap<FSoftClassPath, FSoftObjectPath> InGeneratorMeshes, int32 NumExpectedFavorites);

		TMap<FSoftClassPath, FSoftObjectPath> GeneratorMeshes;
		TFunction<bool(const FSoftObjectPath& AssetPath, bool bSkeletalMesh)> IsAssetAvailable;
		TFunction<bool(const FSoftObjectPath& AssetPath)> IsRetargeterAvailable;
		TFunction<bool(const FSoftClassPath& ClassPath)> IsActorClassAvailable;

		bool IsAvailable(const FAnimGenOfflineCharacterFavorite& Favorite) const;
		bool IsAvailable(const FAnimGenOfflineCharacterSettings& Settings) const;
		FText GetIncompleteReason(const FAnimGenOfflineCharacterSettings& Settings) const;
	};

	// What a favorite file operation did in source control. Nothing produces Submitted. It is listed so a test can assert that.
	enum class EAnimGenOfflineFavoriteSourceControlAction : uint8
	{
		None,
		CheckedOut,
		MarkedForAdd,
		OpenedForDelete,
		RevertedAdd,
		Submitted
	};

	// The name a script result reports for a source control action, such as checked_out.
	const TCHAR* GetFavoriteSourceControlActionName(EAnimGenOfflineFavoriteSourceControlAction Action);

	struct FAnimGenOfflineCharacterFavoriteSaveResult
	{
		bool bSaved = false;
		FText Error;

		// What the call did in source control, as the file operation itself reported it.
		EAnimGenOfflineFavoriteSourceControlAction SourceControlAction = EAnimGenOfflineFavoriteSourceControlAction::None;

		// True when removing the project override of a plugin default brought the default back.
		bool bRestoredPluginDefault = false;
	};

#if WITH_DEV_AUTOMATION_TESTS
	// File and asset operations a test puts in place of the real ones, so favorites are saved and deleted with nothing on disk.
	// An unset function keeps the real operation.
	struct FAnimGenOfflineCharacterFavoriteFileOverrides
	{
		TFunction<bool(const FString& Filename, FText& OutError)> PrepareFavoriteFile;
		TFunction<bool(const FString& Filename, FText& OutError)> PrepareThumbnailFile;
		TFunction<bool(const FString& Filename, FText& OutError)> CanAddFavoriteFile;
		TFunction<bool(const FString& Filename, FText& OutError)> AddFavoriteFile;
		TFunction<FAnimGenOfflineCharacterFavoriteSaveResult(UAnimGenOfflineCharacterFavoriteAsset& Asset)> SaveFavoriteFile;
		TFunction<bool(UAnimGenOfflineCharacterFavoriteAsset& Asset)> DeleteFavoriteAsset;

		// Hears every source control action a file operation reports, with the file it was for.
		TFunction<void(EAnimGenOfflineFavoriteSourceControlAction Action, const FString& Filename)> RecordSourceControlAction;
	};
#endif

	// Project favorites are independent assets so unrelated edits never contend for one binary file.
	class FAnimGenOfflineCharacterFavoriteStore
	{
	public:
		explicit FAnimGenOfflineCharacterFavoriteStore(FAnimGenOfflineRegistry& InRegistry);

		static FName GetProjectFavoritePackagePath();

		// Favorites saved by earlier versions live here and are still discovered on load.
		static FName GetLegacyProjectFavoritePackagePath();

		/**
		 * Reads every project favorite and plugin default. Always keeps the favorites that did read, and reports the ones skipped
		 * along the way through OutError.
		 * @param OutError Names the favorites that were skipped, or is empty.
		 * @param bAllowSynchronousLoads Whether favorites without registry metadata may be loaded now. Otherwise only loaded ones are read.
		 * @param DeferredAssets Favorites still loading elsewhere. They are left out silently instead of being reported as skipped.
		 * @return Always true.
		 */
		bool Load(FText& OutError, bool bAllowSynchronousLoads = true, TConstArrayView<FSoftObjectPath> DeferredAssets = {});

		// True once Load or LoadAssets has run. Favorites can only be saved through a loaded store.
		bool IsLoaded() const;
		const TArray<FAnimGenOfflineStoredCharacterFavorite>& GetFavorites() const;
		bool IsFavoriteNameAvailable(const FString& Name, FName FavoriteIdToIgnore = NAME_None) const;

		FAnimGenOfflineCharacterFavoriteSaveResult SaveFavorite(
			const FAnimGenOfflineCharacterFavorite& Favorite,
			bool bAddNewAssetToSourceControl = false);
		UAnimGenOfflineCharacterFavoriteAsset* LoadFavoriteAsset(FName FavoriteId, bool bAllowSynchronousLoad = true) const;
		FAnimGenOfflineCharacterFavoriteSaveResult DuplicateFavorite(
			FName SourceFavoriteId,
			const FAnimGenOfflineCharacterFavorite& Favorite,
			bool bAddNewAssetToSourceControl = false);
		FAnimGenOfflineCharacterFavoriteSaveResult RemoveFavorite(FName FavoriteId);
		FAnimGenOfflineCharacterFavoriteSaveResult SaveThumbnail(FName FavoriteId, TArrayView64<const FColor> Bitmap);
		bool IsSourceControlAvailable() const;
		void GetFavoriteFilenames(TArray<FString>& OutFilenames) const;
		void GetLocalFavoriteIds(TSet<FName>& OutFavoriteIds, EStateCacheUsage::Type StateCacheUsage = EStateCacheUsage::ForceUpdate) const;
		bool CanAddFavoriteToSourceControl(FName FavoriteId) const;
		bool AddFavoriteToSourceControl(FName FavoriteId, FText& OutError) const;

		// Marks the favorite file for add and reports what was done. It never submits.
		FAnimGenOfflineCharacterFavoriteSaveResult MarkFavoriteForAdd(FName FavoriteId) const;

		// The file a favorite asset is saved to, or an empty string for a plugin default without a project asset.
		FString GetFavoriteFilename(FName FavoriteId) const;

		// Tells the store what a file operation did in source control. The real operations and the ones a test puts in place call it.
		static void ReportSourceControlAction(EAnimGenOfflineFavoriteSourceControlAction Action, const FString& Filename);

#if WITH_DEV_AUTOMATION_TESTS
		// Every store constructed while overrides are set uses them. Null restores the real operations for later stores.
		static void SetFileOverridesForTests(const FAnimGenOfflineCharacterFavoriteFileOverrides* Overrides);
#endif

	private:
#if WITH_DEV_AUTOMATION_TESTS
		friend class FAnimGenOfflinePluginDefaultFavoriteUpdateTest;
		friend class FAnimGenOfflineAssembledFavoriteDuplicateTest;
		friend class FAnimGenOfflineAssembledSourceIntentTest;
		friend class FAnimGenOfflineCharacterFavoritePartialLoadTest;
		friend class FAnimGenOfflineCharacterFavoriteBlueprintDefaultsTest;
		friend class FAnimGenOfflineFavoritePreloadOnlyTest;
		friend class FAnimGenOfflineCharacterFavoriteSaveRollbackRegression337540Test;
		friend class FAnimGenOfflineCharacterFavoriteStaleOverrideRegression337541Test;
		friend class FAnimGenOfflineCharacterFavoriteOptionalSourceControlTest;
		friend class FAnimGenOfflineCharacterFavoriteThumbnailUndoTest;
		friend class FAnimGenOfflineCharacterFavoriteThumbnailPersistenceTest;
		friend class FAnimGenOfflineCharacterFavoriteDeferredLoadTest;
#endif

		void LoadAssets(TConstArrayView<FAssetData> AssetDataList, bool bAllowSynchronousLoads = true,
			TConstArrayView<FSoftObjectPath> DeferredAssets = {});
		FAnimGenOfflineCharacterFavoriteSaveResult SaveFavorite(
			const FAnimGenOfflineCharacterFavorite& Favorite,
			bool bAddNewAssetToSourceControl,
			FObjectThumbnail* Thumbnail);
		static bool ApplyThumbnail(UAnimGenOfflineCharacterFavoriteAsset& Asset, FObjectThumbnail& Thumbnail,
			TFunction<bool(const FString& Filename, FText& OutError)> PrepareFile = {});
		UAnimGenOfflineCharacterFavoriteAsset* CreateFavoriteAsset(
			const FAnimGenOfflineCharacterFavorite& Favorite,
			bool bOverridesPluginDefault,
			FText& OutError) const;
		FAnimGenOfflineCharacterFavoriteSaveResult SaveAsset(
			UAnimGenOfflineCharacterFavoriteAsset& Asset,
			bool bNewAsset,
			bool bAddNewAssetToSourceControl = false) const;
		FAnimGenOfflineStoredCharacterFavorite* FindFavorite(FName FavoriteId);
		const FAnimGenOfflineStoredCharacterFavorite* FindFavorite(FName FavoriteId) const;

		FAnimGenOfflineRegistry& Registry;
		TFunction<bool(const FString& Filename, FText& OutError)> PrepareFavoriteFile;
		TFunction<bool(const FString& Filename, FText& OutError)> PrepareThumbnailFile;

		// Whether the file can be marked for add: source control is on, the file is saved and it is neither added nor tracked.
		TFunction<bool(const FString& Filename, FText& OutError)> CanAddFavoriteFile;
		TFunction<bool(const FString& Filename, FText& OutError)> AddFavoriteFile;
		TFunction<FAnimGenOfflineCharacterFavoriteSaveResult(UAnimGenOfflineCharacterFavoriteAsset& Asset)> SaveFavoriteFile;
		TFunction<bool(UAnimGenOfflineCharacterFavoriteAsset& Asset)> DeleteFavoriteAsset;
		TArray<FAnimGenOfflineStoredCharacterFavorite> Favorites;

		// Favorites dropped by the last load, named so the dialog can surface them instead of only logging.
		TArray<FString> SkippedFavoriteNames;
		bool bLoaded = false;
	};
}
