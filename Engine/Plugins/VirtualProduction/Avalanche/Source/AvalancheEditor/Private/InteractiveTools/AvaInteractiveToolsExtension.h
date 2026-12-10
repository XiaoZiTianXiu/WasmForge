// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAvaEditorExtension.h"
#include "IAvalancheInteractiveToolsModule.h"
#include "Delegates/IDelegateInstance.h"

class IAvalancheInteractiveToolsModule;
class UEdMode;

class FAvaInteractiveToolsExtension : public FAvaEditorExtension
{
public:
	UE_AVA_INHERITS(FAvaInteractiveToolsExtension, FAvaEditorExtension);

	virtual ~FAvaInteractiveToolsExtension() override;

	//~ Begin IAvaEditorExtension
	virtual void PostInvokeTabs() override;
	virtual void Activate() override;
	virtual void Deactivate() override;
	//~ End IAvaEditorExtension

protected:
	void RegisterToolDelegates();

	void UnregisterToolDelegates();

	void RegisterCategories(IAvalancheInteractiveToolsModule* InModule);

	void RegisterTools(IAvalancheInteractiveToolsModule* InModule);
};
