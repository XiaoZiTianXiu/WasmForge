// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "HAL/FileManager.h"
#include "ISourceControlModule.h"
#include "UAFAdvancedCopyTestScratch.h"
#include "ISourceControlProvider.h"
#include "Modules/ModuleManager.h"

#include "RigVMRuntimeAsset.h"
#include "RigVMEditorAsset.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/RigVMNode.h"
#include "RigVMModel/Nodes/RigVMDispatchNode.h"
#include "RigVMCore/RigVMRegistry.h"
#include "RigVMCore/RigVMTemplate.h"
#include "UObject/Package.h"
#include "UObject/ReferenceChainSearch.h"
#include "UObject/Class.h"
#include "UObject/SoftObjectPath.h"

// =============================================================================================
// Move-then-reload regression coverage for RigVM assets.
//
// Repro of the "Could not find function for node ... DISPATCH_RigVMDispatch_CoreEquals" crash
// (RigVMCompiler.cpp checkf in TraverseCallExtern) that fires when a user moves a user-defined
// enum (or a folder containing it) via the content browser and then loads a consuming rig: the
// moved asset recompiles on load (UAF HandlePackageDone -> RecompileVM), and a dispatch node
// (e.g. Core Equals comparing that enum) fails to resolve because its path-derived CPPType token
// is stale after the move. This test drives a UE-DRIVEN MOVE (AssetTools::RenameAssets, which is
// exactly what the content browser move does), reloads the consuming rig from disk, and asserts
// the compile no longer crashes and every resolved dispatch node has a function.
//
// FIXTURES: the checked-in /UAFTestSuites/AdvancedCopy fixtures themselves, moved in place; a snapshot the test takes under
// the project's Saved folder puts them back on the way out, or at the start of the next run (UAFAdvancedCopyTestScratch.h).
// =============================================================================================

namespace UE::UAF::MoveReload::Tests
{

	// The consuming rig plus the two user-defined enums it compares with Core Equals nodes.
	static const TCHAR* GConsumingRigName = TEXT("ControlRigTest");
	static const TArray<FString> GMovedEnumNames = { TEXT("UAF_Enum_Test1"), TEXT("UAF_Enum_Test2") };

	static URigVMEditorAsset* GetEditorAsset(URigVMRuntimeAsset* RigVM)
	{
		if (!RigVM)
		{
			return nullptr;
		}
		UObject* EditorOnly = static_cast<IRigVMRuntimeAssetInterface*>(RigVM)->GetEditorOnlyData();
		return Cast<URigVMEditorAsset>(EditorOnly);
	}

	static URigVMRuntimeAsset* LoadRigVMRuntimeAsset(const FString& ObjectPath)
	{
		return Cast<URigVMRuntimeAsset>(FSoftObjectPath(ObjectPath).TryLoad());
	}

	/** Move a single asset to a new folder via the same API the content browser uses (creates a redirector). */
	static bool MoveAsset(UObject* AssetObject, const FString& NewPackagePath)
	{
		if (!AssetObject)
		{
			return false;
		}
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		TArray<FAssetRenameData> RenameData;
		RenameData.Emplace(AssetObject, NewPackagePath, AssetObject->GetName());
		const bool bOk = AssetTools.RenameAssets(RenameData);
		FAssetRegistryModule::GetRegistry().ScanPathsSynchronous({ NewPackagePath }, /*bForceRescan=*/true);
		return bOk;
	}

	/**
	 * Unloads the fixture tree and the scratch root (hosts first, then the types that can be unloaded, transaction buffer
	 * reset) so the next load is a genuine on-disk load. True when none of the named packages is resident afterwards.
	 */
	static bool UnloadAndPurge(FAutomationTestBase& Test, const TArray<FString>& PackageNames)
	{
		UE::UAF::AdvancedCopy::Tests::UnloadResidentTestPackages(Test);

		bool bAllGone = true;
		for (const FString& PackageName : PackageNames)
		{
			if (UPackage* Resident = FindPackage(nullptr, *PackageName))
			{
				bAllGone = false;
				// Name the holder: the failure is otherwise undiagnosable from the test output.
				UE_LOGF(LogTemp, Display, "%ls is still resident after the unload; shortest reference chain follows.", *PackageName);
				FReferenceChainSearch(Resident, EReferenceChainSearchMode::Shortest | EReferenceChainSearchMode::PrintResults);
			}
		}
		return bAllGone;
	}

