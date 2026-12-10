// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TestMessage.h"

namespace UE::Net
{
	enum class ENetFilterStatus : uint32;
}


namespace UE::Net
{

REPLICATIONSYSTEMTESTPLUGIN_API FTestMessage& operator<<(FTestMessage& Message, ENetFilterStatus);

}
