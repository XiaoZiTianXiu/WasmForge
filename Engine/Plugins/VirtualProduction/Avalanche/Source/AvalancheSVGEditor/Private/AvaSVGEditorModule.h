// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Modules/ModuleManager.h"

class AActor;
class ASVGShapesParentActor;
class FBindingContext;
class IAvalancheInteractiveToolsModule;
class UEdMode;
struct FAvaInteractiveToolsToolParameters;

class FAvaSVGEditorModule : public IModuleInterface
{
public:
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;

private:
	void OnSVGActorSplit(ASVGShapesParentActor* InSVGShapesParent);
	void OnSVGShapesUpdated(AActor* InActor) const;
};
