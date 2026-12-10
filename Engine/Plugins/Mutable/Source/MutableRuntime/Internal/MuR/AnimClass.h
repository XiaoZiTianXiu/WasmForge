// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RefCounted.h"

#include "PassthroughObject.h"

class UClass;

#define UE_API MUTABLERUNTIME_API

namespace UE::Mutable::Private
{
	class FAnimClass : public FResource
	{
	public:
		UE_API virtual int32 GetDataSize() const override;

		TManagedPtr<FAnimClass> Clone() const;

		UE::Tasks::TTask<TStrongObjectPtr<UClass>> PassthroughObject;
		
		TMap<FName, TManagedPtr<const FAnimClass>> LinkedAnimClass;
	};
}

#undef UE_API
