// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Modules/ModuleInterface.h"


class ULiveLinkComponentController;

DECLARE_MULTICAST_DELEGATE_OneParam(FLiveLinkComponentRegistered, ULiveLinkComponentController*);

/**
 * Interface for LiveLinkComponent module
 */
class ILiveLinkComponentsModule : public IModuleInterface
{
public:
	virtual FLiveLinkComponentRegistered& OnLiveLinkComponentRegistered() = 0;

public:
	/** Virtual destructor. */
	virtual ~ILiveLinkComponentsModule() = default;
};
