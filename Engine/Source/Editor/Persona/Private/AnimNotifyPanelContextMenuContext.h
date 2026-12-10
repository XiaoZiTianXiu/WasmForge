// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Input/Events.h"
#include "AnimNotifyPanelContextMenuContext.generated.h"

class SAnimNotifyTrack;
struct INotifyNodeObjectInterface;
struct FAnimNotifyEvent; 

UCLASS()
class UAnimNotifyPanelContextMenuContext : public UObject
{
	GENERATED_BODY()

public:
	TWeakPtr<SAnimNotifyTrack> NotifyTrack = nullptr;
	INotifyNodeObjectInterface* NodeObject = nullptr;
	FAnimNotifyEvent* NotifyEvent = nullptr;
	int32 NotifyIndex = INDEX_NONE;
	int32 NodeIndex = INDEX_NONE;
	FPointerEvent MouseEvent; 
};
