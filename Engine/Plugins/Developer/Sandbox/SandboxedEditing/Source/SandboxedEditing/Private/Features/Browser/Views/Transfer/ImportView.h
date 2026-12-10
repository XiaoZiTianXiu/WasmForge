// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/Browser/ViewModels/Transfer/ImportWorkflow.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

namespace UE::SandboxedEditing
{
class FImportWorkflow;
class FSandboxControlsViewModel;
struct FImportWorkflowResult;

/** Presents dialogues for importing sandboxes. */
class FImportView : public FNoncopyable
{
public:
	
	explicit FImportView(const TSharedRef<FSandboxControlsViewModel>& InViewModel);
	~FImportView();
	
private:
	
	/** Produces the import workflow that the view binds to. */
	const TSharedRef<FSandboxControlsViewModel> ViewModel;
	
	void OnImportWorkflowStarted(FImportWorkflow& InWorkflow);
	void OnImportEnded(const FImportWorkflowResult& InImportResult);
};
}

