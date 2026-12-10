// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"

class IPCGEditorProgressNotification : public TSharedFromThis<IPCGEditorProgressNotification>
{
public:
	virtual ~IPCGEditorProgressNotification() = default;
	
	virtual void Update(uint32 NumRemainingTasks) = 0;

	virtual uint32 GetNumTasks() const = 0;
	virtual uint32 GetNumTasksDone() const = 0;
	virtual const FTextFormat& GetTextFormat() const = 0;

	virtual void Cancel() = 0;
	virtual bool CanCancel() const = 0;

	DECLARE_EVENT(IPCGEditorNotification, FCancelTasksEvent);
	virtual FCancelTasksEvent& OnCancelTasks() = 0;
};
