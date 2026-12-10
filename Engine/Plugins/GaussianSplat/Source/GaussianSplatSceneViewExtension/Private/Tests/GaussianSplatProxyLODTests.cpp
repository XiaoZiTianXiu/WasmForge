// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "GaussianSplatRenderPipeline.h"
#include "Misc/AutomationTest.h"
#include "RenderGraphResources.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatProxyLODTest, "GaussianSplat.HierarchyAccess.ProxyLODQueries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatProxyLODTest::RunTest(const FString& Parameters)
{
	FGaussianSplatRenderProxy Proxy;
	TestEqual(TEXT("Empty proxy has no splats"), Proxy.GetNumSplats(Proxy.GetFinestLODLevel()), 0u);

	// Budget reduction preserves source LOD indices instead of making LOD2 become LOD0.
	Proxy.NumSplats = 96;
	Proxy.FinestLODLevel = 2;
	Proxy.LODSplatCounts = { 0, 0, 64, 32 };
	TestEqual(TEXT("Finest available level is the source LOD2"), Proxy.GetFinestLODLevel(), 2);
	TestEqual(TEXT("Finest-level query excludes coarser splats"), Proxy.GetNumSplats(Proxy.GetFinestLODLevel()), 64u);
	TestEqual(TEXT("Coarser level can be queried independently"), Proxy.GetNumSplats(3), 32u);
	TestEqual(TEXT("Removed source level has no splats"), Proxy.GetNumSplats(0), 0u);
	TestEqual(TEXT("Negative level has no splats"), Proxy.GetNumSplats(-1), 0u);
	TestEqual(TEXT("Past-end level has no splats"), Proxy.GetNumSplats(4), 0u);

	// The debug splat cap exposes only a subset of the finest available level.
	Proxy.NumSplats = 10;
	Proxy.LODSplatCounts.SetNum(Proxy.GetFinestLODLevel() + 1);
	Proxy.LODSplatCounts[Proxy.GetFinestLODLevel()] = Proxy.NumSplats;
	TestEqual(TEXT("Finest-level query respects the debug cap"), Proxy.GetNumSplats(Proxy.GetFinestLODLevel()), 10u);
	TestEqual(TEXT("Debug cap excludes coarser levels"), Proxy.GetNumSplats(3), 0u);

	// Niagara creates a single level without an asset LOD hierarchy.
	Proxy.NumSplats = 17;
	Proxy.FinestLODLevel = 0;
	Proxy.LODSplatCounts = { 17 };
	TestEqual(TEXT("Single-level query returns all generated splats"), Proxy.GetNumSplats(Proxy.GetFinestLODLevel()), 17u);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
