// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FabWebLog.h"

#include "FabLog.h"

#include "Containers/StringConv.h"
#include "Containers/StringView.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformTime.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	constexpr double DuplicateWindowSeconds = 2.0;
	constexpr int32 MaxLoggedChars = 8 * 1024;

	// A payload this size is pathological on its own merits; parsing it is wasted work either way.
	constexpr int32 MaxParsedPayloadChars = 64 * 1024;

	// The parsed FJsonValue tree is destroyed recursively (~FJsonValueArray/~FJsonValueObject each
	// tear down one TArray/TMap of child TSharedPtrs, which destroys the next level), several stack
	// frames per nesting level. A character cap doesn't bound this: "[" and "]" cost one char per
	// level, so MaxParsedPayloadChars alone would still allow tens of thousands of levels. Depth has
	// to be capped on its own. captureError() payloads never need more than a handful of levels.
	constexpr int32 MaxJsonNestingDepth = 64;

	/**
	 * Cheap structural pre-scan for '{'/'[' nesting depth, skipping quoted string contents (so
	 * bracket characters inside a message or stack string don't count). Doesn't need to be a real
	 * JSON validator: a false "too deep" verdict just falls back to raw sanitized text, never lets a
	 * too-deep payload through.
	 */
	bool ExceedsMaxJsonNestingDepth(const FStringView Payload)
	{
		int32 Depth = 0;
		bool bInString = false;
		for (int32 Index = 0; Index < Payload.Len(); ++Index)
		{
			const TCHAR Char = Payload[Index];
			if (bInString)
			{
				if (Char == TEXT('\\'))
				{
					++Index; // Skip the escaped character so a quoted \" doesn't end the string.
				}
				else if (Char == TEXT('"'))
				{
					bInString = false;
				}
				continue;
			}

			switch (Char)
			{
				case TEXT('"'):
					bInString = true;
					break;
				case TEXT('{'):
				case TEXT('['):
					if (++Depth > MaxJsonNestingDepth)
					{
						return true;
					}
					break;
				case TEXT('}'):
				case TEXT(']'):
					--Depth;
					break;
				default:
					break;
			}
		}
		return false;
	}

	// Game thread only, per FabWebLog::Log.
	FString LastPayload;
	ELogVerbosity::Type LastVerbosity = ELogVerbosity::NoLogging;
	double LastLoggedAt = 0.0;
	int32 SuppressedCount = 0;

	void Emit(const ELogVerbosity::Type Verbosity, const TCHAR* Text, const TCHAR* Suffix = TEXT(""))
	{
		// Web text is a %ls argument, never the format string — see FabLog.h.
		switch (Verbosity)
		{
			case ELogVerbosity::Error:
				FAB_LOGF_ERROR("[Web] %ls%ls", Text, Suffix);
				break;
			case ELogVerbosity::Warning:
				FAB_LOGF_WARNING("[Web] %ls%ls", Text, Suffix);
				break;
			case ELogVerbosity::Verbose:
				FAB_LOGF_VERBOSE("[Web] %ls%ls", Text, Suffix);
				break;
			default:
				FAB_LOGF("[Web] %ls%ls", Text, Suffix);
				break;
		}
	}

	/** Indent embedded newlines so web text can't forge a log line, and neutralise other control chars. */
	FString SanitizeForLog(const FStringView In)
	{
		FString Out;
		Out.Reserve(In.Len());
		for (const TCHAR Char : In)
		{
			switch (Char)
			{
				case TEXT('\n'):
					Out.Append(TEXT("\n      "));
					break;
				case TEXT('\r'):
					break;
				default:
					// A NUL would otherwise truncate the line at the formatter.
					Out.AppendChar(Char >= TEXT(' ') || Char == TEXT('\t') ? Char : TEXT(' '));
					break;
			}
		}
		return Out;
	}

	void TruncateForLog(FString& Text)
	{
		if (Text.Len() <= MaxLoggedChars)
		{
			return;
		}

		// Don't cut between the halves of a surrogate pair.
		const int32 CutAt = StringConv::IsHighSurrogate(Text[MaxLoggedChars - 1]) ? MaxLoggedChars - 1 : MaxLoggedChars;
		Text.LeftInline(CutAt, EAllowShrinking::No);
		Text += TEXT("... (truncated)");
	}

	FString ToCompactJsonString(const TSharedPtr<FJsonObject>& Object)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Object, Writer);
		return Out;
	}

	/** Render captureError()'s { message, stack, url, context }; anything else comes back as-is. */
	FString FormatPayload(const FString& Payload)
	{
		if (Payload.Len() > MaxParsedPayloadChars || ExceedsMaxJsonNestingDepth(Payload))
		{
			// One over the cap, so TruncateForLog still marks it as truncated.
			return SanitizeForLog(FStringView(Payload).Left(MaxLoggedChars + 1));
		}

		TSharedPtr<FJsonObject> JsonObject;
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::CreateFromView(Payload);

		FString Message;
		if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()
			|| !JsonObject->TryGetStringField(TEXT("message"), Message))
		{
			return SanitizeForLog(Payload);
		}

		FString Result = SanitizeForLog(Message);

		FString Url;
		if (JsonObject->TryGetStringField(TEXT("url"), Url) && !Url.IsEmpty())
		{
			Result.Append(TEXT("\n  url: "));
			Result.Append(SanitizeForLog(Url));
		}

		// context is free-form (the ErrorBoundary passes { componentStack }), so re-serialize it
		// rather than assuming a schema.
		const TSharedPtr<FJsonObject>* Context = nullptr;
		if (JsonObject->TryGetObjectField(TEXT("context"), Context) && Context && Context->IsValid())
		{
			Result.Append(TEXT("\n  context: "));
			Result.Append(SanitizeForLog(ToCompactJsonString(*Context)));
		}

		// Last, so truncation eats the longest field first.
		FString Stack;
		if (JsonObject->TryGetStringField(TEXT("stack"), Stack) && !Stack.IsEmpty())
		{
			Result.Append(TEXT("\n  stack: "));
			Result.Append(SanitizeForLog(Stack));
		}

		return Result;
	}
}

