// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "DerivedDataCacheStore.h"
#include "DerivedDataRequestOwner.h"
#include "DerivedDataRequestTypes.h"
#include "Templates/UnrealTemplate.h"

template <typename FuncType> class TUniqueFunction;

namespace UE::DerivedData { class FCacheRecord; }

namespace UE::DerivedData::Private
{

// Implemented in DerivedDataCacheModule.cpp
void LaunchTaskInCacheThreadPool(IRequestOwner& Owner, TUniqueFunction<void ()>&& TaskBody);

template <typename RequestType, typename OnCompleteType, typename ExecuteType>
inline void LaunchRequestsInCacheThreadPool(
	TConstArrayView<RequestType> Requests,
	IRequestOwner& Owner,
	OnCompleteType&& OnComplete,
	ExecuteType&& Execute)
{
	if (Owner.GetPriority() == EPriority::Blocking)
	{
		Execute(Requests, Owner, MoveTemp(OnComplete));
		return;
	}
	LaunchTaskInCacheThreadPool(Owner,
		[&Owner, Requests = TArray<RequestType>(Requests), OnComplete = MoveTemp(OnComplete), Execute = Forward<ExecuteType>(Execute)]() mutable
		{
			if (Owner.IsCanceled())
			{
				CompleteWithStatus(MakeArrayView(Requests), MoveTemp(OnComplete), EStatus::Canceled);
				return;
			}
			Execute(MakeArrayView(Requests), Owner, MoveTemp(OnComplete));
		});
}

// Implemented in DerivedDataCacheRecord.cpp
uint64 GetCacheRecordCompressedSize(const FCacheRecord& Record);
uint64 GetCacheRecordTotalRawSize(const FCacheRecord& Record);
uint64 GetCacheRecordRawSize(const FCacheRecord& Record);

} // UE::DerivedData::Private
