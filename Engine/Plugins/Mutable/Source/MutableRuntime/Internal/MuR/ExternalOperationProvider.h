// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Operations.h"
#include "StructUtils/InstancedStruct.h"


namespace UE::Mutable::Private
{
	class IExternalOperationProvider
	{
	public:
		virtual ~IExternalOperationProvider() = default;
		
		virtual const FInstancedStruct& Get(FOperation::ADDRESS Address) const = 0;
	};
}

