// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetToolset.h"

#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryHelpers.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "EditorValidatorSubsystem.h"
#include "Engine/Blueprint.h"
#include "FileHelpers.h"
#include "IAssetTools.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/DataValidation.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/StringBuilder.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "Tasks/Task.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/ToolsetLibrary.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UserAssetTagsEditorSubsystem.h"

bool UAssetToolset::CreateFolder(const FString& Path)
{
	if (!RequireValidPath(Path, EAssetPathExistence::None, /*bRequireWritable=*/true))
	{
		return false;
	}
	UEditorAssetSubsystem* Assets = UE::ToolsetRegistry::GetEditorAssetSubsystem();
	return Assets->DoesDirectoryExist(Path) || Assets->MakeDirectory(Path);
}

TArray<FString> UAssetToolset::ListFolders(const FString& RootPath, bool bRecursive)
{
	if (RootPath.IsEmpty() || RootPath == TEXT("/"))
	{
		return GetAssetContentRoots();
	}
	if (!RequireValidPath(RootPath, EAssetPathExistence::Folder))
	{
		return {};
	}
	UEditorAssetSubsystem* Assets = UE::ToolsetRegistry::GetEditorAssetSubsystem();
	const TArray<FString> FoundItems = Assets->ListAssets(RootPath, bRecursive, /*bIncludeFolder=*/true);
	TArray<FString> Folders;
	for (const FString& Item : FoundItems)
	{
		if (Assets->DoesDirectoryExist(Item) && UToolsetLibrary::IsPathVisible(Item))
		{
			Folders.Add(Item);
		}
	}
	return Folders;
}

bool UAssetToolset::Exists(const FString& Path)
{
	return UE::ToolsetRegistry::AssetExists(Path);
}

bool UAssetToolset::Duplicate(const FString& Path, const FString& NewPath)
{
	if (!RequireValidPath(Path, EAssetPathExistence::Folder | EAssetPathExistence::Asset))
	{
		return false;
	}
	if (!RequireValidPath(NewPath, EAssetPathExistence::None, /*bRequireWritable=*/true))
	{
		return false;
	}
	UEditorAssetSubsystem* Assets = UE::ToolsetRegistry::GetEditorAssetSubsystem();
	if (Assets->DoesDirectoryExist(Path))
	{
		return Assets->DuplicateDirectory(Path, NewPath);
	}
	if (Assets->DoesAssetExist(Path))
	{
		return Assets->DuplicateAsset(Path, NewPath) != nullptr;
	}
	return false;
}

bool UAssetToolset::Move(const FString& Path, const FString& NewPath)
{
	if (!RequireValidPath(Path, EAssetPathExistence::None, /*bRequireWritable=*/true))
	{
		return false;
	}
	if (!RequireValidPath(NewPath, EAssetPathExistence::None, /*bRequireWritable=*/true))
	{
		return false;
	}
	UEditorAssetSubsystem* Assets = UE::ToolsetRegistry::GetEditorAssetSubsystem();
	if (Assets->DoesDirectoryExist(Path))
	{
		return Assets->RenameDirectory(Path, NewPath);
	}
	if (Assets->DoesAssetExist(Path))
	{
		return Assets->RenameAsset(Path, NewPath);
	}
	return false;
}

void UAssetToolset::Delete(const FString& Path)
{
	if (!RequireValidPath(Path, EAssetPathExistence::None, /*bRequireWritable=*/true))
	{
		return;
	}
	UEditorAssetSubsystem* Assets = UE::ToolsetRegistry::GetEditorAssetSubsystem();
	if (Assets->DoesDirectoryExist(Path))
	{
		// Rewire references off any redirectors under the folder (leaving the redirectors in
		// place) so removing the folder does not orphan references from assets outside it. The
		// redirectors themselves are then removed by DeleteDirectory. FixupRedirectorsUnder
		// raises if any could not be rewired, before the folder is touched.
		if (!FixupRedirectorsUnder(Path, /*bDeleteRedirectors=*/false))
		{
			return;
		}
		if (!Assets->DeleteDirectory(Path))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to delete folder: %s"), *Path));
		}
		return;
	}
	if (Assets->DoesAssetExist(Path))
	{
		if (IsRedirector(Path))
		{
			// Rewire the redirector's referencers and remove it, rather than deleting it raw and
			// orphaning the references that resolve through it.
			const TArray<FString> Unfixed = Assets->FixupRedirectors({Path}, /*bDeleteRedirectors=*/true);
			if (Unfixed.Num() > 0)
			{
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(
					TEXT("Could not delete redirector \"%s\": it could not be fixed up (a referencer could not ")
					TEXT("be updated, or the fixup could not run)."), *Path));
				return;
			}
			// A successful fixup with bDeleteRedirectors=true has already removed it; the recheck
			// covers a redirector with no referencers that was left for a plain delete.
			if (Assets->DoesAssetExist(Path) && !Assets->DeleteAsset(Path))
			{
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to delete asset: %s"), *Path));
			}
			return;
		}
		if (!Assets->DeleteAsset(Path))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to delete asset: %s"), *Path));
		}
		return;
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Asset or folder does not exist: %s"), *Path));
}

