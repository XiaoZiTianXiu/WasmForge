// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCharacterFavoriteStore.h"

#include "AnimGenOfflineCharacterFavoriteAsset.h"
#include "UObject/StrongObjectPtr.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Containers/Map.h"
#include "ControlRigEditorAsset.h"
#include "ControlRigRuntimeAsset.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "IAssetTools.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "ISourceControlState.h"
#include "Misc/PackageName.h"
#include "Misc/Change.h"
#include "Misc/ITransaction.h"
#include "Misc/ObjectThumbnail.h"
#include "Misc/Optional.h"
#include "ScopedTransaction.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"
#include "Retargeter/IKRetargeter.h"
#include "SourceControlHelpers.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineCharacterFavoriteStore"

namespace UE::AnimGenOffline
{
	namespace
	{
		const FName ProjectFavoritePackagePath("/Game/AnimGenOffline/CharacterFavorites");
		const FName LegacyProjectFavoritePackagePath("/Game/AnimGenOffline/CharacterPresets");

		// The last skip message logged per favorite asset path or plugin default ID, so a store refresh does not repeat it.
		// Game thread only.
		TMap<FString, FString> ReportedSkippedFavoriteMessages;

		/**
		 * Logs why a favorite is skipped as a warning. A broken favorite is a content problem the store recovers from, so it is
		 * not an error, and the store refreshes often, so each favorite reports again only when its reason changes or after it
		 * loaded successfully in between.
		 * @param Subject The asset path of the favorite, or the ID of a plugin default favorite.
		 * @param Message The full message, naming the favorite and the reason it is skipped.
		 */
		void ReportSkippedFavorite(const FString& Subject, FString&& Message)
		{
			FString& ReportedMessage = ReportedSkippedFavoriteMessages.FindOrAdd(Subject);
			if (ReportedMessage != Message)
			{
				ReportedMessage = MoveTemp(Message);
				UE_LOGF(LogAnimGenOffline, Warning, "%ls", *ReportedMessage);
			}
		}

		// Forgets the reported skip of a favorite that loaded successfully, so breaking it again is reported again.
		void ForgetSkippedFavorite(const FString& Subject)
		{
			ReportedSkippedFavoriteMessages.Remove(Subject);
		}

		FObjectThumbnail GetFavoriteThumbnail(const UAnimGenOfflineCharacterFavoriteAsset& Asset)
		{
			const FString ObjectFullName = Asset.GetFullName();
			if (const FObjectThumbnail* CachedThumbnail = ThumbnailTools::FindCachedThumbnail(ObjectFullName))
			{
				return *CachedThumbnail;
			}
			FObjectThumbnail Thumbnail;
			ThumbnailTools::AssetHasCustomThumbnail(ObjectFullName, Thumbnail);
			return Thumbnail;
		}

		bool CacheFavoriteThumbnail(UAnimGenOfflineCharacterFavoriteAsset& Asset, FObjectThumbnail& Thumbnail)
		{
			FObjectThumbnail* CachedThumbnail = ThumbnailTools::CacheThumbnail(Asset.GetFullName(), &Thumbnail, Asset.GetPackage());
			if (!CachedThumbnail)
			{
				return false;
			}
			CachedThumbnail->MarkAsDirty();
			CachedThumbnail->SetCreatedAfterCustomThumbsEnabled();
			Asset.GetPackage()->MarkPackageDirty();
			Asset.PostEditChange();
			return true;
		}

		FText AssetError(const FString& Filename, const FText& Reason);
		FAnimGenOfflineCharacterFavoriteSaveResult SaveFavoriteAssetFile(UAnimGenOfflineCharacterFavoriteAsset& Asset);

		class FCharacterFavoriteThumbnailChange : public FSwapChange
		{
		public:
			FCharacterFavoriteThumbnailChange(FObjectThumbnail InThumbnail, TFunction<bool(const FString&, FText&)> InPrepareFile)
				: Thumbnail(MoveTemp(InThumbnail))
				, PrepareFile(MoveTemp(InPrepareFile))
			{
			}

			virtual TUniquePtr<FChange> Execute(UObject* Object) override
			{
				UAnimGenOfflineCharacterFavoriteAsset& Asset = *CastChecked<UAnimGenOfflineCharacterFavoriteAsset>(Object);
				FObjectThumbnail CurrentThumbnail = GetFavoriteThumbnail(Asset);
				FText Error;
				if (!CacheFavoriteThumbnail(Asset, Thumbnail))
				{
					Error = LOCTEXT("RestoreThumbnailCacheFailed", "Could not restore the character favorite thumbnail.");
				}
				else if (PrepareFile)
				{
					const FString Filename = FPackageName::LongPackageNameToFilename(
						Asset.GetPackage()->GetName(), FPackageName::GetAssetPackageExtension());
					FText SourceControlError;
					if (!PrepareFile(Filename, SourceControlError))
					{
						Error = AssetError(Filename, SourceControlError);
					}
					else
					{
						Error = SaveFavoriteAssetFile(Asset).Error;
					}
				}
				if (!Error.IsEmpty())
				{
					Asset.GetPackage()->SetDirtyFlag(true);
					UE_LOGF(LogAnimGenOffline, Error, "Could not save restored character favorite thumbnail: %ls", *Error.ToString());
					if (FSlateApplication::IsInitialized())
					{
						FNotificationInfo Info(FText::Format(LOCTEXT("RestoreThumbnailSaveFailed", "Thumbnail undo/redo could not be saved.\n{0}"), Error));
						Info.ExpireDuration = 10.0f;
						const TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info);
						if (Notification.IsValid())
						{
							Notification->SetCompletionState(SNotificationItem::CS_Fail);
						}
					}
				}
				return MakeUnique<FCharacterFavoriteThumbnailChange>(MoveTemp(CurrentThumbnail), PrepareFile);
			}

			virtual FString ToString() const override
			{
				return TEXT("Capture Character Favorite Thumbnail");
			}

			virtual SIZE_T GetSize() const override
			{
				return sizeof(*this) + Thumbnail.AccessImageData().GetAllocatedSize() + Thumbnail.GetCompressedDataSize();
			}

		private:
			FObjectThumbnail Thumbnail;
			TFunction<bool(const FString&, FText&)> PrepareFile;
		};

		FText AssetError(const FString& Filename, const FText& Reason)
		{
			return FText::Format(LOCTEXT("AssetError", "{0}\n\nFile: {1}"), Reason, FText::FromString(Filename));
		}

		bool IsFavoriteAssetFileWritable(const FString& Filename, FText& OutError)
		{
			OutError = FText::GetEmpty();
			if (!IFileManager::Get().FileExists(*Filename) || !IFileManager::Get().IsReadOnly(*Filename))
			{
				return true;
			}

			OutError = LOCTEXT("FavoriteFileReadOnly",
				"The character favorite file is read-only. Check it out or make it writable before saving.");
			return false;
		}

