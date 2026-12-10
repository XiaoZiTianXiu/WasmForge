// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NativeClassIndex.h"

#include "Containers/Map.h"
#include "Async/ParallelFor.h"
#include "CoreGlobals.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Interfaces/IPluginManager.h"
#include "Interfaces/IProjectManager.h"
#include "Logging/LogMacros.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/CompiledInModuleDependencies.h"
#include "Modules/ModuleManager.h"
#include "Modules/ModuleManifest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Templates/UniquePtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealConsoleClassIndex, Log, All);

namespace UE::UnrealConsole::NativeClassIndex
{

namespace Private
{
	// A module's reflected type names, as UHT ENGINE names (the U/A/F prefix already stripped). Delegate
	// signatures are paths within the module's package: Foo__DelegateSignature, or Owner:Foo__DelegateSignature.
	// ScriptNames maps each ScriptName a class, struct or enum is exposed under to its engine name.
	struct FModuleTypeNames
	{
		TArray<FString> Classes;
		TArray<FString> Structs;
		TArray<FString> Enums;
		TArray<FString> Delegates;
		TMap<FString, FString> ScriptNames;
	};

	// UHT name (prefix stripped; case-insensitive, as FString map keys are) -> modules that define it,
	// classes apart from structs, enums and delegates so class-only lookups (commandlets) never match a
	// struct of the same name. EVERY module the manifests describe is recorded, loaded or not; the load state
	// is applied at query time by AddUnloadedModules. Do not filter by load state here - a module
	// loaded when the index was built may be unloaded by the time it is asked about, and an entry
	// skipped now never returns.
	using FNameToModules = TMap<FString, TArray<FName, TInlineAllocator<1>>>;
	static FNameToModules GClassToModules;
	static FNameToModules GOtherTypeToModules;

	template <typename ValueType>
	struct TCaseSensitiveKeyFuncs : TDefaultMapKeyFuncs<FString, ValueType, false>
	{
		static bool Matches(const FString& A, const FString& B) { return A.Equals(B, ESearchCase::CaseSensitive); }
		static uint32 GetKeyHash(const FString& Key) { return FCrc::StrCrc32(*Key); }
	};
	using FModuleList = TArray<FName, TInlineAllocator<1>>;
	// Every indexed type name (classes, structs, enums, delegates) in its exact spelling -> modules defining that spelling
	static TMap<FString, FModuleList, FDefaultSetAllocator, TCaseSensitiveKeyFuncs<FModuleList>> GExactTypeToModules;
	static TMap<FString, FModuleList, FDefaultSetAllocator, TCaseSensitiveKeyFuncs<FModuleList>> GExactEnumToModules;

	// ScriptName -> engine names of the types exposed under it, whether or not their module is loaded
	using FEngineNameList = TArray<FString, TInlineAllocator<1>>;
	static TMap<FString, FEngineNameList, FDefaultSetAllocator, TCaseSensitiveKeyFuncs<FEngineNameList>> GScriptNameToEngineNames;
	static TSet<FString> GEngineNamesWithScriptName;

	static void AddTypeNames(FName ModuleName, const FModuleTypeNames& Types)
	{
		for (const FString& ClassName : Types.Classes)
		{
			GClassToModules.FindOrAdd(ClassName).AddUnique(ModuleName);
			GExactTypeToModules.FindOrAdd(ClassName).AddUnique(ModuleName);
		}
		for (const TArray<FString>* Names : { &Types.Structs, &Types.Enums, &Types.Delegates })
		{
			for (const FString& Name : *Names)
			{
				GOtherTypeToModules.FindOrAdd(Name).AddUnique(ModuleName);
				GExactTypeToModules.FindOrAdd(Name).AddUnique(ModuleName);
			}
		}
		for (const FString& EnumName : Types.Enums)
		{
			GExactEnumToModules.FindOrAdd(EnumName).AddUnique(ModuleName);
		}
		for (const TPair<FString, FString>& ScriptName : Types.ScriptNames)
		{
			GScriptNameToEngineNames.FindOrAdd(ScriptName.Key).AddUnique(ScriptName.Value);
			GEngineNamesWithScriptName.Add(ScriptName.Value);
		}
	}

