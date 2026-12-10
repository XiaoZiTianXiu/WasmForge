// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Compute/Data/PCGProxyForGPUData.h"

#include "PCGDataLog.h"
#include "PCGModule.h"
#include "Compute/Packing/PCGDataCollectionPacking.h"
#include "Helpers/PCGAsync.h"

#include "Misc/StringBuilder.h"
#include "RHIGPUReadback.h"
#include "RenderGraphResources.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGProxyForGPUData)

#define LOCTEXT_NAMESPACE "PCGProxyForGPUData"

PCG_DEFINE_TYPE_INFO(FPCGDataTypeInfoProxyForGPU, UPCGProxyForGPUData)

#if WITH_EDITOR
static TAutoConsoleVariable<bool> CVarWarnOnGPUReadbacks(
	TEXT("pcg.Graph.GPU.WarnOnGPUReadbacks"),
	false,
	TEXT("Emits warnings on nodes which trigger a readback of data from GPU to CPU."));
#endif

void UPCGProxyForGPUData::Initialize(TSharedPtr<FPCGProxyForGPUDataCollection> InDataCollection, int InDataIndexInCollection)
{
	DataCollectionOnGPU = InDataCollection;
	DataIndexInCollection = InDataIndexInCollection;
}

void UPCGProxyForGPUData::AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const
{
	Super::AddToCrc(Ar, bFullDataCrc);

	// This data does not have a bespoke CRC implementation so just use the unique object instance UID.
	AddUIDToCrc(Ar);
}

void UPCGProxyForGPUData::ReleaseTransientResources(const TCHAR* InReason)
{
#ifdef PCG_DATA_USAGE_LOGGING
	UE_LOGF(LogPCG, Warning, "Releasing GPU data for '%ls' due to %ls", *GetName(), InReason ? InReason : TEXT("NOREASON"));
#endif

	DataCollectionOnGPU.Reset();
}

EPCGDataType UPCGProxyForGPUData::GetUnderlyingDataType() const
{
	return GetUnderlyingDataTypeId().AsLegacyType();
}

FPCGDataTypeBaseId UPCGProxyForGPUData::GetUnderlyingDataTypeId() const
{
	if (TSharedPtr<const FPCGProxyForGPUDataCollection> DataCollectionGPU = GetGPUInfo())
	{
		if (const TSharedPtr<const FPCGDataCollectionDesc> DataCollectionDesc = DataCollectionGPU->GetDescription())
		{
			return DataCollectionDesc->GetDataDescriptions()[DataIndexInCollection].GetType().GetId();
		}
	}

	return FPCGDataTypeBaseId{};
}

FIntVector4 UPCGProxyForGPUData::GetNumElements() const
{
	if (TSharedPtr<const FPCGProxyForGPUDataCollection> DataCollectionGPU = GetGPUInfo())
	{
		if (TSharedPtr<const FPCGDataCollectionDesc> Desc = DataCollectionGPU->GetDescription())
		{
			if (Desc->GetDataDescriptions().IsValidIndex(DataIndexInCollection))
			{
				return Desc->GetDataDescriptions()[DataIndexInCollection].GetElementCount();
			}
		}
	}

	return FIntVector4::ZeroValue;
}

TSharedPtr<const FPCGProxyForGPUDataCollection> UPCGProxyForGPUData::GetInputDataCollectionInfo() const
{
	return DataCollectionOnGPU;
}

int UPCGProxyForGPUData::GetDataIndexInCollection() const
{
	return DataIndexInCollection;
}

FIntVector4 UPCGProxyForGPUData::GetElementCount() const
{
	if (TSharedPtr<const FPCGProxyForGPUDataCollection> DataCollectionGPU = GetGPUInfo())
	{
		if (const TSharedPtr<const FPCGDataCollectionDesc> DataCollectionDesc = DataCollectionGPU->GetDescription())
		{
			return DataCollectionDesc->GetDataDescriptions()[DataIndexInCollection].GetElementCount();
		}
	}

	return FIntVector4::ZeroValue;
}

