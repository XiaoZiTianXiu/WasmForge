// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DumpAssetCommandlet.h"

#include "Containers/Set.h"
#include "HAL/FileManager.h"
#include "IO/IoHash.h"
#include "JsonObjectGraph/Stringify.h"
#include "Logging/LogMacros.h"
#include "Misc/CommandLine.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Runtime/AssetRegistry/Internal/AssetRegistry/PackageReader.h"
#include "Serialization/CustomVersion.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/ObjectResource.h"
#include "UObject/Package.h"
#include "UObject/PackageFileSummary.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"

DEFINE_LOG_CATEGORY_STATIC(LogDumpAssetCommandlet, Log, All);

namespace UE::DumpAsset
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

	// Crack the asset's own import table and pre-load every /Script/<Module> it directly references. Needed 
	// when the host (e.g. UnrealConsole) only loads a small subset of modules for startup speed. We only inspect the
	// root package, not transitive refs — if we hit a case where a transitive package needs a module of its own, 
	// expand this to BFS later (either with AR if we know it's valid, or uasset-cracking open search)
	static void PreloadDirectScriptModules(const FString& LongPackageName)
	{
#if IS_MONOLITHIC
		// In a monolithic build every /Script/ module is statically linked and its UClasses are
		// already registered by the time any commandlet runs, so there is nothing to pre-load for
		// class resolution. Calling LoadModule here would only run the module's StartupModule — and a
		// project's primary game module performs game-runtime init that is
		// not valid in a headless host and access-violates. Imported classes still resolve at
		// LoadPackage without it. Pre-loading only matters for modular hosts, where loading a module's
		// DLL is what registers its classes.
		(void)LongPackageName;
#else
		FString PackageFilename;
		if (!FPackageName::DoesPackageExist(LongPackageName, &PackageFilename))
		{
			return;
		}
		FPackageReader Reader;
		if (!Reader.OpenPackageFile(PackageFilename))
		{
			return;
		}
		TArray<FObjectImport> Imports;
		if (!Reader.GetImports(Imports))
		{
			return;
		}

		TSet<FName> Modules;
		static const FString ScriptPrefix(TEXT("/Script/"));
		auto Collect = [&Modules](FName N)
		{
			if (N.IsNone()) return;
			const FString S = N.ToString();
			if (S.StartsWith(ScriptPrefix))
			{
				Modules.Add(FName(*S.RightChop(ScriptPrefix.Len())));
			}
		};
		for (const FObjectImport& Import : Imports)
		{
			Collect(Import.ObjectName);
			Collect(Import.ClassPackage);
		}

		// UE 5.9: a module that failed to load once is not tried again in this process: in a long-lived host (the
		// Unreal Console daemon runs this commandlet many times) a second attempt re-registers its classes, which is fatal
		static TSet<FName> FailedModules;
		int32 Loaded = 0;
		for (FName ModuleName : Modules)
		{
			if (FModuleManager::Get().IsModuleLoaded(ModuleName) || FailedModules.Contains(ModuleName))
			{
				continue;
			}
			if (FModuleManager::Get().LoadModule(ModuleName))
			{
				++Loaded;
			}
			else
			{
				FailedModules.Add(ModuleName);
			}
		}
		if (Loaded > 0)
		{
			UE_LOGF(LogDumpAssetCommandlet, Display,
				"Pre-loaded %d /Script/ module(s) referenced by %ls", Loaded, *LongPackageName);
		}
#endif // IS_MONOLITHIC
	}

	// Read package-header fields (file version, custom versions, GUIDs, hash, size,
	// counts) via FPackageReader and emit them as a compact JSON object. Caller
	// injects this as a sibling of __PackageSummary in the Stringify output.
	// Returns empty string on any read failure. Emits UTF-8 to match the rest
	// of the dump pipeline and avoid TCHAR↔UTF-8 round-trips on the big buffer.
	static FUtf8String BuildPackageFileJson(const FString& LongPackageName)
	{
		FString PackageFilename;
		if (!FPackageName::DoesPackageExist(LongPackageName, &PackageFilename))
		{
			return FUtf8String();
		}
		FPackageReader Reader;
		if (!Reader.OpenPackageFile(PackageFilename))
		{
			return FUtf8String();
		}
		const FPackageFileSummary& Summary = Reader.GetPackageFileSummary();
		const int64 DiskSize = IFileManager::Get().FileSize(*PackageFilename);

		FUtf8String Out;
		// InitialIndent=1 so this object's children sit at two tabs (matching the
		// nesting depth at which we splice the block — one level inside the
		// document's outer braces).
		TSharedRef<TJsonWriter<UTF8CHAR>> Writer = TJsonWriterFactory<UTF8CHAR>::Create(&Out, /*InitialIndent*/ 1);
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("Filename"), PackageFilename);
		Writer->WriteValue(TEXT("FileVersionUE"), (int64)Summary.GetFileVersionUE().ToValue());
		Writer->WriteValue(TEXT("FileVersionLicenseeUE"), Summary.GetFileVersionLicenseeUE());
		Writer->WriteValue(TEXT("PackageFlags"), (double)Summary.GetPackageFlags());
		Writer->WriteValue(TEXT("NameCount"), Summary.NameCount);
		Writer->WriteValue(TEXT("ImportCount"), Summary.ImportCount);
		Writer->WriteValue(TEXT("ExportCount"), Summary.ExportCount);
		Writer->WriteValue(TEXT("TotalHeaderSize"), Summary.TotalHeaderSize);
		Writer->WriteValue(TEXT("DiskSize"), DiskSize);
		Writer->WriteValue(TEXT("PersistentGuid"), Summary.PersistentGuid.ToString(EGuidFormats::Digits));
		Writer->WriteValue(TEXT("SavedHash"), LexToString(Summary.GetSavedHash()));
		// The engine-version stamps live only in the header (not the Asset Registry), so this
		// block is the one place to read "which engine release last saved this package".
		// SavedByEngineVersion is the release that wrote the file; CompatibleWithEngineVersion
		// can differ on a hotfix save (its patch tracks the original release).
		auto WriteEngineVersion = [&Writer](const TCHAR* FieldName, const FEngineVersion& Version)
		{
			Writer->WriteObjectStart(FieldName);
			Writer->WriteValue(TEXT("Major"), (int32)Version.GetMajor());
			Writer->WriteValue(TEXT("Minor"), (int32)Version.GetMinor());
			Writer->WriteValue(TEXT("Patch"), (int32)Version.GetPatch());
			Writer->WriteValue(TEXT("Changelist"), (int64)Version.GetChangelist());
			Writer->WriteValue(TEXT("Branch"), Version.GetBranchDescriptor());
			Writer->WriteValue(TEXT("String"), Version.ToString());
			Writer->WriteObjectEnd();
		};
		WriteEngineVersion(TEXT("SavedByEngineVersion"), Summary.SavedByEngineVersion);
		WriteEngineVersion(TEXT("CompatibleWithEngineVersion"), Summary.CompatibleWithEngineVersion);
		Writer->WriteArrayStart(TEXT("CustomVersions"));
		for (const FCustomVersion& V : Summary.GetCustomVersionContainer().GetAllVersions())
		{
			Writer->WriteObjectStart();
			Writer->WriteValue(TEXT("Key"), V.Key.ToString(EGuidFormats::Digits));
			Writer->WriteValue(TEXT("Version"), V.Version);
			Writer->WriteValue(TEXT("FriendlyName"), V.GetFriendlyName().ToString());
			Writer->WriteObjectEnd();
		}
		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
		Writer->Close();
		return Out;
	}

	// Add a "__PackageFile": {...} field to the Stringify-produced JSON document.
	// Parses the json, adds the field, then converts back to string. The map
	// order can change; if the order of the asset dump were to matter, this
	// would have to inject with raw string manipulation.
	//
	// I/O is UTF-8 throughout to avoid TCHAR↔UTF-8 round-trips on the (often
	// multi-MB) Stringify buffer. The internal FJsonObject still holds
	// TCHAR-keyed values, so parsing/serializing still does an encoding
	// conversion under the hood — but it's pipelined with the parse/format
	// passes instead of being a separate full-buffer copy.
	static FUtf8String InjectPackageFileBlock(const FUtf8String& JsonIn, const FUtf8String& PackageFileJson)
	{
		if (PackageFileJson.IsEmpty()) { return JsonIn; }

		TSharedPtr<FJsonObject> Root;
		{
			const TSharedRef<TJsonReader<UTF8CHAR>> Reader = TJsonReaderFactory<UTF8CHAR>::Create(JsonIn);
			if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
			{
				UE_LOGF(LogDumpAssetCommandlet, Warning,
					"Could not parse Stringify output to inject __PackageFile; returning unmodified.");
				return JsonIn;
			}
		}

		TSharedPtr<FJsonObject> PackageFileObj;
		{
			const TSharedRef<TJsonReader<UTF8CHAR>> Reader = TJsonReaderFactory<UTF8CHAR>::Create(PackageFileJson);
			if (!FJsonSerializer::Deserialize(Reader, PackageFileObj) || !PackageFileObj.IsValid())
			{
				UE_LOGF(LogDumpAssetCommandlet, Warning,
					"Could not parse __PackageFile block; returning unmodified Stringify output.");
				return JsonIn;
			}
		}

		Root->SetObjectField(TEXT("__PackageFile"), PackageFileObj);

		FUtf8String Out;
		const TSharedRef<TJsonWriter<UTF8CHAR>> Writer = TJsonWriterFactory<UTF8CHAR>::Create(&Out);
		FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);
		return Out;
	}

	static FString MakeDefaultOutputPath(const FString& LongPackageName)
	{
		// /Game/Foo/Bar -> Game_Foo_Bar.json under <ProjectSaved>/DumpAsset/.
		// Input is always a long PACKAGE name (no .Object suffix) because
		// callers funnel through ResolveAssetToPackageName, which strips it
		// via FPackageName::ObjectPathToPackageName. So we only need to
		// replace path separators; there's never a '.' to worry about here.
		FString Sanitized = LongPackageName;
		Sanitized.ReplaceCharInline(TEXT('/'), TEXT('_'));
		while (Sanitized.StartsWith(TEXT("_")))
		{
			Sanitized.RightChopInline(1);
		}
		return FPaths::ProjectSavedDir() / TEXT("DumpAsset") / (Sanitized + TEXT(".json"));
	}

	// Reads only the package header (FPackageReader parses the summary; no asset load)
	// to recover the engine-version stamps. Returns false when the file can't be opened
	// as a package (not a real .uasset/.umap, or an I/O error).
	static bool ReadHeaderEngineVersions(const FString& PackageFilename,
		FEngineVersion& OutSavedBy, FEngineVersion& OutCompatible)
	{
		FPackageReader Reader;
		if (!Reader.OpenPackageFile(PackageFilename))
		{
			return false;
		}
		const FPackageFileSummary& Summary = Reader.GetPackageFileSummary();
		OutSavedBy = Summary.SavedByEngineVersion;
		OutCompatible = Summary.CompatibleWithEngineVersion;
		return true;
	}

	// Packs Major.Minor.Patch into one comparable key. The components are uint16 in
	// FEngineVersion, so they fit losslessly and ordering is preserved.
	static uint64 MakeVersionKey(uint16 Major, uint16 Minor, uint16 Patch)
	{
		return ((uint64)Major << 32) | ((uint64)Minor << 16) | (uint64)Patch;
	}

	// Parses "Major[.Minor[.Patch]]" (e.g. "5.8" or "5.8.2"); missing components default
	// to 0. Returns false when the major component isn't numeric.
	static bool ParseVersionThreshold(const FString& In, uint16& OutMajor, uint16& OutMinor, uint16& OutPatch)
	{
		TArray<FString> Parts;
		In.TrimStartAndEnd().ParseIntoArray(Parts, TEXT("."));
		if (Parts.Num() == 0 || !Parts[0].IsNumeric())
		{
			return false;
		}
		OutMajor = (uint16)FCString::Atoi(*Parts[0]);
		OutMinor = Parts.IsValidIndex(1) ? (uint16)FCString::Atoi(*Parts[1]) : 0;
		OutPatch = Parts.IsValidIndex(2) ? (uint16)FCString::Atoi(*Parts[2]) : 0;
		return true;
	}

	// Resolves one scan root (a mounted long package path like "/Engine", or an existing
	// filesystem directory like the engine root) to an absolute directory to walk.
	// Returns false when a "/..."-style path isn't a mounted root.
	static bool ResolveScanRoot(const FString& InRoot, FString& OutDir)
	{
		const FString Root = InRoot.TrimStartAndEnd();
		// A "/..." path that isn't an existing directory is treated as a long package
		// mount path; anything else is taken as a filesystem directory. The directory
		// form lets callers pass the engine root to also catch engine-plugin content
		// that lives outside the /Engine mount.
		if (Root.StartsWith(TEXT("/")) && !FPaths::DirectoryExists(Root))
		{
			const FString WithSlash = Root.EndsWith(TEXT("/")) ? Root : Root + TEXT("/");
			return FPackageName::TryConvertLongPackageNameToFilename(WithSlash, OutDir);
		}
		OutDir = FPaths::ConvertRelativePathToFull(Root);
		return true;
	}

	// One matched package in the scan report.
	struct FScanMatch
	{
		FString Package;
		FString SavedBy;
		int32 Major = 0;
		int32 Minor = 0;
		int32 Patch = 0;
		uint32 Changelist = 0;
		FString Branch;
	};

	// Header-only bulk scan (no asset loads): enumerate every package under one or more
	// content roots and report which engine version each was saved by. Driven by
	// -ScanPath=<root>[,<root>...] with optional -MaxEngineVersion / -MaxChangelist filters
	// (both exclusive upper bounds, i.e. "saved strictly before"). Writes a JSON report
	// (histogram over all readable packages + the list of matches) to -Out.
	static int32 RunScan(const TCHAR* Cmd, const FString& ScanPathArg)
	{
		TArray<FString> Roots;
		ScanPathArg.ParseIntoArray(Roots, TEXT(","));
		if (Roots.Num() == 0)
		{
			UE_LOGF(LogDumpAssetCommandlet, Error, "-ScanPath was empty.");
			return 1;
		}

		uint16 MaxMajor = 0, MaxMinor = 0, MaxPatch = 0;
		bool bHasVersionFilter = false;
		FString MaxVerStr;
		if (FParse::Value(Cmd, TEXT("MaxEngineVersion="), MaxVerStr))
		{
			if (!ParseVersionThreshold(MaxVerStr, MaxMajor, MaxMinor, MaxPatch))
			{
				UE_LOGF(LogDumpAssetCommandlet, Error,
					"Could not parse -MaxEngineVersion=%ls (expected Major[.Minor[.Patch]]).", *MaxVerStr);
				return 1;
			}
			bHasVersionFilter = true;
		}
		const uint64 MaxVersionKey = MakeVersionKey(MaxMajor, MaxMinor, MaxPatch);

		FString MaxClStr;
		const bool bHasChangelistFilter = FParse::Value(Cmd, TEXT("MaxChangelist="), MaxClStr);
		const uint32 MaxChangelist = bHasChangelistFilter ? (uint32)FCString::Strtoui64(*MaxClStr, nullptr, 10) : 0;

		FString OutPath;
		if (!FParse::Value(Cmd, TEXT("Out="), OutPath))
		{
			OutPath = FPaths::ProjectSavedDir() / TEXT("DumpAsset") / TEXT("ScanReport.json");
		}

		// Enumerate package files across every requested root (deduplicated — roots can overlap,
		// e.g. the engine dir plus a /Engine subpath).
		TSet<FString> PackageFileSet;
		for (const FString& Root : Roots)
		{
			FString RootDir;
			if (!ResolveScanRoot(Root, RootDir))
			{
				UE_LOGF(LogDumpAssetCommandlet, Error,
					"-ScanPath entry %ls is neither a mounted long package path nor an existing directory.", *Root);
				return 1;
			}
			UE_LOGF(LogDumpAssetCommandlet, Display, "Scanning packages under %ls ...", *RootDir);
			TArray<FString> Found;
			FPackageName::FindPackagesInDirectory(Found, RootDir);
			PackageFileSet.Append(Found);
		}

		TArray<FString> PackageFiles = PackageFileSet.Array();
		const int32 NumFound = PackageFiles.Num();
		UE_LOGF(LogDumpAssetCommandlet, Display, "Found %d unique package(s); reading headers...", NumFound);

		TMap<FString, int32> VersionHistogram;   // "Major.Minor" -> count, over all readable packages
		TArray<FScanMatch> Matches;
		int32 NumReadFailed = 0;

		for (int32 Index = 0; Index < NumFound; ++Index)
		{
			const FString& File = PackageFiles[Index];
			if (Index > 0 && (Index % 5000) == 0)
			{
				UE_LOGF(LogDumpAssetCommandlet, Display, "  ... %d / %d", Index, NumFound);
			}

			FEngineVersion SavedBy, Compatible;
			if (!ReadHeaderEngineVersions(File, SavedBy, Compatible))
			{
				++NumReadFailed;
				continue;
			}

			VersionHistogram.FindOrAdd(FString::Printf(TEXT("%u.%u"), SavedBy.GetMajor(), SavedBy.GetMinor()))++;

			bool bMatch = true;
			if (bHasVersionFilter)
			{
				bMatch = MakeVersionKey(SavedBy.GetMajor(), SavedBy.GetMinor(), SavedBy.GetPatch()) < MaxVersionKey;
			}
			if (bMatch && bHasChangelistFilter)
			{
				bMatch = SavedBy.GetChangelist() < MaxChangelist;
			}
			if (!bMatch)
			{
				continue;
			}

			FString LongName;
			FPackageName::TryConvertFilenameToLongPackageName(File, LongName);
			FScanMatch& M = Matches.AddDefaulted_GetRef();
			M.Package = LongName.IsEmpty() ? File : LongName;
			M.SavedBy = SavedBy.ToString();
			M.Major = (int32)SavedBy.GetMajor();
			M.Minor = (int32)SavedBy.GetMinor();
			M.Patch = (int32)SavedBy.GetPatch();
			M.Changelist = SavedBy.GetChangelist();
			M.Branch = SavedBy.GetBranchDescriptor();
		}

		FString Out;
		TSharedRef<TJsonWriter<TCHAR>> Writer = TJsonWriterFactory<TCHAR>::Create(&Out);
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("scanPath"), ScanPathArg);
		Writer->WriteValue(TEXT("numFound"), NumFound);
		Writer->WriteValue(TEXT("numReadFailed"), NumReadFailed);
		Writer->WriteValue(TEXT("numMatched"), Matches.Num());
		if (bHasVersionFilter)
		{
			Writer->WriteValue(TEXT("maxEngineVersion"), FString::Printf(TEXT("%u.%u.%u"), MaxMajor, MaxMinor, MaxPatch));
		}
		if (bHasChangelistFilter)
		{
			Writer->WriteValue(TEXT("maxChangelist"), (double)MaxChangelist);
		}
		Writer->WriteObjectStart(TEXT("histogram"));
		VersionHistogram.KeySort([](const FString& A, const FString& B) { return A < B; });
		for (const TPair<FString, int32>& Pair : VersionHistogram)
		{
			Writer->WriteValue(Pair.Key, Pair.Value);
		}
		Writer->WriteObjectEnd();
		Writer->WriteArrayStart(TEXT("packages"));
		for (const FScanMatch& M : Matches)
		{
			Writer->WriteObjectStart();
			Writer->WriteValue(TEXT("package"), M.Package);
			Writer->WriteValue(TEXT("savedBy"), M.SavedBy);
			Writer->WriteValue(TEXT("major"), M.Major);
			Writer->WriteValue(TEXT("minor"), M.Minor);
			Writer->WriteValue(TEXT("patch"), M.Patch);
			Writer->WriteValue(TEXT("changelist"), (double)M.Changelist);
			Writer->WriteValue(TEXT("branch"), M.Branch);
			Writer->WriteObjectEnd();
		}
		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
		Writer->Close();

		IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutPath), /*Tree*/ true);
		if (!FFileHelper::SaveStringToFile(Out, *OutPath))
		{
			UE_LOGF(LogDumpAssetCommandlet, Error, "Could not write scan report to %ls", *OutPath);
			return 1;
		}
		UE_LOGF(LogDumpAssetCommandlet, Display,
			"Scan complete: %d found, %d read-failed, %d matched. Report: %ls",
			NumFound, NumReadFailed, Matches.Num(), *OutPath);
		return 0;
	}
}