	static void AddTypeNames(FName ModuleName, const FJsonObject& ModuleEntry)
	{
		FModuleTypeNames Types;
		ModuleEntry.TryGetStringArrayField(TEXT("Classes"), Types.Classes);
		ModuleEntry.TryGetStringArrayField(TEXT("Structs"), Types.Structs);
		ModuleEntry.TryGetStringArrayField(TEXT("Enums"), Types.Enums);
		ModuleEntry.TryGetStringArrayField(TEXT("Delegates"), Types.Delegates);
		const TSharedPtr<FJsonObject>* ScriptNames = nullptr;
		if (ModuleEntry.TryGetObjectField(TEXT("ScriptNames"), ScriptNames))
		{
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& ScriptName : (*ScriptNames)->Values)
			{
				FString EngineName;
				if (ScriptName.Value.IsValid() && ScriptName.Value->TryGetString(EngineName))
				{
					Types.ScriptNames.Add(FString(FStringView(ScriptName.Key)), MoveTemp(EngineName));
				}
			}
		}
		AddTypeNames(ModuleName, Types);
	}

	static void AddUnloadedModules(const TArray<FName, TInlineAllocator<1>>* Found, TArray<FName>& OutModules)
	{
		if (Found)
		{
			for (FName ModuleName : *Found)
			{
				// A module loaded since the build defines the type already; loading it again
				// resolves nothing new.
				if (!FModuleManager::Get().IsModuleLoaded(ModuleName))
				{
					OutModules.AddUnique(ModuleName);
				}
			}
		}
	}
	static bool bIndexBuilt = false;

#if IS_MONOLITHIC
	/**
	 * Whether the program delays compiled-in types (EnableForDelayedCompiledInTypes). Otherwise every linked type is
	 * registered at startup and the index has nothing to add: an unloaded module it named would define no type that
	 * isn't already there.
	 */
	static bool bDelayingCompiledInTypes = false;

	/** The native-class manifest UBT writes beside the monolithic executable */
	static FString GetExecutableManifestPath()
	{
		return FPaths::ChangeExtension(FPlatformProcess::ExecutablePath(), TEXT("uclasses"));
	}

	/** The text of the manifest beside the monolithic executable, or nothing when it is missing or can't be read */
	static FString ReadExecutableManifestText()
	{
		const FString ManifestPath = GetExecutableManifestPath();
		if (!IFileManager::Get().FileExists(*ManifestPath))
		{
			return FString();
		}

		TArray<uint8> ManifestBytes;
		if (TUniquePtr<FArchive> Reader = TUniquePtr<FArchive>(IFileManager::Get().CreateFileReader(*ManifestPath)))
		{
			const int64 TotalSize = Reader->TotalSize();
			if (TotalSize > 0 && TotalSize <= MAX_int32)
			{
				ManifestBytes.SetNumUninitialized(static_cast<int32>(TotalSize));
				Reader->Serialize(ManifestBytes.GetData(), ManifestBytes.Num());
				if (Reader->IsError())
				{
					ManifestBytes.Empty();
				}
			}
		}
		if (ManifestBytes.IsEmpty())
		{
			UE_LOGF(LogUnrealConsoleClassIndex, Warning, "Could not read '%ls'", *ManifestPath);
			return FString();
		}
		const FUTF8ToTCHAR ManifestText(reinterpret_cast<const UTF8CHAR*>(ManifestBytes.GetData()), ManifestBytes.Num());
		return FString::ConstructFromPtrSize(ManifestText.Get(), ManifestText.Length());
	}

