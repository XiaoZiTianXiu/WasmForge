// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Mutex.h"
#include "Async/UniqueLock.h"
#include "AutoRTFM/Defines.h"
#include "Containers/Array.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Logging/StructuredLog.h"
#include "Misc/AssertionMacros.h"
#include "Misc/FeedbackContext.h"

// A helper class that for the lifetime of the object, intercepts and records UE_LOG/LOGF/LOGFMT warnings.
class AUTORTFM_OPEN FCaptureWarningContext : private FFeedbackContext
{
public:
	FCaptureWarningContext() : OldContext(GWarn)
	{
		checkf(!bCaptureAlreadyExists, TEXT("Only one FCaptureWarningContext is supported at a time"));
		bCaptureAlreadyExists = true;
		GWarn = this;
	}

	~FCaptureWarningContext()
	{
		GWarn = OldContext;
		bCaptureAlreadyExists = false;
	}

	void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
	{
		if (Verbosity == ELogVerbosity::Warning)
		{
			UE::TUniqueLock Lock(Mutex);
			Warnings.Emplace(V);
		}
		else
		{
			OldContext->Serialize(V, Verbosity, Category);
		}
	}

	void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category, double Time) override
	{
		if (Verbosity == ELogVerbosity::Warning)
		{
			UE::TUniqueLock Lock(Mutex);
			Warnings.Emplace(V);
		}
		else
		{
			OldContext->Serialize(V, Verbosity, Category, Time);
		}
	}

	void SerializeRecord(const UE::FLogRecord& Record) override
	{
		if (Record.GetVerbosity() == ELogVerbosity::Warning)
		{
			// Skip FFeedbackContext and allow the base impl to turn the record into a string so we can store it
			FOutputDevice::SerializeRecord(Record);
		}
		else
		{
			OldContext->SerializeRecord(Record);
		}
	}

	TArray<FString> GetWarnings() const
	{
		UE::TUniqueLock Lock(Mutex);
		return Warnings;
	}

	bool HasWarnings() const
	{
		UE::TUniqueLock Lock(Mutex);
		return !Warnings.IsEmpty();
	}

	bool HasWarning(FStringView Expected) const
	{
		UE::TUniqueLock Lock(Mutex);
		for (const FString& Warning : Warnings)
		{
			if (FStringView(Warning).Equals(Expected, ESearchCase::CaseSensitive))
			{
				return true;
			}
		}
		return false;
	}

	bool HasWarningSubstring(FStringView Substr) const
	{
		UE::TUniqueLock Lock(Mutex);
		for (const FString& Warning : Warnings)
		{
			if (FStringView(Warning).Contains(Substr, ESearchCase::CaseSensitive))
			{
				return true;
			}
		}
		return false;
	}

private:
	FCaptureWarningContext(const FCaptureWarningContext&) = delete;
	FCaptureWarningContext& operator = (const FCaptureWarningContext&) = delete;

	FFeedbackContext* OldContext = nullptr;
	TArray<FString> Warnings;
	mutable UE::FMutex Mutex;
	static inline bool bCaptureAlreadyExists = false;
};
