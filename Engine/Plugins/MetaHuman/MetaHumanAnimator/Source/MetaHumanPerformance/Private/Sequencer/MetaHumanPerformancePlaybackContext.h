// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"

class FMetaHumanPerformancePlaybackContext
	: public TSharedFromThis<FMetaHumanPerformancePlaybackContext>
{
public:
	UObject* GetPlaybackContext() const;

private:
	class UWorld* ComputePlaybackContext() const;

	mutable TWeakObjectPtr<class UWorld> WeakCurrentContext;
};
