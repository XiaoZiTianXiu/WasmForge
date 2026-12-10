// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Iris/ReplicationState/ReplicationStateDescriptorConfig.h"
#include "Containers/ArrayView.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ReplicationStateDescriptorConfig)

UReplicationStateDescriptorConfig::UReplicationStateDescriptorConfig()
: Super()
{
}

TConstArrayView<FSupportsStructNetSerializerConfig> UReplicationStateDescriptorConfig::GetSupportsStructNetSerializerList() const
{
	return MakeArrayView(SupportsStructNetSerializerList);
}

TConstArrayView<FReplicationStateDescriptorClassPushModelConfig> UReplicationStateDescriptorConfig::GetEnsureFullyPushModelClassNames() const
{
	return MakeArrayView(EnsureFullyPushModelClassNames);
}