bool UPCGProxyForGPUData::GetDescription(FPCGDataDesc& OutDescription) const
{
	if (TSharedPtr<const FPCGProxyForGPUDataCollection> DataCollectionGPU = GetGPUInfo())
	{
		if (const TSharedPtr<const FPCGDataCollectionDesc> DataCollectionDesc = DataCollectionGPU->GetDescription())
		{
			OutDescription = DataCollectionDesc->GetDataDescriptions()[DataIndexInCollection];
			return true;
		}
	}

	return false;
}

#if !NO_LOGGING
bool UPCGProxyForGPUData::GetDescriptionString(const FPCGDescriptionParams& Params, FString* OutDescription) const
{
	check(IsInGameThread());

	// Detect a discarded buffer / stale index up front without GetGPUInfo()/GetCPUData(), which ensure() in that case.
	const TSharedPtr<const FPCGDataCollectionDesc> CollectionDesc = DataCollectionOnGPU ? DataCollectionOnGPU->GetDescription() : nullptr;
	if (!CollectionDesc || !CollectionDesc->GetDataDescriptions().IsValidIndex(DataIndexInCollection))
	{
		if (OutDescription)
		{
			*OutDescription = FString::Printf(TEXT("%s (Type: %s, GPU proxy)\n  (GPU buffer discarded - no description available)"), *GetName(), *GetClass()->GetName());
		}

		return true;
	}

	if (Params.bDeepDescription)
	{
		const FReadbackResult Readback = GetCPUData(/*InContext=*/nullptr);

		if (!OutDescription)
		{
			return Readback.bComplete;
		}

		if (!Readback.bComplete)
		{
			*OutDescription = FString::Printf(TEXT("%s (read back from GPU proxy) - readback pending..."), *GetName());
			return false;
		}

		if (const UPCGData* CPUData = Readback.TaggedData.Data.Get())
		{
			// Forward the description to the real CPU data, prefixing a single provenance line.
			FString Forwarded;
			CPUData->GetDescriptionString(Params, &Forwarded);
			*OutDescription = FString::Printf(TEXT("%s (read back from GPU proxy)\n%s"), *GetName(), *Forwarded);
			return true;
		}

		// Readback completed but produced no usable CPU data: fall through to the GPU-metadata description below (final).
	}

	// Shallow mode, or the deep-mode fallback when readback produced no CPU data: describe from already-resident GPU metadata
	// (no readback), so this path is always ready - the readiness probe (null out) is trivially ready.
	if (!OutDescription)
	{
		return true;
	}

	TStringBuilder<1024> Description;
	Description.Appendf(TEXT("%s (Type: %s, GPU proxy)"), *GetName(), *GetClass()->GetName());

	const TSharedPtr<const FPCGProxyForGPUDataCollection> GPUInfo = GetGPUInfo();
	if (!GPUInfo)
	{
		Description.Append(TEXT("\n  (GPU buffer discarded - no description available)"));
		*OutDescription = Description.ToString();
		return true;
	}

	Description.Appendf(TEXT("\n  GPU Buffer Size: %u bytes"), GPUInfo->GetBufferSizeBytes());

	FPCGDataDesc Desc;
	if (!GetDescription(Desc))
	{
		Description.Append(TEXT("\n  (no data description available)"));
		*OutDescription = Description.ToString();
		return true;
	}

	// String keys (attribute unique keys and tags) are indices into the data collection's string table.
	const TArray<FString>& StringTable = GPUInfo->GetStringTable();

	Description.Appendf(TEXT("\n  GPU Data Type: %s"), *Desc.GetType().ToString());
	Description.Appendf(TEXT("\n  Element Count: %s (%s)"), *Desc.GetElementCount().ToString(), *UEnum::GetValueAsString(Desc.GetElementDimension()));

	// List attributes on a single line as "Name : Type", flagging only the unallocated ones (allocated is the common case).
	const TConstArrayView<FPCGKernelAttributeDesc> AttributeDescs = Desc.GetAttributeDescriptions();
	const UEnum* KernelAttributeTypeEnum = StaticEnum<EPCGKernelAttributeType>();

	FString AttributeList;
	for (const FPCGKernelAttributeDesc& AttributeDesc : AttributeDescs)
	{
		if (!AttributeList.IsEmpty())
		{
			AttributeList += TEXT(", ");
		}

		const FString TypeString = KernelAttributeTypeEnum ? KernelAttributeTypeEnum->GetNameStringByValue(static_cast<int64>(AttributeDesc.GetAttributeKey().GetType())) : TEXT("Unknown");
		AttributeList += FString::Printf(TEXT("%s : %s%s"), *AttributeDesc.GetAttributeKey().GetIdentifier().ToString(), *TypeString, Desc.IsAttributeAllocated(AttributeDesc) ? TEXT("") : TEXT(" [unallocated]"));
	}

	Description.Appendf(TEXT("\n  Attributes (%d): %s"), AttributeDescs.Num(), *AttributeList);

	const TConstArrayView<int32> TagStringKeys = Desc.GetTagStringKeys();
	if (!TagStringKeys.IsEmpty())
	{
		FString TagsString;
		for (int32 TagStringKey : TagStringKeys)
		{
			if (!TagsString.IsEmpty())
			{
				TagsString += TEXT(", ");
			}

			TagsString += StringTable.IsValidIndex(TagStringKey) ? StringTable[TagStringKey] : FString::Printf(TEXT("<key %d>"), TagStringKey);
		}

		Description.Appendf(TEXT("\n  Tags (%d): %s"), TagStringKeys.Num(), *TagsString);
	}

	*OutDescription = Description.ToString();

	return true;
}
#endif // !NO_LOGGING

