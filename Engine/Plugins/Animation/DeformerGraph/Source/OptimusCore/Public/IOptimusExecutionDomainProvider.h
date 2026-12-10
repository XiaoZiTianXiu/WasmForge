// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IOptimusExecutionDomainProvider.generated.h"



UINTERFACE(MinimalAPI)
class UOptimusExecutionDomainProvider :
	public UInterface
{
	GENERATED_BODY()
};


/** An interface that should be implemented by any class that has an FOptimusExecutionDomain member.
 *  This is used by the property detail specialization code to provide a list of possible domains.
 */
class IOptimusExecutionDomainProvider
{
	GENERATED_BODY()

public:
	/**
	 * Returns a list of execution domains that the implementer of this interface provides.
	 */
	virtual TArray<FName> GetExecutionDomains() const = 0;
};
