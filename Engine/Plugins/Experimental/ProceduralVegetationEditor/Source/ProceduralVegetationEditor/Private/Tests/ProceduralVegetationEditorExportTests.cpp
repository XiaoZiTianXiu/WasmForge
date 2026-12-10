// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Helpers/PVExportHelper.h"
#include "IAssetTools.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "Params/PVExportParams.h"

namespace UE::ProceduralVegetationEditor::ExportTests
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	struct FNaniteCase
	{
		const TCHAR* Name;
		bool bCreateNaniteFoliage;
		bool bVoxelize;
		bool bNaniteSupported;
		bool bNaniteFoliageSupported;
		bool bNaniteVoxelsSupported;
		bool bHasFoliage;

		/** A phrase from each expected warning, in order. */
		TArray<const TCHAR*> ExpectedWarnings;
	};
}

// Every combination the export can meet, since one machine can't produce them all for real.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPVEExportNaniteWarningsTest, "PVE.EditorSubsystem.Export.NaniteWarnings", UE::ProceduralVegetationEditor::ExportTests::TestFlags)
bool FPVEExportNaniteWarningsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ProceduralVegetationEditor::ExportTests;

	const FNaniteCase Cases[] =
	{
		{ TEXT("Nanite, Nanite foliage and voxels supported"), true, true, true, true, true, true, {} },
		{ TEXT("No Nanite support"), false, false, false, false, false, true, { TEXT("without Nanite") } },
		{ TEXT("No Nanite support, foliage merged"), true, false, false, false, false, true, { TEXT("doesn't support Nanite. Its foliage was merged") } },
		{ TEXT("No Nanite support, foliage kept as assembly parts"), true, false, false, true, false, true, { TEXT("doesn't support Nanite. Its foliage was kept as Nanite Assembly parts") } },
		{ TEXT("No Nanite support, no foliage"), true, false, false, true, false, false, { TEXT("without Nanite") } },
		{ TEXT("No Nanite support covers Voxelize"), false, true, false, false, false, true, { TEXT("without Nanite") } },
		{ TEXT("No Nanite foliage support"), true, false, true, false, false, true, { TEXT("Nanite Foliage isn't enabled") } },
		{ TEXT("Nanite foliage not requested"), false, false, true, false, false, true, {} },
		{ TEXT("No foliage to merge"), true, false, true, false, false, false, {} },
		{ TEXT("No voxel support"), false, true, true, false, false, true, { TEXT("without Voxelize shape preservation") } },
		{ TEXT("Voxels allowed without Nanite foliage"), false, true, true, false, true, true, {} },
		{ TEXT("Merged foliage and no voxels"), true, true, true, false, false, true,
			{ TEXT("Nanite Foliage isn't enabled"), TEXT("without Voxelize shape preservation") } },
	};

	for (const FNaniteCase& Case : Cases)
	{
		FPVExportParams Params;
		Params.MeshName = TEXT("TestMesh");
		Params.bCreateNaniteFoliage = Case.bCreateNaniteFoliage;
		Params.NaniteShapePreservation = Case.bVoxelize ? ENaniteShapePreservation::Voxelize : ENaniteShapePreservation::None;

		PV::Export::Internal::FNaniteExportSupport Support;
		Support.bNaniteSupported = Case.bNaniteSupported;
		Support.bNaniteFoliageSupported = Case.bNaniteFoliageSupported;
		Support.bNaniteVoxelsSupported = Case.bNaniteVoxelsSupported;

		const TArray<FString> Warnings = PV::Export::Internal::GatherNaniteWarnings(Params, Support, Case.bHasFoliage);

		if (!TestEqual(FString::Printf(TEXT("%s: number of warnings. Got: %s"), Case.Name, *FString::Join(Warnings, TEXT(" | "))), Warnings.Num(), Case.ExpectedWarnings.Num()))
		{
			continue;
		}
		for (int32 Index = 0; Index < Warnings.Num(); ++Index)
		{
			TestTrue(FString::Printf(TEXT("%s: warning %d mentions \"%s\". Got: %s"), Case.Name, Index, Case.ExpectedWarnings[Index], *Warnings[Index]),
				Warnings[Index].Contains(Case.ExpectedWarnings[Index]));
		}
	}
	return true;
}

// Engine content and engine plugins are covered by the Python tests; these cases need the editor's permission list or a project plugin.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPVEExportFolderGuardTest, "PVE.EditorSubsystem.Export.FolderGuard", UE::ProceduralVegetationEditor::ExportTests::TestFlags)
bool FPVEExportFolderGuardTest::RunTest(const FString& Parameters)
{
	using namespace PV::Export::Internal;

	FString Reason;
	TestTrue(TEXT("Project content can be exported to"), CanExportTo(TEXT("/Game/PVE_FolderGuardTest"), Reason));

	// Game feature plugins are project plugins, so project plugins must stay allowed.
	const TArray<TSharedRef<IPlugin>> Plugins = IPluginManager::Get().GetEnabledPluginsWithContent();
	if (const TSharedRef<IPlugin>* ProjectPlugin = Plugins.FindByPredicate([](const TSharedRef<IPlugin>& Plugin) { return Plugin->GetLoadedFrom() == EPluginLoadedFrom::Project; }))
	{
		const FString PluginFolder = (*ProjectPlugin)->GetMountedAssetPath() / TEXT("PVE_FolderGuardTest");
		TestTrue(FString::Printf(TEXT("A project plugin's content can be exported to: %s"), *PluginFolder), CanExportTo(PluginFolder, Reason));
	}
	else
	{
		AddInfo(TEXT("No project plugin with content is enabled, so the project plugin case wasn't tested."));
	}

	const FName PermissionOwner(TEXT("PVEExportFolderGuardTest"));
	const FString ReadOnlyFolder(TEXT("/Game/PVE_FolderGuardTest/ReadOnly"));
	IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, FStringView(ReadOnlyFolder));
	ON_SCOPE_EXIT
	{
		IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(PermissionOwner);
	};
	TestFalse(TEXT("A read-only folder is refused"), CanExportTo(ReadOnlyFolder, Reason));
	TestTrue(TEXT("A folder next to the read-only one can be exported to"), CanExportTo(TEXT("/Game/PVE_FolderGuardTest/Writable"), Reason));

	// The guard runs before the other checks, so a protected folder is reported as such even with an invalid mesh name.
	FExportTarget Target;
	Target.NodeName = TEXT("ExportA");
	Target.Params.ContentBrowserFolder.Path = ReadOnlyFolder;
	FString Error;
	TestFalse(TEXT("CheckExportTargets refuses a read-only folder"), CheckExportTargets({ Target }, /*bOverwriteExisting=*/false, Error));
	TestTrue(FString::Printf(TEXT("The error is the folder guard's. Got: %s"), *Error), Error.Contains(TEXT("this editor doesn't allow writing there")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
