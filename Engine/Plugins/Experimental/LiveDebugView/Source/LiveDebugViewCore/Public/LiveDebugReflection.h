// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"

class AActor;
class FJsonObject;
class UObject;
class UWorld;

namespace UE::LiveDebugView
{

struct FDescribeOptions
{
	/** Case-insensitive substring matched against each path. Objects are still walked when their own path doesn't match. */
	FString Filter;

	/** 1 lists the object's own properties, functions and components; each extra level expands referenced objects, components and structs. */
	int32 Depth = 1;

	bool bCallFunctions = true;

	/** Include properties and functions declared on UObject, AActor, UActorComponent and USceneComponent. Off by default: builtins like $Location cover most of them. */
	bool bIncludeEngineBase = false;

	int32 MaxEntries = 300;

	/** Most objects walked; deep or wide object graphs stop here and the result is marked truncated. */
	int32 MaxVisitedObjects = 2000;
};

/** Lists the expression paths that are valid on Object, with their types and current values. */
LIVEDEBUGVIEWCORE_API TSharedRef<FJsonObject> DescribeObject(UObject* Object, const FDescribeOptions& Options);

/** Matches the actor's object name exactly, then falls back to a case-insensitive substring match. */
LIVEDEBUGVIEWCORE_API AActor* FindActorByName(UWorld* World, const FString& Name);

} // namespace UE::LiveDebugView
