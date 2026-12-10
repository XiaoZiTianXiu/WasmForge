// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextAnimationGraphItemDetails.h"

#include "AnimNextAnimGraphWorkspaceAssetUserData.h"
#include "ClassIconFinder.h"
#include "Toolkits/AssetEditorToolkitMenuContext.h"
#include "Entries/AnimNextAnimationGraphEntry.h"
#include "WorkspaceItemMenuContext.h"
#include "IWorkspaceEditor.h"
#include "ScopedTransaction.h"
#include "RigVMModel/RigVMClient.h"
#include "ToolMenus.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "Graph/AnimNextAnimationGraph_EditorData.h"

#define LOCTEXT_NAMESPACE "FAnimNextAnimationGraphItemDetails"

namespace UE::UAF::Editor
{
const FSlateBrush* FAnimNextAnimationGraphItemDetails::GetItemIcon(const FWorkspaceOutlinerItemExport& Export) const
{
	return FAppStyle::GetBrush(TEXT("GraphEditor.EventGraph_24x"));
}

}

#undef LOCTEXT_NAMESPACE // "FAnimNextGraphItemDetails"