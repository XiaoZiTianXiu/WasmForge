// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * DEPRECATED
 * 
 * This interface is deprecated and no longer referenced. Its methods are never invoked and will be removed soon.
 * Refer to the IDisplayClusterSerializable interface, which provides common UE binary serialization.
 */
class IDisplayClusterStringSerializable
{
public:

	virtual ~IDisplayClusterStringSerializable() = default;

public:

	UE_DEPRECATED(5.8, "This method is deprecated and no longer used. Refer to IDisplayClusterSerializable instead.")
	virtual FString SerializeToString() const
	{
		return FString();
	}

	UE_DEPRECATED(5.8, "This method is deprecated and no longer used. Refer to IDisplayClusterSerializable instead.")
	virtual bool DeserializeFromString(const FString& ar)
	{
		return false;
	}
};
