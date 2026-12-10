// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "UbaVisualizerBackend.h"
#include "UbaVisualizerSource.h"

namespace uba
{
	// Layout and selection offsets are UTF-16 code units on Windows, UTF-8 bytes on Mac.
	// Never hand a truncated code point to a native text measurer.
	template<typename Char> u32 TooltipTextBoundary(const Char* text, u32 size, u32 length)
	{
		length = Min(length, size);
		if (length < size)
		{
			if constexpr (sizeof(Char) == 2) { if (u32(text[length]) >= 0xdc00 && u32(text[length]) <= 0xdfff && length) --length; }
			else while (length && (u8(text[length]) & 0xc0) == 0x80) --length;
		}
		return length;
	}
	// Presentation data, not space-padded log text. Clipboard reports retain their original format.
	struct TooltipReport
	{
		enum Kind { Title, Section, Pair, Spacer, Stat, Text, Note, SourceLink, Details };
		struct Row
		{
			Kind kind; TString label, value, time, bytes; COLORREF marker = ~0u; u32 indent = 0; SourceLocation source; bool mutedLabel = false;
			bool copyContinuation = false; // This UI row continues the preceding logical clipboard line.
			bool copyBlankLineBefore = false; // Clipboard-only paragraph break; does not alter card geometry.
			LogEntryType severity = LogEntryType_Info;
		};
		struct RowLayout
		{
			Vector<TString> label, value;
			Vector<u32> labelOffsets, valueOffsets; // Original character offsets, including explicit newlines.
			Vector<int> linkWidths;
			u32 copyOffset = 0, copyValueOffsets[3] = {};
			int valueOffset = 0, pairValueWidth = 0, numberWidths[3] = {};
			bool alignWithStats = false;
			bool errorHeading = false;
		};
		// Error blocks retain their identity through wrapping and scrolling. Pixel
		// bounds are cached with the row layout, not recalculated during painting.
		struct ErrorGroup { u32 firstRow = 0, endRow = 0; int top = 0, bottom = 0; };
		Vector<Row> rows;
		Vector<ErrorGroup> errorGroups;
		Vector<RowLayout> layoutRows;
		Vector<int> tops;
		int layoutWidth = 0, layoutAvailableWidth = 0, layoutFontHeight = 0, layoutHeight = 0;
		// Large error cards are prepared over several paints. Keep this state with
		// the report so switching cards or rebuilding a report cannot resume stale rows.
		bool incrementalLayout = false;
		struct LayoutProgress
		{
			bool pending = false, rowStarted = false, copying = false;
			size_t row = 0, error = 0;
			u32 offset = 0;
			int top = 0;
			size_t copyCapacity = 0;
		} layoutProgress;
		struct BuildProgress
		{
			bool pending = false, groupStarted = false;
			size_t failure = 0, failureCount = 0, log = 0, offset = 0;
		} buildProgress;
		int statWidths[4] = {};
		int durationRow = -1;
		bool interactive = false;
		bool detailsExpanded = false;
		bool diagnosticLayout = false; // Wider, prose-friendly layout; statistics remain compact.
		bool wrapAtWords = false;
		int maxWidth = 0; // Optional width cap for prose cards such as Help.
		TString copyText; // Logical rows, not visually wrapped lines.
		TString copyDuration; // The only value that can change without a full report rebuild.
		void Add(Kind kind, StringView label, StringView value = {}, StringView time = {}, StringView bytes = {}, COLORREF marker = ~0u);
		void AddTimer(StringView name, const Timer& timer, u64 frequency);
		void AddTimer(StringView name, const TimeAndBytes& timer, u64 frequency);
		void AddTimer(StringView name, const AtomicU64& bytes, u64 frequency);
		void AddStats(ProcessStats& stats, u64 frequency);
		void AddStats(SessionStats& stats, u64 frequency);
		void AddStats(StorageStats& stats, u64 frequency);
		void AddStats(KernelStats& stats, u64 frequency);
		void AddStats(CacheFetchStats& stats, u64 frequency);
		void AddStats(CacheSendStats& stats, u64 frequency);
		void AddSummary(const SessionSummary& summary);
		bool AddDiagnosticText(const TString& log, size_t* cursor = nullptr, u64 deadline = 0, LogEntryType severity = LogEntryType_Info);
	};
}
