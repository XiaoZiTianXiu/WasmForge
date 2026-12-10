// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FMeshTerrainDetailsSections
{
public:
	static FMeshTerrainDetailsSections* Get();
	static void Initialize();

	static TMap<FName, FName> GetSectionMappings(const FName& SectionName);
private:
	FMeshTerrainDetailsSections();
	~FMeshTerrainDetailsSections() { };

	static void RegisterSculptSubmodeTabs();
	static void RegisterShapeSubmodeTabs();
	static void RegisterEditSubmodeTabs();
	static void RegisterCreateSubmodeTabs();
	static void RegisterPaintSubmodeTabs();
		
	static FMeshTerrainDetailsSections* Instance;
	static TMap<FName, TMap<FName, FName>> AllSectionMappings;
};