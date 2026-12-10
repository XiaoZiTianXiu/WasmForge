// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Templates/Function.h"

/**
 * @brief Base class for synchronized events
 */
struct FAvaMediaSynchronizedEvent
{
	FString Signature;
	TUniqueFunction<void()> Function;

	FAvaMediaSynchronizedEvent(const FString& InSignature, TUniqueFunction<void()> InFunction)
		: Signature(InSignature)
		, Function(MoveTemp(InFunction))
	{
	}
	
	FAvaMediaSynchronizedEvent(FString&& InSignature, TUniqueFunction<void()> InFunction)
		: Signature(MoveTemp(InSignature))
		, Function(MoveTemp(InFunction))
	{
	}

	virtual ~FAvaMediaSynchronizedEvent() = default;
};
