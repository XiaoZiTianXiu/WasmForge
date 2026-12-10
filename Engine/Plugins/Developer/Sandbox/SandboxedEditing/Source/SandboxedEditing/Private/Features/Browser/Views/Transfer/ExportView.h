// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/Browser/ViewModels/Transfer/ExportWorkflow.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

namespace UE::SandboxedEditing
{
class FSandboxControlsViewModel;

/** Presents dialogues for exporting sandboxes. */
class FExportView : public FNoncopyable
{
public:
	
	explicit FExportView(const TSharedRef<FSandboxControlsViewModel>& InViewModel);
	~FExportView();
	
private:
	
	/** Produces the export workflow that the view binds to. */
	const TSharedRef<FSandboxControlsViewModel> ViewModel;

	void OnExportWorkflowStarted(FExportWorkflow& InWorkflow);
	void OnExportEnded(const FExportWorkflowResult& InResult);
};
}

