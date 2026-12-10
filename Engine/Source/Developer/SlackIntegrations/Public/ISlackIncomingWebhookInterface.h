// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FSlackIncomingWebhook;
struct FSlackMessage;

/**
 * Public interface for accessing Slack incoming webhook methods
 */
class ISlackIncomingWebhookInterface
{
public:
	virtual bool SendMessage(const FSlackIncomingWebhook& InWebhook, const FSlackMessage& InMessage) const = 0;
};