	// The executable's .uclasses lists every linked module. Modules whose types are already registered are in it
	// too, and loaded ones are filtered out at query time, as for a modular build.
	static void BuildIndex()
	{
		if (!bDelayingCompiledInTypes)
		{
			return;
		}

		const double StartTime = FPlatformTime::Seconds();
		int32 NumManifestModules = 0;
		int32 NumUnlinkedModules = 0;

		// UBT writes the manifest after every link, but a failed write or a copy can leave one from another build. Only
		// the modules linked into this executable can be started, which its compiled-in dependency table lists.
		TSet<FName> LinkedModules;
		for (const FCompiledInModuleDependencies& LinkedModule : FCompiledInModuleDependencies::GetAll())
		{
			LinkedModules.Add(FName(LinkedModule.ModuleName));
		}

		// { "BuildId": "", "Modules": { "Module": { "Classes": [...], ..., "ScriptNames": { "Script": "Engine", ... } }, ... } }
		const FString ManifestText = ReadExecutableManifestText();
		if (!ManifestText.IsEmpty())
		{
			TSharedPtr<FJsonObject> Manifest;
			const TSharedPtr<FJsonObject>* Modules = nullptr;
			if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::CreateFromView(ManifestText), Manifest) || !Manifest.IsValid())
			{
				UE_LOGF(LogUnrealConsoleClassIndex, Warning, "Could not parse the native-class manifest");
			}
			else if (Manifest->TryGetObjectField(TEXT("Modules"), Modules))
			{
				for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Module : (*Modules)->Values)
				{
					const TSharedPtr<FJsonObject>* ModuleEntry = nullptr;
					if (Module.Value.IsValid() && Module.Value->TryGetObject(ModuleEntry))
					{
						const FName ModuleName(FStringView(Module.Key));
						if (!LinkedModules.IsEmpty() && !LinkedModules.Contains(ModuleName))
						{
							++NumUnlinkedModules;
							continue;
						}
						AddTypeNames(ModuleName, **ModuleEntry);
						++NumManifestModules;
					}
				}
			}
		}
		if (NumUnlinkedModules > 0)
		{
			UE_LOGF(LogUnrealConsoleClassIndex, Warning, "Ignored %d modules that '%ls' lists but aren't linked into the executable: it is from another build",
				NumUnlinkedModules, *GetExecutableManifestPath());
		}
		UE_LOGF(LogUnrealConsoleClassIndex, Display,
			"Native-class index built: %d classes and %d structs/enums/delegates from %d modules in %.0fms.",
			GClassToModules.Num(), GOtherTypeToModules.Num(), NumManifestModules, (FPlatformTime::Seconds() - StartTime) * 1000.0);
	}