	/**
	 * Count dispatch nodes across every model of a rig that are resolved (not wildcard) yet have no
	 * resolved function. This is exactly the condition the compiler asserts on in TraverseCallExtern,
	 * so a non-zero count means the asset would crash / fail to compile after the move.
	 */
	static int32 CountUnresolvedDispatchNodes(URigVMRuntimeAsset* RigVM, int32& OutNumDispatchNodes)
	{
		OutNumDispatchNodes = 0;
		int32 Count = 0;
		URigVMEditorAsset* EditorAsset = GetEditorAsset(RigVM);
		if (!EditorAsset)
		{
			return Count;
		}
		const FRigVMClient* Client = EditorAsset->GetRigVMClient();
		if (!Client)
		{
			return Count;
		}
		for (URigVMGraph* Model : Client->GetAllModels(/*bIncludeFunctionLibrary=*/true, /*bRecursive=*/true))
		{
			if (!Model)
			{
				continue;
			}
			for (URigVMNode* ModelNode : Model->GetNodes())
			{
				if (URigVMDispatchNode* DispatchNode = Cast<URigVMDispatchNode>(ModelNode))
				{
					++OutNumDispatchNodes;
					// A node whose factory is gone, or whose pins fell back to wildcards, is as broken as one that resolves to nothing.
					if (DispatchNode->GetFactory() == nullptr || DispatchNode->HasWildCardPin() || DispatchNode->GetResolvedFunction() == nullptr)
					{
						++Count;
					}
				}
			}
		}
		return Count;
	}

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMMoveReload_MoveThenReloadResolvesDispatchTest,
	"Animation.UAF.MoveReload.MoveThenReloadResolvesDispatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMMoveReload_MoveThenReloadResolvesDispatchTest::RunTest(const FString& Parameters)
{
	// This stream has no copy of the fixtures under /UAFTestSuites/AdvancedCopy (they were saved by a UE6 editor); nothing to run here.
	if (!FPackageName::DoesPackageExist(TEXT("/UAFTestSuites/AdvancedCopy/ControlRigTest"))) { return true; }
	using namespace UE::UAF::MoveReload::Tests;

	IAssetRegistry& AssetRegistry = FAssetRegistryModule::GetRegistry();

	// The move below runs on the fixtures themselves; the snapshot puts them back on the way out.
	const FString RootFolder = FString(UE::UAF::AdvancedCopy::Scratch::FixtureRoot);
	const FString SubFolder = FString(UE::UAF::AdvancedCopy::Scratch::MoveTargetRoot);
	if (!UE::UAF::AdvancedCopy::Tests::SnapshotFixtures(*this))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		UE::UAF::AdvancedCopy::Tests::RestoreFixtures(*this);
	};
	const FString RigObjectPathRoot = RootFolder / (FString(GConsumingRigName) + TEXT(".") + GConsumingRigName);
	const FString RigObjectPathMoved = SubFolder / (FString(GConsumingRigName) + TEXT(".") + GConsumingRigName);