void UAssetToolset::FixUpRedirectors(const FString& Path, bool bDeleteRedirectors)
{
	if (!RequireValidPath(Path, EAssetPathExistence::None, /*bRequireWritable=*/true))
	{
		return;
	}
	if (IsMountPointRoot(Path))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("FixUpRedirectors on the content root \"%s\" would fix up every redirector in it, including ")
			TEXT("ones unrelated to your change. Pass the old path of each asset you moved or renamed instead."),
			*Path));
		return;
	}
	FixupRedirectorsUnder(Path, bDeleteRedirectors);
}

namespace
{
	FString GetProjectContentMount()
	{
		TStringBuilder<256> MountPointPackageName;
		TStringBuilder<256> MountPointFilePath;
		TStringBuilder<256> RelativePath;
		if (!FPackageName::TryGetMountPointForPath(FPaths::ProjectContentDir(), MountPointPackageName,
			MountPointFilePath, RelativePath))
		{
			return FString();
		}
		FString Mount(MountPointPackageName);
		if (!Mount.EndsWith(TEXT("/")))
		{
			Mount.AppendChar(TEXT('/'));
		}
		return Mount;
	}

	bool HasVisibleAssetUnder(const TArray<FName>& PackagePaths)
	{
		FARFilter ExistenceFilter;
		ExistenceFilter.PackagePaths = PackagePaths;
		ExistenceFilter.bRecursivePaths = true;
		ExistenceFilter.bIncludeOnlyOnDiskAssets = true;
		bool bFoundVisible = false;
		IAssetRegistry::Get()->EnumerateAssets(ExistenceFilter, [&bFoundVisible](const FAssetData& AssetData)
		{
			bFoundVisible = IAssetTools::Get().IsAssetVisible(AssetData);
			return !bFoundVisible;
		});
		return bFoundVisible;
	}

	// Runs the registry scan on a background task. Name-substring and visibility filtering stay
	// on the game thread, since IsPathVisible goes through IAssetTools.
	class FFindAssetsQuery : public TSharedFromThis<FFindAssetsQuery>
	{
	public:
		static TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Start(
			const FAssetSearchFilter& InFilter, bool bInMissingIfNothingVisible = false)
		{
			return MakeShared<FFindAssetsQuery>(InFilter, bInMissingIfNothingVisible)->StartQuery();
		}

		FFindAssetsQuery(const FAssetSearchFilter& InFilter, bool bInMissingIfNothingVisible) :
			Filter(InFilter), Result(NewObject<UToolCallAsyncResultAssetPaths>()),
			bMissingIfNothingVisible(bInMissingIfNothingVisible)
		{
		}

