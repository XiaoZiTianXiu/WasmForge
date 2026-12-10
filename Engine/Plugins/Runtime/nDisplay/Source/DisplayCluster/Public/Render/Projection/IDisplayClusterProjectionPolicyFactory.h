// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class IDisplayClusterProjectionPolicy;


/**
 * nDisplay projection policy factory interface
 */
class IDisplayClusterProjectionPolicyFactory
{
public:
	virtual ~IDisplayClusterProjectionPolicyFactory() = default;

public:
	/**
	* Creates a projection policy instance
	*
	* @param PolicyType - Projection policy type, same as specified on registration (useful if the same factory is registered for multiple projection types)
	* @param ProjectionPolicyId - ID of a policy
	* @param InConfigurationProjectionPolicy - policy configuration
	*
	* @return - Projection policy instance
	*/
	virtual TSharedPtr<IDisplayClusterProjectionPolicy, ESPMode::ThreadSafe> Create(const FString& ProjectionPolicyId, const struct FDisplayClusterConfigurationProjection* InConfigurationProjectionPolicy) = 0;
	
};
