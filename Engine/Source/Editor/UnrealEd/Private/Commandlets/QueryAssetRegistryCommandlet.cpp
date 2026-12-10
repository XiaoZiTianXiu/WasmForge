// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "QueryAssetRegistryCommandlet.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "HAL/FileManager.h"
#include "Logging/LogMacros.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

DEFINE_LOG_CATEGORY_STATIC(LogQueryAssetRegistryCommandlet, Log, All);

namespace UE::QueryAssetRegistry
{
	// Accept either a long package/object path (/Game/Foo/Bar[.Bar]) or a filesystem path to 
	// a .uasset/.umap, and produce the long package name.
	static bool ResolveAssetToPackageName(const FString& Input, FString& OutLongPackageName)
	{
		const FString AsPackageName = FPackageName::ObjectPathToPackageName(Input);
		if (FPackageName::IsValidLongPackageName(AsPackageName))
		{
			OutLongPackageName = AsPackageName;
			return true;
		}
		// Validate TryConvertFilenameToLongPackageName returned a valid package name - a unix style file path
		// would return true when no mount matches
		if (FPackageName::TryConvertFilenameToLongPackageName(Input, OutLongPackageName)
			&& FPackageName::IsValidLongPackageName(OutLongPackageName))
		{
			return true;
		}
		OutLongPackageName.Empty();
		return false;
	}

	static void WriteDependencyList(TSharedRef<TJsonWriter<>>& Writer, const TCHAR* FieldName,
		IAssetRegistry& AR, FName PackageName, UE::AssetRegistry::EDependencyCategory Category)
	{
		TArray<FName> Out;
		AR.GetDependencies(PackageName, Out, Category);
		Writer->WriteArrayStart(FieldName);
		for (FName N : Out)
		{
			Writer->WriteValue(N.ToString());
		}
		Writer->WriteArrayEnd();
	}

	static void WriteReferencerList(TSharedRef<TJsonWriter<>>& Writer, const TCHAR* FieldName,
		IAssetRegistry& AR, FName PackageName, UE::AssetRegistry::EDependencyCategory Category)
	{
		TArray<FName> Out;
		AR.GetReferencers(PackageName, Out, Category);
		Writer->WriteArrayStart(FieldName);
		for (FName N : Out)
		{
			Writer->WriteValue(N.ToString());
		}
		Writer->WriteArrayEnd();
	}
}

