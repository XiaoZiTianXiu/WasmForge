// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Iris/ReplicationSystem/ChangeMaskUtil.h"

namespace UE::Net::Private
{

class FDeltaCompressionBaseline
{
public:
	bool IsValid() const { return StateBuffer != nullptr; }

	const ChangeMaskStorageType* ChangeMask = nullptr;
	const uint8* StateBuffer = nullptr;
};

}
