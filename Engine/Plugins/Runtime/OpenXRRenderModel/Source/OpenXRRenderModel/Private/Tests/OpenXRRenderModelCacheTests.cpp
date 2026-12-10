// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Engine/StaticMesh.h"
#include "OpenXRRenderModelCache.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FOpenXRRenderModelCacheAddFindTest,
	"OpenXRRenderModel.Cache.AddFind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FOpenXRRenderModelCacheAddFindTest::RunTest(const FString& Parameters)
{
	FOpenXRRenderModelCache Cache;

	FOpenXRRenderModelCacheKey Key;
	Key.InteractionProfile = static_cast<XrPath>(0x1111);
	Key.DevicePath         = static_cast<XrPath>(0x2222);

	TestNull(TEXT("Empty cache returns null from Find"), Cache.Find(Key));
	TestEqual(TEXT("Empty cache Num() == 0"), Cache.Num(), 0);

	FOpenXRRenderModelCacheValue Value;
	Value.Mesh = nullptr;
	Cache.Add(Key, MoveTemp(Value));

	TestNotNull(TEXT("Find returns non-null after Add"), Cache.Find(Key));
	TestEqual(TEXT("Num() == 1 after single Add"), Cache.Num(), 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FOpenXRRenderModelCacheNegativeEntryTest,
	"OpenXRRenderModel.Cache.NegativeEntry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FOpenXRRenderModelCacheNegativeEntryTest::RunTest(const FString& Parameters)
{
	FOpenXRRenderModelCache Cache;

	FOpenXRRenderModelCacheKey Key;
	Key.InteractionProfile = static_cast<XrPath>(0xAAAA);
	Key.DevicePath         = static_cast<XrPath>(0xBBBB);

	FOpenXRRenderModelCacheValue Negative;
	Negative.Mesh        = nullptr;
	Negative.bIsNegative = true;
	Cache.Add(Key, MoveTemp(Negative));

	const FOpenXRRenderModelCacheValue* Found = Cache.Find(Key);
	TestNotNull(TEXT("Negative entry is findable"), Found);
	if (Found)
	{
		TestNull(TEXT("Negative entry preserves null Mesh"), Found->Mesh.Get());
		TestTrue(TEXT("Negative entry has bIsNegative=true"), Found->bIsNegative);
	}

	// Re-Add overwrites in place.
	FOpenXRRenderModelCacheValue Overwrite;
	Overwrite.Mesh        = nullptr;
	Overwrite.bIsNegative = true;
	Cache.Add(Key, MoveTemp(Overwrite));
	TestEqual(TEXT("Re-Add overwrites; Num() still 1"), Cache.Num(), 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FOpenXRRenderModelCacheDrainAllTest,
	"OpenXRRenderModel.Cache.DrainAll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FOpenXRRenderModelCacheDrainAllTest::RunTest(const FString& Parameters)
{
	FOpenXRRenderModelCache Cache;

	FOpenXRRenderModelCacheKey KeyA;
	KeyA.InteractionProfile = static_cast<XrPath>(0x1000);
	KeyA.DevicePath         = static_cast<XrPath>(0x2000);

	FOpenXRRenderModelCacheKey KeyB;
	KeyB.InteractionProfile = static_cast<XrPath>(0x1001);
	KeyB.DevicePath         = static_cast<XrPath>(0x2001);

	Cache.Add(KeyA, FOpenXRRenderModelCacheValue{});
	Cache.Add(KeyB, FOpenXRRenderModelCacheValue{});
	TestEqual(TEXT("Two entries before drain"), Cache.Num(), 2);

	const int32 Removed = Cache.DrainAll();
	TestEqual(TEXT("DrainAll removed both entries"), Removed, 2);
	TestEqual(TEXT("Cache empty after DrainAll"), Cache.Num(), 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
