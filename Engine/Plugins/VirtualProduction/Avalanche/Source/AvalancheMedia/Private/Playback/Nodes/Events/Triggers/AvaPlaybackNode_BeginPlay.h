// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Playback/Nodes/Events/AvaPlaybackNodeTrigger.h"
#include "AvaPlaybackNode_BeginPlay.generated.h"

class FText;

UCLASS()
class UAvaPlaybackNode_BeginPlay : public UAvaPlaybackNodeTrigger
{
	GENERATED_BODY()

public:
	virtual FText GetNodeDisplayNameText() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual void NotifyPlaybackStateChanged(bool bPlaying) override;
};
