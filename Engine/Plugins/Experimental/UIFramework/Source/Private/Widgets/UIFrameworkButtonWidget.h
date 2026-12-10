// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/Button.h"
#include "Delegates/Delegate.h"
#include "Framework/Application/IInputProcessor.h"
#include "Input/UIActionBindingHandle.h"
#include "UIFrameworkButtonWidget.generated.h"

#define UE_API UIFRAMEWORK_API

class FUIFInputPreProcessor;
class FUIFTouchInputPreProcessor;
struct FInputActionValue;

DECLARE_DELEGATE_RetVal(
	bool,
	FTrackedTouchEnded)

class UInputAction;
class UPlayerController;
class UWidget;

UCLASS(MinimalAPI)
class UUIFrameworkButtonWidget : public UButton
{
	GENERATED_BODY()

public:
	UE_API UUIFrameworkButtonWidget();

	// UWidget interface
	UE_API virtual TSharedRef<SWidget> RebuildWidget() override;
	UE_API virtual void OnWidgetRebuilt() override;
	UE_API virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	UE_API virtual APlayerController* GetOwningPlayer() const override;
	// End of UWidget interface

	void SetTriggeringEnhancedInputAction(UInputAction* InInputAction);

	FSimpleDelegate OnTouchLongPress;
	FSimpleDelegate OnTouchStarted;
	FSimpleDelegate OnTouchEnded;

	FOnButtonClickedEvent OnTriggered;

protected:
	UE_API FReply SlateHandleTouchLongPress(const FPointerEvent& PointerEvent);
	UE_API FReply SlateHandleTouchStarted(const FPointerEvent& PointerEvent);
	UE_API FReply SlateHandleTouchEnded(const FPointerEvent& PointerEvent);

private:

	UFUNCTION()
	void HandleButtonClicked();
	void HandleUIActionBindingFired();
	void ExecuteTriggeredInput();

	void BindTriggeringInputActionToClick();
	void UnbindTriggeringInputActionToClick();

	void StartTrackingTouch(int32 PointerIndex);
	void StopTrackingTouch();

	bool HandleTouchEnded();
	bool HandleTouch();
	bool IsTriggeringInputActionActive() const;
	void HandleEnhancedInputTriggered(const FInputActionValue& Value);

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	TObjectPtr<UInputAction> TriggeringInputAction;

private:
	/** Cached pointer to the underlying slate button owned by this UWidget */
	TSharedPtr<class SUIFrameworkButtonWidget> UIFButton;

	FUIActionBindingHandle TriggeringBindingHandle;

	TSharedPtr<FUIFInputPreProcessor> InputPreProcessor;
	TSharedPtr<FUIFTouchInputPreProcessor> TouchInputPreProcessor;
	uint32 EnhancedInputBindingHandle = 0;
	bool bTouchStarted = false;
	bool bLongPressActive = false;
};

/**
 * Detects long-press on a button
 */
class FUIFInputPreProcessor
	: public IInputProcessor
	, public TSharedFromThis<FUIFInputPreProcessor>
{
public:
	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override {}
	virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;

	FTrackedTouchEnded& OnTrackedTouchEnded() { return OnTrackedTouchEndedDelegate; }

	void StartTrackingTouch(int32 Index);
	void StopTrackingTouch();

	int32 GetTrackedTouchIndex() const { return TrackedTouchIndex; }

private:
	int32 TrackedTouchIndex = INDEX_NONE;
	FTrackedTouchEnded OnTrackedTouchEndedDelegate;
};

/** 
 * Detects taps on a button
 */
class FUIFTouchInputPreProcessor
	: public IInputProcessor
	, public TSharedFromThis<FUIFTouchInputPreProcessor>
{
public:
	FUIFTouchInputPreProcessor();
	virtual ~FUIFTouchInputPreProcessor() override;
	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override;
	virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;

	FTrackedTouchEnded& OnTrackedTouchEnded() { return OnTrackedTouchEndedDelegate; }
	void SetTargetWidget(TWeakPtr<SWidget> InWidget);
	void SetOwningWidget(const UWidget* InWidget);

	void StartTrackingTouch();
	void StopTrackingTouch();

private:

	bool IsInputHittingWidget(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent);

	void SetTouchClaim(int32 PointerIndex, bool bClaimed) const;
	void ReleaseAllTouchClaims();

	FTrackedTouchEnded OnTrackedTouchEndedDelegate;

	TWeakPtr<SWidget> TargetWidget;

	TWeakObjectPtr<const UWidget> OwningWidget;

	TArray<int32> TouchClaimedPointerIndices;

	TArray<FSoftObjectPath> WidgetClassesToIgnore;
};

#undef UE_API
