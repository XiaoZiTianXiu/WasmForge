// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FDisplayClusterSocketOperations;


/**
 * Network packet interface
 */
class IDisplayClusterPacket
{
public:
	virtual ~IDisplayClusterPacket() = default;

public:
	virtual bool SendPacket(FDisplayClusterSocketOperations& SocketOps) = 0;
	virtual bool RecvPacket(FDisplayClusterSocketOperations& SocketOps) = 0;
	virtual FString ToLogString(bool bDetailed = false) const = 0;
};