	private:
		TStrongObjectPtr<UToolCallAsyncResultAssetPaths> StartQuery()
		{
			if (Filter.MaxResults < 0)
			{
				Result->SetError(TEXT("MaxResults must be 0 (no limit) or a positive count."));
				return Result;
			}
			// An empty key can never match a real registry tag, so it isn't a meaningful filter
			// criterion - drop it up front rather than letting it reach ARFilter (where, as the
			// first tag, it would wrongly narrow the registry query to nothing).
			Filter.Tags.RemoveAll([](const FAssetTagFilter& Tag) { return Tag.Key.IsEmpty(); });

			TArray<FString> SearchRoots;
			if (!Filter.FolderPath.IsEmpty())
			{
				SearchRoots.Add(UToolsetLibrary::ResolveAssetPath(Filter.FolderPath));
			}
			else
			{
				// Root-level visibility cannot see aliases; visibility is checked per asset below.
				SearchRoots = UToolsetLibrary::GetAssetContentRoots(/*bRequireVisible=*/false);
				// An overridden project root leaves this mount out.
				if (const FString ProjectContentMount = GetProjectContentMount(); !ProjectContentMount.IsEmpty())
				{
					SearchRoots.AddUnique(ProjectContentMount);
				}
			}

			for (const FString& Root : SearchRoots)
			{
				ARFilter.PackagePaths.Add(FName(*Root));
			}
			ARFilter.bRecursivePaths = Filter.bRecursive;
			// In-memory (not yet saved) assets are excluded: building their FAssetData walks live
			// UObjects, which is both slow and unsafe to do from the background task below.
			ARFilter.bIncludeOnlyOnDiskAssets = true;
			if (Filter.AssetType)
			{
				ARFilter.ClassPaths.Add(Filter.AssetType->GetClassPathName());
				ARFilter.bRecursiveClasses = true;
			}
			// Only the first tag narrows the registry query: ARFilter.TagsAndValues matches with OR
			// semantics, so adding every requested tag here would only ever widen the candidate set.
			// The AND across all requested tags is enforced below, once results are in hand.
			if (!Filter.Tags.IsEmpty())
			{
				ARFilter.TagsAndValues.Add(FName(*Filter.Tags[0].Key), Filter.Tags[0].Value);
			}
			// Lets the registry drop non matching packages itself, rather than copying every asset
			// under the folder only for the per asset check below to discard most of them.
			if (Filter.bEditorOnly.IsSet())
			{
				if (Filter.bEditorOnly.GetValue())
				{
					ARFilter.WithPackageFlags |= PKG_EditorOnly;
				}
				else
				{
					ARFilter.WithoutPackageFlags |= PKG_EditorOnly;
				}
			}

			Task = UE::Tasks::Launch(TEXT("FindAssets.Query"), [this]
			{
				IAssetRegistry& Registry = *IAssetRegistry::Get();
				Registry.GetAssets(ARFilter, AssetDataList);
				if (Filter.AssetType)
				{
					// Covers Blueprint assets whose parent class (at any inheritance depth)
					// matches AssetType.
					TArray<FAssetData> BlueprintAssetDataList;
					UAssetRegistryHelpers::GetBlueprintAssets(ARFilter, BlueprintAssetDataList);
					AssetDataList.Append(MoveTemp(BlueprintAssetDataList));
				}
			});

			// Keeps this query -- and the buffers the task writes into -- alive until the scan
			// completes.
			TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[This = AsShared()](float) -> bool { return This->OnTick(); }));