namespace FabWebLog
{
	void Log(const ELogVerbosity::Type Verbosity, const FString& Payload)
	{
		check(IsInGameThread());

		if (LogFab.IsSuppressed(Verbosity) || FStringView(Payload).TrimStartAndEnd().IsEmpty())
		{
			return;
		}

		// Deduping on the raw payload keeps a burst off the parser entirely. Equals(), not ==, because
		// FString::operator== is case-insensitive and would collapse ids differing only in case.
		const double Now = FPlatformTime::Seconds();
		const bool bSameAsLast = Verbosity == LastVerbosity && Payload.Equals(LastPayload, ESearchCase::CaseSensitive);

		if (bSameAsLast && Now - LastLoggedAt < DuplicateWindowSeconds)
		{
			++SuppressedCount;
			return;
		}

		// Close out the previous burst: fold its tally onto this line if it's the same payload,
		// otherwise give it a line of its own so the count isn't lost.
		FString Tally;
		if (SuppressedCount > 0)
		{
			if (bSameAsLast)
			{
				Tally = FString::Printf(TEXT(" (+%d duplicate(s) suppressed)"), SuppressedCount);
			}
			else
			{
				Emit(LastVerbosity, *FString::Printf(TEXT("(+%d duplicate(s) of the previous message suppressed)"), SuppressedCount));
			}
			SuppressedCount = 0;
		}

		FString Text = FormatPayload(Payload);
		TruncateForLog(Text);
		Emit(Verbosity, *Text, *Tally);

		LastPayload = Payload;
		LastVerbosity = Verbosity;
		LastLoggedAt = Now;
	}
}
