// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaRundownTabFactory.h"

class FAvaRundownEditor;

//Base class for all Tab Factories in Ava SubList Editor
class FAvaRundownSubListTabFactory : public FAvaRundownTabFactory
{
public:
	static const FName TabID;

	FAvaRundownSubListTabFactory(const TSharedPtr<FAvaRundownEditor>& InRundownEditor);

	virtual TSharedRef<SWidget> CreateTabBody(const FWorkflowTabSpawnInfo& InInfo) const override;
};