UPCGProxyForGPUData::FReadbackResult UPCGProxyForGPUData::GetCPUData(FPCGContext* InContext) const
{
	TSharedPtr<FPCGProxyForGPUDataCollection> DataOnGPU = GetGPUInfoMutable();
	if (!DataOnGPU)
	{
		UE_LOGF(LogPCG, Error, "Data collection lost! Enabling the define PCG_DATA_USAGE_LOGGING may help to identify when resource was released.");

		return FReadbackResult{ .bComplete = true };
	}

	FPCGTaggedData ResultData;
	if (!DataOnGPU->GetCPUData(InContext, DataIndexInCollection, ResultData))
	{
		return FReadbackResult{ .bComplete = false };
	}

	return FReadbackResult{ .bComplete = true, .TaggedData = MoveTemp(ResultData) };
}

TSharedPtr<const FPCGProxyForGPUDataCollection> UPCGProxyForGPUData::GetGPUInfo() const
{
	return GetGPUInfoMutable();
}

TSharedPtr<FPCGProxyForGPUDataCollection> UPCGProxyForGPUData::GetGPUInfoMutable() const
{
	if (!DataCollectionOnGPU || !DataCollectionOnGPU->GetDescription())
	{
		ensureMsgf(false, TEXT("Data %s: GPU data collection lost. Enabling the define 'PCG_DATA_USAGE_LOGGING' may help to identify when resource was released."), *GetName());
		return nullptr;
	}
	else if (!DataCollectionOnGPU->GetDescription()->GetDataDescriptions().IsValidIndex(DataIndexInCollection))
	{
		ensureMsgf(false, TEXT("Data %s: DataIndexInCollection (%d) was out of range [0, %d)."), *GetName(), DataIndexInCollection, DataCollectionOnGPU->GetDescription()->GetDataDescriptions().Num());
		return nullptr;
	}

	return DataCollectionOnGPU;
}

FPCGProxyForGPUDataCollection::FPCGProxyForGPUDataCollection(TRefCountPtr<FRDGPooledBuffer> InBuffer, uint32 InBufferSizeBytes, const TSharedPtr<const FPCGDataCollectionDesc> InDescription, const TArray<FString>& InStringTable)
	: Buffer(InBuffer)
	, BufferSizeBytes(InBufferSizeBytes)
	, Description(InDescription)
	, StringTable(InStringTable)
{
}

