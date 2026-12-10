// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/UnrealCanvasPunchMeshViews.h"

#include "BufferVisualizationData.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "ToolSetupUtil.h"

namespace
{
	/** The material ToolSetupUtil::GetUVCheckerboardMaterial instances. Without
	 *  it (plugin content not mounted) that call returns the default material,
	 *  so the view is offered only when this package exists. */
	const TCHAR* UVCheckerPackage = TEXT("/MeshModelingToolsetExp/Materials/CheckerMaterial");

	/** Same cell count as the web viewer's checker. */
	constexpr double UVCheckerDensity = 16.0;

	TConstArrayView<FUnrealCanvasPunchMeshView> Views()
	{
		static const FUnrealCanvasPunchMeshView Table[] = {
			{ TEXT("unlit"), NAME_None, false, false, true },
			{ TEXT("baseColor"), FName(TEXT("BaseColor")) },
			{ TEXT("normal"), FName(TEXT("WorldNormal")) },
			{ TEXT("roughness"), FName(TEXT("Roughness")) },
			{ TEXT("metallic"), FName(TEXT("Metallic")) },
			{ TEXT("occlusion"), FName(TEXT("MaterialAO")) },
			{ TEXT("uvChecker"), NAME_None, false, true },
			{ TEXT("wireframe"), NAME_None, true, false },
		};
		return Table;
	}

	bool IsAvailable(const FUnrealCanvasPunchMeshView& View)
	{
		if (!View.BufferVisualization.IsNone())
		{
			return GetBufferVisualizationData().GetMaterial(View.BufferVisualization) != nullptr;
		}
		if (View.bUVChecker)
		{
			return FPackageName::DoesPackageExist(UVCheckerPackage);
		}
		return true;
	}
}

const FUnrealCanvasPunchMeshView* UnrealCanvasPunchMeshViews::Find(const FString& Id)
{
	for (const FUnrealCanvasPunchMeshView& View : Views())
	{
		if (Id == View.Id)
		{
			return IsAvailable(View) ? &View : nullptr;
		}
	}
	return nullptr;
}

TArray<FString> UnrealCanvasPunchMeshViews::Supported()
{
	TArray<FString> Ids = { TEXT("lit") };
	for (const FUnrealCanvasPunchMeshView& View : Views())
	{
		if (IsAvailable(View))
		{
			Ids.Add(View.Id);
		}
	}
	return Ids;
}

UMaterialInterface* UnrealCanvasPunchMeshViews::NewUVCheckerMaterial()
{
	return ToolSetupUtil::GetUVCheckerboardMaterial(UVCheckerDensity);
}
