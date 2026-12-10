// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkflowOrientedApp/WorkflowTabFactory.h"

class FAvaBroadcastEditor;

//Base class for all Tab Factories in Ava Broadcast Editor
class FAvaBroadcastTabFactory : public FWorkflowTabFactory
{
public:
	
	FAvaBroadcastTabFactory(const FName& InTabID, const TSharedPtr<FAvaBroadcastEditor>& InBroadcastEditor);

protected:

	TWeakPtr<FAvaBroadcastEditor> BroadcastEditorWeak;
};

