// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"

namespace UE::String
{
	/** Replaces all Line Endings with "\n" line terminator */
	CORE_API FString FromHostLineEndings(const FString& InString);
	CORE_API FString FromHostLineEndings(FString&& InString);
	CORE_API void FromHostLineEndingsInline(FString& InString);

	/** Replaces all Line Endings with the host platform line terminator */
	CORE_API FString ToHostLineEndings(const FString& InString);
	CORE_API FString ToHostLineEndings(FString&& InString);
	CORE_API void ToHostLineEndingsInline(FString& InString);

} // UE::String
