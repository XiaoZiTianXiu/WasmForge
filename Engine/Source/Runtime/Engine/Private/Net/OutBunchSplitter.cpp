// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Net/OutBunchSplitter.h"
#include "Net/DataBunch.h"

DEFINE_LOG_CATEGORY(LogNetPartialBunch);

namespace UE::Net
{

void FOutBunchSplitter::Split(FOutBunch* InBunch, TArray<FOutBunch*>& OutBunches)
{
	const int32 MaxPartialBunchSizeBits = GetMaxPartialBunchSizeBits();
	const int FirstAddedBunchIndex = OutBunches.Num();
	if (InBunch->GetNumBits() > MaxSingleBunchSizeBits)
	{
		OutBunches.Reserve(OutBunches.Num() + GetNumPartialBunches(*InBunch));

		uint8* Data = InBunch->GetData();
		int64 BitsLeft = InBunch->GetNumBits();

		while (BitsLeft > 0)
		{
			FOutBunch* PartialBunch = new FOutBunch(MaxPartialBunchSizeBits);
			PartialBunch->bReliable = InBunch->bReliable;
			const int64 BitsThisBunch = FMath::Min<int64>(BitsLeft, MaxPartialBunchSizeBits);
			PartialBunch->SerializeBits(Data, BitsThisBunch);

#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
			PartialBunch->DebugString = FString::Printf(TEXT("Partial[%d]: %s"), OutBunches.Num(), ToCStr(InBunch->GetDebugString()));
#endif

			UE_LOGF(LogNetPartialBunch, Log, "Making partial bunch from content bunch. BitsThisBunch: %" INT64_FMT " bitsLeft: %" INT64_FMT "", BitsThisBunch, BitsLeft - BitsThisBunch);

			ensure((BitsLeft == BitsThisBunch) || (BitsThisBunch % 8 == 0));

			BitsLeft -= BitsThisBunch;
			Data += (BitsThisBunch >> 3);

			OutBunches.Add(PartialBunch);
		}

#if UE_NET_TRACE_ENABLED
		// Transfer the trace collector from InBunch to the first result element so that SendRawBunch can attach the correct profiling scope to the outgoing packet.
		SetTraceCollector(*OutBunches[FirstAddedBunchIndex], GetTraceCollector(*InBunch));
		SetTraceCollector(*InBunch, nullptr);
#endif
	}
	else
	{
		FOutBunch* CopyOfBunch = new FOutBunch(*InBunch);
		OutBunches.Add(CopyOfBunch);

#if UE_NET_TRACE_ENABLED
		SetTraceCollector(*CopyOfBunch, GetTraceCollector(*InBunch));
		SetTraceCollector(*InBunch, nullptr);
#endif
	}
}

int32 FOutBunchSplitter::GetNumPartialBunches(int64 NumBits) const
{
	const int32 MaxPartialBunchSizeBits = GetMaxPartialBunchSizeBits();
	if (NumBits <= MaxSingleBunchSizeBits)
	{
		return 1;
	}

	const int32 NumBunches = (NumBits + MaxPartialBunchSizeBits - 1)/MaxPartialBunchSizeBits;
	return NumBunches;
}

int32 FOutBunchSplitter::GetNumPartialBunches(const FOutBunch& InBunch) const
{
	return GetNumPartialBunches(InBunch.GetNumBits());
}

}
