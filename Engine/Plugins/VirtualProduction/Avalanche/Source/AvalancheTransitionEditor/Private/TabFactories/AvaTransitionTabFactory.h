// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaTransitionEditor.h"
#include "WorkflowOrientedApp/WorkflowTabFactory.h"

/** Base class for all Tab Factories in Motion Design Transition Editor */
class FAvaTransitionTabFactory : public FWorkflowTabFactory
{
public:
	explicit FAvaTransitionTabFactory(FName InTabId, const TSharedRef<FAvaTransitionEditor>& InEditor)
		: FWorkflowTabFactory(InTabId, InEditor)
	{
	}

	TSharedPtr<FAvaTransitionEditor> GetEditor() const
	{
		return StaticCastSharedPtr<FAvaTransitionEditor>(HostingApp.Pin());
	}

protected:
	//~ Begin FWorkflowTabFactory
	virtual FTabSpawnerEntry& RegisterTabSpawner(TSharedRef<FTabManager> InTabManager, const FApplicationMode* InCurrentApplicationMode) const override;
	//~ End FWorkflowTabFactory

	ETabReadOnlyBehavior ReadOnlyBehavior = ETabReadOnlyBehavior::Disabled;
};
