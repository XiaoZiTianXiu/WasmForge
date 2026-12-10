// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshMergeModule.h"
#include "MeshMergeUtilities.h"
#include "Modules/ModuleManager.h"
#include "ToolMenus.h"

class FMeshMergeModule : public IMeshMergeModule
{
public:
	virtual const IMeshMergeUtilities& GetUtilities() const override
	{
		return *dynamic_cast<const IMeshMergeUtilities*>(&Utilities);
	}

	virtual IMeshMergeUtilities& GetUtilities() override
	{
		return Utilities;
	}

	virtual void StartupModule() override
	{
		FModuleManager::Get().LoadModuleChecked("StaticMeshDescription");
	}

	virtual void ShutdownModule() override
	{
		UToolMenus::UnregisterOwner(this);
	}

protected:
	FMeshMergeUtilities Utilities;

};


IMPLEMENT_MODULE(FMeshMergeModule, MeshMergeUtilities);