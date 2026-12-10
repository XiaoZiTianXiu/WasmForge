// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Iris/ReplicationSystem/ReplicationProtocol.h"
#include "HAL/PlatformAtomics.h"

namespace UE::Net
{

void FReplicationProtocol::AddRef() const
{
	++RefCount;
}

void FReplicationProtocol::Release() const
{
	--RefCount;
}

}
