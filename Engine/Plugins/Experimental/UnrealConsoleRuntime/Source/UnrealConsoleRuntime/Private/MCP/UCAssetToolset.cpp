// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UCAssetToolset.h"
#include "UE59DaemonSecurity.h"

#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Dom/JsonObject.h"
#include "EditorAssetLibrary.h"
#include "HAL/FileManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "Misc/FileHelper.h"
#include "Misc/ObjectThumbnail.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "ToolsetRegistry/ToolsetLibrary.h"
#include "UObject/TopLevelAssetPath.h"

namespace UE::UnrealConsole::MCP::Private
{
	void FillAssetData(const FAssetData& In, bool bIncludeTags, FUCAssetData& Out)
	{
		Out.PackageName = In.PackageName.ToString();
		Out.AssetName = In.AssetName.ToString();
		Out.AssetClassPath = In.AssetClassPath.ToString();
		Out.ObjectPath = In.GetSoftObjectPath().ToString();
		if (bIncludeTags)
		{
			In.TagsAndValues.ForEach([&Out](const TPair<FName, FAssetTagValueRef>& Pair)
			{
				Out.Tags.Add(Pair.Key.ToString(), Pair.Value.AsString());
			});
		}
	}

	UE::AssetRegistry::FDependencyQuery BuildPackageQuery(const FUCDependencyOptions& In)
	{
		using namespace UE::AssetRegistry;
		EDependencyQuery Flags = EDependencyQuery::NoRequirements;
		if (In.bIncludeHardPackageReferences)
		{
			Flags |= EDependencyQuery::Hard;
		}
		if (In.bIncludeSoftPackageReferences)
		{
			Flags |= EDependencyQuery::Soft;
		}
		return FDependencyQuery(Flags);
	}

	// Accept either "/Game/Foo" or "/Game/Foo.Foo"; AR wants the full object path.
	FString NormalizeObjectPath(const FString& In)
	{
		// The object suffix is ".AssetName" appended to the package path, where AssetName is the package's
		// leaf segment. Only treat the path as already-normalized when that leaf carries a dot; dots in
		// earlier folder segments (e.g. a versioned plugin dir "Plugin.1.0") must not suppress the append.
		const FString LeafName = FPaths::GetCleanFilename(In);
		if (LeafName.IsEmpty() || LeafName.Contains(TEXT(".")))
		{
			return In;
		}
		return In + TEXT(".") + LeafName;
	}
}

FUCAssetData UUnrealConsoleAssetToolset::GetAssetByObjectPath(const FString& ObjectPath, bool bIncludeTags)
{
	using namespace UE::UnrealConsole::MCP::Private;
	FUCAssetData Out;
	const FString Normalized = NormalizeObjectPath(ObjectPath);
	const FAssetData AD = IAssetRegistry::GetChecked().GetAssetByObjectPath(FSoftObjectPath(Normalized));
	if (AD.IsValid())
	{
		FillAssetData(AD, bIncludeTags, Out);
	}
	return Out;
}

FUCDependencyResult UUnrealConsoleAssetToolset::GetDependencies(const FString& PackageName, const FUCDependencyOptions& Options)
{
	using namespace UE::UnrealConsole::MCP::Private;
	FUCDependencyResult Out;
	Out.PackageName = PackageName;

	TArray<FName> Deps;
	IAssetRegistry::GetChecked().GetDependencies(FName(*PackageName), Deps, UE::AssetRegistry::EDependencyCategory::Package, BuildPackageQuery(Options));
	Out.PackageNames.Reserve(Deps.Num());
	for (const FName& N : Deps)
	{
		Out.PackageNames.Add(N.ToString());
	}
	return Out;
}

FUCDependencyResult UUnrealConsoleAssetToolset::GetReferencers(const FString& PackageName, const FUCDependencyOptions& Options)
{
	using namespace UE::UnrealConsole::MCP::Private;
	FUCDependencyResult Out;
	Out.PackageName = PackageName;

	TArray<FName> Refs;
	IAssetRegistry::GetChecked().GetReferencers(FName(*PackageName), Refs, UE::AssetRegistry::EDependencyCategory::Package, BuildPackageQuery(Options));
	Out.PackageNames.Reserve(Refs.Num());
	for (const FName& N : Refs)
	{
		Out.PackageNames.Add(N.ToString());
	}
	return Out;
}

