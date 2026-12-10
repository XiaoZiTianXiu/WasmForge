// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IWorkspaceEditor.h"
#include "WorkflowOrientedApp/WorkflowTabFactory.h"

namespace UE::UAF::Editor
{
	class SVariableWatch;
	
	struct FVariableWatchTabSummoner : public FWorkflowTabFactory
	{
	public:
		FVariableWatchTabSummoner(TSharedPtr<UE::Workspace::IWorkspaceEditor> InHostingApp);

	private:
		// FWorkflowTabFactory interface
		virtual TSharedRef<SWidget> CreateTabBody(const FWorkflowTabSpawnInfo& Info) const override;
		virtual FText GetTabToolTipText(const FWorkflowTabSpawnInfo& Info) const override;

		// The widget this tab spawner wraps
		TSharedPtr<SVariableWatch> Widget;
	};
}
