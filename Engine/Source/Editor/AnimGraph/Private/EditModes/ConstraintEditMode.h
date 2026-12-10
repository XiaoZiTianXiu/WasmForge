// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNodeEditMode.h"
#include "UnrealWidgetFwd.h"

class FConstraintEditMode : public FAnimNodeEditMode
{
public:
	FConstraintEditMode();

	/** IAnimNodeEditMode interface */
	virtual void EnterMode(class UAnimGraphNode_Base* InEditorNode, struct FAnimNode_Base* InRuntimeNode) override;
	virtual void ExitMode() override;
private:

private:
	struct FAnimNode_Constraint* RuntimeNode;
	class UAnimGraphNode_Constraint* GraphNode;

	// storing current widget mode 
	mutable UE::Widget::EWidgetMode CurWidgetMode;
};