TArray<FUCAssetData> UUnrealConsoleAssetToolset::GetAssets(const FUCAssetFilter& Filter, int32 MaxResults)
{
	using namespace UE::UnrealConsole::MCP::Private;

	FARFilter AR;
	for (const FString& C : Filter.ClassPaths)
	{
		AR.ClassPaths.Add(FTopLevelAssetPath(C));
	}
	for (const FString& P : Filter.PackagePaths)
	{
		AR.PackagePaths.Add(FName(*P));
	}
	AR.bRecursivePaths = Filter.bRecursivePaths;
	AR.bRecursiveClasses = Filter.bRecursiveClasses;

	TArray<FAssetData> Found;
	IAssetRegistry::GetChecked().GetAssets(AR, Found);
	if (MaxResults > 0 && Found.Num() > MaxResults)
	{
		Found.SetNum(MaxResults, EAllowShrinking::No);
	}

	TArray<FUCAssetData> Out;
	Out.Reserve(Found.Num());
	for (const FAssetData& AD : Found)
	{
		FUCAssetData One;
		FillAssetData(AD, Filter.bIncludeTags, One);
		Out.Add(MoveTemp(One));
	}
	return Out;
}

int32 UUnrealConsoleAssetToolset::ScanPaths(const TArray<FString>& Paths, bool bForceRescan)
{
	if (Paths.Num() == 0)
	{
		return 0;
	}
	IAssetRegistry::GetChecked().ScanPathsSynchronous(Paths, bForceRescan);
	return Paths.Num();
}

FUCDumpThumbnailResult UUnrealConsoleAssetToolset::DumpThumbnail(const FString& AssetPath, const FString& OutPath)
{
	using namespace UE::UnrealConsole::MCP::Private;
	FUCDumpThumbnailResult Out;
	Out.AssetPath = AssetPath;
	// UE 5.9: clients choose the file name, never the directory: the file goes under the project's Saved folder
	FString SafeOutPath;
	if (!UE::UnrealConsole::Security::ResolveOutputPathUnderSaved(OutPath, SafeOutPath, &Out.Error))
	{
		return Out;
	}
	Out.OutPath = SafeOutPath;

	const FString ObjectPath = NormalizeObjectPath(AssetPath);
	IAssetRegistry& AR = IAssetRegistry::GetChecked();
	const FAssetData AD = AR.GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
	if (!AD.IsValid())
	{
		Out.Error = FString::Printf(TEXT("asset not found in registry: %s"), *AssetPath);
		// Best-effort disk-path guess so callers can still report it.
		FString GuessedFilename;
		if (FPackageName::TryConvertLongPackageNameToFilename(
			AD.PackageName.IsNone() ? AssetPath : AD.PackageName.ToString(),
			GuessedFilename, TEXT(".uasset")))
		{
			Out.DiskPath = FPaths::ConvertRelativePathToFull(GuessedFilename);
		}
		return Out;
	}
	Out.AssetClass = AD.AssetClassPath.ToString();
	{
		FString Filename;
		if (FPackageName::TryConvertLongPackageNameToFilename(AD.PackageName.ToString(), Filename, TEXT(".uasset")))
		{
			Out.DiskPath = FPaths::ConvertRelativePathToFull(Filename);
		}
	}

	FObjectThumbnail Thumb;
	if (!ThumbnailTools::LoadThumbnailFromPackage(AD, Thumb) || Thumb.GetImageWidth() == 0 || Thumb.GetImageHeight() == 0)
	{
		Out.Error = TEXT("no thumbnail stored for this asset");
		return Out;
	}

	const TArray<uint8>& Bytes = Thumb.AccessCompressedImageData();
	if (Bytes.Num() == 0)
	{
		Out.Error = TEXT("thumbnail has no compressed data");
		return Out;
	}

	// Sniff magic bytes; GetCompressor()->GetMimeType() can lie.
	Out.MimeType = TEXT("application/octet-stream");
	if (Bytes.Num() >= 4)
	{
		if (Bytes[0] == 0xFF && Bytes[1] == 0xD8 && Bytes[2] == 0xFF)
		{
			Out.MimeType = TEXT("image/jpeg");
		}
		else if (Bytes[0] == 0x89 && Bytes[1] == 0x50 && Bytes[2] == 0x4E && Bytes[3] == 0x47)
		{
			Out.MimeType = TEXT("image/png");
		}
	}

	if (!FFileHelper::SaveArrayToFile(Bytes, *SafeOutPath))
	{
		Out.Error = FString::Printf(TEXT("failed to write %s"), *SafeOutPath);
		return Out;
	}

	Out.bOk = true;
	Out.ImageWidth = Thumb.GetImageWidth();
	Out.ImageHeight = Thumb.GetImageHeight();
	Out.ByteCount = Bytes.Num();
	return Out;
}

namespace UE::UnrealConsole::MCP::Private
{
	bool RequireSourceControl(FUCMutationResult& Out)
	{
		// IsEnabled() is useless as a readiness check here: the Perforce provider
		// hardcodes it to true. IsAvailable() reflects an actual open connection
		// (bServerAvailable && !login error && valid workspace), which is what
		// auto-checkout-on-save needs. Gating on IsEnabled() would let the mutation
		// proceed to a save that can't check the file out, failing on the read-only
		// file with a misleading "save failed" rather than this clear message.
		if (!ISourceControlModule::Get().IsEnabled() || !ISourceControlModule::Get().GetProvider().IsAvailable())
		{
			Out.Error = TEXT("Mutation tools require UnrealConsole to be launched with -p4 and a working Perforce connection so auto-checkout can run.");
			return false;
		}
		return true;
	}
}

