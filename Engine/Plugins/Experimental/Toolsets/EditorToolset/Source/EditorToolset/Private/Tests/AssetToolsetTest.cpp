// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetToolsetTestFixtures.h"
#include "DataTableToolsetTestFixtures.h"

#include "AssetToolset.h"

#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "EditorAssetLibrary.h"
#include "Engine/Blueprint.h"
#include "Engine/DataTable.h"
#include "Factories/BlueprintFactory.h"
#include "Factories/DataAssetFactory.h"
#include "Factories/DataTableFactory.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "IAssetTools.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ISourceControlModule.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/ToolsetLibrary.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace AssetToolsetTest
{
	class FAssetToolsetSandbox : public FTestAssetSandbox
	{
	public:
		FAssetToolsetSandbox() : FTestAssetSandbox(TEXT("AssetToolsetSpecTemp")) {}

		/** Creates a folder under the sandbox root that no other test's assets live under. */
		FString UniqueSubfolder(const TCHAR* Prefix)
		{
			const FString Folder = FString::Printf(TEXT("%s/%s/"), *this->Folder(), *UniqueName(Prefix));
			UEditorAssetSubsystem* Eas = GEditor ? GEditor->GetEditorSubsystem<UEditorAssetSubsystem>() : nullptr;
			check(Eas);
			Eas->MakeDirectory(Folder);
			return Folder;
		}

		/** Creates an UAssetToolsetTestAsset in FolderPath, tracked for cleanup. */
		UAssetToolsetTestAsset* CreateAssetIn(const FString& FolderPath, const FString& Name)
		{
			UAssetToolsetTestAsset* Asset = Cast<UAssetToolsetTestAsset>(UE::ToolsetRegistry::CreateAsset(
				FolderPath, Name, UAssetToolsetTestAsset::StaticClass(), NewObject<UDataAssetFactory>()));
			return Asset;
		}

		/** Creates an UAssetToolsetTestAsset in FolderPath, saved to disk and scanned into the
		 *  registry -- FindAssets only considers on-disk assets. */
		UAssetToolsetTestAsset* CreateSavedAssetIn(const FString& FolderPath, const FString& Name)
		{
			UAssetToolsetTestAsset* Asset = CreateAssetIn(FolderPath, Name);
			UAssetToolset::SaveAsset(FolderPath / Name);
			IAssetRegistry::Get()->ScanPathsSynchronous({FolderPath}, true);
			return Asset;
		}

		UAssetToolsetTestAsset* CreateAsset(const TCHAR* Prefix = TEXT("Asset"))
		{
			return CreateAssetIn(Folder(), UniqueName(Prefix));
		}

		/** Creates a DataTable with a real row struct, tracked for cleanup. */
		UDataTable* CreateDataTable(const FString& FolderPath, const FString& Name,
			UScriptStruct* RowStruct = FTableRowBase::StaticStruct())
		{
			UDataTableFactory* DtFactory = NewObject<UDataTableFactory>();
			DtFactory->Struct = RowStruct;
			UDataTable* Table = Cast<UDataTable>(UE::ToolsetRegistry::CreateAsset(
				FolderPath, Name, UDataTable::StaticClass(), DtFactory));
			return Table;
		}

		/** Creates an (uncompiled) Blueprint asset with an Actor parent, tracked for cleanup. */
		UBlueprint* CreateBlueprint(const FString& FolderPath, const FString& Name)
		{
			UBlueprintFactory* BpFactory = NewObject<UBlueprintFactory>();
			BpFactory->ParentClass = AActor::StaticClass();
			UBlueprint* Blueprint = Cast<UBlueprint>(UE::ToolsetRegistry::CreateAsset(
				FolderPath, Name, UBlueprint::StaticClass(), BpFactory));
			return Blueprint;
		}
	};

	// Returns the on-disk .uasset path for an asset at ObjectOrPackagePath, mounted under the sandbox root.
	FString OnDiskPathFor(const FString& PackagePath)
	{
		FString Filename;
		FPackageName::TryConvertLongPackageNameToFilename(PackagePath, Filename, TEXT(".uasset"));
		return Filename;
	}
}

