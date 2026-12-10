// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RewindDebugger/UAFTrace.h"

#include "ObjectTrace.h"
#include "Async/SharedLock.h"
#include "Async/SharedMutex.h"
#include "Async/UniqueLock.h"
#include "Chaos/ParticleDirtyFlags.h"
#include "AnimNextRigVMAsset.h"
#include "UAFAssetInstance.h"
#include "Misc/HashBuilder.h"
#include "Module/AnimNextModuleInstance.h"
#include "Param/ParamType.h"
#include "Serialization/MemoryWriter.h"
#include "ObjectAsTraceIdProxyArchive.h"
#include "Serialization/ObjectWriter.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/UAFInputVariableContext.h"
#include "Variables/UAFNativeInputVariables.h"
#include "Variables/UAFInstanceVariableContainer.h"
#include "Variables/VariableOverrides.h"
#include "Variables/StructDataCache.h"

#if UAF_TRACE_ENABLED


UE_TRACE_EVENT_BEGIN(UAF, Instance)
	UE_TRACE_EVENT_FIELD(uint64, InstanceId)
	UE_TRACE_EVENT_FIELD(uint64, HostInstanceId)
	UE_TRACE_EVENT_FIELD(uint64, OuterObjectId)
	UE_TRACE_EVENT_FIELD(uint64, AssetId)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(UAF, InstanceVariables)
	UE_TRACE_EVENT_FIELD(uint64, Cycle)
	UE_TRACE_EVENT_FIELD(double, RecordingTime)
	UE_TRACE_EVENT_FIELD(uint64, InstanceId)
	UE_TRACE_EVENT_FIELD(uint32, VariableDescriptionHash)
	UE_TRACE_EVENT_FIELD(uint8[], VariableData)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(UAF, InstanceVariablesStruct)
	UE_TRACE_EVENT_FIELD(uint64, Cycle)
	UE_TRACE_EVENT_FIELD(double, RecordingTime)
	UE_TRACE_EVENT_FIELD(uint64, InstanceId)
	UE_TRACE_EVENT_FIELD(uint8[], VariableData)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(UAF, InstanceVariableDescriptions)
	UE_TRACE_EVENT_FIELD(uint32, VariableDescriptionHash)
	UE_TRACE_EVENT_FIELD(uint8[], VariableDescriptionData)
	UE_TRACE_EVENT_FIELD(UE::Trace::AnsiString, Name)
UE_TRACE_EVENT_END()

UE_TRACE_CHANNEL_DEFINE(UAFChannel);

namespace UE::UAF
{

UE::FSharedMutex GTracedInstancesLock;
TSet<uint64> GTracedInstances;

UE::FSharedMutex GTracedPropertiesLock;
TMap<uint32, const UPropertyBag*> GTracedPropertyDescs;

const FGuid FUAFTrace::CustomVersionGUID = FGuid(0x83E9BE13, 0xB1C845DC, 0x86C4D3E5, 0xE66CBE91);

namespace FUAFTraceCustomVersion
{
enum CustomVersionIndex
{
	// Before any version changes were made in the plugin
	FirstVersion = 0,