		bool PrepareFavoriteAssetFile(const FString& Filename, FText& OutError)
		{
			OutError = FText::GetEmpty();
			ISourceControlModule& Module = ISourceControlModule::Get();
			if (!Module.IsEnabled() || !Module.GetProvider().IsAvailable())
			{
				return IsFavoriteAssetFileWritable(Filename, OutError);
			}

			const FSourceControlStatePtr State = Module.GetProvider().GetState(Filename, EStateCacheUsage::ForceUpdate);
			if (State.IsValid() && State->IsAdded())
			{
				return true;
			}
			if (!State.IsValid() || !State->IsSourceControlled())
			{
				return IsFavoriteAssetFileWritable(Filename, OutError);
			}
			if (!State->IsCurrent() || State->IsDeleted() || State->IsConflicted())
			{
				OutError = LOCTEXT("SourceControlStateInvalid",
					"The character favorite has an invalid, outdated, deleted, or conflicted source control state.");
				return false;
			}
			if (State->IsCheckedOut())
			{
				return true;
			}
			if (!USourceControlHelpers::CheckOutFile(Filename, true))
			{
				OutError = USourceControlHelpers::LastErrorMsg();
				if (OutError.IsEmpty())
				{
					OutError = LOCTEXT("CheckoutFailed", "Could not check out the shared character favorite.");
				}
				return false;
			}
			FAnimGenOfflineCharacterFavoriteStore::ReportSourceControlAction(EAnimGenOfflineFavoriteSourceControlAction::CheckedOut, Filename);
			return true;
		}

		// Whether Mark for Add applies to the file: source control is on, the file is saved and it is neither added nor tracked.
		bool CanAddFavoriteAssetFile(const FString& Filename, FText& OutError)
		{
			OutError = FText::GetEmpty();
			ISourceControlModule& Module = ISourceControlModule::Get();
			if (!Module.IsEnabled() || !Module.GetProvider().IsAvailable())
			{
				OutError = LOCTEXT("SourceControlUnavailableForFavoriteAdd",
					"Editor source control is unavailable, so the character favorite could not be marked for add.");
				return false;
			}
			if (!IFileManager::Get().FileExists(*Filename))
			{
				OutError = LOCTEXT("UnsavedFavoriteAssetForAdd",
					"Save the character favorite asset before adding it to source control.");
				return false;
			}

			const FSourceControlStatePtr State = Module.GetProvider().GetState(Filename, EStateCacheUsage::ForceUpdate);
			if (!State.IsValid())
			{
				OutError = LOCTEXT("FavoriteSourceControlStateUnavailable",
					"Could not retrieve the character favorite's source control state.");
				return false;
			}
			if (State->IsAdded())
			{
				OutError = LOCTEXT("FavoriteAlreadyAdded", "The character favorite is already marked for add.");
				return false;
			}
			if (State->IsSourceControlled())
			{
				OutError = LOCTEXT("FavoriteAlreadyTracked", "The character favorite is already tracked by source control.");
				return false;
			}
			if (!State->CanAdd())
			{
				OutError = LOCTEXT("CannotAddFavorite",
					"The active source control provider cannot add the character favorite.");
				return false;
			}
			return true;
		}

		bool AddFavoriteAssetFile(const FString& Filename, FText& OutError)
		{
			OutError = FText::GetEmpty();
			ISourceControlModule& Module = ISourceControlModule::Get();
			if (!Module.IsEnabled() || !Module.GetProvider().IsAvailable())
			{
				OutError = LOCTEXT("SourceControlUnavailableForAdd",
					"Editor source control is unavailable, so the character favorite could not be marked for add.");
				return false;
			}
			if (!USourceControlHelpers::MarkFileForAdd(Filename, true))
			{
				OutError = USourceControlHelpers::LastErrorMsg();
				if (OutError.IsEmpty())
				{
					OutError = LOCTEXT("MarkAddFailed", "The character favorite could not be marked for add.");
				}
				return false;
			}
			FAnimGenOfflineCharacterFavoriteStore::ReportSourceControlAction(EAnimGenOfflineFavoriteSourceControlAction::MarkedForAdd, Filename);
			return true;
		}

		FAnimGenOfflineCharacterFavoriteSaveResult SaveFavoriteAssetFile(UAnimGenOfflineCharacterFavoriteAsset& Asset)
		{
			UPackage* Package = Asset.GetPackage();
			Package->SetPackageFlags(PKG_EditorOnly);
			Package->GetMetaData();
			const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
			const FString Directory = FPaths::GetPath(Filename);
			if (!IFileManager::Get().DirectoryExists(*Directory) && !IFileManager::Get().MakeDirectory(*Directory, true))
			{
				return {false, AssetError(Filename, LOCTEXT("CreateFavoriteDirectoryFailed",
					"Could not create the character favorite directory."))};
			}
			if (IFileManager::Get().FileExists(*Filename) && IFileManager::Get().IsReadOnly(*Filename))
			{
				return {false, AssetError(Filename, LOCTEXT("SaveFavoriteReadOnly",
					"The character favorite file is read-only and cannot be saved."))};
			}

			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			SaveArgs.SaveFlags = SAVE_NoError;
			if (!UPackage::SavePackage(Package, &Asset, *Filename, SaveArgs))
			{
				return {false, AssetError(Filename, LOCTEXT("SaveFailed", "Could not save the character favorite asset."))};
			}

			return {true, FText::GetEmpty()};
		}

		// Deletes the asset with its package, as deleting it in the Content Browser does. The engine reverts a file that was
		// marked for add and opens a tracked file for delete, which is read back from the state of the file and reported.
		bool DeleteFavoriteAssetObject(UAnimGenOfflineCharacterFavoriteAsset& Asset)
		{
			const UPackage* Package = Asset.GetPackage();
			const FString Filename = Package
				? FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension())
				: FString();
			ISourceControlModule& Module = ISourceControlModule::Get();
			const bool bSourceControlAvailable = !Filename.IsEmpty() && Module.IsEnabled() && Module.GetProvider().IsAvailable();
			bool bWasAdded = false;
			bool bWasTracked = false;
			if (bSourceControlAvailable)
			{
				const FSourceControlStatePtr State = Module.GetProvider().GetState(Filename, EStateCacheUsage::ForceUpdate);
				bWasAdded = State.IsValid() && State->IsAdded();
				bWasTracked = State.IsValid() && State->IsSourceControlled() && !bWasAdded;
			}

			TArray<UObject*> AssetsToDelete;
			AssetsToDelete.Add(&Asset);
			if (ObjectTools::DeleteObjects(AssetsToDelete, false) != 1)
			{
				return false;
			}
			if (bWasAdded || bWasTracked)
			{
				const FSourceControlStatePtr State = Module.GetProvider().GetState(Filename, EStateCacheUsage::ForceUpdate);
				if (bWasAdded && (!State.IsValid() || !State->IsAdded()))
				{
					FAnimGenOfflineCharacterFavoriteStore::ReportSourceControlAction(EAnimGenOfflineFavoriteSourceControlAction::RevertedAdd, Filename);
				}
				else if (bWasTracked && State.IsValid() && State->IsDeleted())
				{
					FAnimGenOfflineCharacterFavoriteStore::ReportSourceControlAction(EAnimGenOfflineFavoriteSourceControlAction::OpenedForDelete, Filename);
				}
			}
			return true;
		}

		// What the file operations of the store call that is running did in source control. Game thread only.
		EAnimGenOfflineFavoriteSourceControlAction LastSourceControlAction = EAnimGenOfflineFavoriteSourceControlAction::None;

#if WITH_DEV_AUTOMATION_TESTS
		// The operations a test put in place of the real ones. Game thread only.
		TOptional<FAnimGenOfflineCharacterFavoriteFileOverrides> FileOverridesForTests;
