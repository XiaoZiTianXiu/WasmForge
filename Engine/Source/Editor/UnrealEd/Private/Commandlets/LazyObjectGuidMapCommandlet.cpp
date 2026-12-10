// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Commandlets/LazyObjectGuidMapCommandlet.h"

#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/PackageReader.h"
#include "Async/ParallelFor.h"
#include "Containers/ArrayView.h"
#include "Containers/LockFreeList.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/PlatformFileManager.h"
#include "Logging/StructuredLog.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ReverseIterate.h"
#include "Misc/ScopeExit.h"
#include "Misc/StringBuilder.h"
#include "AssetRegistry/NonBufferingReadOnlyArchive.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/ObjectVersion.h"
#include "UObject/PackageFileSummary.h"

DEFINE_LOG_CATEGORY_STATIC(LogLazyObjectGuidMap, Log, All);

ULazyObjectGuidMapCommandlet::ULazyObjectGuidMapCommandlet(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	LogToConsole = true;
	ShowProgress = true;
}

namespace UE::LazyObjectGuidMap::Private
{

/** Reconstruct the full object path for an export by walking the OuterIndex chain. */
static FSoftObjectPath BuildExportPath(
	FName PackageName,
	int32 ExportIndex,
	const TArray<FObjectExport>& ExportMap,
	const TArray<FObjectImport>& ImportMap)
{
	TArray<FName, TInlineAllocator<8>> NameChain;
	FPackageIndex CurrentIndex = FPackageIndex::FromExport(ExportIndex);

	while (!CurrentIndex.IsNull())
	{
		if (CurrentIndex.IsExport())
		{
			const int32 Idx = CurrentIndex.ToExport();
			if (!ExportMap.IsValidIndex(Idx))
			{
				return FSoftObjectPath();
			}
			NameChain.Add(ExportMap[Idx].ObjectName);
			CurrentIndex = ExportMap[Idx].OuterIndex;
		}
		else if (CurrentIndex.IsImport())
		{
			const int32 Idx = CurrentIndex.ToImport();
			if (!ImportMap.IsValidIndex(Idx))
			{
				return FSoftObjectPath();
			}
			NameChain.Add(ImportMap[Idx].ObjectName);
			CurrentIndex = ImportMap[Idx].OuterIndex;
		}
	}

	if (NameChain.Num() == 0)
	{
		return FSoftObjectPath();
	}

	FName TopLevelName = NameChain.Last();
	TUtf8StringBuilder<256> SubPathBuilder;

	// TopLevelName could be a package name if the name chain contained imports
	TopLevelName.AppendString(SubPathBuilder);
	if (SubPathBuilder.ToView().StartsWith("/"))
	{
		PackageName = TopLevelName;
		NameChain.Pop();
		TopLevelName = NameChain.Last();
	}

	SubPathBuilder.Reset();
	const TArrayView<const FName> SubObjectNames = MakeArrayView(NameChain).LeftChop(1);
	for (const FName& SubObjectName : ReverseIterate(SubObjectNames))
	{
		if (SubPathBuilder.Len() > 0)
		{
			SubPathBuilder.AppendChar(UTF8TEXT('.'));
		}
		SubObjectName.AppendString(SubPathBuilder);
	}

	FTopLevelAssetPath TopLevelPath(PackageName, TopLevelName);
	return FSoftObjectPath(MoveTemp(TopLevelPath), FUtf8String(SubPathBuilder));
}

struct FSkippedPackage
{
	FString Path;
	FString Reason;
};

struct FScanStats
{
	int32 TotalPackages = 0;
	int32 PackagesScanned = 0;
	int32 PackagesTooOld = 0;
	int32 PackagesUnversioned = 0;
	int32 PackagesOpenFailed = 0;
	int32 ExportsWithGuid = 0;
	int32 DuplicateGuids = 0;
};

/** Per-package scan result — produced in parallel, merged on main thread. */
struct FPackageScanResult
{
	TArray<TPair<FGuid, FSoftObjectPath>> FoundGuids;
	FSkippedPackage SkippedInfo;
	bool bScanned = false;
	bool bTooOld = false;
	bool bUnversioned = false;
	bool bOpenFailed = false;
};

/** Scan a single package for object GUIDs. Thread-safe — no shared mutable state. */
static FPackageScanResult ScanPackageForGuids(
	FName PackageName,
	const FString& FilePath,
	FNonBufferingReadOnlyArchive* Loader)
{
	FPackageScanResult Result;

	// Release the unbuffered file handle as soon as we return, regardless of path. The pooled
	// loader is reused for the next package (OpenFile closes any prior handle), but closing
	// promptly here keeps the open-handle count bounded under ParallelFor.
	ON_SCOPE_EXIT
	{
		if (Loader) { Loader->Close(); }
	};

	FPackageReader Reader;
	FPackageReader::EOpenPackageResult OpenResult;

	if (Loader)
	{
		if (!Loader->OpenFile(*FilePath))
		{
			Result.bOpenFailed = true;
			Result.SkippedInfo = { FilePath, TEXT("OpenFailed: UnbufferedIO") };
			return Result;
		}
		// Pass an empty long package name: we never query the reader's LongPackageName (it
		// falls back to the summary's package name internally), and we build object paths
		// ourselves from the PackageName FName. Avoids an FString alloc per package.
		Reader.OpenPackageFile(Loader, FStringView(), &OpenResult);
	}
	else
	{
		// Fallback to standard file open (non-physical platform)
		Reader.OpenPackageFile(FilePath, &OpenResult);
	}

	if (OpenResult != FPackageReader::EOpenPackageResult::Success)
	{
		Result.bOpenFailed = true;
		Result.SkippedInfo = { FilePath, FString::Printf(TEXT("OpenFailed: %s"), LexToString(OpenResult)) };
		return Result;
	}

	const FPackageFileSummary& Summary = Reader.GetPackageFileSummary();

	if (Summary.GetPackageFlags() & PKG_UnversionedProperties)
	{
		Result.bUnversioned = true;
		return Result;
	}

	if (Summary.GetFileVersionUE() < EUnrealEngineObjectUE5Version::SCRIPT_SERIALIZATION_OFFSET)
	{
		Result.bTooOld = true;
		Result.SkippedInfo = { FilePath, TEXT("PackageVersionTooOld") };
		return Result;
	}

	TArray<FObjectExport> ExportMap;
	TArray<FObjectImport> ImportMap;
	if (!Reader.GetExports(ExportMap) || !Reader.GetImports(ImportMap))
	{
		Result.SkippedInfo = { FilePath, TEXT("FailedToReadLinkerTables") };
		return Result;
	}

	Result.bScanned = true;

	for (int32 ExportIdx = 0; ExportIdx < ExportMap.Num(); ++ExportIdx)
	{
		const FObjectExport& Export = ExportMap[ExportIdx];

		if (Export.ScriptSerializationEndOffset <= 0 || Export.ScriptSerializationEndOffset <= Export.ScriptSerializationStartOffset)
		{
			continue;
		}

		// CDOs use UClass::SerializeDefaultObject which does NOT call PossiblySerializeObjectGuid
		if (Export.ObjectFlags & RF_ClassDefaultObject)
		{
			continue;
		}

		// On-disk sizes of the GUID block written by FLazyObjectPtr::PossiblySerializeObjectGuid:
		// a bool serializes as a legacy 32-bit UBOOL (4 bytes), and FGuid is 4x uint32 (16 bytes).
		constexpr int64 SerializedBoolSize = sizeof(uint32);
		constexpr int64 SerializedGuidSize = sizeof(uint32) * 4;

		const int64 GuidFileOffset = Export.SerialOffset + Export.ScriptSerializationEndOffset;
		const int64 ExportDataEnd = Export.SerialOffset + Export.SerialSize;

		// The presence bool must lie wholly within this export's serialized data. If the offset is
		// corrupt or the layout assumption fails, bail rather than read an adjacent export's bytes.
		if (GuidFileOffset < Export.SerialOffset || GuidFileOffset + SerializedBoolSize > ExportDataEnd)
		{
			continue;
		}

		Reader.Seek(GuidFileOffset);

		bool bHasGuid = false;
		Reader << bHasGuid;

		if (Reader.IsError() || !bHasGuid)
		{
			continue;
		}

		// If a GUID follows, it too must fit within the export's data.
		if (GuidFileOffset + SerializedBoolSize + SerializedGuidSize > ExportDataEnd)
		{
			continue;
		}

		FGuid Guid;
		Reader << Guid;

		if (Reader.IsError() || !Guid.IsValid())
		{
			continue;
		}

		FSoftObjectPath ObjectPath = BuildExportPath(PackageName, ExportIdx, ExportMap, ImportMap);
		if (!ObjectPath.IsNull())
		{
			Result.FoundGuids.Emplace(Guid, MoveTemp(ObjectPath));
		}
	}

	return Result;
}

} // namespace UE::LazyObjectGuidMap::Private

