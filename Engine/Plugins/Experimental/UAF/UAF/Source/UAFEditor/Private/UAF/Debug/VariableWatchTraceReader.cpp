// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VariableWatchTraceReader.h"

#if UAF_TRACE_ENABLED
#include "Algo/StableSort.h"
#include "RewindDebugger/AnimNextProvider.h"
#include "IGameplayProvider.h"
#include "ObjectAsTraceIdProxyArchiveReader.h"
#include "Serialization/MemoryReader.h"
#include "StructUtils/InstancedStruct.h"
#include "TraceServices/Model/AnalysisSession.h"
#include "TraceServices/Model/Frames.h"
#include "UObject/UnrealType.h"
#include "Variables/UAFNativeInputVariables.h"
#endif

namespace UE::UAF::Editor
{

#if UAF_TRACE_ENABLED
namespace Private
{
	// The name UAF traces a variable's set under: its owning asset's name, with input variables traced separately
	static FString GetRecordedSetName(const FVariableWatchTraceReader::FRequest& InRequest)
	{
		const UObject* Owner = InRequest.Variable.GetObject().Get();
		if (Owner == nullptr)
		{
			return FString();
		}

		// Native Input structs have no container, so their members are traced in the struct's Input set
		if (const UScriptStruct* Struct = Cast<UScriptStruct>(Owner))
		{
			return IsNativeInputVariablesStruct(Struct) ? Struct->GetName() + TEXT(" (Input)") : FString();
		}

		return InRequest.Scope == EUAFVariableScope::Input
			? Owner->GetName() + TEXT(" (Input)")
			: Owner->GetName();
	}

