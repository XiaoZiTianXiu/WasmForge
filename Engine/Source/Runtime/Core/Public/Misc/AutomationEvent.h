// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "UObject/CoreReflectedTypeAccessors.h"

enum class EAutomationEventType : uint8
{
	Info,
	Warning,
	Error
};

#ifdef COREUOBJECT_API
template<> COREUOBJECT_API UEnum* StaticEnum<EAutomationEventType>();
#endif

struct FAutomationEvent
{
public:
	FAutomationEvent(EAutomationEventType InType, const FString& InMessage)
		: Type(InType)
		, Message(InMessage)
		, Context()
	{
	}

	FAutomationEvent(EAutomationEventType InType, const FString& InMessage, const FString& InContext)
		: Type(InType)
		, Message(InMessage)
		, Context(InContext)
	{
	}

public:

	EAutomationEventType Type;
	FString Message;
	FString Context;
	FGuid Artifact;
};

struct FAutomationExecutionEntry
{
	FAutomationEvent Event;
	FString Filename;
	int32 LineNumber;
	FDateTime Timestamp;

	FAutomationExecutionEntry(FAutomationEvent InEvent)
		: Event(InEvent)
		, Filename()
		, LineNumber(-1)
		, Timestamp(FDateTime::UtcNow())
	{
	}

	FAutomationExecutionEntry(FAutomationEvent InEvent, FString InFilename, int32 InLineNumber)
		: Event(InEvent)
		, Filename(InFilename)
		, LineNumber(InLineNumber)
		, Timestamp(FDateTime::UtcNow())
	{
	}

	CORE_API FString ToString() const;
	CORE_API FString ToStringFormattedEditorLog() const;
};
