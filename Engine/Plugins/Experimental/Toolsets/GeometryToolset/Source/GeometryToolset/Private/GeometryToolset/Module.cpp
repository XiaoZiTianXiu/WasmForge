// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

/**
 * Stub editor module for the Geometry Toolset plugin.
 *
 * The toolset itself is implemented in Python (see Content/Python/geometry_toolset)
 * because every operation is a thin wrapper over GeometryScript's reflected
 * UFunction library. The C++ side exists only to:
 *   - Mount the plugin so its Content/Python/init_unreal.py runs.
 *   - Honour PostEngineInit ordering so ToolsetRegistry is up before our
 *     init_unreal.py registers the GeometryTools class.
 *
 * If we ever need genuine C++ verbs (e.g. async geometry bake, multi-threaded
 * boolean batches, custom collision generation), they go in their own
 * UToolsetDefinition subclass and get registered here. Mirror the
 * BlockoutToolset module pattern.
 */
class FGeometryToolsetModule : public IModuleInterface
{
public:
	virtual void StartupModule() override {}
	virtual void ShutdownModule() override {}
};

IMPLEMENT_MODULE(FGeometryToolsetModule, GeometryToolset);
