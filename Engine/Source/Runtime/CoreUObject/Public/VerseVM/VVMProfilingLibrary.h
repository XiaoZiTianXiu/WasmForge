// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Class.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Package.h"
#include "UObject/ScriptMacros.h"
#include "VVMNativeString.h"

#include "VVMProfilingLibrary.generated.h"

#define UE_API COREUOBJECT_API

/** Source range of a profile-time block */
USTRUCT()
struct FProfileLocus
{
	GENERATED_BODY()
public:
	uint64_t BeginRow;    // 1-based, inclusive
	uint64_t BeginColumn; // 1-based, inclusive (UTF-8 byte offset)
	uint64_t EndRow;      // 1-based
	uint64_t EndColumn;   // 1-based (UTF-8 byte offset)

	::Verse::FNativeString SnippetPath;
};

USTRUCT()
struct FSolarisProfilingData
{
	GENERATED_BODY()

public:
	uint64_t WallTimeStart;
	FProfileLocus Locus;
};

DECLARE_MULTICAST_DELEGATE(FVerseBeginProfilingEventHandler);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FVerseEndProfilingEventHandler, const char* /*UserTag*/, double /*TimeInMs*/, const FProfileLocus& /*Locus*/);

class FVerseProfilingDelegates
{
public:
	static UE_API FVerseBeginProfilingEventHandler OnBeginProfilingEvent;
	static UE_API FVerseEndProfilingEventHandler OnEndProfilingEvent;

	static UE_API void RaiseBeginProfilingEvent();
	static UE_API void RaiseEndProfilingEvent(const char* UserTag, double TimeInMs, const FProfileLocus& /*Locus*/);
};

#undef UE_API
