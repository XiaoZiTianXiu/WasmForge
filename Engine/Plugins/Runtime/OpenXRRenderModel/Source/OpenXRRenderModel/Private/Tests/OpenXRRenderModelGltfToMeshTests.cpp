// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenXRRenderModelGltfToMesh.h"
#include "Engine/StaticMesh.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FString PluginFixturePath(const TCHAR* Name)
	{
		return FPaths::Combine(
			FPaths::EnginePluginsDir(),
			TEXT("Runtime/OpenXRRenderModel/Source/OpenXRRenderModel/Private/Tests/Fixtures"),
			Name);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenXRRenderModelGltfEmptyBuffer,
	"OpenXRRenderModel.GltfToMesh.EmptyBuffer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FOpenXRRenderModelGltfEmptyBuffer::RunTest(const FString& Parameters)
{
	UStaticMesh* M = OpenXRRenderModel::BuildTransientStaticMesh({}, TEXT("empty"));
	TestNull(TEXT("Empty buffer returns nullptr"), M);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenXRRenderModelGltfCubeLoads,
	"OpenXRRenderModel.GltfToMesh.CubeLoads",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FOpenXRRenderModelGltfCubeLoads::RunTest(const FString& Parameters)
{
	TArray<uint8> Buffer;
	if (!FFileHelper::LoadFileToArray(Buffer, *PluginFixturePath(TEXT("cube.glb"))))
	{
		AddError(TEXT("Failed to load cube.glb fixture"));
		return false;
	}

	UStaticMesh* M = OpenXRRenderModel::BuildTransientStaticMesh(Buffer, TEXT("cube"));
	TestNotNull(TEXT("cube.glb produces a non-null mesh"), M);
	if (!M)
	{
		return false;
	}
	TestTrue(TEXT("Mesh has render data"), M->GetRenderData() != nullptr);
	TestTrue(TEXT("Mesh has at least one LOD"), M->GetNumLODs() >= 1);

	const FBox Bounds = M->GetBoundingBox();
	// Cube generated as 2m on each side (extent 1m). After GLTFCore's parse and the OpenXR-UE
	// {-z, x, y} * 100 convention applied during mesh build, the cube is rotated 90° around UE Z
	// but still ~100cm extent on each axis. Tolerance 10cm absorbs floating-point + Blender export
	// idiosyncrasies.
	TestTrue(TEXT("Bounds X extent ~100cm"), FMath::IsNearlyEqual(Bounds.GetExtent().X, 100.f, 10.f));
	TestTrue(TEXT("Bounds Y extent ~100cm"), FMath::IsNearlyEqual(Bounds.GetExtent().Y, 100.f, 10.f));
	TestTrue(TEXT("Bounds Z extent ~100cm"), FMath::IsNearlyEqual(Bounds.GetExtent().Z, 100.f, 10.f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenXRRenderModelGltfTruncated,
	"OpenXRRenderModel.GltfToMesh.TruncatedBuffer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FOpenXRRenderModelGltfTruncated::RunTest(const FString& Parameters)
{
	TArray<uint8> Buffer;
	if (!FFileHelper::LoadFileToArray(Buffer, *PluginFixturePath(TEXT("cube-truncated.glb"))))
	{
		AddError(TEXT("Failed to load cube-truncated.glb fixture"));
		return false;
	}

	UStaticMesh* M = OpenXRRenderModel::BuildTransientStaticMesh(Buffer, TEXT("cube-truncated"));
	TestNull(TEXT("Truncated buffer returns nullptr (no crash)"), M);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
