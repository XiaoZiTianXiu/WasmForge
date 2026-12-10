// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RewindDebuggerTrack.h"

class FRewindDebuggerPlaceholderTrack : public RewindDebugger::FRewindDebuggerTrack
{
public:
	FRewindDebuggerPlaceholderTrack(const FName& InObjectName, const FText& InDisplayName)
		: ObjectName(InObjectName), DisplayName(InDisplayName)
	{
	}

private:
	virtual FName GetNameInternal() const override { return ObjectName; }
	virtual FText GetDisplayNameInternal() const override { return DisplayName; }
	
	FName ObjectName;
	FText DisplayName;
};
