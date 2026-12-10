// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"
#include "Misc/Optional.h"

// Kinds of Blueprint exceptions
namespace EBlueprintExceptionType
{
	enum Type
	{
		Breakpoint,
		Tracepoint,
		WireTracepoint,
		AccessViolation,
		InfiniteLoop,
		NonFatalError,
		FatalError,
		AbortExecution,
		UserRaisedError,
	};
}

// Name for a script exception type worth reporting to a caller, or nullptr for a
// debugging-only signal (Breakpoint/Tracepoint/WireTracepoint) that isn't a real failure.
inline const TCHAR* LexBlueprintExceptionType(EBlueprintExceptionType::Type InType)
{
	switch (InType)
	{
	case EBlueprintExceptionType::Breakpoint: return nullptr;
	case EBlueprintExceptionType::Tracepoint: return nullptr;
	case EBlueprintExceptionType::WireTracepoint: return nullptr;
	case EBlueprintExceptionType::AccessViolation: return TEXT("AccessViolation");
	case EBlueprintExceptionType::InfiniteLoop: return TEXT("InfiniteLoop");
	case EBlueprintExceptionType::NonFatalError: return TEXT("NonFatalError");
	case EBlueprintExceptionType::FatalError: return TEXT("FatalError");
	case EBlueprintExceptionType::AbortExecution: return TEXT("AbortExecution");
	case EBlueprintExceptionType::UserRaisedError: return TEXT("UserRaisedError");
	}
	return nullptr;
}

// Information about a blueprint exception
struct FBlueprintExceptionInfo
{
public:
	FBlueprintExceptionInfo(EBlueprintExceptionType::Type InEventType)
		: EventType(InEventType)
	{
	}

	FBlueprintExceptionInfo(EBlueprintExceptionType::Type InEventType, const FText& InDescription)
		: EventType(InEventType)
		, Description(InDescription)
	{
	}

	EBlueprintExceptionType::Type GetType() const
	{
		return EventType;
	}

	const FText& GetDescription() const
	{
		if (!Description.IsSet())
		{
			Description = FText();
		}
		return Description.GetValue();
	}

private:
	EBlueprintExceptionType::Type EventType;
	
	// We use TOptional<FText> here as an optimization for the common case of an exception with no text.
	// For instance, every tracepoint in the code creates a FBlueprintExceptionInfo with no description.
	// Constructing an empty FText will take a reference on the shared FText::GetEmpty() string, which
	// is especially expensive in AutoRTFM because we need to track reference-count updates in order to
	// undo them. If the caller actually inspects the empty description, we synthesize it on demand.
	mutable TOptional<FText> Description;
};
