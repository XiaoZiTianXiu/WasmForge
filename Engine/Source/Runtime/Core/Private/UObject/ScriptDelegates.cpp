// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UObject/ScriptDelegates.h"

#if UE_USE_DYNAMIC_DELEGATE_PAYLOADS

namespace UE::Core::Private
{
	std::atomic<const IDelegatePayloadCoreUObjectOps*>& GetDelegatePayloadCoreUObjectOps()
	{
		static std::atomic<const IDelegatePayloadCoreUObjectOps*> Result = nullptr;
		return Result;
	}
}

#endif
