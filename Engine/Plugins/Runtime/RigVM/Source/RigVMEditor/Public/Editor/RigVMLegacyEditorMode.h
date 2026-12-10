// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_RIGVMLEGACYEDITOR

#include "CoreMinimal.h"
#include "WorkflowOrientedApp/WorkflowTabManager.h"
#include "RigVMBlueprintLegacy.h"
#include "BlueprintEditorModes.h"

class URigVMBlueprint;
class FRigVMLegacyEditor;

class FRigVMLegacyEditorMode : public FBlueprintEditorApplicationMode
{
public:
	FRigVMLegacyEditorMode(const TSharedRef<FRigVMLegacyEditor>& InRigVMEditor);

	// FApplicationMode interface
	virtual void RegisterTabFactories(TSharedPtr<FTabManager> InTabManager) override;

protected:
	// Set of spawnable tabs
	FWorkflowAllowedTabSet TabFactories;

private:
	TWeakObjectPtr<URigVMBlueprint> RigVMBlueprintPtr;
};

#endif