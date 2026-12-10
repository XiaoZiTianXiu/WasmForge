// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Messages/BookmarkTraceMessages.h"

#include "ProfilingDebugging/FormatArgsTrace.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "Trace/TraceWriter.h"
#include "TraceServices/Utils.h"
#include "TraceWriter/CacheWriteHandler.h"

#if !WITH_EDITOR
#include "AudioInsightsModule.h"
#include "IAudioInsightsTraceModule.h"
#endif // !WITH_EDITOR

namespace UE::Audio::Insights
{
	namespace BookmarkMessageNames
	{
		const FName Bookmark = "AudioInsightsBookmark";
	};

	void TraceAudioInsightsBookmark(const FString& InMessage)
	{
		const FString Label = FString(AudioInsightsBookmarkPrefix) + InMessage;

#if WITH_EDITOR
		// In editor, Audio Insights analyzes its own live trace in-process, so emit the bookmark directly
		TRACE_BOOKMARK(TEXT("%s"), *Label);
#else
		// In standalone, ask the connected live session to emit the bookmark into the trace we analyze
		if (FAudioInsightsModule* const AudioInsightsModule = FAudioInsightsModule::GetModulePtr())
		{
			// The console tokenizer ends the quoted argument at the first embedded double quote, so sanitize the label
			const FString SanitizedLabel = Label.Replace(TEXT("\""), TEXT("'"));
			AudioInsightsModule->GetTraceModule().ExecuteConsoleCommand(FString::Printf(TEXT("Trace.Bookmark \"%s\""), *SanitizedLabel));
		}
#endif // WITH_EDITOR
	}

	FBookmarkTraceMessage::FBookmarkTraceMessage(double InTimestamp, const FString& InLabel)
		: Label(InLabel)
	{
		Timestamp = InTimestamp;
	}

	FBookmarkTraceMessage::FBookmarkTraceMessage(const Trace::IAnalyzer::FOnEventContext& InContext)
	{
		const uint64 Cycle = InContext.EventData.GetValue<uint64>("Cycle");
		Timestamp = InContext.EventTime.AsSeconds(Cycle);

		// Decode FormatArgs the same way the engine's FBookmarksAnalyzer decodes this same event; "Legacy" only refers to its fallback to the event attachment for old traces
		const TArrayView<const uint8> FormatArgs = TraceServices::FTraceAnalyzerUtils::LegacyAttachmentArray("FormatArgs", InContext);

		// All Audio Insights bookmarks carry the full label as a single string argument ("%s"),
		// both from TraceAudioInsightsBookmark and from the Trace.Bookmark console command, so the
		// label can be decoded without the Misc/BookmarkSpec format string. Bookmarks emitted with
		// any other format decode to a non-matching string and are filtered out by the provider.
		TCHAR DecodedLabel[1024];
		TCHAR Temp[1024];
		TraceServices::StringFormat(DecodedLabel, UE_ARRAY_COUNT(DecodedLabel) - 1, Temp, UE_ARRAY_COUNT(Temp) - 1, TEXT("%s"), FormatArgs.GetData());

		Label = DecodedLabel;
	}

	uint32 FBookmarkTraceMessage::GetSizeOf() const
	{
		uint32 MemorySize = sizeof(FBookmarkTraceMessage);

		MemorySize += Label.GetAllocatedSize();

		return MemorySize;
	}

	FCacheWriteHandler FBookmarkTraceMessage::GetCacheWriteHandler() const
	{
		return {
			[](UE::Trace::FTraceWriter& Writer) -> uint32
			{
				// Declare and write BookmarkSpec (once for all bookmark messages)
				const uint32 SpecEventId = Writer.DeclareEvent(ANSITEXTVIEW("Misc"), ANSITEXTVIEW("BookmarkSpec"), UE::Trace::ETraceWriterEventFlags::ImportantNoSync)
					.Field(ANSITEXTVIEW("BookmarkPoint"), UE::Trace::ETraceWriterFieldType::Pointer)
					.Field(ANSITEXTVIEW("Line"),          UE::Trace::ETraceWriterFieldType::Int32)
					.Field(ANSITEXTVIEW("FormatString"),  UE::Trace::ETraceWriterFieldType::WideString)
					.Field(ANSITEXTVIEW("FileName"),      UE::Trace::ETraceWriterFieldType::AnsiString)
					.End();

				constexpr uint64 SyntheticBookmarkPoint = 1;

				Writer.WriteEvent(SpecEventId)
					.Field(ANSITEXTVIEW("BookmarkPoint"), SyntheticBookmarkPoint)
					.Field(ANSITEXTVIEW("Line"),          0)
					.Field(ANSITEXTVIEW("FormatString"),  TEXTVIEW("%s"))
					.Field(ANSITEXTVIEW("FileName"),      ANSITEXTVIEW("AudioInsightsBookmark"))
					.End();

				// Declare Bookmark event (written per cached bookmark message)
				return Writer.DeclareEvent(ANSITEXTVIEW("Misc"), ANSITEXTVIEW("Bookmark"))
					.Field(ANSITEXTVIEW("Cycle"),         UE::Trace::ETraceWriterFieldType::Uint64)
					.Field(ANSITEXTVIEW("BookmarkPoint"), UE::Trace::ETraceWriterFieldType::Pointer)
					.Field(ANSITEXTVIEW("FormatArgs"),    UE::Trace::ETraceWriterFieldType::Uint8 | UE::Trace::ETraceWriterFieldType::ArrayFlag)
					.Field(ANSITEXTVIEW("CallstackId"),   UE::Trace::ETraceWriterFieldType::Uint32)
					.End();
			},
			[](UE::Trace::FTraceWriter& Writer, uint32 EventId, const IAudioCachedMessage& BaseMsg, uint64 TimestampCycles)
			{
				const FBookmarkTraceMessage& Msg = static_cast<const FBookmarkTraceMessage&>(BaseMsg);

				uint8 FormatArgsBuffer[4096];
				const uint16 FormatArgsSize = FFormatArgsTrace::EncodeArguments(FormatArgsBuffer, *Msg.Label);

				constexpr uint64 SyntheticBookmarkPoint = 1;

				Writer.WriteEvent(EventId)
					.Field(ANSITEXTVIEW("Cycle"),         TimestampCycles)
					.Field(ANSITEXTVIEW("BookmarkPoint"), SyntheticBookmarkPoint)
					.Field(ANSITEXTVIEW("FormatArgs"),    TConstArrayView<uint8>(FormatArgsBuffer, FormatArgsSize))
					.Field(ANSITEXTVIEW("CallstackId"),   0u)
					.End();
			}
		};
	}
} // namespace UE::Audio::Insights
