// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/UIFrameworkTouchActionWrapperWidget.h"

#include "SUIFrameworkButtonWidget.h"

extern TAutoConsoleVariable<bool> CVarUIFrameworkButtonInputActionTouchBehavior;

UUIFrameworkTouchActionWrapperWidget::UUIFrameworkTouchActionWrapperWidget()
{
#if WITH_EDITOR
	SetDisplayLabel("Touch Action Wrapper");
#endif
}

bool UUIFrameworkTouchActionWrapperWidget::HandleTouch() const
{
	if (OnClicked.IsBound())
	{
		OnClicked.Broadcast();
		return true;
	}
	
	return false;
}

void UUIFrameworkTouchActionWrapperWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);

	if (TouchInputPreProcessor)
	{
		TouchInputPreProcessor->StopTrackingTouch();
		TouchInputPreProcessor.Reset();
	}
}

TSharedRef<SWidget> UUIFrameworkTouchActionWrapperWidget::RebuildWidget()
{
	TSharedRef<SWidget> Widget = Super::RebuildWidget();

	if (!CVarUIFrameworkButtonInputActionTouchBehavior.GetValueOnGameThread() && !TouchInputPreProcessor)
	{
		TouchInputPreProcessor = MakeShared<FUIFTouchInputPreProcessor>();
		
		TouchInputPreProcessor->SetTargetWidget(MyButton.ToWeakPtr());
		TouchInputPreProcessor->OnTrackedTouchEnded().BindUObject(this, &UUIFrameworkTouchActionWrapperWidget::HandleTouch);
		
		TouchInputPreProcessor->StartTrackingTouch();
	}

	return Widget;
}
