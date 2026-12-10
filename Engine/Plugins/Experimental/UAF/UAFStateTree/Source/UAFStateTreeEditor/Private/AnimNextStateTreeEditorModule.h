// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAnimNextStateTreeEditorModule.h"
#include "UObject/TopLevelAssetPath.h"

namespace UE::UAF::StateTree
{
class FAnimNextStateTreeEditorModule : public IAnimNextStateTreeEditorModule
{
public:	
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	
private:
	FTopLevelAssetPath StateTreeClassPath;
};
}
