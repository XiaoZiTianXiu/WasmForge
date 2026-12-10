// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InsightsLogAnalyzer.h"
#include "TraceSession.h"
#include "Logging/LogVerbosity.h"
#include "Misc/CString.h"
#include "TraceServices/Utils.h"
#include "TraceServices/Model/Log.h"

FInsightsLogAnalyzer::FInsightsLogAnalyzer(TArray<FLogEntry>& InLogMessages)
	: LogMessagesRef(InLogMessages)
{
}

void FInsightsLogAnalyzer::OnAnalysisBegin(const FOnAnalysisContext& Context)
{
	FInterfaceBuilder& Builder = Context.InterfaceBuilder;
	Builder.RouteEvent(RouteId_LogCategory, "Logging", "LogCategory");
	Builder.RouteEvent(RouteId_LogMessageSpec, "Logging", "LogMessageSpec");
	Builder.RouteEvent(RouteId_LogMessage, "Logging", "LogMessage");
}

bool FInsightsLogAnalyzer::OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context)
{
	const FEventData& EventData = Context.EventData;

	switch (RouteId)
	{
	case RouteId_LogCategory:
	{
		uint64 CategoryPointer = EventData.GetValue<uint64>("CategoryPointer", 0);
		uint8 DefaultVerbosity = EventData.GetValue<uint8>("DefaultVerbosity", 0);
		FString Name = TraceServices::FTraceAnalyzerUtils::LegacyAttachmentString<TCHAR>("Name", Context);

		FLogCategory& Cat = Categories.FindOrAdd(CategoryPointer);
		Cat.Name = MoveTemp(Name);
		Cat.DefaultVerbosity = DefaultVerbosity;
		break;
	}
	case RouteId_LogMessageSpec:
	{
		uint64 LogPoint = EventData.GetValue<uint64>("LogPoint", 0);
		uint64 CategoryPointer = EventData.GetValue<uint64>("CategoryPointer", 0);
		int32 Line = EventData.GetValue<int32>("Line", 0);
		uint8 Verbosity = EventData.GetValue<uint8>("Verbosity", 0);

		FString FileName;
		FString FormatString;
		if (EventData.GetString("FileName", FileName))
		{
			EventData.GetString("FormatString", FormatString);
		}
		else if (const uint8* Attachment = EventData.GetAttachment())
		{
			// Pre-named-field traces pack both strings into the attachment: a NUL-terminated ANSI
			// file name followed by the wide format string.
			const ANSICHAR* AnsiFile = reinterpret_cast<const ANSICHAR*>(Attachment);
			FileName = FString(AnsiFile);
			FormatString = FString(reinterpret_cast<const TCHAR*>(Attachment + FCStringAnsi::Strlen(AnsiFile) + 1));
		}

		FLogMessageSpec& Spec = Specs.FindOrAdd(LogPoint);
		Spec.CategoryPointer = CategoryPointer;
		Spec.FormatString = MoveTemp(FormatString);
		Spec.File = MoveTemp(FileName);
		Spec.Line = Line;
		Spec.Verbosity = Verbosity;
		break;
	}
	case RouteId_LogMessage:
	{
		uint64 LogPoint = EventData.GetValue<uint64>("LogPoint", 0);
		uint64 Cycle = EventData.GetValue<uint64>("Cycle", 0);
		double Time = Context.EventTime.AsSeconds(Cycle);
		TArrayView<const uint8> FormatArgsView =
			TraceServices::FTraceAnalyzerUtils::LegacyAttachmentArray("FormatArgs", Context);

		FLogMessageSpec* Spec = Specs.Find(LogPoint);
		if (!Spec)
		{
			// LogMessageSpec is Important, so it is normally replayed first -- but a trimmed
			// important-event cache inverts that, and the real spec still overwrites this one.
			Spec = &Specs.FindOrAdd(LogPoint);
			Spec->FormatString = TEXT("%s");
			Spec->Verbosity = static_cast<uint8>(ELogVerbosity::Error);
		}

		FString MessageText;
		if (!Spec->FormatString.IsEmpty() && FormatArgsView.Num() > 0)
		{
			TCHAR Buffer[4096];
			TraceServices::FormatString(Buffer, UE_ARRAY_COUNT(Buffer),
				*Spec->FormatString, FormatArgsView.GetData());
			MessageText = Buffer;
		}
		else if (!Spec->FormatString.IsEmpty())
		{
			MessageText = Spec->FormatString;
		}

		FString CategoryName;
		if (FLogCategory* Cat = Categories.Find(Spec->CategoryPointer))
		{
			CategoryName = Cat->Name;
		}

		FLogEntry Entry;
		Entry.Time = Time;
		Entry.Verbosity = Spec->Verbosity;
		Entry.Category = MoveTemp(CategoryName);
		Entry.Message = MoveTemp(MessageText);
		Entry.File = Spec->File;
		Entry.Line = Spec->Line;
		LogMessagesRef.Add(MoveTemp(Entry));
		break;
	}
	default:
		break;
	}

	return true;
}