			return Result;
		}

		bool OnTick()
		{
			if (!Task.IsCompleted())
			{
				return true;
			}
			TickerHandle.Reset();

			TSet<FName> Seen;
			const FString NameLower = Filter.Name.ToLower();
			TArray<FString> FoundAssets;
			for (const FAssetData& AssetDataItem : AssetDataList)
			{
				// A safety net for the registry's package flag filter, in case an asset registry path doesn't apply
				// WithPackageFlags or WithoutPackageFlags. It is cheap, so it runs before the string work below.
				if (Filter.bEditorOnly.IsSet() && AssetDataItem.HasAnyPackageFlags(PKG_EditorOnly) != Filter.bEditorOnly.GetValue())
				{
					continue;
				}
				const FName PackageName = AssetDataItem.PackageName;
				TArray<FString> Parts;
				PackageName.ToString().ParseIntoArray(Parts, TEXT("/"));
				// IAssetRegistry::GetAssets matches ARFilter.TagsAndValues with OR semantics (an
				// asset passes if it matches any one entry), so a request for multiple tags needs
				// its own AND check here to actually require all of them.
				bool bMatchesAllTags = true;
				for (const FAssetTagFilter& Tag : Filter.Tags)
				{
					const FName TagName(*Tag.Key);
					// ContainsKeyValue alone isn't enough: an unset tag's value compares equal to
					// an empty-string filter value, so a tag the asset doesn't have at all would
					// incorrectly pass a Value="" filter without this explicit presence check.
					if (!AssetDataItem.TagsAndValues.Contains(TagName) ||
						!AssetDataItem.TagsAndValues.ContainsKeyValue(TagName, Tag.Value))
					{
						bMatchesAllTags = false;
						break;
					}
				}
				if (Seen.Contains(PackageName) ||
					!bMatchesAllTags ||
					(!Filter.Name.IsEmpty() && !AssetDataItem.AssetName.ToString().ToLower().Contains(NameLower)) ||
					// Skip per-actor level assets (legacy Actors/ and WP __ExternalActors__);
					// these are scene actors and should be used via the actor interface.
					Parts.Contains(TEXT("Actors")) || Parts.Contains(TEXT("__ExternalActors__")))
				{
					continue;
				}
				if (!IAssetTools::Get().IsAssetVisible(AssetDataItem))
				{
					continue;
				}
				Seen.Add(PackageName);
				FoundAssets.Add(FString::Printf(TEXT("%s.%s"), *PackageName.ToString(), *AssetDataItem.AssetName.ToString()));
				if (Filter.MaxResults > 0 && FoundAssets.Num() >= Filter.MaxResults)
				{
					break;
				}
			}

			if (bMissingIfNothingVisible && FoundAssets.IsEmpty() && !HasVisibleAssetUnder(ARFilter.PackagePaths))
			{
				Result->SetError(FString::Printf(TEXT("Asset or folder does not exist: %s"), *Filter.FolderPath));
				return false;
			}
			Result->SetValue(MoveTemp(FoundAssets));
			return false;
		}

		FAssetSearchFilter Filter;
		TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Result;
		bool bMissingIfNothingVisible = false;
		FARFilter ARFilter;
		TArray<FAssetData> AssetDataList;
		UE::Tasks::FTask Task;
		FTSTicker::FDelegateHandle TickerHandle;
	};
}

UToolCallAsyncResultAssetPaths* UAssetToolset::FindAssets(const FAssetSearchFilter& Filter)
{
	using namespace UE::AsyncFunctionResult;

	FAssetSearchFilter QueryFilter = Filter;
	bool bMissingIfNothingVisible = false;
	if (Filter.FolderPath == TEXT("/"))
	{
		QueryFilter.FolderPath.Reset();
	}
	else if (!Filter.FolderPath.IsEmpty())
	{
		const FString FolderPath = UToolsetLibrary::ResolveAssetPath(Filter.FolderPath);
		// UEFN hides folders that still hold visible assets so a hidden folder is searched too.
		// A hidden folder and a missing one fail similarly.
		if (!UToolsetLibrary::IsPathVisible(FolderPath))
		{
			bMissingIfNothingVisible = true;
		}
		else if (!RequireValidPath(FolderPath, EAssetPathExistence::Folder))
		{
			return MakeErrorResult<UToolCallAsyncResultAssetPaths>(
				FString::Printf(TEXT("Asset or folder does not exist: %s"), *Filter.FolderPath));
		}
	}
	return FFindAssetsQuery::Start(QueryFilter, bMissingIfNothingVisible).Get();
}

