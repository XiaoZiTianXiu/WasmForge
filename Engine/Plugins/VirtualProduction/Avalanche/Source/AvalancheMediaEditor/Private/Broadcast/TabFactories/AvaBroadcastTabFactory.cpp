// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaBroadcastTabFactory.h"

#include "Broadcast/AvaBroadcastEditor.h"

FAvaBroadcastTabFactory::FAvaBroadcastTabFactory(const FName& InTabID, const TSharedPtr<FAvaBroadcastEditor>& InBroadcastEditor)
	: FWorkflowTabFactory(InTabID, InBroadcastEditor)
	, BroadcastEditorWeak(InBroadcastEditor)
{
}