#endif

		bool IsValidFavorite(const FAnimGenOfflineCharacterFavorite& Favorite)
		{
			return !Favorite.FavoriteId.IsNone() && !Favorite.Name.TrimStartAndEnd().IsEmpty() &&
				(Favorite.Settings.PoseGeneratorClass.IsNull() || Favorite.Settings.PoseGeneratorClass.IsValid());
		}

		FString NormalizeFavoriteName(const FString& Name)
		{
			return Name.TrimStartAndEnd().ToLower();
		}

		// Names only the first few skipped favorites, since the banner has to stay short.
		FText MakeSkippedFavoriteError(TConstArrayView<FString> SkippedFavoriteNames)
		{
			if (SkippedFavoriteNames.IsEmpty())
			{
				return FText::GetEmpty();
			}

			constexpr int32 MaxNamedSkippedFavorites = 4;
			const int32 NumNamedFavorites = SkippedFavoriteNames.Num() < MaxNamedSkippedFavorites
				? SkippedFavoriteNames.Num()
				: MaxNamedSkippedFavorites;
			FString NameList;
			NameList.Reserve(NumNamedFavorites * 64);
			for (int32 NameIndex = 0; NameIndex < NumNamedFavorites; ++NameIndex)
			{
				if (NameIndex > 0)
				{
					NameList.Append(TEXT(", "));
				}
				NameList.Append(SkippedFavoriteNames[NameIndex]);
			}
			if (SkippedFavoriteNames.Num() > NumNamedFavorites)
			{
				NameList.Append(TEXT(", ..."));
			}
			return FText::Format(
				LOCTEXT("SkippedFavorites",
					"Skipped {0} unreadable character {0}|plural(one=favorite,other=favorites): {1}\nSee the log for details."),
				SkippedFavoriteNames.Num(),
				FText::FromString(NameList));
		}
	}

	const TCHAR* GetFavoriteSourceControlActionName(EAnimGenOfflineFavoriteSourceControlAction Action)
	{
		switch (Action)
		{
		case EAnimGenOfflineFavoriteSourceControlAction::CheckedOut:
			return TEXT("checked_out");
		case EAnimGenOfflineFavoriteSourceControlAction::MarkedForAdd:
			return TEXT("marked_for_add");
		case EAnimGenOfflineFavoriteSourceControlAction::OpenedForDelete:
			return TEXT("opened_for_delete");
		case EAnimGenOfflineFavoriteSourceControlAction::RevertedAdd:
			return TEXT("reverted_add");
		case EAnimGenOfflineFavoriteSourceControlAction::Submitted:
			return TEXT("submitted");
		default:
			return TEXT("none");
		}
	}

	bool IsControlRigAsset(const FAssetData& AssetData)
	{
		const UClass* AssetClass = AssetData.GetClass(EResolveClass::No);
		return AssetClass &&
			(AssetClass->ImplementsInterface(UControlRigRuntimeAssetInterface::StaticClass()) ||
				AssetClass->ImplementsInterface(UControlRigEditorAssetInterface::StaticClass()));
	}

	TSharedRef<FAnimGenOfflineCharacterFavoriteEnvironment> FAnimGenOfflineCharacterFavoriteEnvironment::MakeFromAssetRegistry(
		TMap<FSoftClassPath, FSoftObjectPath> InGeneratorMeshes, int32 NumExpectedFavorites)
	{
		const TSharedRef<FAnimGenOfflineCharacterFavoriteEnvironment> Environment = MakeShared<FAnimGenOfflineCharacterFavoriteEnvironment>();
		Environment->GeneratorMeshes = MoveTemp(InGeneratorMeshes);
		IAssetRegistry* AssetRegistry = &FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		struct FAssetAvailability
		{
			bool bSkeletalMesh = false;
			bool bControlRig = false;
			bool bRetargeter = false;
		};
		const TSharedRef<TMap<FSoftObjectPath, FAssetAvailability>> AssetCache = MakeShared<TMap<FSoftObjectPath, FAssetAvailability>>();
		AssetCache->Reserve(NumExpectedFavorites * 4);
		using FGetAssetAvailability = TFunction<const FAssetAvailability&(const FSoftObjectPath&)>;
		const TSharedRef<FGetAssetAvailability> GetAssetAvailability = MakeShared<FGetAssetAvailability>(
			[AssetRegistry, AssetCache](const FSoftObjectPath& Path) -> const FAssetAvailability&
			{
				FAssetAvailability* Availability = AssetCache->Find(Path);
				if (!Availability)
				{
					const FAssetData AssetData = AssetRegistry->GetAssetByObjectPath(Path);
					FAssetAvailability Result;
					if (AssetData.IsValid())
					{
						const UClass* AssetClass = AssetData.GetClass(EResolveClass::No);
						Result.bSkeletalMesh = AssetClass && AssetClass->IsChildOf(USkeletalMesh::StaticClass());
						Result.bControlRig = AssetClass && IsControlRigAsset(AssetData);
						Result.bRetargeter = AssetClass && AssetClass->IsChildOf(UIKRetargeter::StaticClass());
					}
					Availability = &AssetCache->Add(Path, Result);
				}
				return *Availability;
			});
		Environment->IsAssetAvailable = [GetAssetAvailability](const FSoftObjectPath& Path, bool bSkeletalMesh)
			{
				const FAssetAvailability& Availability = (*GetAssetAvailability)(Path);
				return bSkeletalMesh ? Availability.bSkeletalMesh : Availability.bControlRig;
			};
		Environment->IsActorClassAvailable = [](const FSoftClassPath& ClassPath)
		{
			FString AssetPath = ClassPath.ToString();
			AssetPath.RemoveFromEnd(TEXT("_C"));
			IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			return ClassPath.ResolveClass() != nullptr || AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(AssetPath)).IsValid();
		};
		Environment->IsRetargeterAvailable = [GetAssetAvailability](const FSoftObjectPath& Path)
			{
				return (*GetAssetAvailability)(Path).bRetargeter;
			};
		return Environment;
	}

	bool FAnimGenOfflineCharacterFavoriteEnvironment::IsAvailable(const FAnimGenOfflineCharacterFavorite& Favorite) const
	{
		return IsAvailable(Favorite.Settings);
	}

	bool FAnimGenOfflineCharacterFavoriteEnvironment::IsAvailable(const FAnimGenOfflineCharacterSettings& Settings) const
	{
		const FSoftObjectPath* DefaultMesh = GeneratorMeshes.Find(Settings.PoseGeneratorClass);
		if (!DefaultMesh || !IsAssetAvailable)
		{
			return false;
		}
		const FSoftObjectPath& MeshPath = Settings.SkeletalMeshPath.IsNull() ? *DefaultMesh : Settings.SkeletalMeshPath;
		const bool bSourceAvailable = Settings.Source == EAnimGenOfflineCharacterSource::SkeletalMesh
			? !MeshPath.IsNull() && IsAssetAvailable(MeshPath, true)
			: IsActorClassAvailable && IsActorClassAvailable(Settings.ActorClassPath);
		return bSourceAvailable &&
			(Settings.ControlRigAssetPath.IsNull() || IsAssetAvailable(Settings.ControlRigAssetPath, false)) &&
			(Settings.ForwardRetargeterPath.IsNull() ||
				(IsRetargeterAvailable && IsRetargeterAvailable(Settings.ForwardRetargeterPath))) &&
			(Settings.ReverseRetargeterPath.IsNull() ||
				(IsRetargeterAvailable && IsRetargeterAvailable(Settings.ReverseRetargeterPath)));
	}

	FText FAnimGenOfflineCharacterFavoriteEnvironment::GetIncompleteReason(const FAnimGenOfflineCharacterSettings& Settings) const
	{
		if (IsAvailable(Settings))
		{
			return FText::GetEmpty();
		}

		TArray<FText> Problems;
		Problems.Reserve(5);
		const FSoftObjectPath* DefaultMesh = GeneratorMeshes.Find(Settings.PoseGeneratorClass);
		if (!DefaultMesh)
		{
			Problems.Add(Settings.PoseGeneratorClass.IsNull()
				? LOCTEXT("UnsetGenerator", "No pose generator selected. Choose a pose generator.")
				: FText::Format(LOCTEXT("MissingGenerator", "Pose generator unavailable: {0}. Enable its plugin or choose another generator."),
					FText::FromString(Settings.PoseGeneratorClass.ToString())));
		}
		const FSoftObjectPath MeshPath = Settings.SkeletalMeshPath.IsNull() && DefaultMesh ? *DefaultMesh : Settings.SkeletalMeshPath;
		if (Settings.Source != EAnimGenOfflineCharacterSource::SkeletalMesh)
		{
			if (!IsActorClassAvailable || !IsActorClassAvailable(Settings.ActorClassPath))
			{
				Problems.Add(LOCTEXT("MissingActorClass", "The character Actor Blueprint is unavailable."));
			}
		}
		else if (MeshPath.IsNull())
		{
			Problems.Add(LOCTEXT("MissingDefaultMesh", "The generator's default skeletal mesh is unavailable. Choose a skeletal mesh."));
		}
		else if (!IsAssetAvailable || !IsAssetAvailable(MeshPath, true))
		{
			Problems.Add(FText::Format(LOCTEXT("MissingMesh", "Skeletal mesh missing or incompatible: {0}"),
				FText::FromString(MeshPath.ToString())));
		}
		if (!Settings.ControlRigAssetPath.IsNull() && (!IsAssetAvailable || !IsAssetAvailable(Settings.ControlRigAssetPath, false)))
		{
			Problems.Add(FText::Format(LOCTEXT("MissingRig", "Control Rig missing or incompatible: {0}"),
				FText::FromString(Settings.ControlRigAssetPath.ToString())));
		}
		if (!Settings.ForwardRetargeterPath.IsNull() &&
			(!IsRetargeterAvailable || !IsRetargeterAvailable(Settings.ForwardRetargeterPath)))
		{
			Problems.Add(FText::Format(LOCTEXT("MissingForwardRetargeter", "Forward IK Retargeter missing or incompatible: {0}"),
				FText::FromString(Settings.ForwardRetargeterPath.ToString())));
		}
		if (!Settings.ReverseRetargeterPath.IsNull() &&
			(!IsRetargeterAvailable || !IsRetargeterAvailable(Settings.ReverseRetargeterPath)))
		{
			Problems.Add(FText::Format(LOCTEXT("MissingReverseRetargeter", "Reverse IK Retargeter missing or incompatible: {0}"),
				FText::FromString(Settings.ReverseRetargeterPath.ToString())));
		}
		return FText::Join(FText::FromString(TEXT("\n")), Problems);
	}

	FAnimGenOfflineCharacterFavoriteStore::FAnimGenOfflineCharacterFavoriteStore(FAnimGenOfflineRegistry& InRegistry)
		: Registry(InRegistry)
		, PrepareFavoriteFile(PrepareFavoriteAssetFile)
		, PrepareThumbnailFile(PrepareFavoriteAssetFile)
		, CanAddFavoriteFile(CanAddFavoriteAssetFile)
		, AddFavoriteFile(AddFavoriteAssetFile)
		, SaveFavoriteFile(SaveFavoriteAssetFile)
		, DeleteFavoriteAsset(DeleteFavoriteAssetObject)
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (FileOverridesForTests.IsSet())
		{
			const FAnimGenOfflineCharacterFavoriteFileOverrides& Overrides = FileOverridesForTests.GetValue();
			if (Overrides.PrepareFavoriteFile)
			{
				PrepareFavoriteFile = Overrides.PrepareFavoriteFile;
			}
			if (Overrides.PrepareThumbnailFile)
			{
				PrepareThumbnailFile = Overrides.PrepareThumbnailFile;
			}
			if (Overrides.CanAddFavoriteFile)
			{
				CanAddFavoriteFile = Overrides.CanAddFavoriteFile;
			}
			if (Overrides.AddFavoriteFile)
			{
				AddFavoriteFile = Overrides.AddFavoriteFile;
			}
			if (Overrides.SaveFavoriteFile)
			{
				SaveFavoriteFile = Overrides.SaveFavoriteFile;
			}
			if (Overrides.DeleteFavoriteAsset)
			{
				DeleteFavoriteAsset = Overrides.DeleteFavoriteAsset;
			}
		}
