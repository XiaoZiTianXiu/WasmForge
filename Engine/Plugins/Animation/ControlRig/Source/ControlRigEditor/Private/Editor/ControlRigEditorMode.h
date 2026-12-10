// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "WorkflowOrientedApp/WorkflowTabManager.h"
#include "Editor/ControlRigEditor.h"
#include "ControlRigBlueprintLegacy.h"
#if WITH_RIGVMLEGACYEDITOR
#include "BlueprintEditorModes.h"
#include "Editor/ControlRigLegacyEditor.h"
#endif
#include "Editor/RigVMNewEditorMode.h" 
#include "Editor/ControlRigNewEditor.h"

class UControlRigBlueprint;

#if WITH_RIGVMLEGACYEDITOR
class FControlRigLegacyEditorMode : public FBlueprintEditorApplicationMode
{
public:
	FControlRigLegacyEditorMode(const TSharedRef<FControlRigLegacyEditor>& InControlRigEditor, bool bCreateDefaultLayout = true);

	// FApplicationMode interface
	virtual void RegisterTabFactories(TSharedPtr<FTabManager> InTabManager) override;

protected:
	// Set of spawnable tabs
	FWorkflowAllowedTabSet TabFactories;

private:
	TWeakObjectPtr<UControlRigBlueprint> ControlRigBlueprintPtr;
};

class FModularRigLegacyEditorMode : public FControlRigLegacyEditorMode
{
public:
	FModularRigLegacyEditorMode(const TSharedRef<FControlRigLegacyEditor>& InControlRigEditor);

	// FApplicationMode interface
	virtual void RegisterTabFactories(TSharedPtr<FTabManager> InTabManager) override;

	// for now just don't open up the previous edited documents
	virtual void PostActivateMode() override {}
};
#endif

class FControlRigEditorMode : public FRigVMNewEditorMode
{
public:
	FControlRigEditorMode(const TSharedRef<FControlRigEditor>& InControlRigEditor, bool bCreateDefaultLayout = true);

	// FApplicationMode interface
	virtual void RegisterTabFactories(TSharedPtr<FTabManager> InTabManager) override;

private:
	TWeakInterfacePtr<IControlRigEditorAssetInterface> ControlRigBlueprintPtr;
};

class FModularRigEditorMode : public FControlRigEditorMode
{
public:
	FModularRigEditorMode(const TSharedRef<FControlRigEditor>& InControlRigEditor);

	// FApplicationMode interface
	virtual void RegisterTabFactories(TSharedPtr<FTabManager> InTabManager) override;

	// for now just don't open up the previous edited documents
	virtual void PostActivateMode() override {}
};

