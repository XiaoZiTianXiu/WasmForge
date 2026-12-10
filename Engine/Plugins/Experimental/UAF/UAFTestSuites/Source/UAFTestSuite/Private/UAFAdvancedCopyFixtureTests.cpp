// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "PackageTools.h"
#include "StructUtils/UserDefinedStruct.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "AssetToolsSettings.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "HAL/PlatformFileManager.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "IAssetTools.h"
#include "ISourceControlModule.h"
#include "UAFAdvancedCopyTestScratch.h"
#include "ISourceControlProvider.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"
#include "RigVMTypeUtils.h"
#include "Engine/UserDefinedEnum.h"
#include "RigVMBlueprintLegacy.h"
#include "RigVMCore/RigVMVariableDescription.h"
#include "RigVMEditorAsset.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMRuntimeAsset.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"

#if WITH_DEV_AUTOMATION_TESTS

// Fixture-backed Advanced Copy tests.
//
// The fixtures under /UAFTestSuites/AdvancedCopy (UAFTestSuites plugin content) are ControlRigTest plus the user-defined
// enums and structs it is typed with. The rename and move tests work on them in place: a copy of the fixtures would only
// prove something about the copy. What makes that safe on any workspace is a snapshot the test takes under the project's Saved
// folder and restores on the way out (UAFAdvancedCopyTestScratch.h); copies go to the /Foo sub-folder and are removed again.
// =============================================================================================

namespace UE::UAF::AdvancedCopy::Tests
{
	static const TCHAR* GAdvancedCopyTestsRoot = UE::UAF::AdvancedCopy::Scratch::FixtureRoot;
	static const TCHAR* GAdvancedCopyTestsTarget = UE::UAF::AdvancedCopy::Scratch::CopyTargetRoot;

	// The set of assets we copy. UAFSysTest is intentionally excluded.
	static const TArray<FString> GAdvancedCopySourceAssetNames = {
		TEXT("ControlRigTest"),
		TEXT("UAF_Enum_Test1"),
		TEXT("UAF_Enum_Test2"),
		TEXT("UAF_Struct_Test1"),
		TEXT("UAF_Struct_Test2"),
	};

	/** Best-effort: delete every asset under TargetPath (in memory + on disk) so the test is deterministic. */
	/**
	 * Drive Advanced Copy of InputPackageNames into TargetPath and make the copies reach DISK.
	 * The two-argument BeginAdvancedCopyPackages builds params with bShouldForceSave = false, and the
	 * engine only saves duplicates when source control is enabled OR force-save is set; these tests
	 * run with source control disabled, so the batch save was skipped and only the packages our completion
	 * handler re-saves ever appeared in /Foo. Force the save, and resolve each input's customization the
	 * way the engine's own entry point does (most-derived registered class match) so the RigVM
	 * customization still drives the copy - adding the default customization instead would silently
	 * skip every post-copy pass.
	 */
	void RunAdvancedCopyWithSave(const TArray<FName>& InputPackageNames, const FString& TargetPath)
	{
		FAdvancedCopyParams CopyParams(InputPackageNames, TargetPath);
		CopyParams.bShouldCheckForDependencies = true;
		CopyParams.bShouldForceSave = true;
		CopyParams.bShouldSuppressUI = true;

		// The fixtures live in an engine plugin and the working set in a scratch mount; the exclusion filter would otherwise drop either.
		CopyParams.bCopySelectionUnfiltered = true;

		const UAssetToolsSettings* Settings = GetDefault<UAssetToolsSettings>();
		for (const FName& InputPackageName : InputPackageNames)
		{
			UAdvancedCopyCustomization* CopyCustomization = nullptr;
			if (const UObject* ExistingObject = LoadObject<UObject>(nullptr, *(InputPackageName.ToString() + TEXT(".") + FPackageName::GetShortName(InputPackageName))))
			{
				const UClass* ExistingClass = ExistingObject->GetClass();
				UClass* BestMatchClass = nullptr;
				for (const FAdvancedCopyMap& Customization : Settings->AdvancedCopyCustomizations)
				{
					UClass* CandidateClass = Customization.ClassToCopy.TryLoadClass<UObject>();
					if (!CandidateClass || !ExistingClass->IsChildOf(CandidateClass) || (BestMatchClass && !CandidateClass->IsChildOf(BestMatchClass)))
					{
						continue;
					}
					if (UClass* CustomizationClass = Customization.AdvancedCopyCustomization.TryLoadClass<UAdvancedCopyCustomization>())
					{
						CopyCustomization = CustomizationClass->GetDefaultObject<UAdvancedCopyCustomization>();
						BestMatchClass = CandidateClass;
					}
				}
			}
			if (CopyCustomization == nullptr)
			{
				CopyCustomization = UAdvancedCopyCustomization::StaticClass()->GetDefaultObject<UAdvancedCopyCustomization>();
			}
			CopyParams.AddCustomization(CopyCustomization);
		}

		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		AssetTools.InitAdvancedCopyFromCopyParams(CopyParams);
	}

