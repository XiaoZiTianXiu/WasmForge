// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RewindDebugger/UAFTrace.h"

#if UAF_TRACE_ENABLED

#include "CoreMinimal.h"
#include "Common/ProviderLock.h"
#include "Model/PointTimeline.h"
#include "RewindDebugger/UAFLayeringTrace.h"

namespace TraceServices
{
	class IAnalysisSession;
	extern thread_local FProviderLock::FThreadLocalState GUAFLayeringProviderLockState;
}

struct FUAFLayeringTimelineSettings
{
	enum
	{
		EventsPerPage = 1024
	};
};

namespace UE::UAF::Layering
{
	struct FLayerStackTimelineData
	{
		FLayerStackTimelineData(TraceServices::IAnalysisSession& InSession)
			: LayerStackTimeline(InSession.GetLinearAllocator())
		{
		}
		
		TraceServices::TPointTimeline<FLayerStateEntry, FUAFLayeringTimelineSettings> LayerStackTimeline;
		uint64 LayerStackInstanceId = 0;
		double StartTime = -1.0;
		double EndTime = -1.0;
		FString LayerStackAssetPath = FString();
	};
}

class FUAFLayeringProvider : public TraceServices::IProvider, public TraceServices::IEditableProvider
{
public:
	static FName ProviderName;

	FUAFLayeringProvider(TraceServices::IAnalysisSession& InSession);

	//~ IProvider (read lock)
	virtual void BeginRead() const override;
	virtual void EndRead() const override;
	virtual void ReadAccessCheck() const override;

	//~ IEditableProvider (edit lock)
	virtual void BeginEdit() const override;
	virtual void EndEdit() const override;
	virtual void EditAccessCheck() const override;

	void AppendLayerState(uint64 LayerStackInstanceId, double ProfileTime, double RecordingTime, UE::UAF::Layering::FLayerStateEntry& NewEntry, uint64 OuterObjectId);
	TSharedPtr<UE::UAF::Layering::FLayerStackTimelineData> GetLayerStackData(uint64 LayerStackInstanceID) const;
	
private:
	TraceServices::IAnalysisSession& Session;
	mutable TraceServices::FProviderLock Lock;
	
	TMap<uint64, TSharedRef<UE::UAF::Layering::FLayerStackTimelineData>> LayerStackData;
	
};

#endif // UAF_TRACE_ENABLED
