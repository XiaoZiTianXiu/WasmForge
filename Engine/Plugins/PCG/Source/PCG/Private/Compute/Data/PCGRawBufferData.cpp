// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Compute/Data/PCGRawBufferData.h"

#include "PCGModule.h"
#include "PCGDataLog.h"

#include "Misc/StringBuilder.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGRawBufferData)

PCG_DEFINE_TYPE_INFO(FPCGDataTypeInfoRawBuffer, UPCGRawBufferData)

void UPCGRawBufferData::AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const
{
	Super::AddToCrc(Ar, bFullDataCrc);

	// This data does not have a bespoke CRC implementation so just use the unique object instance UID.
	AddUIDToCrc(Ar);
}

void UPCGRawBufferData::GetResourceSizeEx(FResourceSizeEx& CumulativeResourceSize)
{
	Super::GetResourceSizeEx(CumulativeResourceSize);
	CumulativeResourceSize.AddDedicatedSystemMemoryBytes(Data.GetAllocatedSize());
}

void UPCGRawBufferData::ReleaseTransientResources(const TCHAR* InReason)
{
	Super::ReleaseTransientResources(InReason);

	Data.Empty();
}

#if !NO_LOGGING
bool UPCGRawBufferData::GetDescriptionString(const FPCGDescriptionParams& Params, FString* OutDescription) const
{
	if (!OutDescription)
	{
		return true;
	}

	const int32 NumValues = Data.Num();

	TStringBuilder<2048> Description;
	Description.Appendf(TEXT("%s (Type: %s)  (%d uint32(s), %d bytes)"), *GetName(), *GetClass()->GetName(), NumValues, NumValues * static_cast<int32>(sizeof(uint32)));

	if (Params.bDeepDescription && NumValues > 0)
	{
		// Raw buffers are a dense uint32 dump, for which the per-domain MaxElementCount (tuned for attribute/point rows) is too small to be useful, so scale it up here.
		constexpr uint32 RawBufferElementCountScale = 4u;
		const uint32 EffectiveMaxElementCount = FMath::Max<uint32>(1u, Params.MaxElementCount) * RawBufferElementCountScale;
		const int32 MaxValues = FMath::Min<int32>(NumValues, static_cast<int32>(EffectiveMaxElementCount));
		constexpr int32 ValuesPerRow = 16;

		Description.Append(TEXT("\n  Values:"));
		for (int32 RowStart = 0; RowStart < MaxValues; RowStart += ValuesPerRow)
		{
			const int32 RowEnd = FMath::Min(RowStart + ValuesPerRow, MaxValues);
			Description.Appendf(TEXT("\n    [%5d]"), RowStart);
			for (int32 Index = RowStart; Index < RowEnd; ++Index)
			{
				Description.Appendf(TEXT(" %10u"), Data[Index]);
			}
		}

		if (MaxValues < NumValues)
		{
			Description.Appendf(TEXT("\n    ... %d more value(s) not shown (pcg.GraphExecution.LogOutputDataMaxElements=%u x%u)"), NumValues - MaxValues, Params.MaxElementCount, RawBufferElementCountScale);
		}
	}

	*OutDescription = Description.ToString();
	return true;
}
#endif // !NO_LOGGING