int32 ULazyObjectGuidMapCommandlet::Main(const FString& Params)
{
	using namespace UE::LazyObjectGuidMap::Private;

	// Parse arguments
	TArray<FString> Tokens;
	TArray<FString> Switches;
	TMap<FString, FString> ParamVals;
	UCommandlet::ParseCommandLine(*Params, Tokens, Switches, ParamVals);

	FString OutputFile;
	if (const FString* OutputFileParam = ParamVals.Find(TEXT("OutputFile")))
	{
		OutputFile = *OutputFileParam;
	}
	else
	{
		OutputFile = FPaths::ProjectSavedDir() / TEXT("LazyObjectGuidMap.json");
	}

	TArray<FString> ContentPathFilter;
	if (const FString* ContentPathsParam = ParamVals.Find(TEXT("ContentPaths")))
	{
		ContentPathsParam->ParseIntoArray(ContentPathFilter, TEXT(","), true);
		for (FString& Path : ContentPathFilter)
		{
			Path.TrimStartAndEndInline();
		}
	}

	// Discover packages via Asset Registry
	UE_LOGFMT(LogLazyObjectGuidMap, Display, "Scanning asset registry for packages...");

	IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
	AssetRegistry.SearchAllAssets(true);

	FARFilter Filter;
	Filter.bRecursivePaths = true;
	if (ContentPathFilter.Num() > 0)
	{
		for (const FString& Path : ContentPathFilter)
		{
			Filter.PackagePaths.Add(FName(*Path));
		}
	}
	else
	{
		TArray<FString> RootContentPaths;
		FPackageName::QueryRootContentPaths(RootContentPaths);
		for (const FString& RootPath : RootContentPaths)
		{
			Filter.PackagePaths.Add(FName(*RootPath));
		}
	}

	TArray<FAssetData> AssetDataList;
	AssetRegistry.GetAssets(Filter, AssetDataList);

	TSet<FName> UniquePackageNames;
	TSet<FString> ContentRootsScanned;
	for (const FAssetData& Asset : AssetDataList)
	{
		UniquePackageNames.Add(Asset.PackageName);
	}

	TArray<TPair<FName, FString>> PackagesToScan;
	PackagesToScan.Reserve(UniquePackageNames.Num());
	for (const FName PackageName : UniquePackageNames)
	{
		FString PackageNameStr = PackageName.ToString();
		checkf(PackageNameStr.Len() > 1 && PackageNameStr[0] == TEXT('/'),
			TEXT("Unexpected package name from asset registry: '%s'"), *PackageNameStr);

		const int32 SecondSlash = PackageNameStr.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 1);
		ContentRootsScanned.Add((SecondSlash != INDEX_NONE) ? PackageNameStr.Left(SecondSlash) : PackageNameStr);

		FString FilePath;
		if (FPackageName::TryConvertLongPackageNameToFilename(PackageNameStr, FilePath, FPackageName::GetAssetPackageExtension()))
		{
			if (IFileManager::Get().FileExists(*FilePath))
			{
				PackagesToScan.Emplace(PackageName, MoveTemp(FilePath));
				continue;
			}
		}

		if (FPackageName::TryConvertLongPackageNameToFilename(PackageNameStr, FilePath, FPackageName::GetMapPackageExtension()))
		{
			if (IFileManager::Get().FileExists(*FilePath))
			{
				PackagesToScan.Emplace(PackageName, MoveTemp(FilePath));
			}
		}
	}

	UE_LOGFMT(LogLazyObjectGuidMap, Display, "Found {NumPackages} packages to scan.", PackagesToScan.Num());

	// Parallel scan
	const bool bIsPhysicalPlatformFile = &IPlatformFile::GetPlatformPhysical() == &FPlatformFileManager::Get().GetPlatformFile();

	TArray<FPackageScanResult> Results;
	Results.SetNum(PackagesToScan.Num());

	TLockFreePointerListFIFO<FNonBufferingReadOnlyArchive, 0> LoaderFreeList;
	FThreadSafeCounter ProgressCounter;

	const double ScanStartTime = FPlatformTime::Seconds();
	UE_LOGFMT(LogLazyObjectGuidMap, Display, "Scanning {NumPackages} packages in parallel...", PackagesToScan.Num());

	ParallelFor(PackagesToScan.Num(), [&](int32 Index)
	{
		FNonBufferingReadOnlyArchive* Loader = nullptr;
		if (bIsPhysicalPlatformFile)
		{
			Loader = LoaderFreeList.Pop();
			if (!Loader)
			{
				const int64 BufferSize = 1024 * 1024; // 1MB
				Loader = new FNonBufferingReadOnlyArchive(BufferSize);
			}
		}

		Results[Index] = ScanPackageForGuids(
			PackagesToScan[Index].Key,
			PackagesToScan[Index].Value,
			Loader);

		if (Loader)
		{
			LoaderFreeList.Push(Loader);
		}

		const int32 Completed = ProgressCounter.Increment();
		if (Completed % 5000 == 0)
		{
			UE_LOGFMT(LogLazyObjectGuidMap, Display, "  ...{Completed} / {Total} packages scanned", Completed, PackagesToScan.Num());
		}
	});

	// Clean up pooled loaders
	while (FNonBufferingReadOnlyArchive* Loader = LoaderFreeList.Pop())
	{
		delete Loader;
	}

	const double ScanDuration = FPlatformTime::Seconds() - ScanStartTime;
	// UE_LOGFMT serializes values via compact binary and does not honor printf precision specifiers,
	// so pre-format the duration to one decimal where we want that presentation.
	const FString ScanDurationText = FString::Printf(TEXT("%.1f"), ScanDuration);
	UE_LOGFMT(LogLazyObjectGuidMap, Display, "Scan complete in {Duration}s.", ScanDurationText);

	// Merge results on main thread
	TMap<FGuid, FSoftObjectPath> GuidToPathMap;
	TMap<FGuid, TArray<FSoftObjectPath>> DuplicateGuids;
	TArray<FSkippedPackage> SkippedPackages;
	FScanStats Stats;
	Stats.TotalPackages = PackagesToScan.Num();

	for (int32 i = 0; i < Results.Num(); ++i)
	{
		FPackageScanResult& Result = Results[i];

		if (Result.bOpenFailed)
		{
			++Stats.PackagesOpenFailed;
			if (!Result.SkippedInfo.Path.IsEmpty())
			{
				SkippedPackages.Add(MoveTemp(Result.SkippedInfo));
			}
			continue;
		}
		if (Result.bTooOld)
		{
			++Stats.PackagesTooOld;
			if (!Result.SkippedInfo.Path.IsEmpty())
			{
				SkippedPackages.Add(MoveTemp(Result.SkippedInfo));
			}
			continue;
		}
		if (Result.bUnversioned)
		{
			++Stats.PackagesUnversioned;
			continue;
		}
		if (!Result.bScanned)
		{
			if (!Result.SkippedInfo.Path.IsEmpty())
			{
				SkippedPackages.Add(MoveTemp(Result.SkippedInfo));
			}
			continue;
		}

		++Stats.PackagesScanned;

		for (TPair<FGuid, FSoftObjectPath>& Entry : Result.FoundGuids)
		{
			if (const FSoftObjectPath* Existing = GuidToPathMap.Find(Entry.Key))
			{
				++Stats.DuplicateGuids;
				TArray<FSoftObjectPath>& Duplicates = DuplicateGuids.FindOrAdd(Entry.Key);
				if (Duplicates.Num() == 0)
				{
					Duplicates.Add(*Existing);
				}
				Duplicates.Add(MoveTemp(Entry.Value));
			}
			else
			{
				GuidToPathMap.Add(Entry.Key, MoveTemp(Entry.Value));
				++Stats.ExportsWithGuid;
			}
		}
	}

	// Write output JSON
	UE_LOGFMT(LogLazyObjectGuidMap, Display, "Writing {NumMappings} GUID mappings to {OutputFile}", GuidToPathMap.Num(), OutputFile);

	TSharedRef<FJsonObject> RootObject = MakeShared<FJsonObject>();
	RootObject->SetNumberField(TEXT("Version"), 1);
	RootObject->SetStringField(TEXT("GeneratedAt"), FDateTime::UtcNow().ToIso8601());

	// Content roots scanned
	TArray<FString> SortedRoots = ContentRootsScanned.Array();
	SortedRoots.Sort();
	TArray<TSharedPtr<FJsonValue>> ContentRootsArray;
	for (const FString& Root : SortedRoots)
	{
		ContentRootsArray.Add(MakeShared<FJsonValueString>(Root));
	}
	RootObject->SetArrayField(TEXT("ContentRootsScanned"), MoveTemp(ContentRootsArray));

	// Mappings
	TSharedRef<FJsonObject> MappingsObject = MakeShared<FJsonObject>();
	for (const TPair<FGuid, FSoftObjectPath>& Pair : GuidToPathMap)
	{
		MappingsObject->SetStringField(Pair.Key.ToString(EGuidFormats::DigitsWithHyphens), Pair.Value.ToString());
	}
	RootObject->SetObjectField(TEXT("Mappings"), MappingsObject);

	// Unprocessable packages
	TArray<TSharedPtr<FJsonValue>> UnprocessableArray;
	for (const FSkippedPackage& Skipped : SkippedPackages)
	{
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("Path"), Skipped.Path);
		Entry->SetStringField(TEXT("Reason"), Skipped.Reason);
		UnprocessableArray.Add(MakeShared<FJsonValueObject>(Entry));
	}
	RootObject->SetArrayField(TEXT("UnprocessablePackages"), MoveTemp(UnprocessableArray));

	// Duplicate GUIDs
	TSharedRef<FJsonObject> DuplicatesObject = MakeShared<FJsonObject>();
	for (const TPair<FGuid, TArray<FSoftObjectPath>>& Pair : DuplicateGuids)
	{
		TArray<TSharedPtr<FJsonValue>> PathArray;
		for (const FSoftObjectPath& Path : Pair.Value)
		{
			PathArray.Add(MakeShared<FJsonValueString>(Path.ToString()));
		}
		DuplicatesObject->SetArrayField(Pair.Key.ToString(EGuidFormats::DigitsWithHyphens), MoveTemp(PathArray));
	}
	RootObject->SetObjectField(TEXT("DuplicateGuids"), DuplicatesObject);

	// Stats
	TSharedRef<FJsonObject> StatsObject = MakeShared<FJsonObject>();
	StatsObject->SetNumberField(TEXT("TotalPackages"), Stats.TotalPackages);
	StatsObject->SetNumberField(TEXT("PackagesScanned"), Stats.PackagesScanned);
	StatsObject->SetNumberField(TEXT("PackagesTooOld"), Stats.PackagesTooOld);
	StatsObject->SetNumberField(TEXT("PackagesUnversioned"), Stats.PackagesUnversioned);
	StatsObject->SetNumberField(TEXT("PackagesOpenFailed"), Stats.PackagesOpenFailed);
	StatsObject->SetNumberField(TEXT("ExportsWithGuid"), Stats.ExportsWithGuid);
	StatsObject->SetNumberField(TEXT("DuplicateGuids"), Stats.DuplicateGuids);
	StatsObject->SetNumberField(TEXT("ScanDurationSeconds"), ScanDuration);
	RootObject->SetObjectField(TEXT("Stats"), StatsObject);

	FString OutputString;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutputString);
	FJsonSerializer::Serialize(RootObject, Writer);

	if (!FFileHelper::SaveStringToFile(OutputString, *OutputFile))
	{
		UE_LOGFMT(LogLazyObjectGuidMap, Error, "Failed to write output file: {OutputFile}", OutputFile);
		return 1;
	}

	// Also emit the slim runtime INI alongside the JSON. The JSON keeps the full audit
	// (duplicates, unprocessable packages, stats); the INI is the payload consumed by
	// FLazyObjectPathResolver at runtime.
	FString IniOutputFile = FPaths::ChangeExtension(OutputFile, TEXT(".ini"));
	if (const FString* IniOutputParam = ParamVals.Find(TEXT("OutputIni")))
	{
		IniOutputFile = *IniOutputParam;
	}

	TArray<TPair<FGuid, FSoftObjectPath>> SortedMappings;
	SortedMappings.Reserve(GuidToPathMap.Num());
	for (const TPair<FGuid, FSoftObjectPath>& Pair : GuidToPathMap)
	{
		if (DuplicateGuids.Find(Pair.Key) == nullptr)
		{
			SortedMappings.Add(Pair);
		}
	}
	SortedMappings.Sort([](const TPair<FGuid, FSoftObjectPath>& A, const TPair<FGuid, FSoftObjectPath>& B)
	{
		return A.Key < B.Key;
	});

	// Approximate ~120 bytes per mapping
	TStringBuilder<4096> IniBuilder;
	IniBuilder.Reserve(SortedMappings.Num() * 120);
	IniBuilder.Append(TEXT("; Generated by LazyObjectGuidMapCommandlet at "));
	IniBuilder.Append(FDateTime::UtcNow().ToIso8601());
	IniBuilder.Append(TEXT("\r\n; Do not edit by hand.\r\n\r\n[LazyObjectGuidMap]\r\n"));

	for (const TPair<FGuid, FSoftObjectPath>& Pair : SortedMappings)
	{
		IniBuilder.Append(Pair.Key.ToString(EGuidFormats::DigitsWithHyphens));
		IniBuilder.Append(TEXT("="));
		IniBuilder.Append(Pair.Value.ToString());
		IniBuilder.Append(TEXT("\r\n"));
	}

	if (!FFileHelper::SaveStringToFile(IniBuilder.ToView(), *IniOutputFile,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOGFMT(LogLazyObjectGuidMap, Error, "Failed to write INI output file: {IniOutputFile}", IniOutputFile);
		return 1;
	}

	UE_LOGFMT(LogLazyObjectGuidMap, Display, "Wrote {NumMappings} runtime mappings excluding duplicates to {IniOutputFile}",
		SortedMappings.Num(), IniOutputFile);

	// Summary. Lines that represent skipped or ambiguous data are escalated to Warning when their
	// count is non-zero, so an operator scanning the log can spot incomplete coverage at a glance.
	UE_LOGFMT(LogLazyObjectGuidMap, Display, "=== LazyObjectGuidMap Summary ===");
	UE_LOGFMT(LogLazyObjectGuidMap, Display, "  Total packages:       {Count}", Stats.TotalPackages);
	UE_LOGFMT(LogLazyObjectGuidMap, Display, "  Packages scanned:     {Count}", Stats.PackagesScanned);
	UE_LOGFMT(LogLazyObjectGuidMap, Display, "  Exports with GUID:    {Count}", Stats.ExportsWithGuid);
	UE_CLOGFMT(Stats.PackagesTooOld == 0, LogLazyObjectGuidMap, Display, "  Packages too old:     {Count}", Stats.PackagesTooOld);
	UE_CLOGFMT(Stats.PackagesTooOld != 0, LogLazyObjectGuidMap, Warning, "  Packages too old:     {Count}", Stats.PackagesTooOld);
	UE_CLOGFMT(Stats.PackagesUnversioned == 0, LogLazyObjectGuidMap, Display, "  Packages unversioned: {Count}", Stats.PackagesUnversioned);
	UE_CLOGFMT(Stats.PackagesUnversioned != 0, LogLazyObjectGuidMap, Warning, "  Packages unversioned: {Count}", Stats.PackagesUnversioned);
	UE_CLOGFMT(Stats.PackagesOpenFailed == 0, LogLazyObjectGuidMap, Display, "  Packages open failed: {Count}", Stats.PackagesOpenFailed);
	UE_CLOGFMT(Stats.PackagesOpenFailed != 0, LogLazyObjectGuidMap, Warning, "  Packages open failed: {Count}", Stats.PackagesOpenFailed);
	UE_CLOGFMT(Stats.DuplicateGuids == 0, LogLazyObjectGuidMap, Display, "  Duplicate GUIDs:      {Count}", Stats.DuplicateGuids);
	UE_CLOGFMT(Stats.DuplicateGuids != 0, LogLazyObjectGuidMap, Warning, "  Duplicate GUIDs:      {Count}", Stats.DuplicateGuids);
	UE_LOGFMT(LogLazyObjectGuidMap, Display, "  Scan time:            {Duration}s", ScanDurationText);
	UE_LOGFMT(LogLazyObjectGuidMap, Display, "  Output: {OutputFile}", OutputFile);

	return 0;
}
