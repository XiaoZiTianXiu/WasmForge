// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "UAFLayeringProvider.h"

#if UAF_TRACE_ENABLED

namespace TraceServices
{
	thread_local FProviderLock::FThreadLocalState GUAFLayeringProviderLockState;
}

FName FUAFLayeringProvider::ProviderName("UAFLayeringProvider");

FUAFLayeringProvider::FUAFLayeringProvider(TraceServices::IAnalysisSession& InSession)
	: Session(InSession)
{
}

void FUAFLayeringProvider::BeginRead() const
{
	Lock.BeginRead(TraceServices::GUAFLayeringProviderLockState);
}

void FUAFLayeringProvider::EndRead() const
{
	Lock.EndRead(TraceServices::GUAFLayeringProviderLockState);
}

void FUAFLayeringProvider::ReadAccessCheck() const
{
	Lock.ReadAccessCheck(TraceServices::GUAFLayeringProviderLockState);
}

void FUAFLayeringProvider::BeginEdit() const
{
	Lock.BeginWrite(TraceServices::GUAFLayeringProviderLockState);
}

void FUAFLayeringProvider::EndEdit() const
{
	Lock.EndWrite(TraceServices::GUAFLayeringProviderLockState);
}

void FUAFLayeringProvider::EditAccessCheck() const
{
	Lock.WriteAccessCheck(TraceServices::GUAFLayeringProviderLockState);
}

void FUAFLayeringProvider::AppendLayerState(uint64 LayerStackInstanceId, double ProfileTime, double RecordingTime, UE::UAF::Layering::FLayerStateEntry& NewEntry, uint64 OuterObjectId)
{
	using namespace UE::UAF::Layering;
	
	EditAccessCheck();

	TSharedRef<FLayerStackTimelineData>* DataPtr = LayerStackData.Find(LayerStackInstanceId);
	if (DataPtr == nullptr)
	{
		TSharedRef<FLayerStackTimelineData> NewData = MakeShared<FLayerStackTimelineData>(Session);
		NewData->LayerStackInstanceId = LayerStackInstanceId;
		LayerStackData.Add(LayerStackInstanceId, NewData);
		DataPtr = LayerStackData.Find(LayerStackInstanceId);
	}
	
	TSharedRef<FLayerStackTimelineData> Data = *DataPtr;
	
	// Update entries lifetime
	Data->EndTime = RecordingTime;
	if (Data->StartTime < 0)
	{
		Data->StartTime = RecordingTime;
	}
	
	// Cache the asset path from the first event that provides it
	if (Data->LayerStackAssetPath.IsEmpty() && !NewEntry.LayerStackAssetPath.IsEmpty())
	{
		Data->LayerStackAssetPath = NewEntry.LayerStackAssetPath;
	}

	Data->LayerStackTimeline.AppendEvent(ProfileTime, MoveTemp(NewEntry));
}

TSharedPtr<UE::UAF::Layering::FLayerStackTimelineData> FUAFLayeringProvider::GetLayerStackData(uint64 LayerStackInstanceID) const
{
	ReadAccessCheck();
	
	if (const TSharedRef<UE::UAF::Layering::FLayerStackTimelineData>* FoundData = LayerStackData.Find(LayerStackInstanceID))
	{
		return FoundData->ToSharedPtr();
	}
	
	return nullptr;
}


#endif // UAF_TRACE_ENABLED
