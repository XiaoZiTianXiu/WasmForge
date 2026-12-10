// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Iris/ReplicationState/ReplicationStateDescriptor.h"
#include "Iris/Serialization/InternalNetSerializerUtils.h"

namespace UE::Net
{

bool IsUsingStructNetSerializer(const FReplicationStateMemberSerializerDescriptor& MemberDescriptor);
bool IsUsingArrayPropertyNetSerializer(const FReplicationStateMemberSerializerDescriptor& MemberDescriptor);

}

namespace UE::Net
{

inline bool IsUsingStructNetSerializer(const FReplicationStateMemberSerializerDescriptor& MemberDescriptor)
{
	return IsStructNetSerializer(MemberDescriptor.Serializer);
}

inline bool IsUsingArrayPropertyNetSerializer(const FReplicationStateMemberSerializerDescriptor& MemberDescriptor)
{
	return IsArrayPropertyNetSerializer(MemberDescriptor.Serializer);
}

}
