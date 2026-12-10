// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FAvaTransitionEditorViewModel;
class FUICommandList;

class FAvaTransitionActions : public TSharedFromThis<FAvaTransitionActions>
{
public:
	explicit FAvaTransitionActions(FAvaTransitionEditorViewModel& InOwner);

	virtual ~FAvaTransitionActions() = default;

	virtual void BindCommands(const TSharedRef<FUICommandList>& InCommandList) = 0;

	bool IsEditMode() const;

protected:
	FAvaTransitionEditorViewModel& Owner;
};