	// -----<new versions can be added above this line>-------------------------------------------------
	VersionPlusOne,
	LatestVersion = VersionPlusOne - 1
};
}

FCustomVersionRegistration GPropertyBagCustomVersion(FUAFTrace::CustomVersionGUID, FUAFTraceCustomVersion::FirstVersion, TEXT("FUAFTraceCustomVersion"));

void FUAFTrace::Reset()
{
	// Locked separately; the two containers are independent and are never held at the same time.
	{
		UE::TUniqueLock InstancesLock(GTracedInstancesLock);
		GTracedInstances.Empty();
	}

	{
		UE::TUniqueLock PropertiesLock(GTracedPropertiesLock);
		GTracedPropertyDescs.Empty();
	}
}

void FUAFTrace::OutputUAFInstance(const FUAFAssetInstance* AnimNextInstance, const UObject* OuterObject)
{
	bool bChannelEnabled = UE_TRACE_CHANNELEXPR_IS_ENABLED(UAFChannel);
	if (!bChannelEnabled || AnimNextInstance == nullptr)
	{
		return;
	}

	if (CANNOT_TRACE_OBJECT(OuterObject))
	{
		return;
	}
	
	uint64 InstanceId = AnimNextInstance->GetUniqueId();

	bool bTrace = false;

	{
		UE::TSharedLock SharedLock(GTracedInstancesLock);
		bTrace = !GTracedInstances.Contains(InstanceId);
	}

	if (bTrace)
	{
		// A shared lock cannot be upgraded, so re-test under the exclusive lock. This also ensures
		// exactly one thread traces a given instance when several race to trace it at the same time.
		UE::TUniqueLock UniqueLock(GTracedInstancesLock);

		bTrace = !GTracedInstances.Contains(InstanceId);
		if (bTrace)
		{
			GTracedInstances.Add(InstanceId);
		}
	}

	if (bTrace)
	{
		if (AnimNextInstance->GetHost())
		{
			OutputUAFInstance(AnimNextInstance->GetHost(), OuterObject);
		}

		const FUAFAssetInstance* HostInstance = AnimNextInstance->GetHost();
		uint64 HostInstanceId = HostInstance ? HostInstance->GetUniqueId() : FObjectTrace::GetObjectId(OuterObject);

		TRACE_OBJECT(OuterObject);
		TRACE_OBJECT(AnimNextInstance->GetAsset<UUAFRigVMAsset>());
		TRACE_INSTANCE(OuterObject, AnimNextInstance->GetUniqueId(), HostInstanceId, FUAFAssetInstance::StaticStruct(), AnimNextInstance->GetDebugName().ToString());

		UE_TRACE_LOG(UAF, Instance, UAFChannel)
			<< Instance.InstanceId(InstanceId)
			<< Instance.OuterObjectId(FObjectTrace::GetObjectId(OuterObject))
			<< Instance.HostInstanceId(HostInstanceId)
			<< Instance.AssetId(FObjectTrace::GetObjectId(AnimNextInstance->GetAsset<UUAFRigVMAsset>()));
	}
}

uint32 GetPropertyDescHash(const TConstArrayView<FPropertyBagPropertyDesc>& Descs)
{
	FHashBuilder HashBuilder;
	for (const FPropertyBagPropertyDesc& Desc : Descs)
	{
		HashBuilder.Append(Desc.Name);
		HashBuilder.Append(Desc.ContainerTypes);
		HashBuilder.Append(Desc.ID);
		HashBuilder.Append(Desc.PropertyFlags);
		HashBuilder.Append(Desc.ValueType);

		// Q: should we care about metadata?
	}
	return HashBuilder.GetHash();
}

void FUAFTrace::OutputUAFVariables(const FUAFAssetInstance* Instance, const UObject* OuterObject)
{
	bool bChannelEnabled = UE_TRACE_CHANNELEXPR_IS_ENABLED(UAFChannel);
	if (!bChannelEnabled || Instance == nullptr || OuterObject == nullptr)
	{
		return;
	}

	uint64 InstanceId = Instance->GetUniqueId();

	if (CANNOT_TRACE_OBJECT(OuterObject))
	{
		return;
	}

	OutputUAFInstance(Instance, OuterObject);

	bool bVariablesOutput = false;
	if (Instance->Variables.OwnedVariableContainers.Num() > 0)
	{
		for (const TWeakPtr<FUAFInstanceVariableContainer>& OwnedVariableSet : Instance->Variables.AllSharedVariableContainers)
		{
			if (TSharedPtr<FUAFInstanceVariableContainer> PinnedContainer = OwnedVariableSet.Pin())
			{
				if (OutputUAFVariableSet(PinnedContainer.ToSharedRef(), InstanceId, OuterObject))
				{
					bVariablesOutput = true;
				}
			}
		}
	}

	// Input-scope variables live in the root input variable context, not the containers above.
	if (OutputUAFInputVariables(Instance, InstanceId, OuterObject))
	{
		bVariablesOutput = true;
	}

	if (!bVariablesOutput)
	{
		// trace an empty InstanceVariables message, as it's used for lifetime tracking currently
		UE_TRACE_LOG(UAF, InstanceVariables, UAFChannel)
				<< InstanceVariables.Cycle(FPlatformTime::Cycles64())
				<< InstanceVariables.RecordingTime(FObjectTrace::GetWorldElapsedTime(OuterObject->GetWorld()))
				<< InstanceVariables.InstanceId(InstanceId);
	}
}

bool FUAFTrace::OutputUAFVariableSet(const TSharedRef<FUAFInstanceVariableContainer>& InVariableSet, uint64 InstanceId, const UObject* OuterObject)
{
	bool bOutputAnything = false;
	switch (InVariableSet->VariablesContainer.GetIndex())
	{
	case FUAFInstanceVariableContainer::FVariablesContainerType::IndexOfType<FInstancedPropertyBag>():
		{
			// Copy property bag data as it will be modified
			FInstancedPropertyBag InstancedPropertyBag = InVariableSet->VariablesContainer.Get<FInstancedPropertyBag>();
			if (InstancedPropertyBag.GetNumPropertiesInBag() == 0)
			{
				break;
			}

			// Apply overrides into the copy before serializing.
			if (!InVariableSet->ResolvedOverrides.IsEmpty())
			{
				TConstArrayView<FPropertyBagPropertyDesc> PropertyDescs = InstancedPropertyBag.GetPropertyBagStruct()->GetPropertyDescs();
				const int32 VariablesNum = PropertyDescs.Num();
				for (int32 VariableIndex = 0; VariableIndex < VariablesNum; ++VariableIndex)
				{
					if (InVariableSet->ResolvedOverrides[VariableIndex] != nullptr)
					{
						const FPropertyBagPropertyDesc& Desc = PropertyDescs[VariableIndex];
						uint8* Target = Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(InstancedPropertyBag.GetMutableValue().GetMemory());
						uint8* Source = InVariableSet->ResolvedOverrides[VariableIndex];

						Desc.CachedProperty->CopyCompleteValue(Target, Source);
					}
				}
			}

			const FString NameStr = InVariableSet->GetFName().ToString();
			bOutputAnything = OutputVariablePropertyBag(InstancedPropertyBag, *NameStr, InstanceId, OuterObject);
			break;
		}
		case FUAFInstanceVariableContainer::FVariablesContainerType::IndexOfType<FInstancedStruct>():
		{
			TArray<uint8> ArchiveData;
			ArchiveData.Reserve(1024 * 10);

			FMemoryWriter WriterArchive(ArchiveData);
			FObjectAsTraceIdProxyArchive Archive(WriterArchive);

			// Copy property bag data as it will be modified
			FInstancedStruct InstancedStruct = InVariableSet->VariablesContainer.Get<FInstancedStruct>();

			// Apply overrides
			if (!InVariableSet->ResolvedOverrides.IsEmpty())
			{
				for (int32 VariableIndex = 0; VariableIndex < InVariableSet->NumVariables; ++VariableIndex)
				{
					const FStructDataCache::FPropertyInfo& PropertyInfo = InVariableSet->StructDataCache->GetProperties()[VariableIndex];
					const FProperty* Property = PropertyInfo.Property;
					
					uint8* Target = Property->ContainerPtrToValuePtr<uint8>(InstancedStruct.GetMutableMemory());
                    uint8* Source = InVariableSet->ResolvedOverrides[VariableIndex];
					
					Property->CopyCompleteValue(Target, Source);
				}
			}
			
			if (InstancedStruct.IsValid())
			{
				FInstancedStruct::StaticStruct()->SerializeItem(Archive, &InstancedStruct, nullptr);
			}

			bOutputAnything = true;
			UE_TRACE_LOG(UAF, InstanceVariablesStruct, UAFChannel)
					<< InstanceVariablesStruct.Cycle(FPlatformTime::Cycles64())
					<< InstanceVariablesStruct.RecordingTime(FObjectTrace::GetWorldElapsedTime(OuterObject->GetWorld()))
					<< InstanceVariablesStruct.InstanceId(InstanceId)
					<< InstanceVariablesStruct.VariableData(ArchiveData.GetData(), ArchiveData.Num());
			break;
		}
	default:
		checkNoEntry();
		break;
	}

	return bOutputAnything;
}

bool FUAFTrace::OutputVariablePropertyBag(FInstancedPropertyBag& InBag, const TCHAR* InName, uint64 InstanceId, const UObject* OuterObject)
{
	if (InBag.GetNumPropertiesInBag() == 0)
	{
		return false;
	}

	TConstArrayView<FPropertyBagPropertyDesc> PropertyDescs = InBag.GetPropertyBagStruct()->GetPropertyDescs();
	const uint32 PropertyDescHash = GetPropertyDescHash(PropertyDescs);

	TArray<uint8> ArchiveData;
	ArchiveData.Reserve(1024 * 10);

	bool bNeedsPropertyDescs;
	{
		UE::TSharedLock SharedLock(GTracedPropertiesLock);
		bNeedsPropertyDescs = !GTracedPropertyDescs.Contains(PropertyDescHash);
	}

	if (bNeedsPropertyDescs)
	{
		// A shared lock cannot be upgraded, so take the exclusive lock and check again in case
		// someone just serialized before we acquired it
		UE::TUniqueLock UniqueLock(GTracedPropertiesLock);

		if (!GTracedPropertyDescs.Contains(PropertyDescHash))
		{
			GTracedPropertyDescs.Add(PropertyDescHash, InBag.GetPropertyBagStruct());

			// Serialize prop descs
			TArray<FPropertyBagPropertyDesc, TInlineAllocator<64>> PropertyDescriptions;
			PropertyDescriptions.Reserve(PropertyDescs.Num());
			PropertyDescriptions = PropertyDescs;	// need to copy since we can't serialize an array view

			FMemoryWriter WriterArchive(ArchiveData);
			FObjectAsTraceIdProxyArchive Archive(WriterArchive);
			Archive.UsingCustomVersion(CustomVersionGUID);
			Archive.UsingCustomVersion(FPropertyBagCustomVersion::GUID);
			Archive << PropertyDescriptions;

			UE_TRACE_LOG(UAF, InstanceVariableDescriptions, UAFChannel)
				<< InstanceVariableDescriptions.VariableDescriptionHash(PropertyDescHash)
				<< InstanceVariableDescriptions.VariableDescriptionData(ArchiveData.GetData(), ArchiveData.Num())
				<< InstanceVariableDescriptions.Name(TCHAR_TO_ANSI(InName));
		}
	}

	ArchiveData.SetNum(0, EAllowShrinking::No);
	FMemoryWriter WriterArchive(ArchiveData);
	FObjectAsTraceIdProxyArchive Archive(WriterArchive);
	if (UPropertyBag* PropertyBag = const_cast<UPropertyBag*>(InBag.GetPropertyBagStruct()))
	{
		PropertyBag->SerializeItem(Archive, InBag.GetMutableValue().GetMemory(), nullptr);
	}

	UE_TRACE_LOG(UAF, InstanceVariables, UAFChannel)
			<< InstanceVariables.Cycle(FPlatformTime::Cycles64())
			<< InstanceVariables.RecordingTime(FObjectTrace::GetWorldElapsedTime(OuterObject->GetWorld()))
			<< InstanceVariables.InstanceId(InstanceId)
			<< InstanceVariables.VariableDescriptionHash(PropertyDescHash)
			<< InstanceVariables.VariableData(ArchiveData.GetData(), ArchiveData.Num());

	return true;
}

bool FUAFTrace::OutputUAFInputVariables(const FUAFAssetInstance* Instance, uint64 InstanceId, const UObject* OuterObject)
{
	const UUAFRigVMAsset* Asset = Instance->GetAsset<UUAFRigVMAsset>();
	if (Asset == nullptr)
	{
		return false;
	}

	// Input variables can come from this asset, a referenced asset or a referenced native Input struct.
	// Trace the Input bag of each distinct provider as its own set.
	TSet<const UObject*> Providers;
	Providers.Add(Asset);
	Asset->VisitReferencedVariableSources([&Providers](const UObject* InReferencedVariableSource)
	{
		if (Cast<UUAFRigVMAsset>(InReferencedVariableSource) || IsNativeInputVariablesStruct(Cast<UScriptStruct>(InReferencedVariableSource)))
		{
			Providers.Add(InReferencedVariableSource);
		}
		return true;
	});

	bool bOutputAnything = false;
	for (const UObject* Provider : Providers)
	{
		const FInstancedPropertyBag* InputDefaultsPtr = FUAFInputVariableContext::GetProviderInputDefaults(Provider);
		if (InputDefaultsPtr == nullptr)
		{
			continue;
		}
		const FInstancedPropertyBag& InputDefaults = *InputDefaultsPtr;
		const UPropertyBag* InputBag = InputDefaults.GetPropertyBagStruct();
		if (InputBag == nullptr || InputBag->GetPropertyDescs().Num() == 0)
		{
			continue;
		}

		// Start from the compiled Input defaults, then overwrite each slot with the live
		// value. A failed read leaves the compiled default in place.
		FInstancedPropertyBag LiveBag = InputDefaults;
		uint8* BasePtr = LiveBag.GetMutableValue().GetMemory();
		for (const FPropertyBagPropertyDesc& Desc : LiveBag.GetPropertyBagStruct()->GetPropertyDescs())
		{
			if (Desc.CachedProperty == nullptr)
			{
				continue;
			}
			const FAnimNextVariableReference Reference = FAnimNextVariableReference::FromName(Desc.Name, Provider);
			const FAnimNextParamType Type = FAnimNextParamType::FromPropertyBagPropertyDesc(Desc);
			uint8* SlotPtr = Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(BasePtr);
			Instance->GetVariable(Reference, Type, TArrayView<uint8>(SlotPtr, Desc.CachedProperty->GetElementSize()));
		}

		const FString SetName = Provider->GetFName().ToString() + TEXT(" (Input)");
		if (OutputVariablePropertyBag(LiveBag, *SetName, InstanceId, OuterObject))
		{
			bOutputAnything = true;
		}
	}

	return bOutputAnything;
}

}

#endif