FAssetValidationResult UAssetToolset::ValidateAssets(const TArray<FString>& AssetPaths)
{
	if (AssetPaths.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("At least one asset path is required."));
		return FAssetValidationResult();
	}

	UEditorValidatorSubsystem* Subsystem =
		GEditor ? GEditor->GetEditorSubsystem<UEditorValidatorSubsystem>() : nullptr;
	if (!Subsystem)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The editor validator subsystem is unavailable."));
		return FAssetValidationResult();
	}

	IAssetRegistry& Registry = *IAssetRegistry::Get();
	TArray<FAssetData> AssetDataList;
	for (const FString& Path : AssetPaths)
	{
		const FString PackagePath = UE::ToolsetRegistry::ToPackagePath(Path);
		if (!RequireValidPath(PackagePath, EAssetPathExistence::Asset))
		{
			return FAssetValidationResult();
		}
		TArray<FAssetData> Found;
		Registry.GetAssetsByPackageName(FName(*PackagePath), Found);
		if (Found.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Asset does not exist: %s"), *Path));
			return FAssetValidationResult();
		}
		AssetDataList.Add(Found[0]);
	}

	FValidateAssetsSettings Settings;
	Settings.ValidationUsecase = EDataValidationUsecase::Manual;
	// Per-asset details carry each asset's errors/warnings, recovered below.
	Settings.bCollectPerAssetDetails = true;
	// Data-returning call, not interactive UI: no progress window and no notification when
	// everything passes.
	Settings.bSilent = true;
	Settings.bShowIfNoFailures = false;

	FValidateAssetsResults Results;
	Subsystem->ValidateAssetsWithSettings(AssetDataList, Settings, Results);

	FAssetValidationResult Result;
	Result.NumChecked = Results.NumChecked;
	Result.NumValid = Results.NumValid;
	Result.NumInvalid = Results.NumInvalid;
	Result.NumWarnings = Results.NumWarnings;
	Result.NumSkipped = Results.NumSkipped;
	Result.bAssetLimitReached = Results.bAssetLimitReached;

	for (const TPair<FString, FValidateAssetsDetails>& Pair : Results.AssetsDetails)
	{
		for (const FText& Text : Pair.Value.ValidationErrors)
		{
			FAssetValidationMessage Message;
			Message.AssetPath = Pair.Key;
			Message.Message = Text.ToString();
			Result.Errors.Add(Message);
		}
		for (const FText& Text : Pair.Value.ValidationWarnings)
		{
			FAssetValidationMessage Message;
			Message.AssetPath = Pair.Key;
			Message.Message = Text.ToString();
			Result.Warnings.Add(Message);
		}
	}
	return Result;
}

TMap<FString, FString> UAssetToolset::GetAssetTags(const FString& AssetPath)
{
	const FString PackagePath = UE::ToolsetRegistry::ToPackagePath(AssetPath);
	if (!RequireValidPath(PackagePath, EAssetPathExistence::Asset))
	{
		return {};
	}
	const TMap<FName, FString> Raw = UE::ToolsetRegistry::GetEditorAssetSubsystem()->GetTagValues(PackagePath);
	TMap<FString, FString> Result;
	Result.Reserve(Raw.Num());
	for (const TPair<FName, FString>& Pair : Raw)
	{
		Result.Add(Pair.Key.ToString(), Pair.Value);
	}
	return Result;
}

FString UAssetToolset::GetAssetClass(const FString& AssetPath)
{
	const FString PackagePath = UE::ToolsetRegistry::ToPackagePath(AssetPath);
	if (!RequireValidPath(PackagePath, EAssetPathExistence::Asset))
	{
		return FString();
	}
	IAssetRegistry& Registry = *IAssetRegistry::Get();
	TArray<FAssetData> AssetDataList;
	Registry.GetAssetsByPackageName(FName(*PackagePath), AssetDataList);
	check(!AssetDataList.IsEmpty());  // Path already confirmed to exist as an asset above.
	const FAssetData& Data = AssetDataList[0];

	const FTopLevelAssetPath BlueprintClassPath = UBlueprint::StaticClass()->GetClassPathName();
	TSet<FTopLevelAssetPath> DerivedBlueprintClasses;
	Registry.GetDerivedClassNames({BlueprintClassPath}, {}, DerivedBlueprintClasses);
	if (Data.AssetClassPath == BlueprintClassPath || DerivedBlueprintClasses.Contains(Data.AssetClassPath))
	{
		return Data.AssetName.ToString() + TEXT("_C");
	}
	return Data.AssetClassPath.GetAssetName().ToString();
}

TMap<FString, FString> UAssetToolset::GetMetadataTags(const FString& AssetPath)
{
	UObject* Asset = LoadAsset(AssetPath);
	if (!Asset)
	{
		return {};
	}
	const TMap<FName, FString> Raw = UE::ToolsetRegistry::GetEditorAssetSubsystem()->GetMetadataTagValues(Asset);
	TMap<FString, FString> Result;
	Result.Reserve(Raw.Num());
	for (const TPair<FName, FString>& Pair : Raw)
	{
		Result.Add(Pair.Key.ToString(), Pair.Value);
	}
	return Result;
}

