// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuR/Serialisation.h"
#include "MuR/Types.h"
#include "MuR/PassthroughObject.h"
#include "UObject/Object.h"

#define UE_API MUTABLERUNTIME_API

namespace UE::Mutable::Private
{
	/** ExtensionData represents data types that Mutable doesn't support natively.
	* Extensions can provide data, and functionality to operate on that data, without Mutable
	* needing to know what the data refers to.
	*/
	class FExtensionData
	{
	public:
		UE::Tasks::TTask<TStrongObjectPtr<UObject>> PassthroughObject;
	};
}

#undef UE_API