#else
	static void BuildIndex()
	{
		const double StartTime = FPlatformTime::Seconds();

		// Modules are enumerated from the same manifests FModuleManager reads (its FindModulePaths
		// is private), in the same order: every engine-side directory (the engine modules directory,
		// the enterprise root, engine plugins) before every project-side one (the project root,
		// project plugins), matching its engine pass then game pass. With the later directory
		// winning a duplicate name, that is what makes a project module override an engine plugin
		// module of the same name. Duplicate module names resolve by its rule, stated and
		// implemented at the ownership loop below. Each directory is searched recursively, because a module
		// built into a BinariesSubFolder keeps its manifests in that subdirectory and the module
		// manager recurses to find them. Plugins without a Binaries directory just fail the
		// manifest read and contribute nothing.
		//
		// Each directory's classes come from its build-time native-class manifest (.uclasses,
		// written by the WriteMetadata action from UHT's ClassManifest exporter): a module LISTED
		// there is authoritative, even with an empty class list; a module absent from every
		// manifest (e.g. a precompiled module UHT never ran for) is unknown and resolves nothing.
		// A .uclasses whose BuildId does not match its sibling .modules is stale and ignored
		// wholesale.
		TArray<FName> UncoveredModules;
		int32 NumManifestModules = 0;
		{
			// bGameFolder mirrors FModuleManager's bIsGameProjectFolder: it only changes the manifest
			// NAME under a DebugGame configuration (UnrealEditor-DebugGame.modules), where game-project
			// directories carry the DebugGame variant and engine directories stay unsuffixed - pass the
			// wrong flag there and every project module silently vanishes from the index.
			//
			// FModuleManager reads the engine directory a SECOND time with the game flag set under
			// DebugGame, to pick up the Debug manifest beside the Development one. That read is
			// inside its own !WITH_EDITOR guard and this is an editor-only module, so there is no
			// configuration where this host would need it.
			struct FBinariesDirectory
			{
				FString Path;
				bool bGameFolder = false;
			};
			TArray<FBinariesDirectory> SearchRoots;
			SearchRoots.Add({ FPlatformProcess::GetModulesDirectory(), false });
			// An enterprise project adds its own binaries root, under the same condition the
			// engine loop registers it with FModuleManager. The curated boot skips that
			// registration, so a module found only here may still fail to load; the caller
			// reports that rather than the lookup missing silently.
			if (IProjectManager::Get().IsEnterpriseProject() && FPaths::DirectoryExists(FPaths::EnterpriseDir()))
			{
				SearchRoots.Add({ FPaths::Combine(FPaths::EnterpriseDir(), TEXT("Binaries"), FPlatformProcess::GetBinariesSubdirectory()), false });
			}
			// Discovered, not enabled. This host enables almost nothing through IPluginManager, yet
			// FModuleManager still finds and loads those plugins' modules, so filtering to enabled
			// plugins indexes no plugin at all here. What keeps unloadable modules out is the
			// BuildId check below: a directory not built by this build is skipped, and one that
			// was is loadable. A module that still fails to load is reported by the caller.
			const TArray<TSharedRef<IPlugin>> Plugins = IPluginManager::Get().GetDiscoveredPlugins();
			auto AddPluginRoots = [&SearchRoots, &Plugins](bool bProjectPlugins)
			{
				for (const TSharedRef<IPlugin>& Plugin : Plugins)
				{
					if ((Plugin->GetLoadedFrom() == EPluginLoadedFrom::Project) == bProjectPlugins)
					{
						SearchRoots.Add({ Plugin->GetBaseDir() / TEXT("Binaries") / FPlatformProcess::GetBinariesSubdirectory(), bProjectPlugins });
					}
				}
			};
			AddPluginRoots(/*bProjectPlugins*/ false);
			if (FApp::HasProjectName())
			{
				SearchRoots.Add({ FPaths::ProjectDir() / TEXT("Binaries") / FPlatformProcess::GetBinariesSubdirectory(), true });
			}
			AddPluginRoots(/*bProjectPlugins*/ true);

			// Expand each root to itself plus its subdirectories, keeping the root's order, so a
			// module in a BinariesSubFolder is reachable and the engine root still comes first.
			TArray<FBinariesDirectory> BinariesDirectories;
			BinariesDirectories.Reserve(SearchRoots.Num());
			for (const FBinariesDirectory& Root : SearchRoots)
			{
				BinariesDirectories.Add(Root);
				TArray<FString> SubDirectories;
				IFileManager::Get().FindFilesRecursive(SubDirectories, *Root.Path, TEXT("*"), /*Files*/ false, /*Directories*/ true);
				for (const FString& SubDirectory : SubDirectories)
				{
					BinariesDirectories.Add({ SubDirectory, Root.bGameFolder });
				}
			}

			// Directories from other builds are skipped exactly as FModuleManager skips them (FindModulePathsInDirectory):
			// their modules can't load, so indexing them would only name modules that fail. The running build's id is
			// the engine modules directory's.
			FModuleManifest EngineModuleManifest;
			const FString EngineModuleManifestPath = FModuleManifest::GetFileName(FPlatformProcess::GetModulesDirectory(), /*bIsGameFolder*/ false);
			if (!FModuleManifest::TryRead(EngineModuleManifestPath, EngineModuleManifest))
			{
				// Every directory is matched against this id, so without it only the directories
				// exempt from the check survive and almost nothing resolves by bare name. Say so,
				// or the only evidence is a near-zero count in the summary below.
				UE_LOGF(LogUnrealConsoleClassIndex, Warning, "Could not read the engine module manifest '%ls'. No build id is available to validate against, so the native-class index will cover almost nothing and bare class names will not resolve.", *EngineModuleManifestPath);
			}
			const FString CurrentBuildId = EngineModuleManifest.BuildId;

			// Read + parse every directory's manifests in parallel (independent per directory,
			// dominated by JSON parse of the large aggregates); resolve ownership sequentially
			// afterwards in directory order so the precedence stays deterministic.
			struct FDirectoryManifests
			{
				FModuleManifest ModuleManifest;
				TSharedPtr<FJsonObject> ClassModules;
				bool bHasModuleManifest = false;
			};
			TArray<FDirectoryManifests> DirectoryManifests;
			DirectoryManifests.SetNum(BinariesDirectories.Num());
			ParallelFor(BinariesDirectories.Num(), [&BinariesDirectories, &DirectoryManifests, &CurrentBuildId](int32 DirectoryIndex)
			{
				FDirectoryManifests& Result = DirectoryManifests[DirectoryIndex];
				const FString ModuleManifestPath = FModuleManifest::GetFileName(BinariesDirectories[DirectoryIndex].Path, BinariesDirectories[DirectoryIndex].bGameFolder);

				// Same exemption FModuleManager makes for Bridge's prebuilt binaries
				if (!FModuleManifest::TryRead(ModuleManifestPath, Result.ModuleManifest) ||
					(Result.ModuleManifest.BuildId != CurrentBuildId && !BinariesDirectories[DirectoryIndex].Path.Contains(TEXT("/Engine/Plugins/Bridge/"))))
				{
					return;
				}
				Result.bHasModuleManifest = true;

				FString ClassManifestText;
				FString ClassManifestBuildId;
				TSharedPtr<FJsonObject> ClassManifest;
				if (FFileHelper::LoadFileToString(ClassManifestText, *FPaths::ChangeExtension(ModuleManifestPath, TEXT("uclasses"))) &&
					FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ClassManifestText), ClassManifest) &&
					ClassManifest.IsValid() &&
					ClassManifest->TryGetStringField(TEXT("BuildId"), ClassManifestBuildId) &&
					ClassManifestBuildId == Result.ModuleManifest.BuildId)
				{
					const TSharedPtr<FJsonObject>* ModulesObject = nullptr;
					if (ClassManifest->TryGetObjectField(TEXT("Modules"), ModulesObject))
					{
						Result.ClassModules = *ModulesObject;
					}
				}
			});

			// Which directory owns each module, by FModuleManager's rule (FindModulePathsInDirectory):
			// a later directory replaces an earlier one, EXCEPT that nothing outside the engine
			// modules directory may displace an entry already taken from it. Resolved before any
			// types are recorded, because the loser's types must never reach the maps.
			const FString EngineModulesDirectory = FPlatformProcess::GetModulesDirectory();
			TMap<FName, int32> ModuleToOwningDirectory;
			for (int32 DirectoryIndex = 0; DirectoryIndex < BinariesDirectories.Num(); ++DirectoryIndex)
			{
				if (!DirectoryManifests[DirectoryIndex].bHasModuleManifest)
				{
					continue;
				}
				const bool bIsEngineModulesDirectory = BinariesDirectories[DirectoryIndex].Path == EngineModulesDirectory;
				for (const TPair<FString, FString>& NameToFile : DirectoryManifests[DirectoryIndex].ModuleManifest.ModuleNameToFileName)
				{
					const FName ModuleName(*NameToFile.Key);
					if (const int32* OwningDirectory = ModuleToOwningDirectory.Find(ModuleName))
					{
						if (!bIsEngineModulesDirectory && BinariesDirectories[*OwningDirectory].Path == EngineModulesDirectory)
						{
							continue;
						}
					}
					ModuleToOwningDirectory.Add(ModuleName, DirectoryIndex);
				}
			}

			for (int32 DirectoryIndex = 0; DirectoryIndex < BinariesDirectories.Num(); ++DirectoryIndex)
			{
				const FDirectoryManifests& Directory = DirectoryManifests[DirectoryIndex];
				if (!Directory.bHasModuleManifest)
				{
					continue;
				}
				for (const TPair<FString, FString>& NameToFile : Directory.ModuleManifest.ModuleNameToFileName)
				{
					const FName ModuleName(*NameToFile.Key);
					if (ModuleToOwningDirectory[ModuleName] != DirectoryIndex)
					{
						continue;
					}

					const TSharedPtr<FJsonObject>* ModuleEntry = nullptr;
					if (Directory.ClassModules.IsValid() && Directory.ClassModules->TryGetObjectField(NameToFile.Key, ModuleEntry))
					{
						AddTypeNames(ModuleName, **ModuleEntry);
						++NumManifestModules;
					}
					else
					{
						UncoveredModules.Add(ModuleName);
					}
				}
			}
		}

		UE_LOGF(LogUnrealConsoleClassIndex, Display,
			"Native-class index built: %d classes and %d structs/enums/delegates from %d modules in %.0fms.",
			GClassToModules.Num(), GOtherTypeToModules.Num(), NumManifestModules, (FPlatformTime::Seconds() - StartTime) * 1000.0);

		// Not supported, by design: modules built without a class manifest, typically binary-only plugins built
		// elsewhere (Marketplace/Fab, vendor drops). Their types can't be found by name; the module must be named.
		if (!UncoveredModules.IsEmpty())
		{
			UE_LOGF(LogUnrealConsoleClassIndex, Display,
				"%d modules have no class manifest (e.g. binary-only third-party plugins); their types can't be resolved by name. -LogCmds=\"LogUnrealConsoleClassIndex Verbose\" lists them.",
				UncoveredModules.Num());
			for (FName ModuleName : UncoveredModules)
			{
				UE_LOGF(LogUnrealConsoleClassIndex, Verbose, "  no class manifest: %ls", *ModuleName.ToString());
			}
		}
	}