void UAssetToolset::UpdateMetadataTags(
	const FString& AssetPath, const TOptional<TArray<FAssetTagFilter>>& SetTags,
	const TOptional<TArray<FString>>& RemoveTags)
{
	if (!RequireValidPath(AssetPath, EAssetPathExistence::None, /*bRequireWritable=*/true))
	{
		return;
	}
	UObject* Asset = LoadAsset(AssetPath);
	if (!Asset)
	{
		return;
	}
	UEditorAssetSubsystem* Assets = UE::ToolsetRegistry::GetEditorAssetSubsystem();
	const TArray<FAssetTagFilter> SetTagsToApply = SetTags.Get(TArray<FAssetTagFilter>());
	for (const FAssetTagFilter& Tag : SetTagsToApply)
	{
		Assets->SetMetadataTag(Asset, FName(*Tag.Key), Tag.Value);
	}
	const TArray<FString> TagsToRemove = RemoveTags.Get(TArray<FString>());
	for (const FString& Tag : TagsToRemove)
	{
		Assets->RemoveMetadataTag(Asset, FName(*Tag));
	}
}

TArray<FString> UAssetToolset::GetUserAssetTags(const FString& AssetPath)
{
	UObject* Asset = LoadAsset(AssetPath);
	if (!Asset)
	{
		return {};
	}
	const TArray<FName> Tags = Uats()->GetUserAssetTags(Asset);
	TArray<FString> Result;
	Result.Reserve(Tags.Num());
	for (const FName& Tag : Tags)
	{
		Result.Add(Tag.ToString());
	}
	return Result;
}

void UAssetToolset::AddUserAssetTags(const FString& AssetPath, const TArray<FString>& Tags)
{
	if (!RequireValidPath(AssetPath, EAssetPathExistence::None, /*bRequireWritable=*/true))
	{
		return;
	}
	UObject* Asset = LoadAsset(AssetPath);
	if (!Asset)
	{
		return;
	}
	UUserAssetTagsEditorSubsystem* Subsystem = Uats();
	for (const FString& Tag : Tags)
	{
		Subsystem->AddUserAssetTag(Asset, FName(*Tag));
	}
}

void UAssetToolset::RemoveUserAssetTags(const FString& AssetPath, const TArray<FString>& Tags)
{
	if (!RequireValidPath(AssetPath, EAssetPathExistence::None, /*bRequireWritable=*/true))
	{
		return;
	}
	UObject* Asset = LoadAsset(AssetPath);
	if (!Asset)
	{
		return;
	}
	UUserAssetTagsEditorSubsystem* Subsystem = Uats();
	for (const FString& Tag : Tags)
	{
		Subsystem->RemoveUserAssetTag(Asset, FName(*Tag));
	}
}

UObject* UAssetToolset::LoadAsset(const FString& AssetPath)
{
	const FString PackagePath = UE::ToolsetRegistry::ToPackagePath(AssetPath);
	if (!RequireValidPath(PackagePath, EAssetPathExistence::Asset))
	{
		return nullptr;
	}
	UObject* Asset = UE::ToolsetRegistry::GetEditorAssetSubsystem()->LoadAsset(AssetPath);
	if (!Asset)
	{
		// The package exists (confirmed above), but AssetPath's object name doesn't match any
		// object inside it - e.g. a typo in the part after the dot.
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Could not load asset: %s"), *AssetPath));
		return nullptr;
	}
	return Asset;
}

void UAssetToolset::SaveAsset(const FString& AssetPath)
{
	if (!RequireValidPath(AssetPath, EAssetPathExistence::None, /*bRequireWritable=*/true))
	{
		return;
	}
	if (!Exists(AssetPath))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Asset does not exist: %s"), *AssetPath));
		return;
	}
	// Idempotent: a clean asset has nothing to write, so succeed without saving. Raising here
	// would abort batch saves that include already-saved assets.
	if (!IsDirty(AssetPath))
	{
		return;
	}
	if (!UE::ToolsetRegistry::GetEditorAssetSubsystem()->SaveAsset(AssetPath))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to save asset: %s"), *AssetPath));
	}
}

bool UAssetToolset::IsDirty(const FString& AssetPath)
{
	return UE::ToolsetRegistry::AssetIsDirty(AssetPath);
}

