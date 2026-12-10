// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NetWasteNode.h"

#define LOCTEXT_NAMESPACE "UE::Insights::NetworkingProfiler::FNetWasteNode"

namespace UE::Insights::NetworkingProfiler
{

INSIGHTS_IMPLEMENT_RTTI(FNetWasteNode)

namespace
{
	const FText NotApplicableText = LOCTEXT("NotApplicable", "N/A");

	FText FormatWastePercent(uint64 Waste, uint64 Total)
	{
		if (Total == 0)
		{
			return NotApplicableText;
		}
		FNumberFormattingOptions Options;
		Options.MinimumFractionalDigits = 1;
		Options.MaximumFractionalDigits = 1;
		return FText::AsPercent(static_cast<double>(Waste) / static_cast<double>(Total), &Options);
	}

	FText BytesFromBits(uint64 Bits) { return FText::AsNumber((Bits + 7U) / 8U); }
}

FText FNetWasteNode::GetTextForPollCount() const         { return FText::AsNumber(AggregatedStats.PollCount); }
FText FNetWasteNode::GetTextForPollWasteCount() const    { return FText::AsNumber(AggregatedStats.PollWasteCount); }
FText FNetWasteNode::GetTextForPollWastePct() const      { return FormatWastePercent(AggregatedStats.PollWasteCount, AggregatedStats.PollCount); }
FText FNetWasteNode::GetTextForWriteCount() const        { return FText::AsNumber(AggregatedStats.WriteCount); }
FText FNetWasteNode::GetTextForWriteWasteCount() const   { return FText::AsNumber(AggregatedStats.WriteWasteCount); }
FText FNetWasteNode::GetTextForSendWastePct() const      { return FormatWastePercent(AggregatedStats.WriteWasteCount, AggregatedStats.WriteCount); }
FText FNetWasteNode::GetTextForWriteBytes() const        { return BytesFromBits(AggregatedStats.WriteBits); }
FText FNetWasteNode::GetTextForWriteWasteBytes() const   { return BytesFromBits(AggregatedStats.WriteWasteBits); }
FText FNetWasteNode::GetTextForBandwidthWastePct() const { return FormatWastePercent(AggregatedStats.WriteWasteBits, AggregatedStats.WriteBits); }

} // namespace UE::Insights::NetworkingProfiler

#undef LOCTEXT_NAMESPACE