#endif // IS_MONOLITHIC

	// The lazy build and the maps are unsynchronized, and every consumer is a game-thread driver;
	// off-thread callers get "no entry" rather than a race.
	static bool EnsureIndexBuilt()
	{
		if (!IsInGameThread())
		{
			return false;
		}
		if (!bIndexBuilt)
		{
			BuildIndex();
			bIndexBuilt = true;
		}
		return true;
	}
} // namespace Private

	int32 FindModulesForClass(const FString& ClassName, TArray<FName>& OutModules)
	{
		if (Private::EnsureIndexBuilt())
		{
			Private::AddUnloadedModules(Private::GClassToModules.Find(ClassName), OutModules);
		}
		return OutModules.Num();
	}

	int32 FindModulesForType(const FString& TypeName, TArray<FName>& OutModules, ESearchCase::Type SearchCase)
	{
		if (Private::EnsureIndexBuilt())
		{
			if (SearchCase == ESearchCase::CaseSensitive)
			{
				Private::AddUnloadedModules(Private::GExactTypeToModules.Find(TypeName), OutModules);
			}
			else
			{
				Private::AddUnloadedModules(Private::GClassToModules.Find(TypeName), OutModules);
				Private::AddUnloadedModules(Private::GOtherTypeToModules.Find(TypeName), OutModules);
			}
		}
		return OutModules.Num();
	}

	int32 FindModulesForEnum(const FString& EnumName, TArray<FName>& OutModules)
	{
		if (Private::EnsureIndexBuilt())
		{
			Private::AddUnloadedModules(Private::GExactEnumToModules.Find(EnumName), OutModules);
		}
		return OutModules.Num();
	}

	int32 FindEngineNamesForScriptName(const FString& ScriptName, TArray<FString>& OutEngineNames)
	{
		if (Private::EnsureIndexBuilt())
		{
			if (const Private::FEngineNameList* EngineNames = Private::GScriptNameToEngineNames.Find(ScriptName))
			{
				for (const FString& EngineName : *EngineNames)
				{
					OutEngineNames.AddUnique(EngineName);
				}
			}
		}
		return OutEngineNames.Num();
	}

	bool HasScriptName(const FString& EngineName)
	{
		return Private::EnsureIndexBuilt() && Private::GEngineNamesWithScriptName.Contains(EngineName);
	}

#if IS_MONOLITHIC
	bool EnableForDelayedCompiledInTypes()
	{
		// Opened rather than only found, so an unreadable or empty one counts as missing. Not parsed: that costs as much
		// as building the index, which waits until a type is asked for by name.
		const TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Private::GetExecutableManifestPath(), FILEREAD_Silent));
		Private::bDelayingCompiledInTypes = Reader && Reader->TotalSize() > 0;
		return Private::bDelayingCompiledInTypes;
	}
#endif

} // namespace UE::UnrealConsole::NativeClassIndex