	// Tolerate the type-reconcile churn the move + reload produces while the rig repoints from the old enum token to the
	// relocated one: transient reports during RepopulatePins / RefreshAllModels / Reconstruct. "Could not find function for
	// node" is deliberately NOT in this list: it is the error the fix under test removes, so it fails the test.
	AddExpectedError(TEXT("could not be resolved"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("has an incomplete type map"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("pins that no longer exist"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Cannot resolve external variable"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Original function"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Temporary function"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Missing expected permutation"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Source and target pin types are not compatible"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Unable to re-create link"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Cannot add pin Value due to invalid type"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Cannot add pin Argument"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Invalid pin type EUserDefinedEnum_"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Variable Node @@ is ill-formed"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedError(TEXT("Compilation data for public function"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);

	// AddExpectedError treats patterns as regex - use Plain for messages with regex metacharacters.
	// One ensure is tolerated, by its condition text, so a different ensure still fails the test: RigVMController's
	// "TypeIndex != INDEX_NONE" fires while pins are reconciled against a type that is mid-move. The lines that follow a handled
	// ensure (header, callstack frames, separators) carry no condition of their own and only appear after a condition line.
	AddExpectedErrorPlain(TEXT("=== Handled ensure: ==="), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedErrorPlain(TEXT("Ensure condition failed: TypeIndex != INDEX_NONE"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedErrorPlain(TEXT("[Callstack]"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedErrorPlain(TEXT("Stack:"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);

	// The handled-ensure dump emits blank separator lines at Error severity (empty "LogOutputDevice: ").
	AddExpectedError(TEXT("^$"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1, /*IsRegex=*/true);
	AddExpectedErrorPlain(TEXT("begin: stack for UAT"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);
	AddExpectedErrorPlain(TEXT("end: stack for UAT"), EAutomationExpectedErrorFlags::Contains, /*ExpectedOccurrences=*/-1);

	// The working set is in a scratch mount; the engine's counter-based scope is enough and leaves the provider connected.
	FScopedDisableSourceControl DisableSourceControl;

	// 1) Baseline: load the rig at its original location and confirm it compiles cleanly.
	URigVMRuntimeAsset* BaselineRig = LoadRigVMRuntimeAsset(RigObjectPathRoot);
	if (!TestNotNull(TEXT("Loaded ControlRigTest at its original path"), BaselineRig))
	{
		return false;
	}
	int32 NumBaselineDispatchNodes = 0;
	TestEqual(TEXT("Baseline rig has no unresolved dispatch nodes before the move"),
		CountUnresolvedDispatchNodes(BaselineRig, NumBaselineDispatchNodes), 0);
	if (!TestTrue(TEXT("The rig has dispatch nodes to resolve (an empty walk would prove nothing)"), NumBaselineDispatchNodes > 0))
	{
		return false;
	}

	// 2) UE-driven move: relocate the two user-defined enums into the Moved/ subfolder. This is exactly
	//    what a content-browser move of a folder does - it renames the asset and leaves a redirector.
	for (const FString& EnumName : GMovedEnumNames)
	{
		UObject* EnumObj = FSoftObjectPath(RootFolder / (EnumName + TEXT(".") + EnumName)).TryLoad();
		if (!TestNotNull(*FString::Printf(TEXT("Loaded enum %s for move"), *EnumName), EnumObj))
		{
			return false;
		}
		if (!TestTrue(*FString::Printf(TEXT("Moved enum %s into Moved/"), *EnumName), MoveAsset(EnumObj, SubFolder)))
		{
			return false;
		}
	}

	// 3) Force a genuine on-disk reload of the rig: unload everything then load fresh from the original
	//    path. On load the rig recompiles (the crash path); its enum refs follow the redirectors to Moved/
	//    but the path-derived CPPType tokens on its Core Equals pins are stale.
	{
		// Only the rig has to leave memory. Its enums cannot: a user-defined type that has been a property-bag member is held
		// by a transient RF_Standalone UPropertyBag for the rest of the session, and a rig loading from disk against live enums
		// reached through redirectors is exactly the editor-session case.
		TArray<FString> MustBeGone;
		MustBeGone.Add(RootFolder / GConsumingRigName);
		MustBeGone.Add(SubFolder / GConsumingRigName);
		if (!TestTrue(TEXT("The rig left memory before the reload (otherwise the reload hands back the resident object)"), UnloadAndPurge(*this, MustBeGone)))
		{
			return false;
		}
	}

	URigVMRuntimeAsset* ReloadedRig = LoadRigVMRuntimeAsset(RigObjectPathRoot);
	if (!TestNotNull(TEXT("Reloaded ControlRigTest after moving its enums (must not crash on compile)"), ReloadedRig))
	{
		return false;
	}

	// 4) The real gate: after the move + reload, every resolved dispatch node must still have a function.
	//    Before the fix the compiler asserted here; the fix reconciles the stale enum tokens so the Core
	//    Equals dispatch resolves against the moved enum.
	if (!TestNotNull(TEXT("Reloaded rig has editor data (the compile ran)"), GetEditorAsset(ReloadedRig)))
	{
		return false;
	}
	int32 NumReloadedDispatchNodes = 0;
	TestEqual(TEXT("Reloaded rig has no unresolved dispatch nodes after the enum move"),
		CountUnresolvedDispatchNodes(ReloadedRig, NumReloadedDispatchNodes), 0);
	TestEqual(TEXT("The reloaded rig has the same dispatch nodes as the baseline"), NumReloadedDispatchNodes, NumBaselineDispatchNodes);


	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
