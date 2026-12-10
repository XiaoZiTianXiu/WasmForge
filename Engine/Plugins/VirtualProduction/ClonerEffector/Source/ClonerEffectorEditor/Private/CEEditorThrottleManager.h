// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/OptionalFwd.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class UObject;
struct FPropertyChangedEvent;

struct FCEEditorThrottleScope
{
	explicit FCEEditorThrottleScope(FName InPropertyName);

	virtual ~FCEEditorThrottleScope();

	FName GetPropertyName() const
	{
		return PropertyName;
	}

private:
	/** Property that is updating */
	FName PropertyName;
};

/**
 * Used to allow preview when interactively changing a property within cloner/effector
 * Disable slate throttling to allow viewport updates
 */
class FCEEditorThrottleManager : public TSharedFromThis<FCEEditorThrottleManager>
{
public:
	FCEEditorThrottleManager() = default;
	virtual ~FCEEditorThrottleManager();

	void Init();

	void Stop();

private:
	void OnPostPropertyChanged(UObject* InObject, FPropertyChangedEvent& InEvent);

	TOptional<FCEEditorThrottleScope> ThrottleScope;
};