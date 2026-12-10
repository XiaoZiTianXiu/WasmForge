// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkflowOrientedApp/WorkflowTabFactory.h"

class FAvaRundownEditor;

//Base class for all Tab Factories in Ava Rundown Editor
class FAvaRundownTabFactory : public FWorkflowTabFactory
{
public:

	FAvaRundownTabFactory(const FName& InTabID, const TSharedPtr<FAvaRundownEditor>& InRundownEditor);

protected:

	TWeakPtr<FAvaRundownEditor> RundownEditorWeak;
};