	static bool AreAllResolved(TConstArrayView<FVariableWatchTraceReader::FRequest> InRequests)
	{
		return !InRequests.ContainsByPredicate([](const FVariableWatchTraceReader::FRequest& InRequest)
		{
			return !InRequest.bResolved;
		});
	}
}
#endif

void FVariableWatchTraceReader::Read(const TraceServices::IAnalysisSession& InSession, double InTraceTime, uint64 InComponentTraceId, TArrayView<FRequest> InOutRequests)
{
#if UAF_TRACE_ENABLED
	if (RecordedBagsSession != &InSession)
	{
		RecordedBags.Reset();
		RecordedBagsSession = &InSession;
	}

	const FUAFProvider* UAFProvider = InSession.ReadProvider<FUAFProvider>(FUAFProvider::ProviderName);
	const IGameplayProvider* GameplayProvider = InSession.ReadProvider<IGameplayProvider>("GameplayProvider");
	if (UAFProvider == nullptr || GameplayProvider == nullptr || InComponentTraceId == 0 || InOutRequests.IsEmpty())
	{
		return;
	}

	TraceServices::FFrame Frame;
	TraceServices::FFrame PreviousFrame;
	bool bHasPreviousFrame = false;
	{
		TraceServices::FAnalysisSessionReadScope SessionReadScope(InSession);
		const TraceServices::IFrameProvider& FrameProvider = TraceServices::ReadFrameProvider(InSession);
		if (!FrameProvider.GetFrameFromTime(TraceFrameType_Game, InTraceTime, Frame))
		{
			return;
		}

		if (Frame.Index > 0)
		{
			if (const TraceServices::FFrame* Previous = FrameProvider.GetFrame(TraceFrameType_Game, Frame.Index - 1))
			{
				PreviousFrame = *Previous;
				bHasPreviousFrame = true;
			}
		}
	}

	TArray<FString, TInlineAllocator<16>> SetNames;
	SetNames.Reserve(InOutRequests.Num());
	for (const FRequest& Request : InOutRequests)
	{
		SetNames.Add(Private::GetRecordedSetName(Request));
	}

	TraceServices::FProviderReadScopeLock UAFProviderReadScope(*UAFProvider);
	TraceServices::FProviderReadScopeLock GameplayProviderReadScope(*GameplayProvider);

	// The component's system comes first so a variable it shares with the instances it hosts reads from the system.
	// A component that re-initialized its system has more than one, but only the live one has data in a given frame.
	TArray<const FDataInterfaceData*, TInlineAllocator<16>> Instances;
	UAFProvider->EnumerateInstancesWithOuter(InComponentTraceId, [&Instances](const FDataInterfaceData& InInstance)
	{
		Instances.Add(&InInstance);
	});
	Algo::StableSortBy(Instances, [](const FDataInterfaceData* InInstance)
	{
		return InInstance->HostInstanceId == InInstance->OuterObjectId ? 0 : 1;
	});

	auto ReadFrame = [this, UAFProvider, GameplayProvider, &Instances, &SetNames, InOutRequests](const TraceServices::FFrame& InFrame)
	{
		bool bAnyRecorded = false;
		for (const FDataInterfaceData* Instance : Instances)
		{
			Instance->VariablesTimeline.EnumerateEvents(InFrame.StartTime, InFrame.EndTime,
				[this, UAFProvider, GameplayProvider, &SetNames, &bAnyRecorded, InOutRequests](double InStartTime, double InEndTime, uint32 InDepth, const FPropertyVariableData& InData)
				{
					bAnyRecorded = true;

					if (InData.ValueType == EPropertyVariableDataType::PropertyBag)
					{
						ReadPropertyBag(*UAFProvider, *GameplayProvider, InData, InOutRequests, SetNames);
					}
					else
					{
						ReadStruct(*GameplayProvider, InData, InOutRequests);
					}

					return Private::AreAllResolved(InOutRequests) ? TraceServices::EEventEnumerate::Stop : TraceServices::EEventEnumerate::Continue;
				});

			if (Private::AreAllResolved(InOutRequests))
			{
				break;
			}
		}
		return bAnyRecorded;
	};

	// While recording, the newest frame can be reached before its UAF data has been analyzed. Falling back a frame
	// keeps the values from flickering to unavailable at the live edge.
	if (!ReadFrame(Frame) && bHasPreviousFrame)
	{
		ReadFrame(PreviousFrame);
	}
#endif
}

#if UAF_TRACE_ENABLED
void FVariableWatchTraceReader::ReadPropertyBag(const FUAFProvider& InUAFProvider, const IGameplayProvider& InGameplayProvider, const FPropertyVariableData& InData, TArrayView<FRequest> InOutRequests, TConstArrayView<FString> InSetNames)
{
	const FPropertyDescriptionData* Description = InUAFProvider.GetPropertyDescriptionData(InData.DescriptionHash);
	if (Description == nullptr)
	{
		return;
	}

	// Matched on the set name before anything is deserialized, as most recorded sets hold nothing being watched
	bool bAnyWanted = false;
	for (int32 RequestIndex = 0; RequestIndex < InOutRequests.Num(); ++RequestIndex)
	{
		if (!InOutRequests[RequestIndex].bResolved && InSetNames[RequestIndex] == Description->Name)
		{
			bAnyWanted = true;
			break;
		}
	}

	if (!bAnyWanted)
	{
		return;
	}

	FInstancedPropertyBag* Bag = RecordedBags.Find(InData.DescriptionHash);
	if (Bag == nullptr)
	{
		TArray<FPropertyBagPropertyDesc> PropertyDescs;
		FMemoryReader DescriptionReader(Description->PropertyBagData);
		FObjectAsTraceIdProxyArchiveReader DescriptionReaderProxy(DescriptionReader, &InGameplayProvider);
		DescriptionReaderProxy.UsingCustomVersion(FUAFTrace::CustomVersionGUID);
		DescriptionReaderProxy << PropertyDescs;

		Bag = &RecordedBags.Add(InData.DescriptionHash);
		Bag->AddProperties(PropertyDescs);
	}

	UPropertyBag* BagStruct = const_cast<UPropertyBag*>(Bag->GetPropertyBagStruct());
	if (BagStruct == nullptr)
	{
		return;
	}

	FMemoryReader ValueReader(InData.ValueData);
	FObjectAsTraceIdProxyArchiveReader ValueReaderProxy(ValueReader, &InGameplayProvider);
	uint8* BagMemory = Bag->GetMutableValue().GetMemory();
	BagStruct->SerializeItem(ValueReaderProxy, BagMemory, nullptr);

	for (int32 RequestIndex = 0; RequestIndex < InOutRequests.Num(); ++RequestIndex)
	{
		FRequest& Request = InOutRequests[RequestIndex];
		if (Request.bResolved || InSetNames[RequestIndex] != Description->Name)
		{
			continue;
		}

		const FPropertyBagPropertyDesc* Desc = BagStruct->FindPropertyDescByName(Request.Variable.GetName());
		if (Desc == nullptr || Desc->CachedProperty == nullptr || !(FAnimNextParamType::FromPropertyBagPropertyDesc(*Desc) == Request.Type))
		{
			continue;
		}

		Request.DestinationProperty->CopyCompleteValue(Request.DestinationMemory, Desc->CachedProperty->ContainerPtrToValuePtr<uint8>(BagMemory));
		Request.bResolved = true;
	}
}

void FVariableWatchTraceReader::ReadStruct(const IGameplayProvider& InGameplayProvider, const FPropertyVariableData& InData, TArrayView<FRequest> InOutRequests)
{
	const bool bAnyWanted = InOutRequests.ContainsByPredicate([](const FRequest& InRequest)
	{
		const UObject* Owner = InRequest.Variable.GetObject().Get();
		return !InRequest.bResolved && Owner != nullptr && Owner->IsA<UScriptStruct>();
	});

	if (!bAnyWanted)
	{
		return;
	}

	FMemoryReader ValueReader(InData.ValueData);
	FObjectAsTraceIdProxyArchiveReader ValueReaderProxy(ValueReader, &InGameplayProvider);
	FInstancedStruct RecordedStruct;
	FInstancedStruct::StaticStruct()->SerializeItem(ValueReaderProxy, &RecordedStruct, nullptr);

	const UScriptStruct* Struct = RecordedStruct.GetScriptStruct();
	if (Struct == nullptr)
	{
		return;
	}

	for (FRequest& Request : InOutRequests)
	{
		if (Request.bResolved || Request.Variable.GetObject().Get() != Struct)
		{
			continue;
		}

		const FProperty* Property = Struct->FindPropertyByName(Request.Variable.GetName());
		if (Property == nullptr || !(FAnimNextParamType::FromProperty(Property) == Request.Type))
		{
			continue;
		}

		Request.DestinationProperty->CopyCompleteValue(Request.DestinationMemory, Property->ContainerPtrToValuePtr<uint8>(RecordedStruct.GetMemory()));
		Request.bResolved = true;
	}
}
#endif

}
