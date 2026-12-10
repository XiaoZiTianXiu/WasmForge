// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Layout/Visibility.h"
#include "Input/Reply.h"
#include "Widgets/SWidget.h"
#include "Toolkits/IToolkitHost.h"
#include "Toolkits/BaseToolkit.h"

class FGameplayDebuggerToolkit : public FModeToolkit
{
public:
	FGameplayDebuggerToolkit(class FEdMode* InOwningMode);

	// IToolkit interface
	virtual FText GetBaseToolkitName() const override;
	virtual FName GetToolkitFName() const override;
	virtual class FEdMode* GetEditorMode() const override { return DebuggerEdMode; }
	virtual TSharedPtr<class SWidget> GetInlineContent() const override { return MyWidget; }
	// End of IToolkit interface

	// FModeToolkit interface
	virtual void Init(const TSharedPtr<class IToolkitHost>& InitToolkitHost) override;
	// End of FModeToolkit interface

private:
	class FEdMode* DebuggerEdMode;
	TSharedPtr<class SWidget> MyWidget;

	EVisibility GetScreenMessageWarningVisibility() const;
	FReply OnClickedDisableTool();
};
