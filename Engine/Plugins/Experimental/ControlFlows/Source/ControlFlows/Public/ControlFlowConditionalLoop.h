// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Misc/Optional.h"

class FControlFlow;

// In contrast to, for example, iterator loops
class FConditionalLoop : public TSharedFromThis<FConditionalLoop>
{
public:
	CONTROLFLOWS_API FConditionalLoop();
	
	CONTROLFLOWS_API FControlFlow& CheckConditionFirst();
	CONTROLFLOWS_API FControlFlow& RunLoopFirst();
	CONTROLFLOWS_API FControlFlow& ExecuteAtLeastOnce();
	CONTROLFLOWS_API FControlFlow& SetCheckConditionFirst(bool bInValue);

private:
	friend class FControlFlowTask_ConditionalLoop;

	TOptional<bool> CheckConditionalFirst;
	TSharedRef<FControlFlow> FlowLoop;
};