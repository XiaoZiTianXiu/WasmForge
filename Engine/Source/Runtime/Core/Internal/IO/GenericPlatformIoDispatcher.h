// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/UniquePtr.h"

namespace UE
{

class FGenericPlatformIoDispatcherFactory
{
public:
	CORE_API static TUniquePtr<class IPlatformIoDispatcher> Create(struct FPlatformIoDispatcherCreateParams&&);
};

using FPlatformIoDispatcherFactory = FGenericPlatformIoDispatcherFactory;

}
