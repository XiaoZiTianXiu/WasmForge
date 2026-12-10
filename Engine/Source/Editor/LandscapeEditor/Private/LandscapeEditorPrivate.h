// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Logging/LogMacros.h"

#include "Containers/Map.h"

DECLARE_LOG_CATEGORY_EXTERN(LogLandscapeTools, Log, All);

class ALandscapeProxy;
class ULandscapeLayerInfoObject;
class FMenuBuilder;
struct FAssetData;
struct FEditLayerMenuBlock;
using FEditLayerCategoryToEntryMap = TMap<FName, FEditLayerMenuBlock>;


namespace UE::Landscape::Editor::Private
{ 

	namespace Mode
	{
		static const FName Manage(TEXT("ToolMode_Manage"));
		static const FName Sculpt(TEXT("ToolMode_Sculpt"));
		static const FName Paint(TEXT("ToolMode_Paint"));
	}

	namespace Tool
	{
		static const FName NoTool(TEXT("NoTool"));

		static const FName NewLandscape(TEXT("NewLandscape"));
		static const FName ResizeLandscape(TEXT("ResizeLandscape"));
		static const FName ImportExport(TEXT("ImportExport"));

		static const FName Sculpt(TEXT("Sculpt"));
		static const FName Erase(TEXT("Erase"));
		static const FName Paint(TEXT("Paint"));
		static const FName Smooth(TEXT("Smooth"));
		static const FName Flatten(TEXT("Flatten"));
		static const FName Ramp(TEXT("Ramp"));
		static const FName Erosion(TEXT("Erosion"));
		static const FName HydraErosion(TEXT("HydraErosion"));
		static const FName Noise(TEXT("Noise"));
		static const FName Visibility(TEXT("Visibility"));
		static const FName BlueprintBrush(TEXT("BlueprintBrush"));

		static const FName Select(TEXT("Select"));
		static const FName AddComponent(TEXT("AddComponent"));
		static const FName DeleteComponent(TEXT("DeleteComponent"));
		static const FName MoveToLevel(TEXT("MoveToLevel"));

		static const FName Mask(TEXT("Mask"));
		static const FName CopyPaste(TEXT("CopyPaste"));
		static const FName Mirror(TEXT("Mirror"));

		static const FName Splines(TEXT("Splines"));
	}

	namespace Brush
	{
		static const FName Circle(TEXT("BrushSet_Circle"));
		static const FName Alpha(TEXT("BrushSet_Alpha"));
		static const FName Pattern(TEXT("BrushSet_Pattern"));
		static const FName Component(TEXT("BrushSet_Component"));
		static const FName Gizmo(TEXT("BrushSet_Gizmo"));
		static const FName Splines(TEXT("BrushSet_Splines"));
		static const FName Dummy(TEXT("BrushSet_Dummy")); // not mapped to command list
	}

	namespace Falloff
	{
		static const FName Smooth(TEXT("Circle_Smooth"));
		static const FName Linear(TEXT("Circle_Linear"));
		static const FName Spherical(TEXT("Circle_Spherical"));
		static const FName Tip(TEXT("Circle_Tip"));
	}

	int32 GetMaxSizeInComponents();
	TOptional<FString> GetImportExportFilename(const FString& InDialogTitle, const FString& InStartPath, const FString& InDialogTypeString, bool bInImporting);

	void SaveLandscapeProxies(UWorld* InWorld, TArrayView<ALandscapeProxy*> Proxies);

	TArray<FAssetData> GetLandscapeTargetLayerInfoAssets();
	TOptional<FAssetData> FindLandscapeTargetLayerInfoAsset(const FName& LayerName, const FString& TargetLayerAssetPackagePath);

	// Edit layer context menu customization
	void BuildContextMenuFromCategoryEntryMap(const FEditLayerCategoryToEntryMap& InMap, FMenuBuilder& OutMenuBuilder);
}


