// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/LogMacros.h"
#include "Logging/MessageLog.h"
#include "Logging/StructuredLog.h"

#define UE_API ANIMGENOFFLINERUNTIME_API

UE_API DECLARE_LOG_CATEGORY_EXTERN(LogAnimGenOffline, Log, All);

namespace UE::AnimGenOffline
{
	template <typename T>
	using TDecay = std::remove_cv_t<std::remove_reference_t<T>>;

	// Overload for pre-formatted strings (used by LOG_ANIMGENOFFLINE macro).
	inline void AnimGenOfflineLog(ELogVerbosity::Type Verbosity, const FString& FormattedMessage)
	{
		FMessageLog MessageLog(TEXT("AnimGenOffline"));
		switch (Verbosity)
		{
		case ELogVerbosity::Fatal:
		case ELogVerbosity::Error:
			MessageLog.Error(FText::FromString(FormattedMessage));
			break;
		case ELogVerbosity::Warning:
			MessageLog.Warning(FText::FromString(FormattedMessage));
			break;
		default:
			MessageLog.Info(FText::FromString(FormattedMessage));
			break;
		}
	}

	template <typename... Types>
	void AnimGenOfflineLog(ELogVerbosity::Type Verbosity,
	                       UE::Core::TCheckedFormatString<FString::FmtCharType, TDecay<Types>...> Fmt,
	                       Types&&... Args)
	{
		const FString Formatted = FString::Printf(Fmt, Forward<Types>(Args)...);
		AnimGenOfflineLog(Verbosity, Formatted);
	}
}

// A custom logging macro that logs to the UE log window as well as our custom log in the editor.
// The format string is expanded once and the resulting message is reused for both sinks.
#define LOG_ANIMGENOFFLINE(Verbosity, Format, ...) \
do { \
	const FString __AnimGenMsg = FString::Printf(Format, ##__VA_ARGS__); \
	UE_LOGF(LogAnimGenOffline, Verbosity, "%ls", *__AnimGenMsg); \
	UE::AnimGenOffline::AnimGenOfflineLog(ELogVerbosity::Verbosity, __AnimGenMsg); \
} while(0)


#undef UE_API
