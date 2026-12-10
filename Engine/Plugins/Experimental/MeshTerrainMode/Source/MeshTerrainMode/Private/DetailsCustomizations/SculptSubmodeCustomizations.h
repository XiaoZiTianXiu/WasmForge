// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MeshTerrainDetailCustomizations.h"

class SWidget;

namespace UE::MeshTerrain
{
	class FSculptBrushPropertiesCustomizations : public IMeshTerrainPropertyCustomization
	{
	public:
		static TSharedRef<IMeshTerrainPropertyCustomization> MakeInstance();
		virtual TMap<FName, FMeshTerrainCustomizationData> GetCustomizationData() override;
		virtual TMap<FName, FMeshTerrainEditConditionData> GetEditConditionData() override;
	private:
		static TSharedRef<SWidget> MakeBrushSizeWidget(FProperty* BrushSizeProperty, UObject* PropListOwner);
	};

	class FMeshEditingViewPropertiesCustomizations : public IMeshTerrainPropertyCustomization
	{
	public:
		static TSharedRef<IMeshTerrainPropertyCustomization> MakeInstance();
		virtual TMap<FName, FMeshTerrainEditConditionData> GetEditConditionData() override;
	};
}