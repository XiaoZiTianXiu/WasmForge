// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "WorkflowOrientedApp/ApplicationMode.h"
#include "WorkflowOrientedApp/WorkflowTabManager.h"

class FDMXEditor;

/**
 * Holds different DMX Editor modes identifiers
 * It could be more than one different layout for the editor
 */
struct FDMXEditorApplicationMode
{
	// Default layout for DMX editor
	static const FName DefaultsMode;

	static FText GetLocalizedMode(const FName InMode);

	/** No default constructor */
	FDMXEditorApplicationMode() = delete;
};

/**  Holds tabs layout and configuration for DMX default application mode */
class FDMXEditorDefaultApplicationMode : public FApplicationMode
{
public:
	FDMXEditorDefaultApplicationMode(TSharedPtr<FDMXEditor> InDMXEditor);

	//~ Begin FApplicationMode Interface
	virtual void RegisterTabFactories(TSharedPtr<FTabManager> InTabManager) override;
	//~ End FApplicationMode Interface

protected:
	TWeakPtr<FDMXEditor> DMXEditorCachedPtr;

	/** Set of spawnable tabs in Class Defaults mode */
	FWorkflowAllowedTabSet DefaultsTabFactories;
};
