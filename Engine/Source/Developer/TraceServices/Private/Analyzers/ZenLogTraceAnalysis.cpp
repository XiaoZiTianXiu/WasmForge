// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ZenLogTraceAnalysis.h"

#include "AnalysisServicePrivate.h"
#include "Common/Utils.h"
#include "Containers/StringConv.h"
#include "HAL/LowLevelMemTracker.h"
#include "Logging/LogVerbosity.h"
#include "Model/LogPrivate.h"

#include <string>

THIRD_PARTY_INCLUDES_START
// Disable fmt's consteval format-string checking: fmt 8.1.1's FMT_STRING path
// (used by format-inl.h's format_uint helpers, "{:x}" / "{:08x}") fails to
// evaluate as a constant expression under newer Clang's stricter C++20
// consteval rules. Pre-defining FMT_CONSTEVAL to empty short-circuits core.h's
// #ifndef FMT_CONSTEVAL block (note: fmt 8.1.1 wires FMT_CONSTEVAL directly
// from compiler-version checks, NOT from FMT_USE_CONSTEVAL). Runtime format
// validation still applies.
#define FMT_CONSTEVAL
#include <fmt/args.h>
#include <fmt/format.h>
THIRD_PARTY_INCLUDES_END

namespace TraceServices
{

namespace
{

// ---- Wire format (see zencore/logging/tracelog.cpp) --------------------
// Arg blob layout: [count:uint8][descriptors:count][payload:variable]
//
// Descriptor byte = (Category & 0xE0) | (Size & 0x1F)
//   Note: *not* the same encoding as UE's Logging.* events, which use
//   2-bit category / 6-bit size (see FormatArgsTrace.h).
constexpr uint8 ZenArg_CatMask    = 0xE0;
constexpr uint8 ZenArg_SizeMask   = 0x1F;
constexpr uint8 ZenArg_CatBool    = 0x00;
constexpr uint8 ZenArg_CatSInt    = 0x20;
constexpr uint8 ZenArg_CatUInt    = 0x40;
constexpr uint8 ZenArg_CatFloat   = 0x60;
constexpr uint8 ZenArg_CatString  = 0x80;
constexpr uint8 ZenArg_CatPointer = 0xA0;

// Render a ZenLog FormatArgs blob against an ANSI fmt template. Mirrors
// FormatLogArgs in tracelog.cpp so a trace rendered here matches one
// rendered by zen's own viewer. Assumes well-formed templates: TraceServices
// compiles without exceptions, so a mismatched spec/type hits FMT_ASSERT
// (no-op in release, abort in debug) rather than throwing. That's tolerable
// because zen's emit side uses the same fmt library and validates each
// template at the call site.
FString FormatZenLogMessage(FAnsiStringView AnsiFormat, TArrayView<const uint8> Blob)
{
	fmt::dynamic_format_arg_store<fmt::format_context> Store;

	const uint8* Descriptors = nullptr;
	const uint8* Payload = nullptr;
	uint8 Remaining = 0;

	// Empty blobs are legal (log sites with no args); fall through to vformat
	// against an empty store so literal "{{"/"}}" still renders correctly.
	if (Blob.Num() > 0)
	{
		const uint8 Count = Blob[0];
		if (uint32(1) + uint32(Count) <= uint32(Blob.Num()))
		{
			Descriptors = Blob.GetData() + 1;
			Payload     = Blob.GetData() + 1 + Count;
			Remaining   = Count;
			Store.reserve(Count, /*named*/ 0);
		}
	}

	while (Remaining > 0)
	{
		const uint8 Category = (*Descriptors) & ZenArg_CatMask;
		const uint8 ArgSize  = (*Descriptors) & ZenArg_SizeMask;

		switch (Category)
		{
		case ZenArg_CatBool:
		{
			const bool Value = (ArgSize == 1) && (Payload[0] != 0);
			Store.push_back(Value);
			Payload += ArgSize;
			break;
		}
		case ZenArg_CatSInt:
		{
			uint64 Raw = 0;
			if (ArgSize > 0 && ArgSize <= sizeof(Raw))
			{
				FMemory::Memcpy(&Raw, Payload, ArgSize);
			}
			// Sign-extend from the stored width so narrower negative values
			// round-trip correctly through the int64 store.
			int64 Signed = 0;
			switch (ArgSize)
			{
			case 1: Signed = int8(Raw & 0xff); break;
			case 2: Signed = int16(Raw & 0xffff); break;
			case 4: Signed = int32(Raw & 0xffffffff); break;
			case 8: default: Signed = int64(Raw); break;
			}
			Store.push_back(Signed);
			Payload += ArgSize;
			break;
		}
		case ZenArg_CatUInt:
		{
			uint64 Raw = 0;
			if (ArgSize > 0 && ArgSize <= sizeof(Raw))
			{
				FMemory::Memcpy(&Raw, Payload, ArgSize);
			}
			Store.push_back(Raw);
			Payload += ArgSize;
			break;
		}
		case ZenArg_CatFloat:
		{
			if (ArgSize == 4)
			{
				// Preserve float-vs-double so fmt's default "{}" rendering
				// matches what fmt::format against the original value would
				// show (double's default precision differs from float's).
				float F = 0.0f;
				FMemory::Memcpy(&F, Payload, 4);
				Store.push_back(F);
			}
			else if (ArgSize == 8)
			{
				double D = 0.0;
				FMemory::Memcpy(&D, Payload, 8);
				Store.push_back(D);
			}
			Payload += ArgSize;
			break;
		}
		case ZenArg_CatString:
		{
			if (ArgSize == 1)
			{
				const char* S = reinterpret_cast<const char*>(Payload);
				const size_t Len = FCStringAnsi::Strlen(S);
				// dynamic_format_arg_store copies strings into its own storage,
				// so this view only needs to outlive the push_back call.
				Store.push_back(fmt::string_view(S, Len));
				Payload += Len + 1;
			}
			else
			{
				// Wider strings (e.g. UTF-16) aren't emitted by the current
				// encoder and we have no way to tell how many payload bytes to
				// skip, so further decoding would read garbage. Surface a
				// placeholder and stop - partial output beats misaligned output.
				Store.push_back(fmt::string_view("<?>", 3));
				Remaining = 1; // loop end will decrement to 0
			}
			break;
		}
		case ZenArg_CatPointer:
		{
			uint64 Raw = 0;
			if (ArgSize > 0 && ArgSize <= sizeof(Raw))
			{
				FMemory::Memcpy(&Raw, Payload, ArgSize);
			}
			// Round-trip as void* so fmt's default "{}" renders "0x..." hex,
			// matching a direct fmt::format against the original pointer.
			Store.push_back(reinterpret_cast<const void*>(static_cast<uintptr_t>(Raw)));
			Payload += ArgSize;
			break;
		}
		default:
		{
			// Unknown category: ArgSize may not correspond to real payload
			// bytes, so continuing would desync the cursor. Stop with a
			// placeholder.
			Store.push_back(fmt::string_view("<arg>", 5));
			Remaining = 1; // loop end will decrement to 0
			break;
		}
		}

		++Descriptors;
		--Remaining;
	}

	const std::string Rendered = fmt::vformat(fmt::string_view(AnsiFormat.GetData(), AnsiFormat.Len()), Store);
	return FString::ConstructFromPtrSize(Rendered.c_str(), int32(Rendered.size()));
}

} // namespace

FZenLogTraceAnalyzer::FZenLogTraceAnalyzer(IAnalysisSession& InSession, FLogProvider& InLogProvider)
	: Session(InSession)
	, LogProvider(InLogProvider)
{
}

void FZenLogTraceAnalyzer::OnAnalysisBegin(const FOnAnalysisContext& Context)
{
	auto& Builder = Context.InterfaceBuilder;

	// Event names must match the ones emitted by UE_TRACE_EVENT_BEGIN in
	// zen/src/zencore/logging/tracelog.cpp.
	Builder.RouteEvent(RouteId_Category,    "ZenLog", "Category");
	Builder.RouteEvent(RouteId_MessageSpec, "ZenLog", "MessageSpec");
	Builder.RouteEvent(RouteId_Message,     "ZenLog", "Message");
}

void FZenLogTraceAnalyzer::OnAnalysisEnd()
{
	FAnalysisSessionEditScope _(Session);

	// Category and MessageSpec are marked Important, so zen's trace runtime
	// replays them before any non-Important Message event. Seeing pending
	// messages here at all means something went wrong upstream (spec emit
	// lost, corrupted trace, ...). Surface it; don't silently drop.
	if (UnresolvedCount > 0)
	{
		UE_LOGF(LogTraceServices, Warning, "[ZenLog] %llu messages with unknown spec (LogPoint) still pending at analysis end", UnresolvedCount);
	}

	UE_LOGF(LogTraceServices, Log, "[ZenLog] Analysis completed (%llu messages, %llu flushed from pending queue).",
		MessageCount, PendingFlushCount);
}

bool FZenLogTraceAnalyzer::OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context)
{
	LLM_SCOPE_BYNAME(TEXT("Insights/FZenLogTraceAnalyzer"));

	const auto& EventData = Context.EventData;
	switch (RouteId)
	{
	case RouteId_Category:
	{
		const uint64 CategoryPointer = EventData.GetValue<uint64>("CategoryPointer");
		const ELogVerbosity::Type DefaultVerbosity =
			static_cast<ELogVerbosity::Type>(EventData.GetValue<uint8>("DefaultVerbosity"));

		FString Name;
		EventData.GetString("Name", Name);

		FAnalysisSessionEditScope _(Session);
		FLogCategoryInfo& Category = LogProvider.GetCategory(CategoryPointer);
		Category.Name = Session.StoreString(*Name);
		Category.DefaultVerbosity = DefaultVerbosity;
		break;
	}
	case RouteId_MessageSpec:
	{
		const uint64 LogPoint = EventData.GetValue<uint64>("LogPoint");
		const uint64 CategoryPointer = EventData.GetValue<uint64>("CategoryPointer");
		const int32 Line = EventData.GetValue<int32>("Line");
		const ELogVerbosity::Type Verbosity =
			static_cast<ELogVerbosity::Type>(EventData.GetValue<uint8>("Verbosity"));

		FAnsiStringView AnsiFileName;
		EventData.GetString("FileName", AnsiFileName);

		FAnsiStringView AnsiFormatString;
		EventData.GetString("FormatString", AnsiFormatString);

		FAnalysisSessionEditScope _(Session);

		const FString FileString = FString::ConstructFromPtrSize(AnsiFileName.GetData(), AnsiFileName.Len());
		const FString FormatStringWide = FString::ConstructFromPtrSize(AnsiFormatString.GetData(), AnsiFormatString.Len());
		const TCHAR* File = Session.StoreString(*FileString);
		const TCHAR* FormatStringTchar = Session.StoreString(*FormatStringWide);

		FLogMessageSpec& Spec = LogProvider.GetMessageSpec(LogPoint);
		Spec.Category = &LogProvider.GetCategory(CategoryPointer);
		Spec.Line = Line;
		Spec.Verbosity = Verbosity;
		Spec.File = File;
		// Stored verbatim (fmt-syntax) so anyone inspecting the spec sees the
		// original template. The UI never re-formats from this string because
		// AppendMessage(LogPoint, Time, StoredText) pre-renders.
		Spec.FormatString = FormatStringTchar;

		// Stash the ANSI copy keyed by LogPoint for fmt to parse at render
		// time. Re-converting TCHAR->ANSI on every Message would work but
		// wastes cycles; the format string is stable per LogPoint.
		TArray<ANSICHAR>& StoredAnsi = FormatStringByLogPoint.FindOrAdd(LogPoint);
		StoredAnsi.SetNumUninitialized(AnsiFormatString.Len() + 1);
		FMemory::Memcpy(StoredAnsi.GetData(), AnsiFormatString.GetData(), AnsiFormatString.Len());
		StoredAnsi[AnsiFormatString.Len()] = 0;

		// Flush any messages that arrived before this spec. Called inside the
		// edit scope so AppendMessage's WriteAccessCheck is satisfied.
		TArray<FPendingMessage> Pending;
		if (PendingByLogPoint.RemoveAndCopyValue(LogPoint, Pending))
		{
			for (const FPendingMessage& Msg : Pending)
			{
				const FString Rendered = FormatZenLogMessage(
					FAnsiStringView(StoredAnsi.GetData(), StoredAnsi.Num() - 1),
					Msg.ArgBlob);
				const TCHAR* StoredText = Session.StoreString(*Rendered);
				LogProvider.AppendMessage(LogPoint, Msg.Time, StoredText);
				++MessageCount;
				++PendingFlushCount;
				--UnresolvedCount;
			}
		}
		break;
	}
	case RouteId_Message:
	{
		const uint64 LogPoint = EventData.GetValue<uint64>("LogPoint");
		const uint64 Cycle = EventData.GetValue<uint64>("Cycle");
		const double Time = Context.EventTime.AsSeconds(Cycle);
		const TArrayView<const uint8> Blob = EventData.GetArrayView<uint8>("FormatArgs");

		FAnalysisSessionEditScope _(Session);

		if (const TArray<ANSICHAR>* FormatAnsi = FormatStringByLogPoint.Find(LogPoint))
		{
			const FString Rendered = FormatZenLogMessage(
				FAnsiStringView(FormatAnsi->GetData(), FormatAnsi->Num() - 1),
				Blob);
			const TCHAR* StoredText = Session.StoreString(*Rendered);
			LogProvider.AppendMessage(LogPoint, Time, StoredText);
			++MessageCount;
		}
		else
		{
			// Spec hasn't arrived yet - copy the blob and replay on MessageSpec.
			// Blob memory is owned by the trace analyzer and will be reused
			// after this call returns, so the copy is mandatory.
			TArray<FPendingMessage>& Queue = PendingByLogPoint.FindOrAdd(LogPoint);
			FPendingMessage& Pending = Queue.AddDefaulted_GetRef();
			Pending.Time = Time;
			Pending.ArgBlob.Append(Blob.GetData(), Blob.Num());
			++UnresolvedCount;
		}

		Session.UpdateDurationSeconds(Time);
		break;
	}
	}

	return true;
}

} // namespace TraceServices
