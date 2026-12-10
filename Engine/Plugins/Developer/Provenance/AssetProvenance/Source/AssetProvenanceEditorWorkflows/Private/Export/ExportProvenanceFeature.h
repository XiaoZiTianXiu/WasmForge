// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Export/ExportListener.h"
#include "Export/ViewModels/ExportProvenanceViewModel.h"
#include "Export/Views/ExportProvenanceNotificationView.h"
#include "Export/Views/SidecarConflictView.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenanceEditorWorkflows
{
/**
 * Writes the provenance of exported assets into, or next to, the files they are exported to, for as long as it exists.
 *
 * Construct only once the editor engine is initialized.
 * @see UProvenanceEditorWorkflowSettings and UProvenanceEditorWorkflowUserSettings for what an export does.
 */
class FExportProvenanceFeature : public FNoncopyable
{
public:

	FExportProvenanceFeature();

private:

	const TSharedRef<FExportProvenanceViewModel> ViewModel;

	FExportProvenanceNotificationView NotificationView;
	FSidecarConflictView SidecarConflictView;

	/** Declared last, so it is destroyed first and no export reaches the view model while the views are gone. */
	FExportListener Listener;
};
}
