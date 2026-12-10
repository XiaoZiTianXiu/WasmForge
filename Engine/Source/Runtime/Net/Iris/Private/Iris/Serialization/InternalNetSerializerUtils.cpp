// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Iris/Serialization/InternalNetSerializerUtils.h"

namespace UE::Net
{

bool IsObjectReferenceNetSerializer(const FNetSerializer* NetSerializer)
{
	bool bIsObjectReferenceNetSerializer = false;
	bIsObjectReferenceNetSerializer = bIsObjectReferenceNetSerializer || (NetSerializer == &UE_NET_GET_SERIALIZER(FObjectNetSerializer));
	bIsObjectReferenceNetSerializer = bIsObjectReferenceNetSerializer || (NetSerializer == &UE_NET_GET_SERIALIZER(FObjectPtrNetSerializer));
	bIsObjectReferenceNetSerializer = bIsObjectReferenceNetSerializer || (NetSerializer == &UE_NET_GET_SERIALIZER(FWeakObjectNetSerializer));
	bIsObjectReferenceNetSerializer = bIsObjectReferenceNetSerializer || (NetSerializer == &UE_NET_GET_SERIALIZER(FScriptInterfaceNetSerializer));
	bIsObjectReferenceNetSerializer = bIsObjectReferenceNetSerializer || (NetSerializer == &UE_NET_GET_SERIALIZER(FClassNetSerializer));
	return bIsObjectReferenceNetSerializer;
}

}

