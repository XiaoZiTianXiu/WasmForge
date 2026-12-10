// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"
#include "SkeletalMeshModelingModeToolExtensions.h"

struct FExtensionToolDescription;
struct FExtensionToolQueryInfo;
class IControlRigEditor;
class FUICommandList;
class FExtender;
class FRigVMEditorBase;

/**
 * FDirectMeshControlModule is the main editor module for the Direct Mesh Control plugin.
 */
class FDirectMeshControlModule : public IModuleInterface, public ISkeletalMeshModelingModeToolExtension
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** IModelingModeToolExtension implementation */
	virtual FText GetExtensionName() override;
	virtual FText GetToolSectionName() override;
	virtual bool GetExtensionExtendedInfo(FModelingModeExtensionExtendedInfo& InfoOut) override;
	virtual void GetExtensionTools(const FExtensionToolQueryInfo& InQueryInfo, TArray<FExtensionToolDescription>& OutTools) override;
};