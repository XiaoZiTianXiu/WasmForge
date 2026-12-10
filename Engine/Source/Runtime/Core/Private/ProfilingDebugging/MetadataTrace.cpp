// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ProfilingDebugging/MetadataTrace.h"

#if UE_TRACE_METADATA_ENABLED
////////////////////////////////////////////////////////////////////////////////////////////////////

UE_TRACE_CHANNEL_DEFINE(MetadataChannel, "Metadata stack management for trace context propagation. Associated with memory allocations.");

UE_TRACE_EVENT_DEFINE(MetadataStack, ClearScope);
UE_TRACE_EVENT_DEFINE(MetadataStack, SaveStack);
UE_TRACE_EVENT_DEFINE(MetadataStack, RestoreStack);

////////////////////////////////////////////////////////////////////////////////////////////////////
AUTORTFM_OPEN
static uint32 AtomicMetadataCounter()
{
	static std::atomic_uint32_t Counter(1);
	return Counter.fetch_add(1u);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
uint32 FMetadataTrace::SaveStack()
{
	const uint32 Id = AtomicMetadataCounter();
	UE_TRACE_LOG(MetadataStack, SaveStack, MetadataChannel)
			<< SaveStack.Id(Id);
	return Id;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
FMetadataRestoreScope::FMetadataRestoreScope(uint32 SavedMetadataIdentifier)
{
	if (UE_TRACE_CHANNELEXPR_IS_ENABLED(MetadataChannel) & (SavedMetadataIdentifier != 0))
	{
		ActivateScope(SavedMetadataIdentifier);
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////
FMetadataRestoreScope::~FMetadataRestoreScope()
{
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void FMetadataRestoreScope::ActivateScope(uint32 InStackId)
{
	if (auto LogScope = FMetadataStackRestoreStackFields::LogScopeType::ScopedEnter<FMetadataStackRestoreStackFields>())
	{
		if (const auto& __restrict MemoryScope = *(FMetadataStackRestoreStackFields*)(&LogScope))
		{
			Inner.SetActive();
			LogScope += LogScope << MemoryScope.Id(InStackId);
		}
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////
#endif // UE_TRACE_METADATA_ENABLED
