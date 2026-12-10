// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IWorkspaceOutlinerItemDetails.h"

namespace UE::UAF::Editor
{

class FAnimNextModuleItemDetails : public UE::Workspace::IWorkspaceOutlinerItemDetails
{
public:
	FAnimNextModuleItemDetails() = default;
	virtual ~FAnimNextModuleItemDetails() override = default;
	virtual const FSlateBrush* GetItemIcon(const FWorkspaceOutlinerItemExport& Export) const override;
};

}
