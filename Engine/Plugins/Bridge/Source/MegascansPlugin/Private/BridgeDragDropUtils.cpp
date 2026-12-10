// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "BridgeDragDropUtils.h"

TSharedPtr<FBridgeDragDropImpl> FBridgeDragDrop::Instance;

void FBridgeDragDrop::Initialize()
{
	if (!Instance.IsValid())
	{
		Instance = MakeShareable(new FBridgeDragDropImpl);
	}
}

void FBridgeDragDropImpl::SetOnAddProgressiveStageData(FOnAddProgressiveStageDataCallback InDelegate)
{
    OnAddProgressiveStageDataDelegate = InDelegate;
}
