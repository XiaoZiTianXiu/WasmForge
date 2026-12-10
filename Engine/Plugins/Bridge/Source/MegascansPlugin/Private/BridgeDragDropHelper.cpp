// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "BridgeDragDropHelper.h"

TSharedPtr<FBridgeDragDropHelperImpl> FBridgeDragDropHelper::Instance;

void FBridgeDragDropHelper::Initialize()
{
	if (!Instance.IsValid())
	{
		Instance = MakeShareable(new FBridgeDragDropHelperImpl);
	}
}

void FBridgeDragDropHelperImpl::SetOnAddProgressiveStageData(FOnAddProgressiveStageDataCallbackInternal InDelegate)
{
    OnAddProgressiveStageDataDelegate = InDelegate;
}
