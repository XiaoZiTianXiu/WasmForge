// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IWorkspaceOutlinerItemDetails.h"

class UUAFRigVMAssetEditorData;
enum class EAnimNextEditorDataNotifType : uint8;

namespace UE::UAF::Editor
{

class FAnimNextAssetItemDetails : public UE::Workspace::IWorkspaceOutlinerItemDetails
{
public:
	FAnimNextAssetItemDetails() = default;

	UAFEDITOR_API virtual const FSlateBrush* GetItemIcon(const FWorkspaceOutlinerItemExport& Export) const override;
	UAFEDITOR_API virtual bool HandleDoubleClick(const FToolMenuContext& ToolMenuContext) const override;

	static void RegisterToolMenuExtensions();
	static void UnregisterToolMenuExtensions();
};

}
