// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Playback/Nodes/Events/AvaPlaybackNodeFlow.h"
#include "AvaPlaybackNode_Hub.generated.h"

class FText;
struct FAvaPlaybackEventParameters;

UCLASS()
class UAvaPlaybackNode_Hub : public UAvaPlaybackNodeFlow
{
	GENERATED_BODY()

public:
	virtual FText GetNodeDisplayNameText() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual int32 GetMaxChildNodes() const override { return MaxAllowedChildNodes; }

	virtual void TickEvent(float DeltaTime, FAvaPlaybackEventParameters& OutEventParameters) override;
};