BEGIN_DEFINE_SPEC(FAssetToolsetSpec, "AIAssistant.Toolsets.EditorToolset.AssetToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	// Waits for one or more pending FindAssets calls (launched independently, so they can be
	// waited on together) before running Then.
	void FindAssetsThen(TArray<TStrongObjectPtr<UToolCallAsyncResultAssetPaths>> PendingResults, TFunction<void()> Then)
	{
		AddCommand(new FFunctionLatentCommand(
			[PendingResults, Then]() mutable -> bool
			{
				for (const TStrongObjectPtr<UToolCallAsyncResultAssetPaths>& Pending : PendingResults)
				{
					if (!Pending->bIsComplete)
					{
						return false;
					}
				}
				Then();
				return true;
			}));
	}

	void FindAssetsThen(TStrongObjectPtr<UToolCallAsyncResultAssetPaths> PendingResult, TFunction<void()> Then)
	{
		FindAssetsThen(TArray<TStrongObjectPtr<UToolCallAsyncResultAssetPaths>>{MoveTemp(PendingResult)}, MoveTemp(Then));
	}

	// A visible path is rejected immediately; a hidden one is searched first and rejected on the result.
	void ExpectFolderReportedMissing(const FAssetSearchFilter& Filter, const TCHAR* ExpectedEngineError = nullptr)
	{
		if (!UToolsetLibrary::IsPathVisible(UToolsetLibrary::ResolveAssetPath(Filter.FolderPath)))
		{
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Pending;
			const FString Error = CaptureError([&Filter, &Pending]()
			{
				Pending.Reset(UAssetToolset::FindAssets(Filter));
			});
			TestTrue(TEXT("not raised up front, like an existing hidden folder"), Error.IsEmpty());
			FindAssetsThen(Pending, [this, Pending]()
			{
				TestTrue(TEXT("rejected"), Pending->Error.Contains(TEXT("does not exist")));
			});
			return;
		}
		if (ExpectedEngineError)
		{
			AddExpectedErrorPlain(ExpectedEngineError);
		}
		UToolCallAsyncResultAssetPaths* Result = nullptr;
		const FString Error = CaptureError([&Filter, &Result]()
		{
			Result = UAssetToolset::FindAssets(Filter);
		});
		TestTrue(TEXT("raised"), Error.Contains(TEXT("does not exist")));
		if (!TestNotNull(TEXT("Result"), Result))
		{
			return;
		}
		TestTrue(TEXT("Complete"), Result->bIsComplete);
		TestTrue(TEXT("rejected"), Result->Error.Contains(TEXT("does not exist")));
	}

	// Creates and returns a two-asset reference graph (Referencer -> Target), both saved to disk
	// and scanned into the registry, so GetReferencers/GetDependencies/redirector tests have a
	// real on-disk hard dependency to work with.
	struct FReferenceGraph
	{
		FString TargetPath;
		FString TargetFolder;
		FString ReferencerPath;
		FString ReferencerFolder;
	};

	// Places Target and Referencer in their own dedicated subfolders of FolderPath (not directly in
	// FolderPath itself), so a folder-granularity visibility deny-list entry (the only granularity
	// FPathPermissionList supports - see IAssetTools::IsAssetVisible, which only ever consults
	// AssetData.PackagePath, the containing folder) can hide one without hiding the other.
	FReferenceGraph MakeSavedReferenceGraph(const FString& FolderPath, const TCHAR* TargetName, const TCHAR* ReferencerName)
	{
		const FString TargetFolder = FolderPath / TargetName + TEXT("/");
		const FString ReferencerFolder = FolderPath / ReferencerName + TEXT("/");
		UAssetToolset::CreateFolder(TargetFolder);
		UAssetToolset::CreateFolder(ReferencerFolder);

		UAssetToolsetTestAsset* Target = Sandbox->CreateAssetIn(TargetFolder, TargetName);
		UAssetToolsetTestAsset* Referencer = Sandbox->CreateAssetIn(ReferencerFolder, ReferencerName);
		Referencer->Reference = Target;

		FReferenceGraph Graph;
		Graph.TargetPath = TargetFolder / TargetName;
		Graph.TargetFolder = TargetFolder;
		Graph.ReferencerPath = ReferencerFolder / ReferencerName;
		Graph.ReferencerFolder = ReferencerFolder;
		UAssetToolset::SaveAsset(Graph.TargetPath);
		UAssetToolset::SaveAsset(Graph.ReferencerPath);

		IAssetRegistry& Registry = *IAssetRegistry::Get();
		Registry.ScanPathsSynchronous({FolderPath}, true);
		return Graph;
	}

	TUniquePtr<AssetToolsetTest::FAssetToolsetSandbox> Sandbox;

END_DEFINE_SPEC(FAssetToolsetSpec)

void FAssetToolsetSpec::Define()
{
	using namespace AssetToolsetTest;

	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FAssetToolsetSandbox>();
	});

	AfterAll([this]()
	{
		// In case a failed test left its visibility rules registered.
		IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(TEXT("AssetToolsetSpecFindAssetsHiddenTest"));
		IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(TEXT("AssetToolsetSpecFindAssetsExposedTest"));
		Sandbox.Reset();
	});

	Describe(TEXT("CreateFolder / Exists"), [this]()
	{
		It(TEXT("creates and finds a folder"), [this]()
		{
			const FString Folder = Sandbox->Folder() / Sandbox->UniqueName(TEXT("Folder")) + TEXT("/");
			TestTrue(TEXT("created"), UAssetToolset::CreateFolder(Folder));
			TestTrue(TEXT("exists"), UAssetToolset::Exists(Folder));
		});

		It(TEXT("rejects a path outside the project's valid asset roots"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::CreateFolder(TEXT("/NotAMount/Escaped"));
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("is outside this project")));
		});

		It(TEXT("rejects a hidden path even though it would otherwise be writable"), [this]()
		{
			const FString Folder = Sandbox->Folder() / Sandbox->UniqueName(TEXT("Hidden")) + TEXT("/");
			TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
			const FName TestOwner = TEXT("AssetToolsetSpecCreateFolderHiddenTest");
			FolderPermissions->AddDenyListItem(TestOwner, Folder);
			ON_SCOPE_EXIT { FolderPermissions->UnregisterOwner(TestOwner); };

			const FString Error = CaptureError([&]()
			{
				UAssetToolset::CreateFolder(Folder);
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("does not exist")));
		});

		It(TEXT("reports an existing-but-hidden asset the same as a nonexistent one"), [this]()
		{
			// Visibility is folder-granularity only (IAssetTools::IsAssetVisible only ever
			// consults the asset's containing folder), so this asset gets its own dedicated
			// folder and the folder - not the asset's own longer path - is what gets denied.
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("HiddenExists"));
			Sandbox->CreateAssetIn(Folder, TEXT("Solo"));
			const FString Path = Folder / TEXT("Solo");
			TestTrue(TEXT("visible before deny"), UAssetToolset::Exists(Path));

			TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
			const FName TestOwner = TEXT("AssetToolsetSpecExistsHiddenTest");
			FolderPermissions->AddDenyListItem(TestOwner, Folder);
			ON_SCOPE_EXIT { FolderPermissions->UnregisterOwner(TestOwner); };

			TestFalse(TEXT("hidden"), UAssetToolset::Exists(Path));
		});
	});

	Describe(TEXT("ListFolders"), [this]()
	{
		It(TEXT("lists nested folders"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("ListRoot"));
			const FString SubFolder = Folder / TEXT("Sub") + TEXT("/");
			UAssetToolset::CreateFolder(SubFolder);

			const TArray<FString> Folders = UAssetToolset::ListFolders(Folder, true);
			TestTrue(TEXT("contains subfolder"), Folders.Contains(SubFolder));
		});

		It(TEXT("excludes a folder the folder-visibility permission list would hide"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("ListHidden"));
			const FString SubFolder = Folder / TEXT("Sub") + TEXT("/");
			UAssetToolset::CreateFolder(SubFolder);

			TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
			const FName TestOwner = TEXT("AssetToolsetSpecListFoldersHiddenTest");
			FolderPermissions->AddDenyListItem(TestOwner, SubFolder);
			ON_SCOPE_EXIT { FolderPermissions->UnregisterOwner(TestOwner); };

			const TArray<FString> Folders = UAssetToolset::ListFolders(Folder, true);
			TestFalse(TEXT("hidden subfolder omitted"), Folders.Contains(SubFolder));
		});

		It(TEXT("lists the content roots for / and for an empty path"), [this]()
		{
			const TArray<FString> Roots = UAssetToolset::GetAssetContentRoots();
			TestFalse(TEXT("roots found"), Roots.IsEmpty());
			TestTrue(TEXT("/"), UAssetToolset::ListFolders(TEXT("/"), true) == Roots);
			TestTrue(TEXT("empty"), UAssetToolset::ListFolders(TEXT(""), true) == Roots);
			TestTrue(TEXT("/ non-recursive"), UAssetToolset::ListFolders(TEXT("/"), false) == Roots);
		});

		It(TEXT("raises for a path that does not map to a content root"), [this]()
		{
			// DoesDirectoryExist logs a real engine error for a path that fails to map to any root.
			AddExpectedErrorPlain(TEXT("does not map to a root"));
			const FString Error = CaptureError([]()
			{
				UAssetToolset::ListFolders(TEXT("/NotAMount"), true);
			});
			TestTrue(TEXT("raised"), Error.Contains(TEXT("does not exist")));
		});

		It(TEXT("raises for a missing folder under a valid root"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("ListMissing"));
			const FString Error = CaptureError([&Folder]()
			{
				UAssetToolset::ListFolders(Folder / TEXT("NotThere") + TEXT("/"), true);
			});
			TestTrue(TEXT("raised"), Error.Contains(TEXT("does not exist")));
		});
	});

	Describe(TEXT("Duplicate"), [this]()
	{
		It(TEXT("duplicates an asset"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("DupeAsset"));
			Sandbox->CreateAssetIn(Folder, TEXT("Source"));
			const FString SourcePath = Folder / TEXT("Source");
			const FString DestPath = Folder / TEXT("Dupe");

			TestTrue(TEXT("duplicated"), UAssetToolset::Duplicate(SourcePath, DestPath));
			TestTrue(TEXT("dupe exists"), UAssetToolset::Exists(DestPath));
		});

		It(TEXT("duplicates a folder"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("DupeFolder"));
			const FString SubFolder = Folder / TEXT("Sub") + TEXT("/");
			UAssetToolset::CreateFolder(SubFolder);
			Sandbox->CreateAssetIn(SubFolder, TEXT("Inner"));

			const FString DestFolder = Folder / TEXT("Copy") + TEXT("/");
			TestTrue(TEXT("duplicated"), UAssetToolset::Duplicate(SubFolder, DestFolder));
			TestTrue(TEXT("copied inner asset exists"), UAssetToolset::Exists(DestFolder / TEXT("Inner")));
		});

		It(TEXT("rejects a hidden source even though it exists"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("DupeHiddenSrc"));
			Sandbox->CreateAssetIn(Folder, TEXT("Source"));
			const FString SourcePath = Folder / TEXT("Source");

			TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
			const FName TestOwner = TEXT("AssetToolsetSpecDuplicateHiddenSourceTest");
			// Visibility is folder-granularity only; Folder holds only this one asset, so denying
			// the folder has the same effect as denying just this asset.
			FolderPermissions->AddDenyListItem(TestOwner, Folder);
			ON_SCOPE_EXIT { FolderPermissions->UnregisterOwner(TestOwner); };

			const FString Error = CaptureError([&]()
			{
				UAssetToolset::Duplicate(SourcePath, Folder / TEXT("Dupe"));
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("does not exist")));
		});

		It(TEXT("rejects a destination outside the project's valid asset roots"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("DupeOutsideDest"));
			Sandbox->CreateAssetIn(Folder, TEXT("Source"));
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::Duplicate(Folder / TEXT("Source"), TEXT("/NotAMount/Escaped"));
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("is outside this project")));
		});

		It(TEXT("raises for a nonexistent source rather than silently returning false"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("DupeMissingSrc"));
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::Duplicate(Folder / TEXT("NotThere"), Folder / TEXT("Dupe"));
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("does not exist")));
		});
	});

	Describe(TEXT("Move"), [this]()
	{
		It(TEXT("moves an asset"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("MoveAsset"));
			Sandbox->CreateAssetIn(Folder, TEXT("Source"));
			const FString NewPath = Folder / TEXT("Renamed");
			TestTrue(TEXT("moved"), UAssetToolset::Move(Folder / TEXT("Source"), NewPath));
			TestTrue(TEXT("exists at new path"), UAssetToolset::Exists(NewPath));
		});

		It(TEXT("moves a folder"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("MoveFolder"));
			const FString SubFolder = Folder / TEXT("Sub") + TEXT("/");
			UAssetToolset::CreateFolder(SubFolder);
			const FString NewSubFolder = Folder / TEXT("NewSub") + TEXT("/");
			TestTrue(TEXT("moved"), UAssetToolset::Move(SubFolder, NewSubFolder));
			TestTrue(TEXT("exists at new path"), UAssetToolset::Exists(NewSubFolder));
		});

		It(TEXT("rejects a destination outside the project's valid asset roots"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("MoveOutsideDest"));
			Sandbox->CreateAssetIn(Folder, TEXT("Source"));
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::Move(Folder / TEXT("Source"), TEXT("/NotAMount/Escaped"));
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("is outside this project")));
		});

		It(TEXT("rejects a source outside the project's valid asset roots"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("MoveOutsideSrc"));
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::Move(TEXT("/NotAMount/Escaped"), Folder / TEXT("New"));
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("is outside this project")));
		});
	});

	Describe(TEXT("Delete"), [this]()
	{
		It(TEXT("deletes an asset"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("DeleteAsset"));
			Sandbox->CreateAssetIn(Folder, TEXT("Doomed"));
			const FString Path = Folder / TEXT("Doomed");
			TestTrue(TEXT("exists before delete"), UAssetToolset::Exists(Path));
			UAssetToolset::Delete(Path);
			TestFalse(TEXT("gone after delete"), UAssetToolset::Exists(Path));
		});

		It(TEXT("deletes a folder"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("DeleteFolder"));
			const FString SubFolder = Folder / TEXT("Sub") + TEXT("/");
			UAssetToolset::CreateFolder(SubFolder);
			UAssetToolset::Delete(SubFolder);
			TestFalse(TEXT("gone after delete"), UAssetToolset::Exists(SubFolder));
		});

		It(TEXT("raises for a path that is neither an existing asset nor folder"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::Delete(TEXT("/Game/AssetToolsetSpecDoesNotExist/Nope"));
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("does not exist")));
		});

		It(TEXT("rejects a path outside the project's valid asset roots"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::Delete(TEXT("/NotAMount/Escaped"));
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("is outside this project")));
		});
	});

	Describe(TEXT("Redirector fixup (FixUpRedirectors / Delete)"), [this]()
	{
		// Each test below renames Target within Folder while Referencer's package is made
		// read-only on disk, so the automatic reference fixup that a rename would normally
		// perform cannot resave the referencer, leaving a redirector at Target's original path
		// with Referencer still pointing through it. If the environment does not cooperate (e.g.
		// running with elevated privileges that ignore the read-only bit), no redirector is left
		// and the test skips itself rather than hard-failing.

		It(TEXT("rewires referencers to the target but leaves the redirector by default"), [this]()
		{
			if (ISourceControlModule::Get().IsEnabled())
			{
				return;
			}
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FixupDefault"));
			FReferenceGraph Graph = MakeSavedReferenceGraph(Folder, TEXT("Target"), TEXT("Referencer"));
			const FString RedirectorPath = Graph.TargetPath;
			const FString RenamedPath = Graph.TargetFolder / TEXT("Target2");
			const FString ReferencerFile = AssetToolsetTest::OnDiskPathFor(Graph.ReferencerPath);
			IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
			PlatformFile.SetReadOnly(*ReferencerFile, true);
			AddExpectedErrorPlain(TEXT("Not checked-out or writable"), EAutomationExpectedErrorFlags::Contains, -1);
			UAssetToolset::Move(RedirectorPath, RenamedPath);
			PlatformFile.SetReadOnly(*ReferencerFile, false);

			IAssetRegistry& Registry = *IAssetRegistry::Get();
			Registry.ScanPathsSynchronous({Folder}, true);

			if (!UAssetToolset::IsRedirector(RedirectorPath))
			{
				AddInfo(TEXT("Environment did not leave a redirector (referencer was still writable); skipping."));
				return;
			}

			UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				UAssetToolset::FixUpRedirectors(Folder, false);
			});
			TestTrue(TEXT("no fixup failure"), ExceptionHandler.GetException().IsEmpty());

			TestTrue(TEXT("redirector kept"), UAssetToolset::Exists(RedirectorPath));
			Registry.ScanPathsSynchronous({Folder}, true);
			const TArray<FString> Deps = UAssetToolset::GetDependencies(Graph.ReferencerPath);
			TestTrue(TEXT("referencer now points at Target2"), Deps.ContainsByPredicate(
				[](const FString& Dep) { return Dep.EndsWith(TEXT("Target2.Target2")); }));
		});

		It(TEXT("deletes the redirector when bDeleteRedirectors is true"), [this]()
		{
			if (ISourceControlModule::Get().IsEnabled())
			{
				return;
			}
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FixupDelete"));
			FReferenceGraph Graph = MakeSavedReferenceGraph(Folder, TEXT("Target"), TEXT("Referencer"));
			const FString RedirectorPath = Graph.TargetPath;
			const FString RenamedPath = Graph.TargetFolder / TEXT("Target2");
			const FString ReferencerFile = AssetToolsetTest::OnDiskPathFor(Graph.ReferencerPath);
			IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
			PlatformFile.SetReadOnly(*ReferencerFile, true);
			AddExpectedErrorPlain(TEXT("Not checked-out or writable"), EAutomationExpectedErrorFlags::Contains, -1);
			UAssetToolset::Move(RedirectorPath, RenamedPath);
			PlatformFile.SetReadOnly(*ReferencerFile, false);

			IAssetRegistry& Registry = *IAssetRegistry::Get();
			Registry.ScanPathsSynchronous({Folder}, true);

			if (!UAssetToolset::IsRedirector(RedirectorPath))
			{
				AddInfo(TEXT("Environment did not leave a redirector (referencer was still writable); skipping."));
				return;
			}

			UAssetToolset::FixUpRedirectors(Folder, true);
			TestFalse(TEXT("redirector removed"), UAssetToolset::Exists(RedirectorPath));
			TestTrue(TEXT("target survives"), UAssetToolset::Exists(RenamedPath));
		});

		It(TEXT("is a no-op for a folder with no redirectors"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FixupNoop"));
			Sandbox->CreateAssetIn(Folder, TEXT("Plain"));
			UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				UAssetToolset::FixUpRedirectors(Folder, false);
			});
			TestTrue(TEXT("no error"), ExceptionHandler.GetException().IsEmpty());
		});

		It(TEXT("rejects a path outside the project's valid asset roots"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::FixUpRedirectors(TEXT("/NotAMount/Escaped"), false);
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("is outside this project")));
		});

		It(TEXT("rejects a bare content root, with or without a trailing slash"), [this]()
		{
			const FString ErrorWithSlash = CaptureError([&]()
			{
				UAssetToolset::FixUpRedirectors(TEXT("/Game/"), false);
			});
			TestTrue(TEXT("rejected with trailing slash"),
				ErrorWithSlash.Contains(TEXT("Pass the old path of each asset")));

			const FString ErrorWithoutSlash = CaptureError([&]()
			{
				UAssetToolset::FixUpRedirectors(TEXT("/Game"), false);
			});
			TestTrue(TEXT("rejected without trailing slash"),
				ErrorWithoutSlash.Contains(TEXT("Pass the old path of each asset")));
		});

		It(TEXT("Delete on a redirector rewires referencers and removes it directly (not via FixUpRedirectors)"), [this]()
		{
			if (ISourceControlModule::Get().IsEnabled())
			{
				return;
			}
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("DeleteRedirector"));
			FReferenceGraph Graph = MakeSavedReferenceGraph(Folder, TEXT("Target"), TEXT("Referencer"));
			const FString RedirectorPath = Graph.TargetPath;
			const FString RenamedPath = Graph.TargetFolder / TEXT("Target2");
			const FString ReferencerFile = AssetToolsetTest::OnDiskPathFor(Graph.ReferencerPath);
			IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
			PlatformFile.SetReadOnly(*ReferencerFile, true);
			AddExpectedErrorPlain(TEXT("Not checked-out or writable"), EAutomationExpectedErrorFlags::Contains, -1);
			UAssetToolset::Move(RedirectorPath, RenamedPath);
			PlatformFile.SetReadOnly(*ReferencerFile, false);

			IAssetRegistry& Registry = *IAssetRegistry::Get();
			Registry.ScanPathsSynchronous({Folder}, true);

			if (!UAssetToolset::IsRedirector(RedirectorPath))
			{
				AddInfo(TEXT("Environment did not leave a redirector (referencer was still writable); skipping."));
				return;
			}

			UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				UAssetToolset::Delete(RedirectorPath);
			});
			TestTrue(TEXT("no delete failure"), ExceptionHandler.GetException().IsEmpty());

			TestFalse(TEXT("redirector removed"), UAssetToolset::Exists(RedirectorPath));
			TestTrue(TEXT("target survives"), UAssetToolset::Exists(RenamedPath));
			Registry.ScanPathsSynchronous({Folder}, true);
			const TArray<FString> Deps = UAssetToolset::GetDependencies(Graph.ReferencerPath);
			TestTrue(TEXT("referencer now points at Target2"), Deps.ContainsByPredicate(
				[](const FString& Dep) { return Dep.EndsWith(TEXT("Target2.Target2")); }));
		});

		It(TEXT("Delete on a regular (non-redirector) asset just deletes it"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("DeleteRegular"));
			Sandbox->CreateAssetIn(Folder, TEXT("Plain"));
			const FString Path = Folder / TEXT("Plain");
			UAssetToolset::Delete(Path);
			TestFalse(TEXT("gone"), UAssetToolset::Exists(Path));
		});
	});

	Describe(TEXT("FindAssets"), [this]()
	{
		It(TEXT("finds an asset created directly under the search folder"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FindBasic"));
			Sandbox->CreateSavedAssetIn(Folder, TEXT("Solo"));
			FAssetSearchFilter SearchFilter;
			SearchFilter.FolderPath = Folder;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Pending(UAssetToolset::FindAssets(SearchFilter));
			FindAssetsThen(Pending, [this, Pending, Folder]()
			{
				const TArray<FString>& Results = Pending->Value;
				TestEqual(TEXT("one result"), Results.Num(), 1);
				TestTrue(TEXT("matches expected object path"), Results.Contains(Folder / TEXT("Solo.Solo")));
			});
		});

		It(TEXT("includes a child folder's asset by default, excludes it with bRecursive=false"), [this]()
		{
			const FString ParentFolder = Sandbox->UniqueSubfolder(TEXT("FindRecursive"));
			const FString ChildFolder = ParentFolder / TEXT("Child");
			Sandbox->CreateSavedAssetIn(ChildFolder, TEXT("Nested"));

			FAssetSearchFilter RecursiveFilter;
			RecursiveFilter.FolderPath = ParentFolder;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> RecursivePending(UAssetToolset::FindAssets(RecursiveFilter));

			FAssetSearchFilter NonRecursiveFilter;
			NonRecursiveFilter.FolderPath = ParentFolder;
			NonRecursiveFilter.bRecursive = false;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> NonRecursivePending(UAssetToolset::FindAssets(NonRecursiveFilter));

			FindAssetsThen({RecursivePending, NonRecursivePending}, [this, RecursivePending, NonRecursivePending, ChildFolder]()
			{
				TestTrue(TEXT("recursive (default) search includes the child folder's asset"),
					RecursivePending->Value.Contains(ChildFolder / TEXT("Nested.Nested")));
				TestFalse(TEXT("non-recursive search excludes the child folder's asset"),
					NonRecursivePending->Value.Contains(ChildFolder / TEXT("Nested.Nested")));
			});
		});

		It(TEXT("an unset, empty or / folder path returns the union of searching every content root individually"), [this]()
		{
			// A custom test-mounted sandbox root is not itself one of GetAssetContentRoots()'s
			// roots (it is registered directly via FPackageName::RegisterMountPoint, not as a
			// project/plugin content root), so this does not - and should not - prove a sandboxed
			// asset is reachable via an unset/empty folder path. It proves that case is exactly
			// equivalent to unioning every real root.
			TArray<TStrongObjectPtr<UToolCallAsyncResultAssetPaths>> RootPending;
			TArray<FString> SearchedRoots = UAssetToolset::GetAssetContentRoots();
			SearchedRoots.AddUnique(TEXT("/Game/"));
			for (const FString& Root : SearchedRoots)
			{
				FAssetSearchFilter RootFilter;
				RootFilter.FolderPath = Root;
				RootFilter.MaxResults = 0;
				RootPending.Add(TStrongObjectPtr<UToolCallAsyncResultAssetPaths>(UAssetToolset::FindAssets(RootFilter)));
			}
			FAssetSearchFilter UnsetFilter;
			UnsetFilter.MaxResults = 0;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> UnsetPending(UAssetToolset::FindAssets(UnsetFilter));
			FAssetSearchFilter ExplicitEmptyFilter;
			ExplicitEmptyFilter.FolderPath = FString();
			ExplicitEmptyFilter.MaxResults = 0;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> ExplicitEmptyPending(UAssetToolset::FindAssets(ExplicitEmptyFilter));
			FAssetSearchFilter SlashFilter;
			SlashFilter.FolderPath = TEXT("/");
			SlashFilter.MaxResults = 0;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> SlashPending(UAssetToolset::FindAssets(SlashFilter));

			TArray<TStrongObjectPtr<UToolCallAsyncResultAssetPaths>> AllPending = RootPending;
			AllPending.Add(UnsetPending);
			AllPending.Add(ExplicitEmptyPending);
			AllPending.Add(SlashPending);
			FindAssetsThen(AllPending, [this, RootPending, UnsetPending, ExplicitEmptyPending, SlashPending]()
			{
				TSet<FString> Expected;
				for (const TStrongObjectPtr<UToolCallAsyncResultAssetPaths>& Pending : RootPending)
				{
					Expected.Append(Pending->Value);
				}
				const TSet<FString> WithUnset(UnsetPending->Value);
				const TSet<FString> WithExplicitEmpty(ExplicitEmptyPending->Value);
				const TSet<FString> WithSlash(SlashPending->Value);
				TestEqual(TEXT("unset matches expected"), WithUnset.Num(), Expected.Num());
				TestEqual(TEXT("explicit empty matches expected"), WithExplicitEmpty.Num(), Expected.Num());
				TestEqual(TEXT("/ matches expected"), WithSlash.Num(), Expected.Num());
				for (const FString& Item : Expected)
				{
					TestTrue(FString::Printf(TEXT("whole-project search includes %s"), *Item), WithUnset.Contains(Item));
				}
			});
		});

		It(TEXT("an empty folder path still searches /Game when the project root is overridden"), [this]()
		{
			// Roots are captured synchronously, so restoring on scope exit is safe. Reset would drop UEFN's own override.
			const FString PreviousRoot = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			UEditorAssetLibrary::OverrideProjectRootAssetDirectory(Sandbox->Folder().Mid(1));
			ON_SCOPE_EXIT
			{
				UEditorAssetLibrary::OverrideProjectRootAssetDirectory(PreviousRoot);
			};
			FAssetSearchFilter GameFilter;
			GameFilter.FolderPath = TEXT("/Game/");
			GameFilter.MaxResults = 0;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> GamePending(UAssetToolset::FindAssets(GameFilter));
			FAssetSearchFilter UnsetFilter;
			UnsetFilter.MaxResults = 0;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> UnsetPending(UAssetToolset::FindAssets(UnsetFilter));
			FindAssetsThen({GamePending, UnsetPending}, [this, GamePending, UnsetPending]()
			{
				TestTrue(TEXT("/Game search succeeded"), GamePending->Error.IsEmpty());
				TestTrue(TEXT("whole-project search succeeded"), UnsetPending->Error.IsEmpty());
				if (GamePending->Value.IsEmpty())
				{
					AddWarning(TEXT("/Game holds no assets, so nothing was compared."));
				}
				const TSet<FString> WithUnset(UnsetPending->Value);
				for (const FString& Item : GamePending->Value)
				{
					TestTrue(FString::Printf(TEXT("whole-project search includes %s"), *Item), WithUnset.Contains(Item));
				}
			});
		});

		It(TEXT("omitting MaxResults defaults to 100"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FindDefaultMax"));
			for (int32 Index = 0; Index < 3; ++Index)
			{
				Sandbox->CreateSavedAssetIn(Folder, FString::Printf(TEXT("DefaultMaxItem%d"), Index));
			}
			FAssetSearchFilter UnsetMaxFilter;
			UnsetMaxFilter.FolderPath = Folder;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> UnsetPending(UAssetToolset::FindAssets(UnsetMaxFilter));
			FAssetSearchFilter Explicit100Filter;
			Explicit100Filter.FolderPath = Folder;
			Explicit100Filter.MaxResults = 100;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Explicit100Pending(UAssetToolset::FindAssets(Explicit100Filter));
			FindAssetsThen({UnsetPending, Explicit100Pending}, [this, UnsetPending, Explicit100Pending]()
			{
				TestEqual(TEXT("unset MaxResults matches an explicit 100"), UnsetPending->Value.Num(), Explicit100Pending->Value.Num());
			});
		});

		It(TEXT("filters by case-insensitive name substring"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FindName"));
			Sandbox->CreateSavedAssetIn(Folder, TEXT("MyAction"));
			Sandbox->CreateSavedAssetIn(Folder, TEXT("OtherAsset"));
			FAssetSearchFilter SearchFilter;
			SearchFilter.FolderPath = Folder;
			SearchFilter.Name = TEXT("action");
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Pending(UAssetToolset::FindAssets(SearchFilter));
			FindAssetsThen(Pending, [this, Pending, Folder]()
			{
				TestTrue(TEXT("matches MyAction"), Pending->Value.Contains(Folder / TEXT("MyAction.MyAction")));
				TestFalse(TEXT("excludes OtherAsset"), Pending->Value.Contains(Folder / TEXT("OtherAsset.OtherAsset")));
			});
		});

		It(TEXT("filters by asset type"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FindType"));
			Sandbox->CreateSavedAssetIn(Folder, TEXT("Saved"));
			FAssetSearchFilter SearchFilter;
			SearchFilter.FolderPath = Folder;
			SearchFilter.AssetType = UAssetToolsetTestAsset::StaticClass();
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Pending(UAssetToolset::FindAssets(SearchFilter));
			FindAssetsThen(Pending, [this, Pending, Folder]()
			{
				TestTrue(TEXT("found saved asset by type"), Pending->Value.Contains(Folder / TEXT("Saved.Saved")));
			});
		});

		It(TEXT("filters by whether packages are saved editor-only, and unset returns both"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FindEditorOnly"));
			UAssetToolsetTestAsset* EditorOnlyAsset = Sandbox->CreateAssetIn(Folder, TEXT("EditorOnlyAsset"));
			EditorOnlyAsset->GetPackage()->SetPackageFlags(PKG_EditorOnly);
			UAssetToolset::SaveAsset(Folder / TEXT("EditorOnlyAsset"));
			Sandbox->CreateSavedAssetIn(Folder, TEXT("GameAsset"));
			IAssetRegistry::Get()->ScanPathsSynchronous({Folder}, true);

			FAssetSearchFilter UnsetFilter;
			UnsetFilter.FolderPath = Folder;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> UnsetPending(UAssetToolset::FindAssets(UnsetFilter));

			FAssetSearchFilter EditorOnlyFilter = UnsetFilter;
			EditorOnlyFilter.bEditorOnly = true;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> EditorOnlyPending(UAssetToolset::FindAssets(EditorOnlyFilter));

			FAssetSearchFilter GameFilter = UnsetFilter;
			GameFilter.bEditorOnly = false;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> GamePending(UAssetToolset::FindAssets(GameFilter));

			FindAssetsThen({UnsetPending, EditorOnlyPending, GamePending}, [this, UnsetPending, EditorOnlyPending, GamePending, Folder]()
			{
				const FString EditorOnlyPath = Folder / TEXT("EditorOnlyAsset.EditorOnlyAsset");
				const FString GamePath = Folder / TEXT("GameAsset.GameAsset");
				TestTrue(TEXT("unset finds the editor-only asset"), UnsetPending->Value.Contains(EditorOnlyPath));
				TestTrue(TEXT("unset finds the game asset"), UnsetPending->Value.Contains(GamePath));
				TestEqual(TEXT("true finds only the editor-only asset"), EditorOnlyPending->Value, TArray<FString>({ EditorOnlyPath }));
				TestEqual(TEXT("false finds only the game asset"), GamePending->Value, TArray<FString>({ GamePath }));
			});
		});

		It(TEXT("excludes an unsaved in-memory asset"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FindUnsaved"));
			Sandbox->CreateAssetIn(Folder, TEXT("Unsaved"));
			FAssetSearchFilter SearchFilter;
			SearchFilter.FolderPath = Folder;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Pending(UAssetToolset::FindAssets(SearchFilter));
			FindAssetsThen(Pending, [this, Pending, Folder]()
			{
				TestFalse(TEXT("unsaved asset not found"), Pending->Value.Contains(Folder / TEXT("Unsaved.Unsaved")));
			});
		});

		It(TEXT("caps results at MaxResults, and 0 means unlimited"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FindMax"));
			for (int32 Index = 0; Index < 3; ++Index)
			{
				Sandbox->CreateSavedAssetIn(Folder, FString::Printf(TEXT("Item%d"), Index));
			}
			FAssetSearchFilter CappedFilter;
			CappedFilter.FolderPath = Folder;
			CappedFilter.MaxResults = 2;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> CappedPending(UAssetToolset::FindAssets(CappedFilter));
			FAssetSearchFilter UncappedFilter;
			UncappedFilter.FolderPath = Folder;
			UncappedFilter.MaxResults = 0;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> UncappedPending(UAssetToolset::FindAssets(UncappedFilter));
			FindAssetsThen({CappedPending, UncappedPending}, [this, CappedPending, UncappedPending]()
			{
				TestEqual(TEXT("capped at 2"), CappedPending->Value.Num(), 2);
				TestEqual(TEXT("uncapped returns all 3"), UncappedPending->Value.Num(), 3);
			});
		});

		It(TEXT("rejects a negative MaxResults"), [this]()
		{
			FAssetSearchFilter NegativeFilter;
			NegativeFilter.MaxResults = -1;
			UToolCallAsyncResultAssetPaths* Result = UAssetToolset::FindAssets(NegativeFilter);
			if (!TestNotNull(TEXT("Result"), Result))
			{
				return;
			}
			// Validation runs before the registry scan is launched, so this completes synchronously.
			TestTrue(TEXT("Complete"), Result->bIsComplete);
			TestTrue(TEXT("rejected"), Result->Error.Contains(TEXT("MaxResults")));
		});

		It(TEXT("raises for a path that does not map to a content root"), [this]()
		{
			FAssetSearchFilter UnmountedFilter;
			UnmountedFilter.FolderPath = TEXT("/NotAMount");
			// DoesDirectoryExist logs a real engine error for a path that fails to map to any root.
			ExpectFolderReportedMissing(UnmountedFilter, TEXT("does not map to a root"));
		});

		It(TEXT("raises for a missing folder under a valid root"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FindMissing"));
			FAssetSearchFilter MissingFilter;
			MissingFilter.FolderPath = Folder / TEXT("NotThere") + TEXT("/");
			ExpectFolderReportedMissing(MissingFilter);
		});

		It(TEXT("excludes an asset the visibility permission list would hide"), [this]()
		{
			const FString ParentFolder = Sandbox->UniqueSubfolder(TEXT("FindHidden"));
			const FString HiddenFolder = ParentFolder / TEXT("Hidden");
			Sandbox->CreateSavedAssetIn(HiddenFolder, TEXT("Hideable"));

			TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
			const FName TestOwner = TEXT("AssetToolsetSpecFindAssetsHiddenTest");
			// Visibility is folder-granularity only; HiddenFolder holds only this one asset, so
			// denying the folder has the same effect as denying just this asset. The parent stays
			// visible so the search reaches the registry and the per-asset filter does the hiding.
			FolderPermissions->AddDenyListItem(TestOwner, HiddenFolder);

			FAssetSearchFilter HiddenFilter;
			HiddenFilter.FolderPath = HiddenFolder;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> HiddenPending(UAssetToolset::FindAssets(HiddenFilter));

			FAssetSearchFilter SearchFilter;
			SearchFilter.FolderPath = ParentFolder;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Pending(UAssetToolset::FindAssets(SearchFilter));
			FindAssetsThen({HiddenPending, Pending}, [this, HiddenPending, Pending, HiddenFolder, TestOwner]()
			{
				// Kept registered until the scan actually runs, not just for the duration of the
				// synchronous part of this test.
				ON_SCOPE_EXIT { IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(TestOwner); };
				TestTrue(TEXT("hidden folder with nothing visible reported missing"),
					HiddenPending->Error.Contains(TEXT("does not exist")));
				TestFalse(TEXT("hidden asset omitted"), Pending->Value.Contains(HiddenFolder / TEXT("Hideable.Hideable")));
			});
		});

		It(TEXT("searches a hidden folder that still holds visible assets"), [this]()
		{
			const FString HiddenFolder = Sandbox->UniqueSubfolder(TEXT("FindHiddenParent"));
			const FString ExposedFolder = HiddenFolder / TEXT("Exposed");
			Sandbox->CreateSavedAssetIn(ExposedFolder, TEXT("ExposedAsset"));

			const FName TestOwner = TEXT("AssetToolsetSpecFindAssetsExposedTest");
			// Allowing only the subfolder hides the parent folder but not the asset.
			IAssetTools::Get().GetFolderPermissionList()->AddAllowListItem(TestOwner, ExposedFolder);

			FAssetSearchFilter HiddenFilter;
			HiddenFilter.FolderPath = HiddenFolder;
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Pending(UAssetToolset::FindAssets(HiddenFilter));
			FindAssetsThen(Pending, [this, Pending, ExposedFolder, TestOwner]()
			{
				ON_SCOPE_EXIT { IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(TestOwner); };
				TestTrue(TEXT("no error"), Pending->Error.IsEmpty());
				TestTrue(TEXT("visible asset found"), Pending->Value.Contains(ExposedFolder / TEXT("ExposedAsset.ExposedAsset")));
			});
		});

		It(TEXT("tags filter matches a DataTable's RowStructure tag, excludes a plain DataAsset, and excludes a wrong tag value"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FindTags"));
			UDataTable* Table = Sandbox->CreateDataTable(Folder, TEXT("TestTable"));
			Sandbox->CreateAssetIn(Folder, TEXT("TestAction"));
			const FString TablePath = Folder / TEXT("TestTable");
			const FString ActionPath = Folder / TEXT("TestAction");
			UAssetToolset::SaveAsset(TablePath);
			UAssetToolset::SaveAsset(ActionPath);
			IAssetRegistry& Registry = *IAssetRegistry::Get();
			Registry.ScanPathsSynchronous({Folder}, true);

			const TMap<FString, FString> TableTags = UAssetToolset::GetAssetTags(TablePath);
			const FString* RowStructureValue = TableTags.Find(TEXT("RowStructure"));
			if (!TestNotNull(TEXT("DataTable has a RowStructure tag"), RowStructureValue))
			{
				return;
			}

			FAssetSearchFilter TagFilter;
			TagFilter.FolderPath = Folder;
			TagFilter.Tags.Add(FAssetTagFilter{TEXT("RowStructure"), *RowStructureValue});
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Pending(UAssetToolset::FindAssets(TagFilter));

			FAssetSearchFilter WrongValueFilter;
			WrongValueFilter.FolderPath = Folder;
			WrongValueFilter.Tags.Add(FAssetTagFilter{TEXT("RowStructure"), *RowStructureValue + TEXT("_wrong")});
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> WrongValuePending(UAssetToolset::FindAssets(WrongValueFilter));

			FindAssetsThen({Pending, WrongValuePending}, [this, Pending, WrongValuePending, TablePath, ActionPath]()
			{
				TestTrue(TEXT("matches the DataTable"), Pending->Value.Contains(TablePath + TEXT(".TestTable")));
				TestFalse(TEXT("excludes the plain DataAsset"), Pending->Value.Contains(ActionPath + TEXT(".TestAction")));
				TestFalse(TEXT("excludes the DataTable when queried with the wrong tag value"),
					WrongValuePending->Value.Contains(TablePath + TEXT(".TestTable")));
			});
		});

		It(TEXT("tags filter requires every requested tag, not just one of them"), [this]()
		{
			// Two DataTables built from different row structs, so each has a real, distinct
			// RowStructure registry tag - no single table can match both.
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FindTagsAnd"));
			UDataTable* TableA = Sandbox->CreateDataTable(Folder, TEXT("TableA"), FTableRowBase::StaticStruct());
			UDataTable* TableB = Sandbox->CreateDataTable(Folder, TEXT("TableB"), FDataTableToolsetTestRow::StaticStruct());
			const FString TableAPath = Folder / TEXT("TableA");
			const FString TableBPath = Folder / TEXT("TableB");
			UAssetToolset::SaveAsset(TableAPath);
			UAssetToolset::SaveAsset(TableBPath);
			IAssetRegistry& Registry = *IAssetRegistry::Get();
			Registry.ScanPathsSynchronous({Folder}, true);

			const TMap<FString, FString> TagsA = UAssetToolset::GetAssetTags(TableAPath);
			const TMap<FString, FString> TagsB = UAssetToolset::GetAssetTags(TableBPath);
			const FString* ValueA = TagsA.Find(TEXT("RowStructure"));
			const FString* ValueB = TagsB.Find(TEXT("RowStructure"));
			if (!TestNotNull(TEXT("TableA has a RowStructure tag"), ValueA) ||
				!TestNotNull(TEXT("TableB has a RowStructure tag"), ValueB))
			{
				return;
			}

			FAssetSearchFilter BothTagsFilter;
			BothTagsFilter.FolderPath = Folder;
			BothTagsFilter.Tags.Add(FAssetTagFilter{TEXT("RowStructure"), *ValueA});
			BothTagsFilter.Tags.Add(FAssetTagFilter{TEXT("RowStructure"), *ValueB});
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Pending(UAssetToolset::FindAssets(BothTagsFilter));

			FindAssetsThen(Pending, [this, Pending, TableAPath, TableBPath]()
			{
				TestFalse(TEXT("excludes TableA, which only matches one of the two requested tags"),
					Pending->Value.Contains(TableAPath + TEXT(".TableA")));
				TestFalse(TEXT("excludes TableB, which only matches one of the two requested tags"),
					Pending->Value.Contains(TableBPath + TEXT(".TableB")));
			});
		});

		It(TEXT("tags filter excludes an asset missing a requested tag, even when the filter value is empty"), [this]()
		{
			// The real tag must come first: only Filter.Tags[0] reaches ARFilter, so an absent-only
			// tag would short-circuit the registry query before the presence check below ever runs.
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FindTagsMissingSecond"));
			UDataTable* Table = Sandbox->CreateDataTable(Folder, TEXT("TestTable"));
			const FString TablePath = Folder / TEXT("TestTable");
			UAssetToolset::SaveAsset(TablePath);
			IAssetRegistry& Registry = *IAssetRegistry::Get();
			Registry.ScanPathsSynchronous({Folder}, true);

			const TMap<FString, FString> Tags = UAssetToolset::GetAssetTags(TablePath);
			const FString* RowStructureValue = Tags.Find(TEXT("RowStructure"));
			if (!TestNotNull(TEXT("DataTable has a RowStructure tag"), RowStructureValue))
			{
				return;
			}

			FAssetSearchFilter EmptyValueFilter;
			EmptyValueFilter.FolderPath = Folder;
			EmptyValueFilter.Tags.Add(FAssetTagFilter{TEXT("RowStructure"), *RowStructureValue});
			EmptyValueFilter.Tags.Add(FAssetTagFilter{TEXT("NoSuchTag"), TEXT("")});
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Pending(UAssetToolset::FindAssets(EmptyValueFilter));

			FindAssetsThen(Pending, [this, Pending, TablePath]()
			{
				TestFalse(TEXT("excludes the table, which lacks the second requested tag"),
					Pending->Value.Contains(TablePath + TEXT(".TestTable")));
			});
		});

		It(TEXT("tags filter ignores an empty-key entry rather than letting it null out the whole search"), [this]()
		{
			// Only the first tag is passed to ARFilter (see StartQuery) to narrow the registry
			// query; an empty key there would query for a tag no real asset can have, discarding
			// legitimate matches for a real tag later in the list. Empty-key entries must be
			// stripped before that happens, not just before the final AND check.
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("FindTagsEmptyKeyFirst"));
			UDataTable* Table = Sandbox->CreateDataTable(Folder, TEXT("TestTable"));
			const FString TablePath = Folder / TEXT("TestTable");
			UAssetToolset::SaveAsset(TablePath);
			IAssetRegistry& Registry = *IAssetRegistry::Get();
			Registry.ScanPathsSynchronous({Folder}, true);

			const TMap<FString, FString> Tags = UAssetToolset::GetAssetTags(TablePath);
			const FString* RowStructureValue = Tags.Find(TEXT("RowStructure"));
			if (!TestNotNull(TEXT("DataTable has a RowStructure tag"), RowStructureValue))
			{
				return;
			}

			FAssetSearchFilter FilterWithEmptyKeyFirst;
			FilterWithEmptyKeyFirst.FolderPath = Folder;
			FilterWithEmptyKeyFirst.Tags.Add(FAssetTagFilter{TEXT(""), TEXT("")});
			FilterWithEmptyKeyFirst.Tags.Add(FAssetTagFilter{TEXT("RowStructure"), *RowStructureValue});
			TStrongObjectPtr<UToolCallAsyncResultAssetPaths> Pending(UAssetToolset::FindAssets(FilterWithEmptyKeyFirst));

			FindAssetsThen(Pending, [this, Pending, TablePath]()
			{
				TestTrue(TEXT("still matches the DataTable via the real, second tag"),
					Pending->Value.Contains(TablePath + TEXT(".TestTable")));
			});
		});
	});

	Describe(TEXT("ValidateAssets"), [this]()
	{
		It(TEXT("raises for a real folder, not just a missing path"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("ValidateFolder"));
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::ValidateAssets({Folder});
			});
			TestFalse(TEXT("rejected"), Error.IsEmpty());
		});

		It(TEXT("checks a real asset without raising"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("ValidateAsset"));
			Sandbox->CreateAssetIn(Folder, TEXT("Solo"));
			UAssetToolset::SaveAsset(Folder / TEXT("Solo"));
			IAssetRegistry& Registry = *IAssetRegistry::Get();
			Registry.ScanPathsSynchronous({Folder}, true);

			UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
			FAssetValidationResult Result;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				Result = UAssetToolset::ValidateAssets({Folder / TEXT("Solo")});
			});
			TestTrue(TEXT("no error"), ExceptionHandler.GetException().IsEmpty());
			TestEqual(TEXT("one asset checked"), Result.NumChecked, 1);
		});
	});

	Describe(TEXT("Tags"), [this]()
	{
		It(TEXT("GetAssetTags raises for a non-existent asset"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::GetAssetTags(TEXT("/Game/AssetToolsetSpecDoesNotExist/Fake"));
			});
			TestFalse(TEXT("rejected"), Error.IsEmpty());
		});

		It(TEXT("GetAssetTags rejects a folder path"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("TagsFolder"));
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::GetAssetTags(Folder);
			});
			TestFalse(TEXT("rejected"), Error.IsEmpty());
		});

		It(TEXT("sets and gets metadata tags"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("MetaSetGet"));
			Sandbox->CreateAssetIn(Folder, TEXT("Solo"));
			const FString Path = Folder / TEXT("Solo");
			TArray<FAssetTagFilter> SetTags;
			SetTags.Add(FAssetTagFilter{TEXT("TagA"), TEXT("value_a")});
			SetTags.Add(FAssetTagFilter{TEXT("TagB"), TEXT("value_b")});
			UAssetToolset::UpdateMetadataTags(Path, SetTags, {});
			const TMap<FString, FString> Tags = UAssetToolset::GetMetadataTags(Path);
			const FString* A = Tags.Find(TEXT("TagA"));
			const FString* B = Tags.Find(TEXT("TagB"));
			if (TestNotNull(TEXT("TagA present"), A))
			{
				TestEqual(TEXT("TagA value"), *A, FString(TEXT("value_a")));
			}
			if (TestNotNull(TEXT("TagB present"), B))
			{
				TestEqual(TEXT("TagB value"), *B, FString(TEXT("value_b")));
			}
		});

		It(TEXT("removes metadata tags; removing a missing tag is a no-op"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("MetaRemove"));
			Sandbox->CreateAssetIn(Folder, TEXT("Solo"));
			const FString Path = Folder / TEXT("Solo");
			TArray<FAssetTagFilter> SetTags;
			SetTags.Add(FAssetTagFilter{TEXT("TagA"), TEXT("value_a")});
			SetTags.Add(FAssetTagFilter{TEXT("TagB"), TEXT("value_b")});
			UAssetToolset::UpdateMetadataTags(Path, SetTags, {});
			UAssetToolset::UpdateMetadataTags(Path, {}, TArray<FString>{TEXT("TagA"), TEXT("TagC")});
			const TMap<FString, FString> Tags = UAssetToolset::GetMetadataTags(Path);
			TestFalse(TEXT("TagA removed"), Tags.Contains(TEXT("TagA")));
			TestTrue(TEXT("TagB preserved"), Tags.Contains(TEXT("TagB")));
		});

		It(TEXT("GetMetadataTags raises for a non-existent asset"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::GetMetadataTags(TEXT("/Game/AssetToolsetSpecDoesNotExist/Fake"));
			});
			TestFalse(TEXT("rejected"), Error.IsEmpty());
		});

		It(TEXT("UpdateMetadataTags rejects a path outside the project's valid asset roots"), [this]()
		{
			TArray<FAssetTagFilter> SetTags;
			SetTags.Add(FAssetTagFilter{TEXT("Tag"), TEXT("value")});
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::UpdateMetadataTags(TEXT("/NotAMount/Escaped"), SetTags, {});
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("is outside this project")));
		});

		It(TEXT("UpdateMetadataTags raises for a plain non-existent (in-bounds) asset"), [this]()
		{
			TArray<FAssetTagFilter> SetTags;
			SetTags.Add(FAssetTagFilter{TEXT("MyTag"), TEXT("value")});
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::UpdateMetadataTags(TEXT("/Game/AssetToolsetSpecDoesNotExist/Fake"), SetTags, {});
			});
			TestFalse(TEXT("rejected"), Error.IsEmpty());
		});

		It(TEXT("round-trips User Asset Tags: add, list, remove"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("UserTags"));
			Sandbox->CreateAssetIn(Folder, TEXT("Solo"));
			const FString Path = Folder / TEXT("Solo");
			UAssetToolset::AddUserAssetTags(Path, {TEXT("Alpha"), TEXT("Beta")});
			TArray<FString> Tags = UAssetToolset::GetUserAssetTags(Path);
			TestTrue(TEXT("has Alpha"), Tags.Contains(TEXT("Alpha")));
			TestTrue(TEXT("has Beta"), Tags.Contains(TEXT("Beta")));

			UAssetToolset::RemoveUserAssetTags(Path, {TEXT("Alpha")});
			Tags = UAssetToolset::GetUserAssetTags(Path);
			TestFalse(TEXT("Alpha removed"), Tags.Contains(TEXT("Alpha")));
			TestTrue(TEXT("Beta preserved"), Tags.Contains(TEXT("Beta")));
		});

		It(TEXT("AddUserAssetTags rejects a path outside the project's valid asset roots"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::AddUserAssetTags(TEXT("/NotAMount/Escaped"), {TEXT("Tag")});
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("is outside this project")));
		});

		It(TEXT("RemoveUserAssetTags rejects a path outside the project's valid asset roots"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::RemoveUserAssetTags(TEXT("/NotAMount/Escaped"), {TEXT("Tag")});
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("is outside this project")));
		});
	});

	Describe(TEXT("GetAssetClass"), [this]()
	{
		It(TEXT("returns the native class name for non-Blueprint assets"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("ClassNative"));
			Sandbox->CreateAssetIn(Folder, TEXT("Solo"));
			TestEqual(TEXT("native class"),
				UAssetToolset::GetAssetClass(Folder / TEXT("Solo")), FString(TEXT("AssetToolsetTestAsset")));
		});

		It(TEXT("returns the generated class name (Name_C) for Blueprint assets"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("ClassBlueprint"));
			Sandbox->CreateBlueprint(Folder, TEXT("TestBP"));
			const FString Path = Folder / TEXT("TestBP");
			UAssetToolset::SaveAsset(Path);
			IAssetRegistry& Registry = *IAssetRegistry::Get();
			Registry.ScanPathsSynchronous({Folder}, true);
			TestEqual(TEXT("generated class"), UAssetToolset::GetAssetClass(Path), FString(TEXT("TestBP_C")));
		});

		It(TEXT("raises for a non-existent asset"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::GetAssetClass(TEXT("/Game/AssetToolsetSpecDoesNotExist/Fake"));
			});
			TestFalse(TEXT("rejected"), Error.IsEmpty());
		});

		It(TEXT("raises for a real folder, not just a missing path"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("ClassFolder"));
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::GetAssetClass(Folder);
			});
			TestFalse(TEXT("rejected"), Error.IsEmpty());
		});
	});

	Describe(TEXT("Load / Save / IsDirty / Reload"), [this]()
	{
		It(TEXT("loads an asset"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("LoadBasic"));
			UAssetToolsetTestAsset* Asset = Sandbox->CreateAssetIn(Folder, TEXT("Solo"));
			TestEqual(TEXT("same object"), UAssetToolset::LoadAsset(Folder / TEXT("Solo")), Cast<UObject>(Asset));
		});

		It(TEXT("LoadAsset raises for a real folder, not just a missing path"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("LoadFolder"));
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::LoadAsset(Folder);
			});
			TestFalse(TEXT("rejected"), Error.IsEmpty());
		});

		It(TEXT("LoadAsset raises rather than crashing when the object name doesn't match the package's actual asset"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("LoadTypo"));
			Sandbox->CreateSavedAssetIn(Folder, TEXT("Solo"));
			// The package exists and RequireValidPath's existence check only looks at the package
			// path (ToPackagePath strips everything from the dot onward), so a typo'd object name
			// after the dot must still be caught here rather than reaching LoadAsset unchecked.
			const FString WrongObjectName = Folder / TEXT("Solo.NotSolo");
			// UEditorAssetSubsystem::LoadAsset itself logs an Error-severity line when it can't
			// resolve the object name, ahead of our own RaiseScriptError.
			AddExpectedErrorPlain(TEXT("could not be found in the Asset Registry"), EAutomationExpectedErrorFlags::Contains, 1);
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::LoadAsset(WrongObjectName);
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("Could not load asset")));
		});

		It(TEXT("saves a dirty asset, then reports it as no longer dirty"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("SaveBasic"));
			UAssetToolsetTestAsset* Asset = Sandbox->CreateAssetIn(Folder, TEXT("Solo"));
			const FString Path = Folder / TEXT("Solo");
			Asset->GetPackage()->SetDirtyFlag(true);
			UAssetToolset::SaveAsset(Path);
			TestFalse(TEXT("clean after save"), UAssetToolset::IsDirty(Path));
			TestTrue(TEXT("uasset written to disk"),
				IFileManager::Get().FileExists(*AssetToolsetTest::OnDiskPathFor(Path)));
		});

		It(TEXT("succeeds without raising when saving an asset with no unsaved changes"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("SaveClean"));
			Sandbox->CreateAssetIn(Folder, TEXT("Solo"));
			const FString Path = Folder / TEXT("Solo");
			UAssetToolset::SaveAsset(Path);
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::SaveAsset(Path);
			});
			TestTrue(TEXT("no error"), Error.IsEmpty());
			TestFalse(TEXT("still clean"), UAssetToolset::IsDirty(Path));
		});

		It(TEXT("SaveAsset rejects a path outside the project's valid asset roots"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::SaveAsset(TEXT("/NotAMount/Escaped"));
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("is outside this project")));
		});

		It(TEXT("reports an asset that exists only in memory as dirty"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("DirtyNeverSaved"));
			Sandbox->CreateAssetIn(Folder, TEXT("Solo"));
			const FString Path = Folder / TEXT("Solo");
			TestTrue(TEXT("dirty before first save"), UAssetToolset::IsDirty(Path));
			UAssetToolset::SaveAsset(Path);
			TestFalse(TEXT("clean after save"), UAssetToolset::IsDirty(Path));
		});

		It(TEXT("reload discards unsaved in-memory changes"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("Reload"));
			UAssetToolsetTestAsset* Asset = Sandbox->CreateAssetIn(Folder, TEXT("Solo"));
			const FString Path = Folder / TEXT("Solo");
			UAssetToolset::SaveAsset(Path);

			Asset->Modify();
			Asset->bFlag = true;
			Asset->GetPackage()->SetDirtyFlag(true);
			TestTrue(TEXT("dirty after in-memory edit"), UAssetToolset::IsDirty(Path));

			UObject* Reloaded = UAssetToolset::ReloadAsset(Path);
			UAssetToolsetTestAsset* ReloadedAsset = Cast<UAssetToolsetTestAsset>(Reloaded);
			if (TestNotNull(TEXT("reloaded"), ReloadedAsset))
			{
				TestFalse(TEXT("flag reverted"), ReloadedAsset->bFlag);
			}
			TestFalse(TEXT("clean after reload"), UAssetToolset::IsDirty(Path));
		});

		It(TEXT("ReloadAsset raises when the asset does not exist"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("ReloadMissing"));
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::ReloadAsset(Folder / TEXT("Nonexistent"));
			});
			TestFalse(TEXT("rejected"), Error.IsEmpty());
		});
	});

	Describe(TEXT("GetReferencers / GetDependencies"), [this]()
	{
		It(TEXT("both directions are consistent for a real reference"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("RefConsistent"));
			FReferenceGraph Graph =
				MakeSavedReferenceGraph(Folder, TEXT("Target"), TEXT("Referencer"));

			const FString TargetObj = Graph.TargetPath + TEXT(".Target");
			const FString ReferencerObj = Graph.ReferencerPath + TEXT(".Referencer");

			const TArray<FString> Referencers = UAssetToolset::GetReferencers(Graph.TargetPath);
			TestTrue(TEXT("Referencer references Target"), Referencers.Contains(ReferencerObj));

			const TArray<FString> Dependencies = UAssetToolset::GetDependencies(Graph.ReferencerPath);
			TestTrue(TEXT("Referencer depends on Target"), Dependencies.Contains(TargetObj));
		});

		It(TEXT("both are empty for a freshly created, unsaved asset"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("RefEmpty"));
			Sandbox->CreateAssetIn(Folder, TEXT("Solo"));
			const FString ObjPath = Folder / TEXT("Solo.Solo");
			TestEqual(TEXT("no referencers"), UAssetToolset::GetReferencers(ObjPath).Num(), 0);
			TestEqual(TEXT("no dependencies"), UAssetToolset::GetDependencies(ObjPath).Num(), 0);
		});

		It(TEXT("both raise for a non-existent asset"), [this]()
		{
			FString Error = CaptureError([&]()
			{
				UAssetToolset::GetReferencers(TEXT("/Game/AssetToolsetSpecDoesNotExist/Fake"));
			});
			TestFalse(TEXT("GetReferencers rejected"), Error.IsEmpty());

			Error = CaptureError([&]()
			{
				UAssetToolset::GetDependencies(TEXT("/Game/AssetToolsetSpecDoesNotExist/Fake"));
			});
			TestFalse(TEXT("GetDependencies rejected"), Error.IsEmpty());
		});

		It(TEXT("both raise for a real folder, not just a missing path"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("RefFolder"));
			FString Error = CaptureError([&]()
			{
				UAssetToolset::GetReferencers(Folder);
			});
			TestFalse(TEXT("GetReferencers rejected"), Error.IsEmpty());

			Error = CaptureError([&]()
			{
				UAssetToolset::GetDependencies(Folder);
			});
			TestFalse(TEXT("GetDependencies rejected"), Error.IsEmpty());
		});

		It(TEXT("GetReferencers raises cleanly for a nonexistent trailing-slash path"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UAssetToolset::GetReferencers(TEXT("/Game/AssetToolsetSpecNoSuchFolder/"));
			});
			TestFalse(TEXT("rejected"), Error.IsEmpty());
		});

		It(TEXT("treats an invisible queried asset as nonexistent"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("RefInvisibleSelf"));
			Sandbox->CreateAssetIn(Folder, TEXT("Solo"));
			const FString Path = Folder / TEXT("Solo");

			TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
			const FName TestOwner = TEXT("AssetToolsetSpecRefInvisibleSelfTest");
			// Visibility is folder-granularity only; Folder holds only this one asset, so denying
			// the folder has the same effect as denying just this asset.
			FolderPermissions->AddDenyListItem(TestOwner, Folder);
			ON_SCOPE_EXIT { FolderPermissions->UnregisterOwner(TestOwner); };

			const FString Error = CaptureError([&]()
			{
				UAssetToolset::GetReferencers(Path);
			});
			TestTrue(TEXT("rejected"), Error.Contains(TEXT("does not exist")));
		});

		It(TEXT("excludes a referencer that itself is not visible"), [this]()
		{
			const FString Folder = Sandbox->UniqueSubfolder(TEXT("RefInvisibleOther"));
			FReferenceGraph Graph =
				MakeSavedReferenceGraph(Folder, TEXT("Target"), TEXT("Referencer"));
			const FString ReferencerObj = Graph.ReferencerPath + TEXT(".Referencer");

			TestTrue(TEXT("visible before deny"), UAssetToolset::GetReferencers(Graph.TargetPath).Contains(ReferencerObj));

			TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
			const FName TestOwner = TEXT("AssetToolsetSpecRefInvisibleOtherTest");
			// Visibility is folder-granularity only (IAssetTools::IsAssetVisible only ever consults
			// the asset's containing folder), so deny the referencer's own dedicated folder rather
			// than its full asset path - and MakeSavedReferenceGraph put Target in a separate
			// folder precisely so this doesn't also hide Target.
			FolderPermissions->AddDenyListItem(TestOwner, Graph.ReferencerFolder);
			ON_SCOPE_EXIT { FolderPermissions->UnregisterOwner(TestOwner); };

			TestFalse(TEXT("hidden referencer omitted"),
				UAssetToolset::GetReferencers(Graph.TargetPath).Contains(ReferencerObj));
		});
	});

	Describe(TEXT("GetAssetContentRoots"), [this]()
	{
		It(TEXT("includes /Game/ and every visible enabled plugin's content path"), [this]()
		{
			const TArray<FString> Roots = UAssetToolset::GetAssetContentRoots();
			TestTrue(TEXT("includes /Game/"), Roots.Contains(TEXT("/Game/")));

			const TArray<FString> PluginPaths = UToolsetLibrary::GetPluginContentPaths(/*bIncludeEngine=*/true);
			for (const FString& PluginPath : PluginPaths)
			{
				if (UToolsetLibrary::IsPathVisible(PluginPath))
				{
					TestTrue(FString::Printf(TEXT("includes visible plugin content path %s"), *PluginPath),
						Roots.Contains(PluginPath));
				}
			}
		});

		It(TEXT("the contains filter narrows to a case-insensitive substring match"), [this]()
		{
			const TArray<FString> AllRoots = UAssetToolset::GetAssetContentRoots();
			const FString* Target = AllRoots.FindByPredicate(
				[](const FString& Root) { return Root != TEXT("/Game/"); });
			if (!TestNotNull(TEXT("a second root exists"), Target))
			{
				return;
			}
			FString Needle = *Target;
			if (Needle.StartsWith(TEXT("/")))
			{
				Needle.RightChopInline(1);
			}
			if (Needle.EndsWith(TEXT("/")))
			{
				Needle.LeftChopInline(1);
			}
			const TArray<FString> Filtered = UAssetToolset::GetAssetContentRoots(Needle.ToUpper());
			TestTrue(TEXT("target root present"), Filtered.Contains(*Target));
		});

		It(TEXT("a contains filter matching nothing returns an empty list"), [this]()
		{
			TestEqual(TEXT("empty"), UAssetToolset::GetAssetContentRoots(TEXT("NoSuchPluginXYZ")).Num(), 0);
		});

		It(TEXT("the writable filter includes /Game/ in an unrestricted project"), [this]()
		{
			TestTrue(TEXT("includes /Game/"),
				UAssetToolset::GetAssetContentRoots(TEXT(""), true).Contains(TEXT("/Game/")));
		});

		It(TEXT("the writable filter excludes a root the writable-folder permission list denies"), [this]()
		{
			const TArray<FString> AllRoots = UAssetToolset::GetAssetContentRoots();
			const FString* Target = AllRoots.FindByPredicate(
				[](const FString& Root) { return Root != TEXT("/Game/"); });
			if (!TestNotNull(TEXT("a second root exists"), Target))
			{
				return;
			}
			TSharedRef<FPathPermissionList>& WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			const FName TestOwner = TEXT("AssetToolsetSpecWritableRootsTest");
			WritableFolders->AddDenyListItem(TestOwner, *Target);
			ON_SCOPE_EXIT { WritableFolders->UnregisterOwner(TestOwner); };

			TestTrue(TEXT("present without the writable filter"), UAssetToolset::GetAssetContentRoots().Contains(*Target));
			TestFalse(TEXT("excluded with the writable filter"),
				UAssetToolset::GetAssetContentRoots(TEXT(""), true).Contains(*Target));
		});
	});

	Describe(TEXT("GetVirtualPaths"), [this]()
	{
		It(TEXT("converts a list of paths, defaulting to identity when no virtual mapping applies"), [this]()
		{
			const TArray<FString> Input = {TEXT("/Game/Foo"), TEXT("/Game/Bar")};
			const TArray<FString> Result = UAssetToolset::GetVirtualPaths(Input);
			TestEqual(TEXT("same count"), Result.Num(), Input.Num());
		});
	});

	Describe(TEXT("ToPackagePath (UE::ToolsetRegistry::AssetHelpers)"), [this]()
	{
		It(TEXT("normalizes full object paths to package paths"), [this]()
		{
			TestEqual(TEXT("object path"),
				UE::ToolsetRegistry::ToPackagePath(TEXT("/Game/Foo/Bar.Bar")), FString(TEXT("/Game/Foo/Bar")));
			TestEqual(TEXT("already a package path"),
				UE::ToolsetRegistry::ToPackagePath(TEXT("/Game/Foo/Bar")), FString(TEXT("/Game/Foo/Bar")));
			TestEqual(TEXT("script path"),
				UE::ToolsetRegistry::ToPackagePath(TEXT("/Script/Engine.InputAction")), FString(TEXT("/Script/Engine")));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