UObject* UAssetToolset::ReloadAsset(const FString& AssetPath)
{
	if (!Exists(AssetPath))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Asset does not exist: %s"), *AssetPath));
		return nullptr;
	}
	UObject* Asset = LoadAsset(AssetPath);
	if (!Asset)
	{
		return nullptr;
	}
	UPackage* Package = Asset->GetPackage();
	bool bAnyReloaded = false;
	FText ErrorMessage;
	// ReloadPackages reports real failures via the error message; the bool only reports whether
	// the loaded set changed, which a clean in-sync asset leaves false.
	UEditorLoadingAndSavingUtils::ReloadPackages(
		{Package}, bAnyReloaded, ErrorMessage, EReloadPackagesInteractionMode::AssumePositive);
	if (!ErrorMessage.ToString().TrimStartAndEnd().IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Failed to reload %s: %s"), *AssetPath, *ErrorMessage.ToString()));
		return nullptr;
	}
	// Reload reinstances the object, so the prior handle is stale; re-resolve it.
	return LoadAsset(AssetPath);
}

TArray<FString> UAssetToolset::GetReferencers(const FString& AssetPath)
{
	const FString PackagePath = UE::ToolsetRegistry::ToPackagePath(AssetPath);
	if (!RequireValidPath(PackagePath, EAssetPathExistence::Asset))
	{
		return {};
	}
	IAssetRegistry& Registry = *IAssetRegistry::Get();
	TArray<FName> Referencers;
	Registry.K2_GetReferencers(FName(*PackagePath), FAssetRegistryDependencyOptions(), Referencers);
	return PackageNamesToObjectPaths(Referencers);
}

TArray<FString> UAssetToolset::GetDependencies(const FString& AssetPath)
{
	const FString PackagePath = UE::ToolsetRegistry::ToPackagePath(AssetPath);
	if (!RequireValidPath(PackagePath, EAssetPathExistence::Asset))
	{
		return {};
	}
	IAssetRegistry& Registry = *IAssetRegistry::Get();
	TArray<FName> Dependencies;
	Registry.K2_GetDependencies(FName(*PackagePath), FAssetRegistryDependencyOptions(), Dependencies);
	return PackageNamesToObjectPaths(Dependencies);
}

TArray<FString> UAssetToolset::GetAssetContentRoots(const FString& Contains, bool bWritable)
{
	TArray<FString> Roots = UToolsetLibrary::GetAssetContentRoots(/*bRequireVisible=*/true);
	if (!Contains.IsEmpty())
	{
		Roots = Roots.FilterByPredicate([&Contains](const FString& Root)
		{
			return Root.Contains(Contains, ESearchCase::IgnoreCase);
		});
	}
	if (bWritable)
	{
		Roots = Roots.FilterByPredicate([](const FString& Root)
		{
			return UToolsetLibrary::IsPathWritable(Root);
		});
	}
	return Roots;
}

TArray<FString> UAssetToolset::GetVirtualPaths(const TArray<FString>& Paths)
{
	TArray<FString> Result;
	Result.Reserve(Paths.Num());
	for (const FString& Path : Paths)
	{
		Result.Add(UToolsetLibrary::ConvertToVirtualPath(Path));
	}
	return Result;
}

bool UAssetToolset::RequireValidPath(const FString& Path, EAssetPathExistence Existence, bool bRequireWritable)
{
	if (Existence != EAssetPathExistence::None)
	{
		UEditorAssetSubsystem* Assets = UE::ToolsetRegistry::GetEditorAssetSubsystem();
		// A trailing slash leaves no asset name for DoesAssetExist to check, which makes it log an
		// engine error rather than just returning false.
		const bool bHasAssetName = !Path.EndsWith(TEXT("/"));
		const bool bPathExists =
			(EnumHasAnyFlags(Existence, EAssetPathExistence::Folder) && Assets->DoesDirectoryExist(Path)) ||
			(EnumHasAnyFlags(Existence, EAssetPathExistence::Asset) && bHasAssetName && Assets->DoesAssetExist(Path));
		if (!bPathExists)
		{
			UKismetSystemLibrary::RaiseScriptError(
				FString::Printf(TEXT("Asset or folder does not exist: %s"), *Path));
			return false;
		}
	}
	if (!UToolsetLibrary::IsPathVisible(Path))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Asset or folder does not exist: %s"), *Path));
		return false;
	}
	if (bRequireWritable && !UToolsetLibrary::ValidateAssetPath(Path, /*bRequireWritable=*/true))
	{
		return false;  // ValidateAssetPath already reported the error via a script error.
	}
	return true;
}

