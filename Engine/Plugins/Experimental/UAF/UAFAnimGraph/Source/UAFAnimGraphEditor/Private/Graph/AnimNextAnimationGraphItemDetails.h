// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Common/AnimNextAssetItemDetails.h"

namespace UE::UAF::Editor
{

class FAnimNextAnimationGraphItemDetails : public FAnimNextAssetItemDetails
{
public:
	FAnimNextAnimationGraphItemDetails() = default;
	
	UAFANIMGRAPHEDITOR_API virtual const FSlateBrush* GetItemIcon(const FWorkspaceOutlinerItemExport& Export) const override;

};

}
