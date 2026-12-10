// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UInteractiveTool;
class UPolyEditActivityContext;
class UPolyEditPreviewMesh;

namespace UE {
namespace Geometry {
namespace PolyEditActivityUtil {

	enum class EPreviewMaterialType
	{
		SourceMaterials, PreviewMaterial, UVMaterial
	};

	UPolyEditPreviewMesh* CreatePolyEditPreviewMesh(UInteractiveTool& Tool, const UPolyEditActivityContext& ActivityContext);

	void UpdatePolyEditPreviewMaterials(UInteractiveTool& Tool, const UPolyEditActivityContext& ActivityContext,
		UPolyEditPreviewMesh& EditPreviewMesh, EPreviewMaterialType MaterialType);

}}}