FString UAssetToolset::AssetDataToObjectPath(const FAssetData& AssetData)
{
	return FString::Printf(TEXT("%s.%s"), *AssetData.PackageName.ToString(), *AssetData.AssetName.ToString());
}

TArray<FString> UAssetToolset::PackageNamesToObjectPaths(const TArray<FName>& PackageNames)
{
	IAssetRegistry& Registry = *IAssetRegistry::Get();
	TArray<FString> Result;
	for (const FName& PackageName : PackageNames)
	{
		TArray<FAssetData> Found;
		Registry.GetAssetsByPackageName(PackageName, Found);
		for (const FAssetData& AssetDataItem : Found)
		{
			if (UToolsetLibrary::IsPathVisible(AssetDataItem.PackageName.ToString()))
			{
				Result.Add(AssetDataToObjectPath(AssetDataItem));
			}
		}
	}
	return Result;
}

bool UAssetToolset::FixupRedirectorsUnder(const FString& Path, bool bDeleteRedirectors)
{
	const TArray<FString> Redirectors = FindRedirectorsUnder(Path);
	if (Redirectors.IsEmpty())
	{
		return true;
	}
	TArray<FString> Unfixed = UE::ToolsetRegistry::GetEditorAssetSubsystem()->FixupRedirectors(Redirectors, bDeleteRedirectors);
	if (!Unfixed.IsEmpty())
	{
		Unfixed.Sort();
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Could not fix up these redirectors (a referencer could not be updated, or the fixup could not ")
			TEXT("run): %s"), *FString::Join(Unfixed, TEXT(", "))));
		return false;
	}
	return true;
}

bool UAssetToolset::IsRedirector(const FString& AssetPath)
{
	IAssetRegistry& Registry = *IAssetRegistry::Get();
	TArray<FAssetData> Found;
	Registry.GetAssetsByPackageName(FName(*UE::ToolsetRegistry::ToPackagePath(AssetPath)), Found);
	for (const FAssetData& AssetDataItem : Found)
	{
		if (AssetDataItem.IsRedirector())
		{
			return true;
		}
	}
	return false;
}

TArray<FString> UAssetToolset::FindRedirectorsUnder(const FString& Path)
{
	IAssetRegistry& Registry = *IAssetRegistry::Get();
	UEditorAssetSubsystem* Assets = UE::ToolsetRegistry::GetEditorAssetSubsystem();
	TArray<FAssetData> Found;
	if (Assets->DoesDirectoryExist(Path))
	{
		// The folder is enumerated through the registry, which may not have indexed newly written
		// assets yet, so scan it synchronously first to avoid missing redirectors.
		Registry.ScanPathsSynchronous({Path}, true);
		FARFilter Filter;
		Filter.PackagePaths.Add(FName(*Path));
		Filter.bRecursivePaths = true;
		Registry.GetAssets(Filter, Found);
	}
	else
	{
		Registry.GetAssetsByPackageName(FName(*UE::ToolsetRegistry::ToPackagePath(Path)), Found);
	}
	TArray<FString> Redirectors;
	for (const FAssetData& AssetDataItem : Found)
	{
		if (AssetDataItem.IsRedirector())
		{
			Redirectors.Add(AssetDataToObjectPath(AssetDataItem));
		}
	}
	return Redirectors;
}

bool UAssetToolset::IsMountPointRoot(const FString& Path)
{
	FString Normalized = UToolsetLibrary::ResolveAssetPath(Path);
	if (Normalized.EndsWith(TEXT("/")))
	{
		Normalized.LeftChopInline(1);
	}
	for (FString Root : UToolsetLibrary::GetAssetContentRoots(/*bRequireVisible=*/false))
	{
		if (Root.EndsWith(TEXT("/")))
		{
			Root.LeftChopInline(1);
		}
		if (Normalized.Equals(Root, ESearchCase::IgnoreCase))
		{
			return true;
		}
	}
	return false;
}

UUserAssetTagsEditorSubsystem* UAssetToolset::Uats()
{
	UUserAssetTagsEditorSubsystem* Subsystem =
		GEditor ? GEditor->GetEditorSubsystem<UUserAssetTagsEditorSubsystem>() : nullptr;
	check(Subsystem);
	return Subsystem;
}
