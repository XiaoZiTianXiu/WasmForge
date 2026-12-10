// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UIFrameworkButtonWidget.h"
#include "UIFrameworkTouchActionWrapperWidget.generated.h"

/**
 * DEPRECATED: Functionality merged into Custom Button. Set a
 * TriggeringInputAction on a Custom Button instead.
 */
UCLASS(MinimalAPI, meta = (DisplayName = "Touch Action Wrapper"))
class UUIFrameworkTouchActionWrapperWidget : public UUIFrameworkButtonWidget
{
	GENERATED_BODY()

public:
	UUIFrameworkTouchActionWrapperWidget();

	bool HandleTouch() const;
private:

	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

	TSharedPtr<FUIFTouchInputPreProcessor> TouchInputPreProcessor;
};