#endif
	}

#if WITH_DEV_AUTOMATION_TESTS
	void FAnimGenOfflineCharacterFavoriteStore::SetFileOverridesForTests(const FAnimGenOfflineCharacterFavoriteFileOverrides* Overrides)
	{
		if (Overrides)
		{
			FileOverridesForTests = *Overrides;
		}
		else
		{
			FileOverridesForTests.Reset();
		}
	}
#endif

	void FAnimGenOfflineCharacterFavoriteStore::ReportSourceControlAction(EAnimGenOfflineFavoriteSourceControlAction Action, const FString& Filename)
	{
		LastSourceControlAction = Action;
#if WITH_DEV_AUTOMATION_TESTS
		if (FileOverridesForTests.IsSet() && FileOverridesForTests.GetValue().RecordSourceControlAction)
		{
			FileOverridesForTests.GetValue().RecordSourceControlAction(Action, Filename);
		}
#endif
	}

	FName FAnimGenOfflineCharacterFavoriteStore::GetProjectFavoritePackagePath()
	{
		return ProjectFavoritePackagePath;
	}

	FName FAnimGenOfflineCharacterFavoriteStore::GetLegacyProjectFavoritePackagePath()
	{
		return LegacyProjectFavoritePackagePath;
	}

	bool FAnimGenOfflineCharacterFavoriteStore::Load(FText& OutError, bool bAllowSynchronousLoads, TConstArrayView<FSoftObjectPath> DeferredAssets)
	{
		OutError = FText::GetEmpty();
		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TArray<FAssetData> AssetDataList;
		AssetRegistry.GetAssetsByPath(ProjectFavoritePackagePath, AssetDataList, true);
		AssetRegistry.GetAssetsByPath(LegacyProjectFavoritePackagePath, AssetDataList, true);
		LoadAssets(AssetDataList, bAllowSynchronousLoads, DeferredAssets);
		OutError = MakeSkippedFavoriteError(SkippedFavoriteNames);
		return true;
	}

	void FAnimGenOfflineCharacterFavoriteStore::LoadAssets(TConstArrayView<FAssetData> AssetDataList, bool bAllowSynchronousLoads,
		TConstArrayView<FSoftObjectPath> DeferredAssets)
	{
		bLoaded = false;
		Favorites.Reset();
		SkippedFavoriteNames.Reset();
		Favorites.Reserve(AssetDataList.Num() + Registry.GetDefaultCharacterFavorites().Num());
		TSet<FName> FavoriteIds;
		FavoriteIds.Reserve(AssetDataList.Num() + Registry.GetDefaultCharacterFavorites().Num());
		TSet<FString> FavoriteNames;
		FavoriteNames.Reserve(AssetDataList.Num() + Registry.GetDefaultCharacterFavorites().Num());
		TMap<FString, FName> DefaultFavoriteIdsByName;
		DefaultFavoriteIdsByName.Reserve(Registry.GetDefaultCharacterFavorites().Num());
		for (const FAnimGenOfflineCharacterFavorite& DefaultFavorite : Registry.GetDefaultCharacterFavorites())
		{
			DefaultFavoriteIdsByName.FindOrAdd(NormalizeFavoriteName(DefaultFavorite.Name), DefaultFavorite.FavoriteId);
		}

		const FTopLevelAssetPath FavoriteClassPath = UAnimGenOfflineCharacterFavoriteAsset::StaticClass()->GetClassPathName();
		for (const FAssetData& AssetData : AssetDataList)
		{
			if (AssetData.AssetClassPath != FavoriteClassPath)
			{
				continue;
			}

			FAnimGenOfflineCharacterFavorite Favorite;
			UAnimGenOfflineCharacterFavoriteAsset* Asset = nullptr;
			const bool bHasMetadata = UAnimGenOfflineCharacterFavoriteAsset::ReadRegistryFavorite(AssetData, Favorite);
			if (!bHasMetadata)
			{
				Asset = Cast<UAnimGenOfflineCharacterFavoriteAsset>(bAllowSynchronousLoads ? AssetData.GetAsset() : AssetData.GetSoftObjectPath().ResolveObject());
				if (Asset)
				{
					Favorite = Asset->Favorite;
				}
			}
			if (!Asset && !bHasMetadata)
			{
				if (DeferredAssets.Contains(AssetData.GetSoftObjectPath()))
				{
					continue;
				}
				ReportSkippedFavorite(AssetData.GetSoftObjectPath().ToString(), FString::Printf(TEXT("Skipping character favorite asset %s: the asset could not be loaded."),
					*AssetData.GetSoftObjectPath().ToString()));
				SkippedFavoriteNames.Add(AssetData.AssetName.ToString());
				continue;
			}
			if (!IsValidFavorite(Favorite))
			{
				ReportSkippedFavorite(AssetData.GetSoftObjectPath().ToString(), FString::Printf(TEXT("Skipping character favorite asset %s: invalid favorite ID, name, or pose generator path."),
					*AssetData.GetSoftObjectPath().ToString()));
				SkippedFavoriteNames.Add(AssetData.AssetName.ToString());
				continue;
			}
			if (FavoriteIds.Contains(Favorite.FavoriteId))
			{
				ReportSkippedFavorite(AssetData.GetSoftObjectPath().ToString(), FString::Printf(TEXT("Skipping character favorite asset %s: duplicate favorite ID %s."),
					*AssetData.GetSoftObjectPath().ToString(), *Favorite.FavoriteId.ToString()));
				SkippedFavoriteNames.Add(Favorite.Name);
				continue;
			}
			const FString NormalizedName = NormalizeFavoriteName(Favorite.Name);
			const FName* DefaultFavoriteId = DefaultFavoriteIdsByName.Find(NormalizedName);
			if ((DefaultFavoriteId && *DefaultFavoriteId != Favorite.FavoriteId) || FavoriteNames.Contains(NormalizedName))
			{
				ReportSkippedFavorite(AssetData.GetSoftObjectPath().ToString(), FString::Printf(TEXT("Skipping character favorite asset %s: duplicate favorite name %s."),
					*AssetData.GetSoftObjectPath().ToString(), *Favorite.Name));
				SkippedFavoriteNames.Add(Favorite.Name);
				continue;
			}

			FAnimGenOfflineStoredCharacterFavorite& StoredFavorite = Favorites.AddDefaulted_GetRef();
			StoredFavorite.Favorite = Favorite;
			StoredFavorite.Favorite.Name.TrimStartAndEndInline();
			StoredFavorite.Asset = TSoftObjectPtr<UAnimGenOfflineCharacterFavoriteAsset>(AssetData.GetSoftObjectPath());
			StoredFavorite.bIsPluginDefault = false;
			StoredFavorite.bHasRegistryMetadata = bHasMetadata;
			FavoriteIds.Add(StoredFavorite.Favorite.FavoriteId);
			FavoriteNames.Add(NormalizedName);
			if (!ReportedSkippedFavoriteMessages.IsEmpty())
			{
				ForgetSkippedFavorite(AssetData.GetSoftObjectPath().ToString());
			}
		}

		for (const FAnimGenOfflineCharacterFavorite& DefaultFavorite : Registry.GetDefaultCharacterFavorites())
		{
			FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = FindFavorite(DefaultFavorite.FavoriteId);
			if (!StoredFavorite)
			{
				const FString NormalizedName = NormalizeFavoriteName(DefaultFavorite.Name);
				if (FavoriteNames.Contains(NormalizedName))
				{
					ReportSkippedFavorite(DefaultFavorite.FavoriteId.ToString(), FString::Printf(TEXT("Skipping plugin default character favorite %s: duplicate favorite name %s."),
						*DefaultFavorite.FavoriteId.ToString(), *DefaultFavorite.Name));
					SkippedFavoriteNames.Add(DefaultFavorite.Name);
					continue;
				}
				StoredFavorite = &Favorites.AddDefaulted_GetRef();
				StoredFavorite->Favorite = DefaultFavorite;
				StoredFavorite->Favorite.Name.TrimStartAndEndInline();
				FavoriteNames.Add(NormalizedName);
				if (!ReportedSkippedFavoriteMessages.IsEmpty())
				{
					ForgetSkippedFavorite(DefaultFavorite.FavoriteId.ToString());
				}
			}
			StoredFavorite->bIsPluginDefault = true;
			StoredFavorite->DefaultThumbnailAssetPath = Registry.GetDefaultCharacterFavoriteThumbnail(DefaultFavorite.FavoriteId);
		}

		bLoaded = true;
	}

	bool FAnimGenOfflineCharacterFavoriteStore::IsLoaded() const
	{
		return bLoaded;
	}

	const TArray<FAnimGenOfflineStoredCharacterFavorite>& FAnimGenOfflineCharacterFavoriteStore::GetFavorites() const
	{
		return Favorites;
	}

	bool FAnimGenOfflineCharacterFavoriteStore::IsFavoriteNameAvailable(const FString& Name, FName FavoriteIdToIgnore) const
	{
		const FString TrimmedName = Name.TrimStartAndEnd();
		if (TrimmedName.IsEmpty())
		{
			return false;
		}

		// The registry name of a plugin default stays taken while a project override shows that default under another name.
		// A favorite saved under it would be skipped by the next load and its file would stay behind.
		for (const FAnimGenOfflineCharacterFavorite& DefaultFavorite : Registry.GetDefaultCharacterFavorites())
		{
			if (DefaultFavorite.FavoriteId != FavoriteIdToIgnore && DefaultFavorite.Name.TrimStartAndEnd().Equals(TrimmedName, ESearchCase::IgnoreCase))
			{
				return false;
			}
		}
		return !Favorites.ContainsByPredicate(
			[&TrimmedName, FavoriteIdToIgnore](const FAnimGenOfflineStoredCharacterFavorite& StoredFavorite)
			{
				return StoredFavorite.Favorite.FavoriteId != FavoriteIdToIgnore &&
					StoredFavorite.Favorite.Name.Equals(TrimmedName, ESearchCase::IgnoreCase);
			});
	}

	FAnimGenOfflineCharacterFavoriteSaveResult FAnimGenOfflineCharacterFavoriteStore::SaveFavorite(
		const FAnimGenOfflineCharacterFavorite& Favorite,
		bool bAddNewAssetToSourceControl)
	{
		return SaveFavorite(Favorite, bAddNewAssetToSourceControl, nullptr);
	}

	FAnimGenOfflineCharacterFavoriteSaveResult FAnimGenOfflineCharacterFavoriteStore::DuplicateFavorite(
		FName SourceFavoriteId,
		const FAnimGenOfflineCharacterFavorite& Favorite,
		bool bAddNewAssetToSourceControl)
	{
		const FAnimGenOfflineStoredCharacterFavorite* SourceFavorite = FindFavorite(SourceFavoriteId);
		if (!bLoaded || !SourceFavorite)
		{
			return {false, LOCTEXT("MissingDuplicateSource", "The character favorite to duplicate is unavailable.")};
		}

		if (Favorite.FavoriteId == SourceFavoriteId)
		{
			return {false, LOCTEXT("DuplicateFavoriteIdentity", "The duplicate must have its own character favorite ID.")};
		}
		const TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> SourceAsset(SourceFavorite->Asset.LoadSynchronous());
		FAnimGenOfflineCharacterFavorite Duplicate = Favorite;
		Duplicate.Settings = SourceAsset ? SourceAsset->Favorite.Settings : SourceFavorite->Favorite.Settings;

		FObjectThumbnail Thumbnail;
		if (SourceAsset)
		{
			Thumbnail = GetFavoriteThumbnail(*SourceAsset);
		}
		if (Thumbnail.IsEmpty() && !SourceFavorite->DefaultThumbnailAssetPath.IsNull())
		{
			IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			const FAssetData ThumbnailAssetData =
				AssetRegistry.GetAssetByObjectPath(SourceFavorite->DefaultThumbnailAssetPath);
			if (ThumbnailAssetData.IsValid())
			{
				ThumbnailTools::AssetHasCustomThumbnail(ThumbnailAssetData.GetFullName(), Thumbnail);
			}
		}

		return SaveFavorite(Duplicate, bAddNewAssetToSourceControl, Thumbnail.IsEmpty() ? nullptr : &Thumbnail);
	}

	FAnimGenOfflineCharacterFavoriteSaveResult FAnimGenOfflineCharacterFavoriteStore::SaveFavorite(
		const FAnimGenOfflineCharacterFavorite& Favorite,
		bool bAddNewAssetToSourceControl,
		FObjectThumbnail* Thumbnail)
	{
		LastSourceControlAction = EAnimGenOfflineFavoriteSourceControlAction::None;
		if (!bLoaded || !IsValidFavorite(Favorite))
		{
			return {false, LOCTEXT("InvalidFavorite", "The character favorite has an invalid ID, name, or pose generator path.")};
		}
		if (!IsFavoriteNameAvailable(Favorite.Name, Favorite.FavoriteId))
		{
			return {false, LOCTEXT("DuplicateFavoriteName", "A character favorite with this name already exists.")};
		}

		FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = FindFavorite(Favorite.FavoriteId);
		UAnimGenOfflineCharacterFavoriteAsset* Asset = StoredFavorite ? StoredFavorite->Asset.LoadSynchronous() : nullptr;
		const bool bNewAsset = !Asset;
		const bool bOverridesPluginDefault = StoredFavorite && StoredFavorite->bIsPluginDefault;
		if (bNewAsset)
		{
			FText CreateError;
			Asset = CreateFavoriteAsset(Favorite, bOverridesPluginDefault, CreateError);
			if (!Asset)
			{
				return {false, CreateError};
			}
		}

		UPackage* Package = Asset->GetPackage();
		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		FText SourceControlError;
		if (!bNewAsset && !PrepareFavoriteFile(Filename, SourceControlError))
		{
			return {false, AssetError(Filename, SourceControlError)};
		}

		const FAnimGenOfflineCharacterFavorite PreviousFavorite = Asset->Favorite;
		const bool bPreviouslyOverrodePluginDefault = Asset->bOverridesPluginDefault;
		const bool bWasDirty = Package->IsDirty();
		Asset->Modify();
		Asset->Favorite = Favorite;
		Asset->Favorite.Name.TrimStartAndEndInline();
		Asset->bOverridesPluginDefault = bOverridesPluginDefault;
		Asset->PostEditChange();

		FAnimGenOfflineCharacterFavoriteSaveResult Result;
		if (bNewAsset && Thumbnail && !CacheFavoriteThumbnail(*Asset, *Thumbnail))
		{
			Result = {false, AssetError(Filename,
				LOCTEXT("DuplicateThumbnailFailed", "Could not copy the character favorite thumbnail."))};
		}
		else
		{
			Result = SaveAsset(*Asset, bNewAsset, bAddNewAssetToSourceControl);
		}
		Result.SourceControlAction = LastSourceControlAction;
		if (!Result.bSaved)
		{
			if (bNewAsset)
			{
				// Deleting the package leaves the asset standalone and in the registry, which renames the next save.
				ObjectTools::DeleteObjectsUnchecked({Asset});
			}
			else
			{
				Asset->Favorite = PreviousFavorite;
				Asset->bOverridesPluginDefault = bPreviouslyOverrodePluginDefault;
				Asset->PostEditChange();
				Package->SetDirtyFlag(bWasDirty);
			}
			return Result;
		}

		if (!StoredFavorite)
		{
			StoredFavorite = &Favorites.AddDefaulted_GetRef();
		}
		StoredFavorite->Favorite = Asset->Favorite;
		StoredFavorite->Asset = Asset;
		StoredFavorite->bIsPluginDefault = bOverridesPluginDefault;
		StoredFavorite->bHasRegistryMetadata = true;
		if (bOverridesPluginDefault)
		{
			StoredFavorite->DefaultThumbnailAssetPath = Registry.GetDefaultCharacterFavoriteThumbnail(Favorite.FavoriteId);
		}
		return Result;
	}

	UAnimGenOfflineCharacterFavoriteAsset* FAnimGenOfflineCharacterFavoriteStore::LoadFavoriteAsset(FName FavoriteId, bool bAllowSynchronousLoad) const
	{
		const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = FindFavorite(FavoriteId);
		return StoredFavorite ? (bAllowSynchronousLoad ? StoredFavorite->Asset.LoadSynchronous() : StoredFavorite->Asset.Get()) : nullptr;
	}

	bool FAnimGenOfflineCharacterFavoriteStore::IsSourceControlAvailable() const
	{
		ISourceControlModule& Module = ISourceControlModule::Get();
		return Module.IsEnabled() && Module.GetProvider().IsAvailable();
	}

	void FAnimGenOfflineCharacterFavoriteStore::GetFavoriteFilenames(TArray<FString>& OutFilenames) const
	{
		OutFilenames.Reset(Favorites.Num());
		for (const FAnimGenOfflineStoredCharacterFavorite& StoredFavorite : Favorites)
		{
			if (StoredFavorite.Asset.IsNull())
			{
				continue;
			}
			FString Filename = FPackageName::LongPackageNameToFilename(
				StoredFavorite.Asset.ToSoftObjectPath().GetLongPackageName(), FPackageName::GetAssetPackageExtension());
			Filename = FPaths::ConvertRelativePathToFull(Filename);
			FPaths::NormalizeFilename(Filename);
			if (IFileManager::Get().FileExists(*Filename))
			{
				OutFilenames.Add(MoveTemp(Filename));
			}
		}
	}

	void FAnimGenOfflineCharacterFavoriteStore::GetLocalFavoriteIds(TSet<FName>& OutFavoriteIds, EStateCacheUsage::Type StateCacheUsage) const
	{
		OutFavoriteIds.Reset();
		if (!IsSourceControlAvailable())
		{
			return;
		}

		TArray<FString> Filenames;
		GetFavoriteFilenames(Filenames);
		if (Filenames.IsEmpty())
		{
			return;
		}

		TMap<FString, FName> FavoriteIdsByFilename;
		FavoriteIdsByFilename.Reserve(Favorites.Num());
		for (const FAnimGenOfflineStoredCharacterFavorite& StoredFavorite : Favorites)
		{
			if (StoredFavorite.Asset.IsNull())
			{
				continue;
			}
			FString Filename = FPackageName::LongPackageNameToFilename(
				StoredFavorite.Asset.ToSoftObjectPath().GetLongPackageName(), FPackageName::GetAssetPackageExtension());
			Filename = FPaths::ConvertRelativePathToFull(Filename);
			FPaths::NormalizeFilename(Filename);
			FavoriteIdsByFilename.Add(MoveTemp(Filename), StoredFavorite.Favorite.FavoriteId);
		}

		TArray<FSourceControlStateRef> States;
		States.Reserve(Filenames.Num());
		ISourceControlProvider& Provider = ISourceControlModule::Get().GetProvider();
		if (Provider.GetState(Filenames, States, StateCacheUsage) != ECommandResult::Succeeded)
		{
			return;
		}

		OutFavoriteIds.Reserve(States.Num());
		for (const FSourceControlStateRef& StateReference : States)
		{
			const ISourceControlState& State = StateReference.Get();
			if (State.IsUnknown() || State.IsAdded() || State.IsSourceControlled())
			{
				continue;
			}
			FString Filename = FPaths::ConvertRelativePathToFull(State.GetFilename());
			FPaths::NormalizeFilename(Filename);
			if (const FName* FavoriteId = FavoriteIdsByFilename.Find(Filename))
			{
				OutFavoriteIds.Add(*FavoriteId);
			}
		}
	}

	bool FAnimGenOfflineCharacterFavoriteStore::CanAddFavoriteToSourceControl(FName FavoriteId) const
	{
		if (!IsSourceControlAvailable())
		{
			return false;
		}

		const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = FindFavorite(FavoriteId);
		const UAnimGenOfflineCharacterFavoriteAsset* Asset = StoredFavorite ? StoredFavorite->Asset.LoadSynchronous() : nullptr;
		if (!Asset)
		{
			return false;
		}

		const FString Filename = FPackageName::LongPackageNameToFilename(
			Asset->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension());
		if (!IFileManager::Get().FileExists(*Filename))
		{
			return false;
		}
		const FSourceControlStatePtr State =
			ISourceControlModule::Get().GetProvider().GetState(Filename, EStateCacheUsage::ForceUpdate);
		return State.IsValid() && !State->IsAdded() && !State->IsSourceControlled() && State->CanAdd();
	}

	bool FAnimGenOfflineCharacterFavoriteStore::AddFavoriteToSourceControl(FName FavoriteId, FText& OutError) const
	{
		const FAnimGenOfflineCharacterFavoriteSaveResult Result = MarkFavoriteForAdd(FavoriteId);
		OutError = Result.Error;
		return Result.bSaved;
	}

	FAnimGenOfflineCharacterFavoriteSaveResult FAnimGenOfflineCharacterFavoriteStore::MarkFavoriteForAdd(FName FavoriteId) const
	{
		LastSourceControlAction = EAnimGenOfflineFavoriteSourceControlAction::None;
		const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = FindFavorite(FavoriteId);
		const UAnimGenOfflineCharacterFavoriteAsset* Asset = StoredFavorite ? StoredFavorite->Asset.LoadSynchronous() : nullptr;
		if (!Asset)
		{
			return {false, LOCTEXT("MissingFavoriteAssetForAdd", "The character favorite asset is unavailable.")};
		}

		const FString Filename = FPackageName::LongPackageNameToFilename(
			Asset->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension());
		FAnimGenOfflineCharacterFavoriteSaveResult Result;
		Result.bSaved = CanAddFavoriteFile(Filename, Result.Error) && AddFavoriteFile(Filename, Result.Error);
		Result.SourceControlAction = LastSourceControlAction;
		return Result;
	}

	FString FAnimGenOfflineCharacterFavoriteStore::GetFavoriteFilename(FName FavoriteId) const
	{
		const FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = FindFavorite(FavoriteId);
		if (!StoredFavorite || StoredFavorite->Asset.IsNull())
		{
			return FString();
		}
		return FPackageName::LongPackageNameToFilename(
			StoredFavorite->Asset.ToSoftObjectPath().GetLongPackageName(), FPackageName::GetAssetPackageExtension());
	}

	FAnimGenOfflineCharacterFavoriteSaveResult FAnimGenOfflineCharacterFavoriteStore::RemoveFavorite(FName FavoriteId)
	{
		LastSourceControlAction = EAnimGenOfflineFavoriteSourceControlAction::None;
		FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = FindFavorite(FavoriteId);
		if (!bLoaded || !StoredFavorite)
		{
			return {false, LOCTEXT("DeleteUnknownFavorite", "The character favorite is not known.")};
		}
		if (StoredFavorite->Asset.IsNull())
		{
			return {false, LOCTEXT("DeleteDefault", "Plugin default favorites cannot be deleted.")};
		}
		UAnimGenOfflineCharacterFavoriteAsset* Asset = StoredFavorite->Asset.LoadSynchronous();
		if (!Asset)
		{
			return {false, LOCTEXT("MissingFavoriteAsset", "The character favorite asset is unavailable.")};
		}

		if (!DeleteFavoriteAsset(*Asset))
		{
			return {false, LOCTEXT("DeleteFailed", "Could not delete the character favorite asset.")};
		}
		FAnimGenOfflineCharacterFavoriteSaveResult Result;
		Result.bSaved = true;
		Result.SourceControlAction = LastSourceControlAction;

		// The asset of a plugin default is its project override. Without it the default is back as the plugin registers it.
		const FAnimGenOfflineCharacterFavorite* DefaultFavorite = StoredFavorite->bIsPluginDefault
			? Registry.GetDefaultCharacterFavorites().FindByPredicate([FavoriteId](const FAnimGenOfflineCharacterFavorite& Candidate)
				{
					return Candidate.FavoriteId == FavoriteId;
				})
			: nullptr;
		if (DefaultFavorite)
		{
			StoredFavorite->Favorite = *DefaultFavorite;
			StoredFavorite->Favorite.Name.TrimStartAndEndInline();
			StoredFavorite->Asset.Reset();
			StoredFavorite->bHasRegistryMetadata = false;
			StoredFavorite->DefaultThumbnailAssetPath = Registry.GetDefaultCharacterFavoriteThumbnail(FavoriteId);
			Result.bRestoredPluginDefault = true;
			return Result;
		}
		Favorites.RemoveAll([FavoriteId](const FAnimGenOfflineStoredCharacterFavorite& Candidate)
			{
				return Candidate.Favorite.FavoriteId == FavoriteId;
			});
		return Result;
	}

	FAnimGenOfflineCharacterFavoriteSaveResult FAnimGenOfflineCharacterFavoriteStore::SaveThumbnail(
		FName FavoriteId,
		TArrayView64<const FColor> Bitmap)
	{
		LastSourceControlAction = EAnimGenOfflineFavoriteSourceControlAction::None;
		FAnimGenOfflineStoredCharacterFavorite* StoredFavorite = FindFavorite(FavoriteId);
		UAnimGenOfflineCharacterFavoriteAsset* Asset = StoredFavorite ? StoredFavorite->Asset.LoadSynchronous() : nullptr;
		if (!bLoaded || !StoredFavorite || StoredFavorite->bIsPluginDefault || !Asset)
		{
			return {false, LOCTEXT("ThumbnailDefault", "Only project character favorites can receive captured thumbnails.")};
		}

		const int32 ThumbnailSize = ThumbnailTools::DefaultThumbnailSize;
		if (Bitmap.Num() != static_cast<int64>(ThumbnailSize) * ThumbnailSize)
		{
			return {false, LOCTEXT("ThumbnailSize", "The captured character thumbnail has an unexpected image size.")};
		}

		UPackage* Package = Asset->GetPackage();
		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		FText SourceControlError;
		if (!PrepareThumbnailFile(Filename, SourceControlError))
		{
			return {false, AssetError(Filename, SourceControlError)};
		}

		FObjectThumbnail Thumbnail;
		Thumbnail.SetImageSize(ThumbnailSize, ThumbnailSize);
		TArray<uint8>& ImageData = Thumbnail.AccessImageData();
		const int64 ImageDataSize = Bitmap.Num() * sizeof(FColor);
		ImageData.AddUninitialized(ImageDataSize);
		FMemory::Memcpy(ImageData.GetData(), Bitmap.GetData(), ImageDataSize);

		FObjectThumbnail PreviousThumbnail = GetFavoriteThumbnail(*Asset);
		const bool bWasDirty = Package->IsDirty();

		// A transaction the caller opened is never canceled from here. A cancel inside it would also cancel the edits the caller
		// made before this call.
		const bool bJoinsCallerTransaction = GEditor && GEditor->IsTransactionActive();
		FScopedTransaction Transaction(TEXT("AnimGenOfflineCharacterFavoriteThumbnail"),
			LOCTEXT("CaptureThumbnailTransaction", "Capture Character Favorite Thumbnail"), Asset);
		if (!ApplyThumbnail(*Asset, Thumbnail, PrepareThumbnailFile))
		{
			if (!bJoinsCallerTransaction)
			{
				Transaction.Cancel();
			}
			return {false, LOCTEXT("ThumbnailCacheFailed", "Could not cache the captured character thumbnail."), LastSourceControlAction};
		}
		FAnimGenOfflineCharacterFavoriteSaveResult Result = SaveAsset(*Asset, false);
		Result.SourceControlAction = LastSourceControlAction;
		if (!Result.bSaved)
		{
			CacheFavoriteThumbnail(*Asset, PreviousThumbnail);
			Package->SetDirtyFlag(bWasDirty);
			if (!bJoinsCallerTransaction)
			{
				Transaction.Cancel();
			}
		}
		return Result;
	}

	bool FAnimGenOfflineCharacterFavoriteStore::ApplyThumbnail(UAnimGenOfflineCharacterFavoriteAsset& Asset, FObjectThumbnail& Thumbnail,
		TFunction<bool(const FString& Filename, FText& OutError)> PrepareFile)
	{
		Asset.SetFlags(RF_Transactional);
		if (GUndo)
		{
			GUndo->SetPrimaryObject(&Asset);
			GUndo->StoreUndo(&Asset, MakeUnique<FCharacterFavoriteThumbnailChange>(GetFavoriteThumbnail(Asset), MoveTemp(PrepareFile)));
		}
		return CacheFavoriteThumbnail(Asset, Thumbnail);
	}

	UAnimGenOfflineCharacterFavoriteAsset* FAnimGenOfflineCharacterFavoriteStore::CreateFavoriteAsset(
		const FAnimGenOfflineCharacterFavorite& Favorite,
		bool bOverridesPluginDefault,
		FText& OutError) const
	{
		const FString SanitizedName = ObjectTools::SanitizeObjectName(Favorite.Name);
		const FString BaseAssetName = SanitizedName.IsEmpty()
			? TEXT("AnimGenOfflineCharacterFavorite")
			: TEXT("AnimGenOfflineCharacterFavorite_") + SanitizedName;
		const FString BasePackageName = ProjectFavoritePackagePath.ToString() / BaseAssetName;
		FString PackageName;
		FString AssetName;
		FAssetToolsModule::GetModule().Get().CreateUniqueAssetName(BasePackageName, FString(), PackageName, AssetName);
		const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
		if (!PrepareFavoriteFile(Filename, OutError))
		{
			OutError = AssetError(Filename, OutError);
			return nullptr;
		}

		UPackage* Package = CreatePackage(*PackageName);
		Package->SetPackageFlags(PKG_EditorOnly);
		UAnimGenOfflineCharacterFavoriteAsset* Asset = NewObject<UAnimGenOfflineCharacterFavoriteAsset>(
			Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		if (!Asset)
		{
			OutError = LOCTEXT("CreateAssetFailed", "Could not create the character favorite asset.");
			return nullptr;
		}
		Asset->Favorite = Favorite;
		Asset->bOverridesPluginDefault = bOverridesPluginDefault;
		Package->MarkPackageDirty();
		return Asset;
	}

	FAnimGenOfflineCharacterFavoriteSaveResult FAnimGenOfflineCharacterFavoriteStore::SaveAsset(
		UAnimGenOfflineCharacterFavoriteAsset& Asset,
		bool bNewAsset,
		bool bAddNewAssetToSourceControl) const
	{
		FAnimGenOfflineCharacterFavoriteSaveResult Result = SaveFavoriteFile(Asset);
		if (!Result.bSaved)
		{
			return Result;
		}
		if (bNewAsset)
		{
			const FString Filename = FPackageName::LongPackageNameToFilename(Asset.GetPackage()->GetName(), FPackageName::GetAssetPackageExtension());
			FAssetRegistryModule::AssetCreated(&Asset);
			if (bAddNewAssetToSourceControl)
			{
				FText AddError;
				if (!AddFavoriteFile(Filename, AddError))
				{
					return {true, AssetError(Filename, AddError)};
				}
			}
		}
		return {true, FText::GetEmpty()};
	}

	FAnimGenOfflineStoredCharacterFavorite* FAnimGenOfflineCharacterFavoriteStore::FindFavorite(FName FavoriteId)
	{
		return Favorites.FindByPredicate([FavoriteId](const FAnimGenOfflineStoredCharacterFavorite& Candidate)
			{
				return Candidate.Favorite.FavoriteId == FavoriteId;
			});
	}

	const FAnimGenOfflineStoredCharacterFavorite* FAnimGenOfflineCharacterFavoriteStore::FindFavorite(FName FavoriteId) const
	{
		return Favorites.FindByPredicate([FavoriteId](const FAnimGenOfflineStoredCharacterFavorite& Candidate)
			{
				return Candidate.Favorite.FavoriteId == FavoriteId;
			});
	}
}

#undef LOCTEXT_NAMESPACE
