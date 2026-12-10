// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaType.h"

enum class ECheckBoxState : uint8;
struct FAvaRundownPage;

class IAvaRundownInstancedPageView
{
public:
	UE_AVA_TYPE(IAvaRundownInstancedPageView);

	virtual ~IAvaRundownInstancedPageView() = default;

	virtual ECheckBoxState IsEnabled() const = 0;
	virtual void SetEnabled(ECheckBoxState InState) = 0;

	virtual FName GetChannelName() const = 0;
	virtual bool SetChannel(FName InChannel) = 0;

	virtual const FAvaRundownPage& GetTemplate() const = 0;
	virtual FText GetTemplateDescription() const = 0;
};