int32 UDumpAssetCommandlet::Main(const FString& Params)
{
	const TCHAR* Cmd = *Params;

	// Header-only bulk scan mode (no asset loads): -ScanPath=<mount path or directory>[,...].
	FString ScanPath;
	if (FParse::Value(Cmd, TEXT("ScanPath="), ScanPath))
	{
		return UE::DumpAsset::RunScan(Cmd, ScanPath);
	}

	FString AssetArg;
	if (!FParse::Value(Cmd, TEXT("AssetPath="), AssetArg)
		&& !FParse::Value(Cmd, TEXT("Asset="), AssetArg))
	{
		UE_LOGF(LogDumpAssetCommandlet, Error,
			"Missing -AssetPath=<filesystem path to .uasset or /Game/... package path>");
		return 1;
	}

	FString PackageName;
	if (!UE::DumpAsset::ResolveAssetToPackageName(AssetArg, PackageName))
	{
		UE_LOGF(LogDumpAssetCommandlet, Error, "Could not resolve asset path: %ls", *AssetArg);
		return 1;
	}

	UE::DumpAsset::PreloadDirectScriptModules(PackageName);

	UE_LOGF(LogDumpAssetCommandlet, Display, "Loading package: %ls", *PackageName);
	UPackage* Package = LoadPackage(nullptr, *PackageName, LOAD_None);
	if (!Package)
	{
		UE_LOGF(LogDumpAssetCommandlet, Error, "Failed to load package: %ls", *PackageName);
		return 1;
	}

	// Collect top-level objects (direct children of the package). Stringify will
	// follow owned subobjects from there. Pass EGetObjectsFlags::None explicitly
	// — ForEachObjectWithOuter defaults to IncludeNestedObjects, which would
	// iterate every transitive child only to be discarded by a filter. None
	// gives us exactly the direct children with no post-filtering needed.
	TArray<const UObject*> RootObjects;
	ForEachObjectWithOuter(Package, [&RootObjects](UObject* Obj)
	{
		RootObjects.Add(Obj);
	}, EGetObjectsFlags::None);

	if (RootObjects.Num() == 0)
	{
		UE_LOGF(LogDumpAssetCommandlet, Warning, "Package %ls contained no objects", *PackageName);
		return 1;
	}

	FJsonStringifyOptions Options;
	// Defaults aim for "human/Claude-readable dump of every property":
	//   - DisableDeltaEncoding: emit every property, not just deltas vs the CDO.
	//   - DisableNativeSerializers: skip the __SerialData blocks. Those hold each
	//     class's native UObject::Serialize() output (compiled bytecode, body-setup
	//     blobs, etc.) as opaque base64/typed-primitive streams. They quadruple
	//     output size and aren't useful for inspection.
	//   - editor-only data IS kept (that's where graphs like UMaterial live).
	Options.Flags |= EJsonStringifyFlags::DisableDeltaEncoding;
	Options.Flags |= EJsonStringifyFlags::DisableNativeSerializers;
	if (FParse::Param(Cmd, TEXT("DeltaEncode")))
	{
		Options.Flags &= ~EJsonStringifyFlags::DisableDeltaEncoding;
	}
	if (FParse::Param(Cmd, TEXT("IncludeNativeSerializers")))
	{
		Options.Flags &= ~EJsonStringifyFlags::DisableNativeSerializers;
	}
	if (FParse::Param(Cmd, TEXT("FilterEditorOnly")))
	{
		Options.Flags |= EJsonStringifyFlags::FilterEditorOnlyData;
	}

	FUtf8String FinalJson = UE::JsonObjectGraph::Stringify(RootObjects, Options);

	// Inject a `__PackageFile` block carrying header info that's invisible to
	// the JsonObjectGraph view (file version, custom-version friendly names,
	// PersistentGuid, saved hash, disk size, import/export/name counts) —
	// unless -SkipPackageFile is set. Bulk callers iterating over many
	// packages who only need the property graph can pass that to avoid the
	// FPackageReader open + JSON parse/serialize round-trip per dump.
	if (!FParse::Param(Cmd, TEXT("SkipPackageFile")))
	{
		const FUtf8String PackageFileJson = UE::DumpAsset::BuildPackageFileJson(PackageName);
		FinalJson = UE::DumpAsset::InjectPackageFileBlock(FinalJson, PackageFileJson);
	}

	// -stdout: emit the JSON through the engine log pipeline instead of writing
	// a .json file, breaking up per line to overcome internal buffer limits for large outputs
	if (FParse::Param(Cmd, TEXT("stdout")))
	{
		const FString WholeJson((FUtf8StringView(FinalJson)));
		TArray<FString> Lines;
		WholeJson.ParseIntoArrayLines(Lines, /*CullEmpty*/ false);
		for (const FString& Line : Lines)
		{
			UE_LOGF(LogDumpAssetCommandlet, Display, "%ls", *Line);
		}
		return 0;
	}

	FString OutPath;
	if (!FParse::Value(Cmd, TEXT("Out="), OutPath))
	{
		OutPath = UE::DumpAsset::MakeDefaultOutputPath(PackageName);
	}

	// CreateFileWriter doesn't create intermediate directories; the default
	// ProjectSaved/DumpAsset/ subdir won't exist on a clean Saved tree (first
	// invocation after a wipe/clone), so make it explicitly here.
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutPath), /*Tree*/ true);
	TUniquePtr<FArchive> Writer(IFileManager::Get().CreateFileWriter(*OutPath));
	if (!Writer)
	{
		UE_LOGF(LogDumpAssetCommandlet, Error, "Could not open %ls for writing", *OutPath);
		return 1;
	}
	// FinalJson is already UTF-8 bytes — write them straight to disk.
	Writer->Serialize(const_cast<UTF8CHAR*>(*FinalJson), FinalJson.Len());
	const bool bWriteFailed = Writer->IsError();
	const bool bCloseFailed = !Writer->Close();
	if (bWriteFailed || bCloseFailed)
	{
		// Disk full, permission denied, or any other I/O error during the
		// write. Surface it instead of returning success with a truncated
		// file, and delete the partial output so callers (especially the
		// daemon) don't consume garbage thinking the dump succeeded.
		UE_LOGF(LogDumpAssetCommandlet, Error,
			"Write failed for %ls (serialize_error=%d close_error=%d)",
			*OutPath, bWriteFailed ? 1 : 0, bCloseFailed ? 1 : 0);
		IFileManager::Get().Delete(*OutPath);
		return 1;
	}

	UE_LOGF(LogDumpAssetCommandlet, Display, "Wrote %ls (%lld bytes)", *OutPath, IFileManager::Get().FileSize(*OutPath));
	return 0;
}
