// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaTransitionDebugDefinitions.h"

#if UE_AVA_WITH_TRANSITION_DEBUG

#include "AvaTransitionDebugInfo.h"
#include "Containers/Array.h"
#include "Templates/SharedPointer.h"

class IAvaTransitionDebuggableExtension;
struct FStateTreeInstanceDebugId;

/** Active State Tree Instance running in debug mode */
class FAvaTransitionTreeDebugInstance
{
public:
	explicit FAvaTransitionTreeDebugInstance(const FStateTreeInstanceDebugId& InId, const FString& InName);

	~FAvaTransitionTreeDebugInstance();

	bool operator==(const FStateTreeInstanceDebugId& InId) const;

	void EnterDebuggable(const TSharedPtr<IAvaTransitionDebuggableExtension>& InDebuggable);

	void ExitDebuggable(const TSharedPtr<IAvaTransitionDebuggableExtension>& InDebuggable);

private:
	void Reset();

	TArray<TWeakPtr<IAvaTransitionDebuggableExtension>> Debuggables;

	FAvaTransitionDebugInfo DebugInfo;
};

#endif // UE_AVA_WITH_TRANSITION_DEBUG
