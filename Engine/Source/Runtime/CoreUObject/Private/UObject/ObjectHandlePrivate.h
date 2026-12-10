// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "UObject/Object.h"
#include "UObject/UObjectArray.h"

namespace UE::CoreUObject::Private
{
	struct FObjectHandleUtils
	{
		FORCEINLINE static const ObjectPtr_Private::TNonAccessTrackedObjectPtr<UObject>& GetNonAccessTrackedOuter(UObjectBase* Object)
		{
			return Object->OuterPrivate;
		}

		FORCEINLINE static UObject* GetNonAccessTrackedOuterNoResolve(const UObjectBase* Object)
		{
#if UE_WITH_REMOTE_OBJECT_HANDLE
			return Object->OuterPrivate.GetNoResolve();
#else
			return Object->OuterPrivate;
#endif 
		}

#if UE_WITH_REMOTE_OBJECT_HANDLE
		static void ChangeRemoteId(UObjectBase* Object, FRemoteObjectId Id);
#endif

		FORCEINLINE static FRemoteObjectId GetRemoteId(const UObjectBase* Object)
		{
#if UE_WITH_REMOTE_OBJECT_HANDLE
			// The id lives on the object for its whole lifetime, so it's valid even before the object is registered in GUObjectArray.
			return Object ? Object->GetRemoteId() : FRemoteObjectId();
#else
			return FRemoteObjectId();
#endif // UE_WITH_REMOTE_OBJECT_HANDLE
		}
	};
}

