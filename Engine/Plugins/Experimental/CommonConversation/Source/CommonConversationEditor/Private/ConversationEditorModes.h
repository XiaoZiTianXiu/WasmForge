// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkflowOrientedApp/WorkflowTabManager.h"
#include "WorkflowOrientedApp/ApplicationMode.h"

class FConversationEditor;

//////////////////////////////////////////////////////////////////////
//

/** Application mode for main conversation editing mode */
class FConversationEditorApplicationMode_GraphView : public FApplicationMode
{
public:
	FConversationEditorApplicationMode_GraphView(TSharedPtr<FConversationEditor> InConversationEditor);

	virtual void RegisterTabFactories(TSharedPtr<FTabManager> InTabManager) override;
	virtual void PreDeactivateMode() override;
	virtual void PostActivateMode() override;

protected:
	TWeakPtr<FConversationEditor> ConversationEditor;

	// Set of spawnable tabs in behavior tree editing mode
	FWorkflowAllowedTabSet ConversationEditorTabFactories;
};
