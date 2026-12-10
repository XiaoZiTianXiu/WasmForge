// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

#define UE_API GEOMETRYMODE_API

class FName;

typedef FName FEditorModeID;

struct FGeometryEditingModes
{
	static UE_API FEditorModeID EM_Geometry;
	static UE_API FEditorModeID EM_Bsp;
	static UE_API FEditorModeID EM_TextureAlign;
};
/**
 * Geometry mode module
 */
class FGeometryModeModule : public IModuleInterface
{
public:
	// IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	// End of IModuleInterface
};

#undef UE_API