int32 UQueryAssetRegistryCommandlet::Main(const FString& Params)
{
	const TCHAR* Cmd = *Params;

	FString AssetArg;
	if (!FParse::Value(Cmd, TEXT("AssetPath="), AssetArg) && !FParse::Value(Cmd, TEXT("Asset="), AssetArg))
	{
		UE_LOGF(LogQueryAssetRegistryCommandlet, Error,
			"Missing -AssetPath=<filesystem path to .uasset or /Game/... package path>");
		return 1;
	}

	FString PackageName;
	if (!UE::QueryAssetRegistry::ResolveAssetToPackageName(AssetArg, PackageName))
	{
		UE_LOGF(LogQueryAssetRegistryCommandlet, Error, "Could not resolve asset path: %ls", *AssetArg);
		return 1;
	}

	// Scan paths so the AR has data to answer queries with. Default scope is the
	// path containing the target asset; -ScanPath= overrides (use `/Game` for the
	// whole project, or a more focused path for speed).
	FString ScanPath;
	if (!FParse::Value(Cmd, TEXT("ScanPath="), ScanPath))
	{
		// Strip the asset name to scan the asset's containing directory.
		ScanPath = FPaths::GetPath(PackageName);
		if (ScanPath.IsEmpty())
		{
			ScanPath = TEXT("/Game");
		}
	}

	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	UE_LOGF(LogQueryAssetRegistryCommandlet, Display, "Scanning %ls ...", *ScanPath);
	const double ScanStart = FPlatformTime::Seconds();
	AR.ScanPathsSynchronous({ScanPath}, /*bForceRescan*/ false);
	const double ScanMs = (FPlatformTime::Seconds() - ScanStart) * 1000.0;
	UE_LOGF(LogQueryAssetRegistryCommandlet, Display, "Scan took %.1fms", ScanMs);

	const FName PackageFName(*PackageName);

	// AssetData for any top-level asset(s) in the package
	TArray<FAssetData> AssetsInPackage;
	AR.GetAssetsByPackageName(PackageFName, AssetsInPackage, /*bIncludeOnlyOnDiskAssets*/ false);

	// Detect "package not in registry" — happens when the scan didn't cover the
	// containing directory or when the path resolves to a name that doesn't
	// correspond to a real package on disk. We flag it as a separate
	// "packageFound": false field rather than returning empty arrays as if the
	// package existed but happened to have no deps/refs.
	const TOptional<FAssetPackageData> PkgData = AR.GetAssetPackageDataCopy(PackageFName);
	const bool bPackageFound = AssetsInPackage.Num() > 0 || PkgData.IsSet();
	if (!bPackageFound)
	{
		UE_LOGF(LogQueryAssetRegistryCommandlet, Warning,
			"Package %ls not found in AssetRegistry after scanning %ls. "
			"Output will reflect the empty result; try a broader -ScanPath if expected.",
			*PackageName, *ScanPath);
	}

	FString JsonText;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonText);
	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("package"), PackageName);
	Writer->WriteValue(TEXT("packageFound"), bPackageFound);
	Writer->WriteValue(TEXT("scanPath"), ScanPath);
	Writer->WriteValue(TEXT("scanDurationMs"), ScanMs);

	// ----- AssetData (one entry per top-level asset in the package) -----
	Writer->WriteArrayStart(TEXT("assets"));
	for (const FAssetData& AD : AssetsInPackage)
	{
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("objectPath"), AD.GetObjectPathString());
		Writer->WriteValue(TEXT("class"), AD.AssetClassPath.ToString());
		Writer->WriteValue(TEXT("packagePath"), AD.PackagePath.ToString());
		Writer->WriteValue(TEXT("assetName"), AD.AssetName.ToString());

		// Tag/value pairs — the AR's queryable per-asset metadata
		Writer->WriteObjectStart(TEXT("tags"));
		AD.TagsAndValues.ForEach([&Writer](const TPair<FName, FAssetTagValueRef>& Pair)
		{
			Writer->WriteValue(Pair.Key.ToString(), Pair.Value.AsString());
		});
		Writer->WriteObjectEnd();

		Writer->WriteObjectEnd();
	}
	Writer->WriteArrayEnd();

	// ----- PackageData (disk size, hashes, custom versions) -----
	if (PkgData.IsSet())
	{
		Writer->WriteObjectStart(TEXT("packageData"));
		Writer->WriteValue(TEXT("diskSize"), PkgData->DiskSize);
		Writer->WriteValue(TEXT("packageSavedHash"), LexToString(PkgData->GetPackageSavedHash()));
		Writer->WriteValue(TEXT("fileVersionUE"), (int32)PkgData->FileVersionUE.ToValue());
		Writer->WriteArrayStart(TEXT("importedClasses"));
		for (FName ClassName : PkgData->ImportedClasses)
		{
			Writer->WriteValue(ClassName.ToString());
		}
		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
	}

	// ----- Dependencies (split by category) -----
	using namespace UE::AssetRegistry;
	Writer->WriteObjectStart(TEXT("dependencies"));
	UE::QueryAssetRegistry::WriteDependencyList(Writer, TEXT("package"),    AR, PackageFName, EDependencyCategory::Package);
	UE::QueryAssetRegistry::WriteDependencyList(Writer, TEXT("searchableName"), AR, PackageFName, EDependencyCategory::SearchableName);
	UE::QueryAssetRegistry::WriteDependencyList(Writer, TEXT("manage"),     AR, PackageFName, EDependencyCategory::Manage);
	Writer->WriteObjectEnd();

	// ----- Referencers (reverse lookup — what depends on this package) -----
	Writer->WriteObjectStart(TEXT("referencers"));
	UE::QueryAssetRegistry::WriteReferencerList(Writer, TEXT("package"),    AR, PackageFName, EDependencyCategory::Package);
	UE::QueryAssetRegistry::WriteReferencerList(Writer, TEXT("searchableName"), AR, PackageFName, EDependencyCategory::SearchableName);
	UE::QueryAssetRegistry::WriteReferencerList(Writer, TEXT("manage"),     AR, PackageFName, EDependencyCategory::Manage);
	Writer->WriteObjectEnd();

	Writer->WriteObjectEnd();
	Writer->Close();

	// -stdout: emit the JSON through the engine log pipeline instead of writing
	// a .json file, breaking up per line to overcome internal buffer limits for large outputs
	if (FParse::Param(Cmd, TEXT("stdout")))
	{
		TArray<FString> Lines;
		JsonText.ParseIntoArrayLines(Lines, /*CullEmpty*/ false);
		for (const FString& Line : Lines)
		{
			UE_LOGF(LogQueryAssetRegistryCommandlet, Display, "%ls", *Line);
		}
		return 0;
	}

	FString OutPath;
	if (!FParse::Value(Cmd, TEXT("Out="), OutPath))
	{
		FString Sanitized = PackageName;
		Sanitized.ReplaceCharInline(TEXT('/'), TEXT('_'));
		while (Sanitized.StartsWith(TEXT("_"))) { Sanitized.RightChopInline(1); }
		OutPath = FPaths::ProjectSavedDir() / TEXT("QueryAssetRegistry") / (Sanitized + TEXT(".json"));
	}
	// CreateFileWriter doesn't create intermediate directories; the default
	// ProjectSaved/QueryAssetRegistry/ subdir won't exist on a clean Saved
	// tree (first invocation after a wipe/clone), so make it explicitly here.
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutPath), /*Tree*/ true);
	TUniquePtr<FArchive> ArOut(IFileManager::Get().CreateFileWriter(*OutPath));
	if (!ArOut)
	{
		UE_LOGF(LogQueryAssetRegistryCommandlet, Error, "Could not open %ls for writing", *OutPath);
		return 1;
	}
	FTCHARToUTF8 Utf8(*JsonText);
	ArOut->Serialize((void*)Utf8.Get(), Utf8.Length());
	const bool bWriteFailed = ArOut->IsError();
	const bool bCloseFailed = !ArOut->Close();
	if (bWriteFailed || bCloseFailed)
	{
		// Disk full, permission denied, or any other I/O error. Surface it
		// instead of logging "Wrote N bytes" with a truncated file on disk —
		// the daemon would otherwise hand the partial JSON back to a caller
		// that has no way to know it's broken. Delete the partial output too.
		UE_LOGF(LogQueryAssetRegistryCommandlet, Error,
			"Write failed for %ls (serialize_error=%d close_error=%d)",
			*OutPath, bWriteFailed ? 1 : 0, bCloseFailed ? 1 : 0);
		IFileManager::Get().Delete(*OutPath);
		return 1;
	}
	UE_LOGF(LogQueryAssetRegistryCommandlet, Display, "Wrote %ls (%lld bytes)", *OutPath, IFileManager::Get().FileSize(*OutPath));
	return 0;
}
