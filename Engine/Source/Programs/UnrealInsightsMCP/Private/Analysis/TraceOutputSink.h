// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringConv.h"
#include "Containers/UnrealString.h"

#include <stdio.h>

/**
 * String-level byte-emission seam for the one-shot CLI. The analysis/emission code writes formatted
 * lines through this interface instead of calling puts()/fprintf(stdout, ...) directly, decoupling
 * emission from its destination.
 *
 * The line-oriented calls each emit exactly one line; appending the trailing newline is the sink's
 * responsibility, matching the original puts() contract. EmitJsonFragment() is the exception: it
 * emits part of a record, and the newline arrives only at EmitJsonLineEnd().
 *
 * Flush fragments only at whole-appended-piece boundaries, never at an exact character count, or a
 * UTF-16 surrogate pair can straddle a flush and per-fragment TCHAR_TO_UTF8 corrupts it.
 *
 * CLI-only seam. There is deliberately no session sink: the server writes typed records into its
 * session maps via the retention policy, not formatted strings, so it never goes through here.
 */
class ITraceOutputSink
{
public:
	virtual ~ITraceOutputSink() = default;

	// Emit one JSONL record (a complete JSON object serialized to a single line).
	virtual void EmitJsonLine(const FString& Line) = 0;

	// Emit part of a JSONL record, no trailing newline, for records too large for one FString.
	// const TCHAR* rather than const FString&: operator* on both FString and TStringBuilder yields
	// one, so callers can stream from either with no intermediate conversion.
	virtual void EmitJsonFragment(const TCHAR* Fragment) = 0;
	virtual void EmitJsonLineEnd() = 0;

	// Emit one line of the -summary text block.
	virtual void EmitSummaryLine(const FString& Line) = 0;

	// Emit one CSV row (header or data).
	virtual void EmitCsvRow(const FString& Row) = 0;
};

/**
 * The CLI destination: writes each line to stdout as UTF-8 followed by '\n' via puts() (fputs() and
 * fputc() on the fragment path), reproducing TraceQuery's exact byte contract. stdout stays CRT
 * block-buffered (no setvbuf change).
 */
class FStdoutSink final : public ITraceOutputSink
{
public:
	virtual void EmitJsonLine(const FString& Line) override
	{
		puts(TCHAR_TO_UTF8(*Line));
	}

	virtual void EmitJsonFragment(const TCHAR* Fragment) override
	{
		fputs(TCHAR_TO_UTF8(Fragment), stdout);
	}

	virtual void EmitJsonLineEnd() override
	{
		fputc('\n', stdout);
	}

	virtual void EmitSummaryLine(const FString& Line) override
	{
		puts(TCHAR_TO_UTF8(*Line));
	}

	virtual void EmitCsvRow(const FString& Row) override
	{
		puts(TCHAR_TO_UTF8(*Row));
	}
};