bool FPCGProxyForGPUDataCollection::GetCPUData(FPCGContext* InContext, int32 InDataIndex, FPCGTaggedData& OutData)
{
	PCG::TScopeLock Lock(ReadbackLock);

	if (bReadbackDataProcessed)
	{
		OutData = ReadbackData.IsValidIndex(InDataIndex) ? ReadbackData[InDataIndex] : FPCGTaggedData();
		return true;
	}

	if (!ReadbackRequest && !bReadbackDataArrived)
	{
#if WITH_EDITOR
		if (CVarWarnOnGPUReadbacks.GetValueOnAnyThread())
		{
			PCGLog::LogWarningOnGraph(LOCTEXT("PerformingReadback", "Performing readback"), InContext);
		}
#endif

		ReadbackRequest = MakeShared<FRHIGPUBufferReadback>(TEXT("FPCGProxyForGPUDataCollectionReadback"));

		ENQUEUE_RENDER_COMMAND(ReadbackDataCollection)([WeakThis=AsWeak(), ReadbackRequest=ReadbackRequest, Buffer=Buffer, BufferSizeBytes=BufferSizeBytes](FRHICommandListImmediate& RHICmdList)
		{
			LLM_SCOPE_BYTAG(PCG);

			FRDGPooledBuffer* RDGBuffer = Buffer.GetReference();

			FRHIBuffer* SourceBufferRHI = Buffer->GetRHI();
			RHICmdList.Transition(FRHITransitionInfo(SourceBufferRHI, ERHIAccess::Unknown, ERHIAccess::CopySrc));

			ReadbackRequest->EnqueueCopy(RHICmdList, SourceBufferRHI);

			auto ExecuteAsync = [](auto&& RunnerFunc) -> void
			{
				if (IsInActualRenderingThread())
				{
					AsyncTask(ENamedThreads::ActualRenderingThread, [RunnerFunc]()
					{
						RunnerFunc(RunnerFunc);
					});
				}
				else
				{
					// In specific cases (Server, -onethread, etc) the RenderingThread is actually the same as the GameThread.
					// When this happens we want to avoid calling AsyncTask which could put us in a infinite task execution loop. 
					// The reason is that if we are running this callback through the task graph we might stay in an executing loop until it has no tasks to execute,
					// since we are pushing a new task as long as our data isn't ready and we are not advancing the GameThread as we are already on the GameThread this causes a infinite task execution.
					// Instead delay to GameThread with ExecuteOnGameThread
					ExecuteOnGameThread(UE_SOURCE_LOCATION, [RunnerFunc]()
					{
						RunnerFunc(RunnerFunc);
					});
				}
			};

			auto RunnerFunc = [WeakThis, ReadbackRequest, BufferSizeBytes, ExecuteAsync](auto&& RunnerFunc) -> void
			{
				LLM_SCOPE_BYTAG(PCG);

				if (TSharedPtr<FPCGProxyForGPUDataCollection> This = WeakThis.Pin())
				{
					if (ReadbackRequest->IsReady())
					{
						if (void* RawData = ReadbackRequest->Lock(BufferSizeBytes))
						{
							uint32* DataAsUint = static_cast<uint32*>(RawData);

							This->RawReadbackData.SetNumUninitialized(BufferSizeBytes);
							FMemory::Memcpy(This->RawReadbackData.GetData(), RawData, BufferSizeBytes);
						}

						ReadbackRequest->Unlock();

						This->bReadbackDataArrived = true;
					}
					else
					{
						ExecuteAsync(RunnerFunc);
					}
				}
			};

			ExecuteAsync(RunnerFunc);

		});
	}

	if (!bReadbackDataArrived)
	{
		OutData = FPCGTaggedData();
		return false;
	}

	ReadbackRequest.Reset();

	bReadbackDataProcessed = true;

	if (!RawReadbackData.IsEmpty())
	{
		FPCGDataCollection DataFromGPU;
		const EPCGUnpackDataCollectionResult Result = PCGDataCollectionPackingHelpers::UnpackDataCollection(InContext, Description, RawReadbackData, /*OutputPinLabelAlias*/NAME_None, StringTable, DataFromGPU);

		RawReadbackData.Empty();

		if (Result != EPCGUnpackDataCollectionResult::Success)
		{
			OutData = FPCGTaggedData();
			return true;
		}

		ReadbackData.Reset();
		ReadbackDataRefs.Reset();

		for (const FPCGTaggedData& TaggedData : DataFromGPU.TaggedData)
		{
			ReadbackData.Add(TaggedData);
			ReadbackDataRefs.Add(TStrongObjectPtr<const UPCGData>(TaggedData.Data));
		}
	}

	OutData = ReadbackData.IsValidIndex(InDataIndex) ? ReadbackData[InDataIndex] : FPCGTaggedData();
	return true;
}

#undef LOCTEXT_NAMESPACE
