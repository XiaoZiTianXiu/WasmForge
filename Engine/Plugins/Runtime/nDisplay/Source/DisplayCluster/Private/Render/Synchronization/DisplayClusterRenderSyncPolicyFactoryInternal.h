// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Render/Synchronization/IDisplayClusterRenderSyncPolicyFactory.h"


/**
 * Factory for internal synchronization policies
 */
class FDisplayClusterRenderSyncPolicyFactoryInternal
	: public IDisplayClusterRenderSyncPolicyFactory
{
public:
	FDisplayClusterRenderSyncPolicyFactoryInternal() = default;
	virtual ~FDisplayClusterRenderSyncPolicyFactoryInternal() = default;

public:
	virtual TSharedPtr<IDisplayClusterRenderSyncPolicy> Create(const FString& InPolicyType, const TMap<FString, FString>& Parameters) override;
};
