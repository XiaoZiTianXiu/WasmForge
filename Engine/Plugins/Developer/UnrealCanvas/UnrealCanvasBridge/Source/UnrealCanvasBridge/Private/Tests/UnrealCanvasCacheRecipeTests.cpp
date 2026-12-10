// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "Editor.h"
#include "RenderUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasCacheMeshRecipeSubstrate,
	"UnrealCanvas.AssetCache.MeshRecipeSubstrate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasCacheMeshRecipeSubstrate::RunTest(const FString& Parameters)
{
	const FString Recipe = UUnrealCanvasAssetConversionCache::RecipeForKind(TEXT("mesh"));
	TestEqual(TEXT("The mesh recipe names this session's Substrate setting"),
		Recipe, Substrate::IsSubstrateEnabled() ? FString(TEXT("mesh3substrate")) : FString(TEXT("mesh3")));

	// Entries of the other setting and of earlier versions stay in the mesh folder for eviction and the sweep.
	for (const TCHAR* Other : { TEXT("mesh3"), TEXT("mesh3substrate"), TEXT("mesh2"), TEXT("mesh1") })
	{
		const FUnrealCanvasConversionKindDesc* Desc = UUnrealCanvasAssetConversionCache::FindConversionKindForRecipe(Other);
		TestTrue(FString::Printf(TEXT("%s maps to the mesh kind"), Other), Desc != nullptr && Desc->Kind == TEXT("mesh"));
	}
	TestNull(TEXT("A variant alone names no kind"), UUnrealCanvasAssetConversionCache::FindConversionKindForRecipe(TEXT("substrate")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasCacheConversionProgress,
	"UnrealCanvas.AssetCache.ConversionProgress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasCacheConversionProgress::RunTest(const FString& Parameters)
{
	const UUnrealCanvasAssetConversionCache* Cache = GEditor ? GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>() : nullptr;
	if (Cache == nullptr)
	{
		AddError(TEXT("The conversion cache does not run in the editor"));
		return false;
	}
	using EStage = FUnrealCanvasConversionProgress::EStage;
	const FString Unknown = FString::ChrN(64, TEXT('e'));
	TestTrue(TEXT("An artifact nobody asked for is not converting"), Cache->GetConversionProgress(TEXT("mesh"), Unknown).Stage == EStage::None);
	TestTrue(TEXT("A kind with no recipe has no conversion"), Cache->GetConversionProgress(TEXT("nokind"), Unknown).Stage == EStage::None);
	TestTrue(TEXT("A malformed hash has no conversion"), Cache->GetConversionProgress(TEXT("mesh"), TEXT("not-a-hash")).Stage == EStage::None);

	// A first conversion in a session still gets an estimate.
	const FUnrealCanvasConversionKindDesc* Mesh = UUnrealCanvasAssetConversionCache::FindConversionKind(TEXT("mesh"));
	TestTrue(TEXT("The mesh kind estimates its imports before timing one"), Mesh != nullptr && Mesh->DefaultSecondsPerMB > 0.0);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