FUCMutationResult UUnrealConsoleAssetToolset::SaveAsset(const FString& AssetPath)
{
	using namespace UE::UnrealConsole::MCP::Private;
	FUCMutationResult Out;
	Out.AssetPath = AssetPath;
	if (!RequireSourceControl(Out))
	{
		return Out;
	}

	Out.bOk = UEditorAssetLibrary::SaveAsset(AssetPath, /*bOnlyIfIsDirty*/ false);
	if (!Out.bOk)
	{
		Out.Error = TEXT("UEditorAssetLibrary::SaveAsset returned false (see log for details).");
	}
	return Out;
}

FUCMutationResult UUnrealConsoleAssetToolset::SetProperty(const FString& AssetPath, const FString& PropertyName, const FString& ValueJson)
{
	using namespace UE::UnrealConsole::MCP::Private;
	FUCMutationResult Out;
	Out.AssetPath = AssetPath;
	if (!RequireSourceControl(Out))
	{
		return Out;
	}

	UObject* Asset = UEditorAssetLibrary::LoadAsset(AssetPath);
	if (!Asset)
	{
		Out.Error = FString::Printf(TEXT("failed to load asset: %s"), *AssetPath);
		return Out;
	}

	// PropertyName is an externally-supplied MCP argument; escape it before embedding it as the JSON
	// object key so a quote or backslash can't break out of the string or inject extra keys/values.
	// Escape backslash first, then quote, so the quote's added backslash isn't doubled.
	FString EscapedName = PropertyName;
	EscapedName.ReplaceInline(TEXT("\\"), TEXT("\\\\"), ESearchCase::CaseSensitive);
	EscapedName.ReplaceInline(TEXT("\""), TEXT("\\\""), ESearchCase::CaseSensitive);
	const FString PropsJson = FString::Printf(TEXT("{\"%s\":%s}"), *EscapedName, *ValueJson);

	// ValueJson is also externally supplied and is spliced into the value position raw. Parse the
	// constructed object back and require exactly one key: a value smuggling extra "k":v pairs (JSON
	// injection, e.g. `0.5,"Other":1`) would yield more than one top-level key, which we reject. This
	// also validates that ValueJson is well-formed. A legitimate nested object/array stays the single
	// key's value (one top-level key), so this doesn't restrict struct/array property values.
	{
		TSharedPtr<FJsonObject> ParsedObj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(PropsJson);
		if (!FJsonSerializer::Deserialize(Reader, ParsedObj) || !ParsedObj.IsValid())
		{
			Out.Error = FString::Printf(TEXT("valueJson is not valid JSON for property '%s'."), *PropertyName);
			return Out;
		}
		if (ParsedObj->Values.Num() != 1)
		{
			Out.Error = TEXT("valueJson must be a single JSON value (it appears to inject additional keys).");
			return Out;
		}
	}

	if (!UToolsetLibrary::SetObjectProperties(Asset, PropsJson))
	{
		Out.Error = FString::Printf(TEXT("SetObjectProperties failed for '%s' on %s"), *PropertyName, *AssetPath);
		return Out;
	}

	if (!UEditorAssetLibrary::SaveLoadedAsset(Asset, /*bOnlyIfIsDirty*/ false))
	{
		Out.Error = TEXT("save after set-property failed");
		return Out;
	}

	Out.bOk = true;
	return Out;
}

FUCMutationResult UUnrealConsoleAssetToolset::DuplicateAsset(const FString& SourceAssetPath, const FString& DestPackagePath)
{
	using namespace UE::UnrealConsole::MCP::Private;
	FUCMutationResult Out;
	Out.AssetPath = SourceAssetPath;
	Out.DestPath = DestPackagePath;
	if (!RequireSourceControl(Out))
	{
		return Out;
	}

	UObject* New = UEditorAssetLibrary::DuplicateAsset(SourceAssetPath, DestPackagePath);
	if (!New)
	{
		Out.Error = TEXT("UEditorAssetLibrary::DuplicateAsset returned null (see log for details).");
		return Out;
	}
	Out.bOk = true;
	return Out;
}

FUCMutationResult UUnrealConsoleAssetToolset::DeleteAsset(const FString& AssetPath)
{
	using namespace UE::UnrealConsole::MCP::Private;
	FUCMutationResult Out;
	Out.AssetPath = AssetPath;
	if (!RequireSourceControl(Out))
	{
		return Out;
	}

	Out.bOk = UEditorAssetLibrary::DeleteAsset(AssetPath);
	if (!Out.bOk)
	{
		Out.Error = TEXT("UEditorAssetLibrary::DeleteAsset returned false (see log for details).");
	}
	return Out;
}

#if UC_WITH_TOOLSETCORE
bool UUnrealConsoleAssetToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}
#endif
