// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ILiveLinkComponentModule.h"

class FLiveLinkComponentsModule : public ILiveLinkComponentsModule
{
public:
	virtual FLiveLinkComponentRegistered& OnLiveLinkComponentRegistered() override { return OnLiveLinkComponentRegisteredDelegate; }

private:
	FLiveLinkComponentRegistered OnLiveLinkComponentRegisteredDelegate;
};