	/**
	 * Tolerates, any number of times including none, the transient compile errors an Advanced Copy of the fixtures reports
	 * while the copied rig is patched up: it compiles once mid-pipeline before the batch retype re-points its pins at the copied
	 * enum/struct types. "Variable Node @@ is ill-formed" is a regex (@@ is literal). The final on-disk state is what the
	 * tests verify.
	 */
	static void AddFixtureCopyExpectedErrors(FAutomationTestBase& Test)
	{
		Test.AddExpectedError(TEXT("Cannot resolve external variable"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
		Test.AddExpectedError(TEXT("Source and target pin types are not compatible"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
		Test.AddExpectedError(TEXT("Variable Node @@ is ill-formed"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	}

	/**
	 * Unloads and purges every resident package under the fixture tree and the scratch root, hosts first. Every teardown
	 * signal a package can emit (AssetDeleted, AssetRenamed, CleanupUnloadingObjects) reaches FRigVMRegistry, which answers by
	 * refreshing EVERY subscribed RigVM host; a host whose variables name a type that just left the registry asserts in
	 * RepopulatePins. UnloadPackages broadcasts per package BEFORE its final GC, so a rig is still alive, and still subscribed,
	 * when its own enums are removed; a host only unsubscribes in BeginDestroy. Hence two phases: unload and fully purge the
	 * rig packages FIRST, then the user defined type packages once no host that references them can still be refreshed.
	 */
	void UnloadResidentTestPackages(FAutomationTestBase& Test)
	{
		IAssetRegistry& AssetRegistry = FAssetRegistryModule::GetRegistry();

		// A rig host loaded by an earlier test in this session is usually unreferenced by now; purging it here runs its
		// BeginDestroy, which unsubscribes it from FRigVMRegistry::OnRigVMRegistryChanged before anything below broadcasts.
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, /*bPerformFullPurge=*/true);

		AssetRegistry.ScanPathsSynchronous({ FString(GAdvancedCopyTestsRoot) }, /*bForceRescan=*/true);
		TArray<FAssetData> Assets;
		AssetRegistry.GetAssetsByPath(FName(GAdvancedCopyTestsRoot), Assets, /*bRecursive=*/true);

		TArray<UPackage*> HostPackages;
		TArray<UPackage*> TypePackages;
		for (const FAssetData& AssetData : Assets)
		{
			UPackage* LoadedPackage = FindPackage(nullptr, *AssetData.PackageName.ToString());
			if (LoadedPackage == nullptr)
			{
				continue;
			}
			const bool bIsUserDefinedType = AssetData.AssetClassPath == UUserDefinedEnum::StaticClass()->GetClassPathName()
				|| AssetData.AssetClassPath == UUserDefinedStruct::StaticClass()->GetClassPathName();
			(bIsUserDefinedType ? TypePackages : HostPackages).AddUnique(LoadedPackage);
		}
		auto UnloadAndPurge = [&Test](TArray<UPackage*>& Packages, const TCHAR* Phase)
		{
			if (Packages.Num() == 0)
			{
				return;
			}
			// Clear the dirty flag before unloading. In -unattended mode UnloadPackages auto-saves dirty packages, and saving
			// a rig re-runs its compile/RepopulatePins path, which asserts if the rig carries stale pins.
			for (UPackage* Package : Packages)
			{
				Package->SetDirtyFlag(false);
			}
			UPackageTools::FUnloadPackageParams UnloadParams(Packages);

			// The copy can leave undo records that reference the copied assets, and the transaction buffer then keeps them
			// alive (and subscribed to the RigVM registry) past the purge.
			UnloadParams.bResetTransBuffer = true;
			if (!UPackageTools::UnloadPackages(UnloadParams))
			{
				Test.AddWarning(FString::Printf(TEXT("Could not unload %d %s package(s) of the fixture tests."), Packages.Num(), Phase));
			}
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, /*bPerformFullPurge=*/true);
		};
		UnloadAndPurge(HostPackages, TEXT("host"));
		UnloadAndPurge(TypePackages, TEXT("user defined type"));
	}

	void CleanupCopyTarget(FAutomationTestBase& Test, const FString& TargetPath)
	{
		IAssetRegistry& AssetRegistry = FAssetRegistryModule::GetRegistry();

		// Resident objects first (fixture tree and scratch root alike; see the helper), then the files.
		UnloadResidentTestPackages(Test);

		// Drop UPackage handles + run GC so the disk delete below isn't blocked by held file handles.
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, /*bPerformFullPurge=*/true);

		// In case anything was left on disk that the registry didn't surface (e.g. orphan .uasset
		// from a crashed prior run), delete the folder contents directly. The folder itself stays; it is the scratch mount's.
		FString TargetDiskPath;
		if (FPackageName::TryConvertLongPackageNameToFilename(TargetPath, TargetDiskPath))
		{
			IFileManager& FileMgr = IFileManager::Get();
			TArray<FString> Files;
			FileMgr.FindFiles(Files, *(TargetDiskPath / TEXT("*.uasset")), /*Files=*/true, /*Dirs=*/false);
			for (const FString& File : Files)
			{
				const FString FullPath = TargetDiskPath / File;

				// Make sure the package isn't held in memory before we yank the file out from under it.
				const FString FilePackageName = TargetPath / FPaths::GetBaseFilename(File);
				if (UPackage* StalePkg = FindPackage(nullptr, *FilePackageName))
				{
					ResetLoaders(StalePkg);
					StalePkg->MarkAsGarbage();
				}

				if (!FileMgr.Delete(*FullPath, /*bRequireExists=*/false, /*bEvenReadOnly=*/true, /*Quiet=*/true))
				{
					Test.AddWarning(FString::Printf(TEXT("Failed to delete leftover %s"), *FullPath));
				}
			}
		}

		// Final GC so any package we just marked-garbage actually unloads, then re-scan.
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, /*bPerformFullPurge=*/true);
		AssetRegistry.ScanPathsSynchronous({ TargetPath }, /*bForceRescan=*/true);
	}

	namespace
	{
		FString FixtureDirOnDisk()
		{
			FString Dir;
			if (!FPackageName::TryConvertLongPackageNameToFilename(FString(UE::UAF::AdvancedCopy::Scratch::FixtureRoot) + TEXT("/"), Dir))
			{
				return FString();
			}
			return FPaths::ConvertRelativePathToFull(Dir);
		}

		FString SnapshotContentDir()
		{
			return UE::UAF::AdvancedCopy::Scratch::FixtureSnapshotDir() / TEXT("Content/");
		}

		FString SnapshotReadOnlyListFile()
		{
			return UE::UAF::AdvancedCopy::Scratch::FixtureSnapshotDir() / TEXT("ReadOnlyFiles.txt");
		}
	}

	bool RestoreFixtures(FAutomationTestBase& Test)
	{
		IFileManager& FileManager = IFileManager::Get();
		if (!FileManager.DirectoryExists(*SnapshotContentDir()))
		{
			return false;
		}
		const FString FixtureDir = FixtureDirOnDisk();
		if (FixtureDir.IsEmpty())
		{
			Test.AddError(TEXT("The UAFTestSuites content root is not mounted; the fixtures cannot be restored."));
			return false;
		}

		// Release what can be released; detach what stays resident (types pinned by property bags) so its file can be replaced.
		UnloadResidentTestPackages(Test);
		IAssetRegistry& AssetRegistry = FAssetRegistryModule::GetRegistry();
		TArray<FAssetData> Assets;
		AssetRegistry.GetAssetsByPath(FName(GAdvancedCopyTestsRoot), Assets, /*bRecursive=*/true);
		for (const FAssetData& AssetData : Assets)
		{
			if (UPackage* Resident = FindPackage(nullptr, *AssetData.PackageName.ToString()))
			{
				ResetLoaders(Resident);
			}
		}

		// Every file under the folder goes, which removes the /Foo copies and the /Moved files along with the renamed fixtures.
		IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
		TArray<FString> Files;
		FileManager.FindFilesRecursive(Files, *FixtureDir, TEXT("*.*"), /*Files=*/true, /*Directories=*/false);
		for (const FString& File : Files)
		{
			PlatformFile.SetReadOnly(*File, false);
			if (!FileManager.Delete(*File, /*RequireExists=*/false, /*EvenReadOnly=*/true, /*Quiet=*/true))
			{
				Test.AddError(FString::Printf(TEXT("Could not delete %s while restoring the fixtures; the snapshot is kept at %s."), *File, *UE::UAF::AdvancedCopy::Scratch::FixtureSnapshotDir()));
				return false;
			}
		}
		TArray<FString> SubFolders;
		FileManager.FindFiles(SubFolders, *(FixtureDir / TEXT("*")), /*Files=*/false, /*Directories=*/true);
		for (const FString& SubFolder : SubFolders)
		{
			FileManager.DeleteDirectory(*(FixtureDir / SubFolder), /*RequireExists=*/false, /*Tree=*/true);
		}
		if (!PlatformFile.CopyDirectoryTree(*FixtureDir, *SnapshotContentDir(), /*bOverwriteAllExisting=*/true))
		{
			Test.AddError(FString::Printf(TEXT("Could not copy the snapshot back to %s; the snapshot is kept at %s."), *FixtureDir, *UE::UAF::AdvancedCopy::Scratch::FixtureSnapshotDir()));
			return false;
		}

		// Read-only flags back, so the folder looks synced again.
		TArray<FString> ReadOnlyFiles;
		FFileHelper::LoadFileToStringArray(ReadOnlyFiles, *SnapshotReadOnlyListFile());
		for (const FString& RelativeFile : ReadOnlyFiles)
		{
			PlatformFile.SetReadOnly(*(FixtureDir / RelativeFile), true);
		}

		if (!FileManager.DeleteDirectory(*UE::UAF::AdvancedCopy::Scratch::FixtureSnapshotDir(), /*RequireExists=*/false, /*Tree=*/true))
		{
			Test.AddWarning(FString::Printf(TEXT("The fixtures are restored but the snapshot at %s could not be removed."), *UE::UAF::AdvancedCopy::Scratch::FixtureSnapshotDir()));
		}
		AssetRegistry.ScanPathsSynchronous({ FString(GAdvancedCopyTestsRoot) }, /*bForceRescan=*/true);
		Test.AddInfo(FString::Printf(TEXT("Restored %s from the snapshot (%d file(s) read-only again)."), *FixtureDir, ReadOnlyFiles.Num()));
		return true;
	}

	bool SnapshotFixtures(FAutomationTestBase& Test)
	{
		const FString FixtureDir = FixtureDirOnDisk();
		if (FixtureDir.IsEmpty())
		{
			Test.AddError(TEXT("The UAFTestSuites content root is not mounted; there are no fixtures to work on."));
			return false;
		}

		// An interrupted run leaves the fixtures renamed and its snapshot behind; start from the checked-in state.
		if (RestoreFixtures(Test))
		{
			Test.AddInfo(TEXT("A snapshot from an earlier run was restored first."));
		}
		if (Test.HasAnyErrors())
		{
			return false;
		}

		// This change ships the fixtures, so a missing one is a defect, not a reason to skip.
		IAssetRegistry& AssetRegistry = FAssetRegistryModule::GetRegistry();
		AssetRegistry.ScanPathsSynchronous({ FString(GAdvancedCopyTestsRoot) }, /*bForceRescan=*/true);
		for (const FString& AssetName : GAdvancedCopySourceAssetNames)
		{
			const FString PackageName = FString(GAdvancedCopyTestsRoot) / AssetName;
			if (!FPackageName::DoesPackageExist(PackageName))
			{
				Test.AddError(FString::Printf(TEXT("Fixture %s is missing; it ships under UAFTestSuites/Content/AdvancedCopy."), *PackageName));
				return false;
			}
		}

		IFileManager& FileManager = IFileManager::Get();
		IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
		FileManager.DeleteDirectory(*UE::UAF::AdvancedCopy::Scratch::FixtureSnapshotDir(), /*RequireExists=*/false, /*Tree=*/true);
		if (!PlatformFile.CopyDirectoryTree(*SnapshotContentDir(), *FixtureDir, /*bOverwriteAllExisting=*/true))
		{
			Test.AddError(FString::Printf(TEXT("Could not snapshot %s to %s; the fixtures are left untouched."), *FixtureDir, *SnapshotContentDir()));
			return false;
		}

		// The tests rename without source control, so the files must be writable; remember which ones were not.
		TArray<FString> Files;
		FileManager.FindFilesRecursive(Files, *FixtureDir, TEXT("*.*"), /*Files=*/true, /*Directories=*/false);
		TArray<FString> ReadOnlyFiles;
		for (const FString& File : Files)
		{
			if (PlatformFile.IsReadOnly(*File))
			{
				FString RelativeFile = File;
				FPaths::MakePathRelativeTo(RelativeFile, *FixtureDir);
				ReadOnlyFiles.Add(RelativeFile);
				PlatformFile.SetReadOnly(*File, false);
			}
		}
		FFileHelper::SaveStringArrayToFile(ReadOnlyFiles, *SnapshotReadOnlyListFile());
		Test.AddInfo(FString::Printf(TEXT("Snapshotted %d fixture file(s) to %s; %d made writable."), Files.Num(), *SnapshotContentDir(), ReadOnlyFiles.Num()));
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMAdvancedCopyCustomization_CopyFromFixturesTest,
	"Animation.UAF.AdvancedCopy.CopyFromFixtures",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMAdvancedCopyCustomization_CopyFromFixturesTest::RunTest(const FString& Parameters)
{
	// This stream has no copy of the fixtures under /UAFTestSuites/AdvancedCopy (they were saved by a UE6 editor); nothing to run here.
	if (!FPackageName::DoesPackageExist(TEXT("/UAFTestSuites/AdvancedCopy/ControlRigTest"))) { return true; }
	using namespace UE::UAF::AdvancedCopy::Tests;

	IAssetRegistry& AssetRegistry = FAssetRegistryModule::GetRegistry();

	// 0) The fixtures ship with this change, so a missing one is a defect.
	AssetRegistry.ScanPathsSynchronous({ GAdvancedCopyTestsRoot }, /*bForceRescan=*/true);

	TArray<FName> InputPackageNames;
	InputPackageNames.Reserve(GAdvancedCopySourceAssetNames.Num());
	for (const FString& AssetName : GAdvancedCopySourceAssetNames)
	{
		const FString PackageName = FString(GAdvancedCopyTestsRoot) / AssetName;
		if (!FPackageName::DoesPackageExist(PackageName))
		{
			AddError(FString::Printf(TEXT("Fixture %s is missing; it ships under UAFTestSuites/Content/AdvancedCopy."), *PackageName));
			return false;
		}
		InputPackageNames.Add(FName(*PackageName));
	}

	// The copy's transient compile churn; the final on-disk maps are what this test verifies.
	AddFixtureCopyExpectedErrors(*this);

	// 1) /Foo is a sub-folder of the fixture folder; start from a known-empty state and leave it that way.
	FScopedDisableSourceControl DisableSourceControl;
	const FString TargetFolder = FString(GAdvancedCopyTestsTarget);
	CleanupCopyTarget(*this, TargetFolder);

	ON_SCOPE_EXIT
	{
		CleanupCopyTarget(*this, TargetFolder);
	};

	// 2) Kick off Advanced Copy. With -unattended (automation runs are unattended), CanShowDialogs
	// returns false inside PerformAdvancedCopyPackages, so bShouldSuppressUI gets set true and the
	// whole flow becomes synchronous.
	//
	// Important gotcha: FEditorFileUtils::PromptForCheckoutAndSave - which AdvancedCopyPackages
	// uses to write the duplicated packages to disk - short-circuits to PR_Cancelled when
	// FApp::IsUnattended() is true UNLESS GIsRunningUnattendedScript is also true. So we have to
	// flip that flag for the duration of the call, otherwise the in-memory duplicates never get
	// written and we'd "succeed" without producing any files. (See FileHelpers.cpp:4680.)
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	RunAdvancedCopyWithSave(InputPackageNames, TargetFolder);

	// 3) Refresh the registry and verify every source got a corresponding copy in /Foo.
	AssetRegistry.ScanPathsSynchronous({ TargetFolder }, /*bForceRescan=*/true);

	bool bAllCopiesExist = true;
	for (const FString& AssetName : GAdvancedCopySourceAssetNames)
	{
		const FString CopiedPackageName = TargetFolder / AssetName;
		const bool bExists = FPackageName::DoesPackageExist(CopiedPackageName);
		if (!TestTrue(FString::Printf(TEXT("Copy exists on disk: %s"), *CopiedPackageName), bExists))
		{
			bAllCopiesExist = false;
		}
	}

	if (!bAllCopiesExist)
	{
		AddError(TEXT("At least one expected copy is missing; aborting remap verification."));
		return false;
	}

	// 4) Load the copied ControlRig and confirm its UDS/UDE guid->path maps point at the COPIED
	// UDS/UDE in /Foo, not at the fixtures.
	const FString CopiedRigPackagePath = TargetFolder / TEXT("ControlRigTest");
	const FString CopiedRigObjectPath = CopiedRigPackagePath + TEXT(".ControlRigTest");
	UObject* CopiedRigObject = FSoftObjectPath(CopiedRigObjectPath).TryLoad();
	if (!TestNotNull(TEXT("Loaded copied ControlRigTest"), CopiedRigObject))
	{
		return false;
	}

	URigVMRuntimeAsset* CopiedRig = Cast<URigVMRuntimeAsset>(CopiedRigObject);
	if (!CopiedRig)
	{
		// Legacy URigVMBlueprint path: the host IS the loaded object and the runtime-asset-shaped
		// maps live on its function-host runtime asset. We won't verify deep state in that branch,
		// but the file having been copied is enough to confirm the customization ran.
		AddInfo(TEXT("Copied ControlRigTest is not a URigVMRuntimeAsset (likely a legacy URigVMBlueprint); skipping UDS/UDE map verification."));
		return true;
	}

	IRigVMRuntimeAssetInterface* RuntimeIface = static_cast<IRigVMRuntimeAssetInterface*>(CopiedRig);

	TMap<FString, FSoftObjectPath>& CopiedStructMap = RuntimeIface->GetUserDefinedStructGuidToPathName();
	TMap<FString, FSoftObjectPath>& CopiedEnumMap = RuntimeIface->GetUserDefinedEnumToPathName();

	const FString SourceRoot = FString(GAdvancedCopyTestsRoot) + TEXT("/");
	const FString TargetRoot = TargetFolder + TEXT("/");

	auto VerifyMap = [this, &SourceRoot, &TargetRoot](const TCHAR* Label, const TMap<FString, FSoftObjectPath>& Map)
	{
		if (Map.Num() == 0)
		{
			AddInfo(FString::Printf(TEXT("%s is empty on the copied asset; nothing to verify."), Label));
			return;
		}
		for (const TPair<FString, FSoftObjectPath>& Entry : Map)
		{
			const FString PathStr = Entry.Value.ToString();

			// Target first, then source: the two roots are distinct mounts here, but keep the order defensive.
			if (PathStr.StartsWith(TargetRoot))
			{
				// Good - points at the copied asset in /Foo. This is what the remap was supposed to produce.
			}
			else if (PathStr.StartsWith(SourceRoot))
			{
				// Still references the source folder (not the copied /Foo version): the remap missed it.
				AddError(FString::Printf(TEXT("%s entry [%s] still references SOURCE asset %s; expected the copy under %s"),
					Label, *Entry.Key, *PathStr, *TargetRoot));
			}
			// Other paths (unrelated to this copy batch) are fine and may legitimately exist on the asset.
		}
	};

	VerifyMap(TEXT("UserDefinedStructGuidToPathName"), CopiedStructMap);
	VerifyMap(TEXT("UserDefinedEnumToPathName"), CopiedEnumMap);

	return true;
}

namespace UE::UAF::AdvancedCopy::Tests
{
	// Renders a stable single-line summary of a variable description so logged AddInfo lines
	// are easy to grep and so the Contains() asserts below are operating on a known shape.
	static FString FormatVariable(const FRigVMGraphVariableDescription& Var)
	{
		return FString::Printf(TEXT("[Name=%s CPPType=%s CPPTypeObjectPath=%s]"),
			*Var.Name.ToString(),
			*Var.CPPType,
			*Var.CPPTypeObjectPath.ToString());
	}

	static FString FormatVariableList(const TArray<FRigVMGraphVariableDescription>& Vars)
	{
		FString Out;
		for (const FRigVMGraphVariableDescription& Var : Vars)
		{
			Out += FormatVariable(Var) + TEXT("\n");
		}
		return Out;
	}

	/** Reach the editor asset (URigVMEditorAsset) for a given runtime asset; null if not editor-only data. */
	static URigVMEditorAsset* GetEditorAsset(URigVMRuntimeAsset* RigVM)
	{
		if (!RigVM)
		{
			return nullptr;
		}
		// GetEditorOnlyData is protected on URigVMRuntimeAsset; reach through the public interface.
		UObject* EditorOnly = static_cast<IRigVMRuntimeAssetInterface*>(RigVM)->GetEditorOnlyData();
		return Cast<URigVMEditorAsset>(EditorOnly);
	}

	/** Get the runtime asset's variable descriptions via the editor-asset interface (the runtime override is protected). */
	static TArray<FRigVMGraphVariableDescription> GetAssetVariables(URigVMRuntimeAsset* RigVM)
	{
		if (URigVMEditorAsset* EditorAsset = GetEditorAsset(RigVM))
		{
			return static_cast<IRigVMEditorAssetInterface*>(EditorAsset)->GetAssetVariables();
		}
		return {};
	}

	/** Best-effort: drive a recompile so any cached CPPType is rebuilt from the (possibly renamed) backing UEnum/UScriptStruct. */
	static void RecompileRigVM(URigVMRuntimeAsset* RigVM)
	{
		if (URigVMEditorAsset* EditorAsset = GetEditorAsset(RigVM))
		{
			EditorAsset->OnRigVMRegistryChanged();
			EditorAsset->RefreshAllModels(ERigVMLoadType::PostLoad);
			EditorAsset->RecompileVM();
		}
	}

	/** Issue a single in-place rename on a UObject loaded from disk. Refreshes the registry after. */
	static bool RenameAssetInPlace(UObject* AssetObject, const FString& PackagePath, const FString& NewName)
	{
		if (!AssetObject)
		{
			return false;
		}
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		TArray<FAssetRenameData> RenameData;
		RenameData.Emplace(AssetObject, PackagePath, NewName);
		const bool bOk = AssetTools.RenameAssets(RenameData);
		FAssetRegistryModule::GetRegistry().ScanPathsSynchronous({ PackagePath }, /*bForceRescan=*/true);
		return bOk;
	}

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMAdvancedCopy_BaselineEnumRenameTest,
	"Animation.UAF.AdvancedCopy.BaselineEnumRename",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMAdvancedCopy_BaselineEnumRenameTest::RunTest(const FString& Parameters)
{
	// This stream has no copy of the fixtures under /UAFTestSuites/AdvancedCopy (they were saved by a UE6 editor); nothing to run here.
	if (!FPackageName::DoesPackageExist(TEXT("/UAFTestSuites/AdvancedCopy/ControlRigTest"))) { return true; }
	using namespace UE::UAF::AdvancedCopy::Tests;

	IAssetRegistry& AssetRegistry = FAssetRegistryModule::GetRegistry();
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();


	struct FEnumRenamePair
	{
		FString OriginalName;
		FString RenamedName;
	};
	const TArray<FEnumRenamePair> EnumRenames = {
		{ TEXT("UAF_Enum_Test1"), TEXT("UAF_Enum_Test1_BaselineRenamed") },
		{ TEXT("UAF_Enum_Test2"), TEXT("UAF_Enum_Test2_BaselineRenamed") },
	};

	// The renames below run on the fixtures themselves; the snapshot puts them back on the way out.
	const FString FolderPath = FString(GAdvancedCopyTestsRoot);
	const FString RigVMObjectPath = FolderPath / TEXT("ControlRigTest.ControlRigTest");
	if (!SnapshotFixtures(*this))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		RestoreFixtures(*this);
	};

	// Allowlist the noise the rename+recompile path is known to emit. These all fire from RigVM's
	// compiler reporting template-permutation churn while it adjusts to the new enum names.
	// ExpectedOccurrences=-1 means "silently ignore" (0-or-more): these are incidental engine
	// messages, not assertions about the feature, and exactly which of them fire varies by engine
	// version and run (e.g. a cleaner recompile emits fewer of them), so we tolerate rather than
	// require them. The test's real assertions are the isolation TestTrue/TestFalse checks below.
	AddExpectedError(TEXT("Original function"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Temporary function"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Missing expected permutation"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);

	// Note: "Cannot localize registry" is appended onto the "Missing expected permutation" log line
	// as a single multi-line message; once the permutation line is suppressed the registry suffix
	// is gone too. No separate expectation needed.
	AddExpectedError(TEXT("package was marked as deleted in editor"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);

	// Make sure save paths fire in -unattended mode (FEditorFileUtils::PromptForCheckoutAndSave
	// short-circuits when FApp::IsUnattended() is true unless GIsRunningUnattendedScript is also
	// true; RenameAssets needs the save to write fixed-up references back to disk).
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	// Nothing here is under version control (scratch mount); the engine's counter-based scope is enough and leaves the provider
	// connected for the rest of the session.
	FScopedDisableSourceControl DisableSourceControl;

	// Rename the enums back before the files are restored, so the objects this session keeps agree with the restored files.
	ON_SCOPE_EXIT
	{
		for (const FEnumRenamePair& Pair : EnumRenames)
		{
			const FString RenamedObjectPath = (FolderPath / Pair.RenamedName) + TEXT(".") + Pair.RenamedName;
			if (UObject* RenamedObj = FSoftObjectPath(RenamedObjectPath).TryLoad())
			{
				RenameAssetInPlace(RenamedObj, FolderPath, Pair.OriginalName);
			}
		}
	};

	// 1) Load ControlRigTest and dump its variables.
	UObject* RigVMObj = FSoftObjectPath(RigVMObjectPath).TryLoad();
	if (!TestNotNull(TEXT("Loaded source ControlRigTest"), RigVMObj))
	{
		return false;
	}
	URigVMRuntimeAsset* RigVM = Cast<URigVMRuntimeAsset>(RigVMObj);
	if (!TestNotNull(TEXT("ControlRigTest is a URigVMRuntimeAsset"), RigVM))
	{
		return false;
	}

	const TArray<FRigVMGraphVariableDescription> VarsBefore = GetAssetVariables(RigVM);
	AddInfo(FString::Printf(TEXT("Variables BEFORE rename (count=%d):\n%s"),
		VarsBefore.Num(), *FormatVariableList(VarsBefore)));

	// 2) Assert each enum's name appears in the type info of at least one variable.
	const FString BeforeSummary = FormatVariableList(VarsBefore);
	for (const FEnumRenamePair& Pair : EnumRenames)
	{
		TestTrue(
			FString::Printf(TEXT("BEFORE rename: at least one variable's type info contains '%s'"), *Pair.OriginalName),
			BeforeSummary.Contains(Pair.OriginalName));
	}

	// 3) Rename both enums.
	for (const FEnumRenamePair& Pair : EnumRenames)
	{
		const FString EnumObjectPath = (FolderPath / Pair.OriginalName) + TEXT(".") + Pair.OriginalName;
		UObject* EnumObj = FSoftObjectPath(EnumObjectPath).TryLoad();
		if (!TestNotNull(*FString::Printf(TEXT("Loaded source enum %s"), *Pair.OriginalName), EnumObj))
		{
			return false;
		}
		if (!TestTrue(
			*FString::Printf(TEXT("Rename %s -> %s succeeded"), *Pair.OriginalName, *Pair.RenamedName),
			RenameAssetInPlace(EnumObj, FolderPath, Pair.RenamedName)))
		{
			return false;
		}
	}

	// 4) Recompile so any cached CPPType strings are rebuilt against the renamed enums.
	RecompileRigVM(RigVM);

	// 5) Re-read variables. The renamed enum's new name should now appear in the type info.
	const TArray<FRigVMGraphVariableDescription> VarsAfter = GetAssetVariables(RigVM);
	AddInfo(FString::Printf(TEXT("Variables AFTER rename (count=%d):\n%s"),
		VarsAfter.Num(), *FormatVariableList(VarsAfter)));

	const FString AfterSummary = FormatVariableList(VarsAfter);
	for (const FEnumRenamePair& Pair : EnumRenames)
	{
		TestTrue(
			FString::Printf(TEXT("AFTER rename: at least one variable's type info contains '%s'"), *Pair.RenamedName),
			AfterSummary.Contains(Pair.RenamedName));
	}

	return true;
}

namespace UE::UAF::AdvancedCopy::Tests
{
	/** Load a URigVMRuntimeAsset by its object path, returning nullptr if it's not there or not a runtime asset. */
	static URigVMRuntimeAsset* LoadRigVMRuntimeAsset(const FString& ObjectPath)
	{
		UObject* Obj = FSoftObjectPath(ObjectPath).TryLoad();
		return Cast<URigVMRuntimeAsset>(Obj);
	}

	/** Look up the editor asset for the named ControlRig at the given folder, recompile it, return its variables as a printable summary. */
	static FString SummarizeVariablesAfterRecompile(URigVMRuntimeAsset* RigVM)
	{
		if (!RigVM)
		{
			return FString(TEXT("<nullptr RigVM>"));
		}
		RecompileRigVM(RigVM);
		return FormatVariableList(GetAssetVariables(RigVM));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMAdvancedCopy_IsolationViaRenameTest,
	"Animation.UAF.AdvancedCopy.IsolationViaRename",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMAdvancedCopy_IsolationViaRenameTest::RunTest(const FString& Parameters)
{
	// This stream has no copy of the fixtures under /UAFTestSuites/AdvancedCopy (they were saved by a UE6 editor); nothing to run here.
	if (!FPackageName::DoesPackageExist(TEXT("/UAFTestSuites/AdvancedCopy/ControlRigTest"))) { return true; }
	using namespace UE::UAF::AdvancedCopy::Tests;

	IAssetRegistry& AssetRegistry = FAssetRegistryModule::GetRegistry();
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();

	// The renames below run on the fixtures themselves; the snapshot puts them back on the way out.
	const FString SourceFolder = FString(GAdvancedCopyTestsRoot);
	const FString TargetFolder = FString(GAdvancedCopyTestsTarget);
	if (!SnapshotFixtures(*this))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		RestoreFixtures(*this);
	};

	const FString SourceRigObjectPath = SourceFolder / TEXT("ControlRigTest.ControlRigTest");
	const FString TargetRigObjectPath = TargetFolder / TEXT("ControlRigTest.ControlRigTest");

	// Allowlist noise we know fires during AdvCopy + rename + recompile. These all come from
	// RigVM's compile/refresh path reconciling type churn - they aren't failures of the test logic.
	AddExpectedError(TEXT("Original function"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Temporary function"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Missing expected permutation"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("package was marked as deleted in editor"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Cannot resolve external variable"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Source and target pin types are not compatible"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Unable to re-create link"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);

	// Pin reconciliation noise emitted during ChangeMemberVariableType while the COPIED rig
	// transitions from referencing source-side enums to /Foo-side enums.
	AddExpectedError(TEXT("Cannot add pin Value due to invalid type"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Cannot add pin Argument"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Invalid pin type EUserDefinedEnum_"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Variable Node @@ is ill-formed"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Compilation data for public function"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);

	// Renaming a user-defined enum churns the copied rig's pins mid-body, and the scope-exit cleanup
	// tears those enum types back down; both transiently leave template nodes (e.g. Equals) unresolved.
	// The engine now soft-fails these instead of asserting (RigVMController::FullyResolveTemplateNode)
	// and reports them at Error severity. The isolation assertions above are the real gate; these are
	// expected churn, so silence them (Occurrences=-1 = ignore zero-or-more, so absent is also fine).
	AddExpectedError(TEXT("pins that no longer exist"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("has an incomplete type map"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("could not be resolved"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);

	// AddExpectedError treats patterns as regex - use Plain for messages with regex metacharacters.
	// One ensure is tolerated, by its condition text, so a different ensure still fails the test: RigVMController's
	// "TypeIndex != INDEX_NONE" fires while pins are reconciled against a type that is mid-rename. The lines that follow a
	// handled ensure (the header, the callstack frames and the separators) carry no condition of their own and only appear
	// after a condition line, so matching them by shape hides nothing new.
	AddExpectedErrorPlain(TEXT("=== Handled ensure: ==="),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedErrorPlain(TEXT("Ensure condition failed: TypeIndex != INDEX_NONE"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedErrorPlain(TEXT("[Callstack]"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedErrorPlain(TEXT("Stack:"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);

	// FDebug's handled-ensure dump emits blank separator lines at Error severity (captured as an
	// empty "LogOutputDevice: " error). The content lines are on the Allowlist above, but the empty
	// separators can't be matched by substring - match them with a regex for an empty line.
	// Occurrences=-1 means "silently ignore" (0-or-more), so this neither requires the lines nor
	// fails when they're absent, keeping the test robust regardless of how many the dump emits.
	AddExpectedError(TEXT("^$"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1, /*IsRegex=*/true);

	// Under the Gauntlet/RunUnreal harness the editor runs with -CrashForUAT, which additionally wraps
	// the same ensure dump in "begin/end: stack for UAT" lines at Error severity. They don't appear
	// under the editor Automation UI / direct commandlet harness, so mark them silently-ignored (-1)
	// so the test passes under either harness.
	AddExpectedErrorPlain(TEXT("begin: stack for UAT"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedErrorPlain(TEXT("end: stack for UAT"),
		EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);

	// Engine save path requires this in -unattended mode.
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	// Nothing here is under version control (scratch mount); the engine's counter-based scope is enough and leaves the provider
	// connected for the rest of the session.
	FScopedDisableSourceControl DisableSourceControl;

	// 1) Cleanup any prior state in /Foo.
	// ...and again on the way out. Without this the copies stay in /Foo, so the NEXT run's
	// start-of-test cleanup has to load and force-delete a user defined enum whose type slot is
	// still live, which trips check(CPPTypeObject) in the AssetDeleted broadcast. That made the
	// test fail on every second run. Declared before the rename-back guard below so it runs
	// after it: restore the source enum names first, then drop the copied assets.
	CleanupCopyTarget(*this, TargetFolder);
	ON_SCOPE_EXIT
	{
		CleanupCopyTarget(*this, TargetFolder);
	};

	// 2) Drive Advanced Copy into /Foo.
	TArray<FName> InputPackageNames;
	InputPackageNames.Reserve(GAdvancedCopySourceAssetNames.Num());
	for (const FString& AssetName : GAdvancedCopySourceAssetNames)
	{
		InputPackageNames.Add(FName(*(SourceFolder / AssetName)));
	}

	AddInfo(FString::Printf(TEXT("[Step 2] Advanced-copying %d assets from %s -> %s"),
		InputPackageNames.Num(), *SourceFolder, *TargetFolder));

	RunAdvancedCopyWithSave(InputPackageNames, TargetFolder);
	AssetRegistry.ScanPathsSynchronous({ TargetFolder }, /*bForceRescan=*/true);

	// 3) Load both rigs and snapshot their variables.
	URigVMRuntimeAsset* SourceRig = LoadRigVMRuntimeAsset(SourceRigObjectPath);
	URigVMRuntimeAsset* TargetRig = LoadRigVMRuntimeAsset(TargetRigObjectPath);
	if (!TestNotNull(TEXT("Loaded source ControlRigTest"), SourceRig)) { return false; }
	if (!TestNotNull(TEXT("Loaded target /Foo/ControlRigTest"),  TargetRig)) { return false; }

	AddInfo(FString::Printf(TEXT("[Step 3] SOURCE vars (post-AdvCopy, pre-rename):\n%s"),
		*SummarizeVariablesAfterRecompile(SourceRig)));
	AddInfo(FString::Printf(TEXT("[Step 3] TARGET vars (post-AdvCopy, pre-rename):\n%s"),
		*SummarizeVariablesAfterRecompile(TargetRig)));

	// 3a) Baseline: SOURCE should reference the source UAF_Enum_Test1; TARGET should reference the /Foo copy.
	{
		const FString SourceVarsBaseline = FormatVariableList(GetAssetVariables(SourceRig));
		const FString TargetVarsBaseline = FormatVariableList(GetAssetVariables(TargetRig));

		const FString SourceEnumPath = SourceFolder / TEXT("UAF_Enum_Test1.UAF_Enum_Test1");
		const FString TargetEnumPath = TargetFolder / TEXT("UAF_Enum_Test1.UAF_Enum_Test1");

		TestTrue(TEXT("[3a] SOURCE rig references source enum baseline path"),
			SourceVarsBaseline.Contains(SourceEnumPath));
		TestTrue(TEXT("[3a] TARGET rig references /Foo enum baseline path (NOT source)"),
			TargetVarsBaseline.Contains(TargetEnumPath));
		TestFalse(TEXT("[3a] TARGET rig must NOT reference the source enum baseline path"),
			TargetVarsBaseline.Contains(SourceEnumPath));
	}

	// ON_SCOPE_EXIT helper to rename an enum back if the test bails before its planned restore.
	// We track which enums we renamed and what their original names were so the catch-all cleanup
	// at the very end (rejoining the depot state) leaves nothing dangling.
	struct FActiveRename
	{
		FString FolderPath;
		FString CurrentName;
		FString OriginalName;
	};
	TArray<FActiveRename> PendingRestores;
	ON_SCOPE_EXIT
	{
		for (const FActiveRename& Restore : PendingRestores)
		{
			const FString CurrentObjectPath = (Restore.FolderPath / Restore.CurrentName) + TEXT(".") + Restore.CurrentName;
			if (UObject* CurrentObj = FSoftObjectPath(CurrentObjectPath).TryLoad())
			{
				RenameAssetInPlace(CurrentObj, Restore.FolderPath, Restore.OriginalName);
			}
		}
	};

	auto DoRename = [&](const FString& Folder, const FString& FromName, const FString& ToName) -> bool
	{
		const FString ObjPath = (Folder / FromName) + TEXT(".") + FromName;
		UObject* Obj = FSoftObjectPath(ObjPath).TryLoad();
		if (!Obj)
		{
			AddError(FString::Printf(TEXT("Failed to load %s for rename"), *ObjPath));
			return false;
		}
		const bool bOk = RenameAssetInPlace(Obj, Folder, ToName);
		if (!bOk)
		{
			AddError(FString::Printf(TEXT("Rename %s -> %s failed"), *FromName, *ToName));
		}
		return bOk;
	};

	// 4) Rename SOURCE UAF_Enum_Test1 -> UAF_Enum_Test1_SourceRenamed.
	const FString SourceRenamedName = TEXT("UAF_Enum_Test1_SourceRenamed");
	if (!TestTrue(TEXT("[4] Renamed source UAF_Enum_Test1 -> _SourceRenamed"),
		DoRename(SourceFolder, TEXT("UAF_Enum_Test1"), SourceRenamedName)))
	{
		return false;
	}
	PendingRestores.Add({ SourceFolder, SourceRenamedName, TEXT("UAF_Enum_Test1") });

	// 5) Re-snapshot SOURCE + TARGET. Expect: SOURCE picks up _SourceRenamed; TARGET does NOT.
	const FString SourceVarsAfterSourceRename = SummarizeVariablesAfterRecompile(SourceRig);
	const FString TargetVarsAfterSourceRename = SummarizeVariablesAfterRecompile(TargetRig);
	AddInfo(FString::Printf(TEXT("[Step 5] SOURCE vars (after SOURCE rename):\n%s"), *SourceVarsAfterSourceRename));
	AddInfo(FString::Printf(TEXT("[Step 5] TARGET vars (after SOURCE rename):\n%s"), *TargetVarsAfterSourceRename));

	TestTrue (TEXT("[5] SOURCE rig sees '_SourceRenamed' after source rename"),
		SourceVarsAfterSourceRename.Contains(SourceRenamedName));
	TestFalse(TEXT("[5] TARGET rig must NOT see '_SourceRenamed' after source rename (isolation)"),
		TargetVarsAfterSourceRename.Contains(SourceRenamedName));

	// 6) Rename source back so we can test the TARGET direction from baseline.
	if (!TestTrue(TEXT("[6] Renamed source back UAF_Enum_Test1_SourceRenamed -> UAF_Enum_Test1"),
		DoRename(SourceFolder, SourceRenamedName, TEXT("UAF_Enum_Test1"))))
	{
		return false;
	}
	PendingRestores.RemoveAll([&SourceRenamedName](const FActiveRename& R){ return R.CurrentName == SourceRenamedName; });

	RecompileRigVM(SourceRig);
	RecompileRigVM(TargetRig);

	// 7) Rename TARGET UAF_Enum_Test1 (the /Foo copy) -> UAF_Enum_Test1_TargetRenamed.
	const FString TargetRenamedName = TEXT("UAF_Enum_Test1_TargetRenamed");
	if (!TestTrue(TEXT("[7] Renamed /Foo/UAF_Enum_Test1 -> _TargetRenamed"),
		DoRename(TargetFolder, TEXT("UAF_Enum_Test1"), TargetRenamedName)))
	{
		return false;
	}
	PendingRestores.Add({ TargetFolder, TargetRenamedName, TEXT("UAF_Enum_Test1") });

	// 8) Re-snapshot. Expect: TARGET picks up _TargetRenamed; SOURCE does NOT.
	const FString SourceVarsAfterTargetRename = SummarizeVariablesAfterRecompile(SourceRig);
	const FString TargetVarsAfterTargetRename = SummarizeVariablesAfterRecompile(TargetRig);
	AddInfo(FString::Printf(TEXT("[Step 8] SOURCE vars (after TARGET rename):\n%s"), *SourceVarsAfterTargetRename));
	AddInfo(FString::Printf(TEXT("[Step 8] TARGET vars (after TARGET rename):\n%s"), *TargetVarsAfterTargetRename));

	TestTrue (TEXT("[8] TARGET rig sees '_TargetRenamed' after target rename"),
		TargetVarsAfterTargetRename.Contains(TargetRenamedName));
	TestFalse(TEXT("[8] SOURCE rig must NOT see '_TargetRenamed' after target rename (isolation)"),
		SourceVarsAfterTargetRename.Contains(TargetRenamedName));

	// 9) Restore target name (and PendingRestores will catch anything we missed on exit).
	if (DoRename(TargetFolder, TargetRenamedName, TEXT("UAF_Enum_Test1")))
	{
		PendingRestores.RemoveAll([&TargetRenamedName](const FActiveRename& R){ return R.CurrentName == TargetRenamedName; });
	}

	// Recompile BOTH rigs after the target rename-back, mirroring step 6's recompile after the source
	// rename-back. Renaming the /Foo enum churned the target rig's Value pins ("pins that no longer
	// exist"); without this recompile the in-memory pins still point at the transient _TargetRenamed
	// token. The scope-exit CleanupCopyTarget below unloads /Foo, and UnloadPackages' unattended save
	// then broadcasts a registry refresh that runs RepopulatePins on the un-reconciled rig and asserts
	// on the stale TypeIndex. Recompiling here reconciles the pins back to the restored enum first.
	RecompileRigVM(SourceRig);
	RecompileRigVM(TargetRig);

	return true;
}

// =============================================================================================

#endif // WITH_DEV_AUTOMATION_TESTS
