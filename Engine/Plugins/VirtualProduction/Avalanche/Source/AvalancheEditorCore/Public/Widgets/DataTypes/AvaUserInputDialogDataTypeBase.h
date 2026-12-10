// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Delegates/DelegateCombinations.h"
#include "Templates/SharedPointer.h"

class SWidget;

struct FAvaUserInputDialogDataTypeBase : public TSharedFromThis<FAvaUserInputDialogDataTypeBase>
{
	friend class SAvaUserInputDialog;

	virtual ~FAvaUserInputDialogDataTypeBase() = default;

	virtual TSharedRef<SWidget> CreateInputWidget() = 0;

	virtual bool IsValueValid()
	{
		return true;
	}

protected:
	FSimpleDelegate OnCommit;

	void OnUserCommit()
	{
		if (IsValueValid())
		{
			OnCommit.ExecuteIfBound();
		}
	}
};
