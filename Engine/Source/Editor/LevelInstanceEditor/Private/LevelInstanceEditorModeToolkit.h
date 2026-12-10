// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"
#include "Toolkits/BaseToolkit.h"
#include "UObject/NameTypes.h"

class IToolkitHost;
class SWidget;
class UEdMode;

class FLevelInstanceEditorModeToolkit : public FModeToolkit
{
public:
	FLevelInstanceEditorModeToolkit();
	virtual ~FLevelInstanceEditorModeToolkit();

	// IToolkit interface 
	virtual void Init(const TSharedPtr<IToolkitHost>& InitToolkitHost, TWeakObjectPtr<UEdMode> InOwningMode);

	virtual FName GetToolkitFName() const override;
	virtual FText GetBaseToolkitName() const override;

	virtual void RequestModeUITabs() override;

private:
	TSharedPtr<SWidget> ViewportOverlayWidget;
};