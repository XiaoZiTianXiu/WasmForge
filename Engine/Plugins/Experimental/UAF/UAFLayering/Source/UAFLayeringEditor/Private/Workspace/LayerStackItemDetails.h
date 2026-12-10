// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IWorkspaceOutlinerItemDetails.h"

namespace UE::UAF::LayeringEditor
{
	class ULayerStackItemDetails : public UE::Workspace::IWorkspaceOutlinerItemDetails
	{
	public:
		virtual bool HandleSelected(const FToolMenuContext& ToolMenuContext) const override;
		virtual const FSlateBrush* GetItemIcon(const FWorkspaceOutlinerItemExport& Export) const override;
	};
	
	class ULayerStackLayerItemDetails : public UE::Workspace::IWorkspaceOutlinerItemDetails
	{
	public:
		virtual bool IsExpandedByDefault() const override;
		virtual FString GetDisplayString(const FWorkspaceOutlinerItemExport& Export) const override;
		virtual const FSlateBrush* GetItemIcon(const FWorkspaceOutlinerItemExport& Export) const override;
		virtual bool HandleSelected(const FToolMenuContext& ToolMenuContext) const override;
		virtual bool HandleDoubleClick(const FToolMenuContext& ToolMenuContext) const override;
		virtual int32 GetSortPriority(const FWorkspaceOutlinerItemExport& Export) const override;
	};
}

