// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

// Interface class for views of recorded debug data
class IRewindDebuggerView : public SCompoundWidget
{
	public:
		// unique name for widget
		virtual FName GetName() const = 0;

		// id of target object
		virtual uint64 GetObjectId() const = 0;

		// called by the debugger when the scrubbing bar position changes
		virtual void SetTimeMarker(double InTimeMarker) = 0;
};
