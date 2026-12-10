// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UIFrameworkButtonWidget.h"

#include "SUIFrameworkButtonWidget.h"

#include "Algo/FindLast.h"
#include "CommonActivatableWidget.h"
#include "CommonInputTypeEnum.h"
#include "CommonUITypes.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Input/CommonUIInputTypes.h"
#include "InputTriggers.h"
#include "Slate/SObjectWidget.h"
#include "TimerManager.h"
#include "UIFModule.h"
#include "UIFWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UIFrameworkButtonWidget)

TAutoConsoleVariable<bool> CVarUIFrameworkButtonInputActionTouchBehavior(
	TEXT("UIFramework.Button.EnableInputActionTouchBehavior"),
	true,
	TEXT("Enables touch-driven and physical-input-action behavior on UIFrameworkButtonWidget (UE-380009)."),
	ECVF_Default);

UUIFrameworkButtonWidget::UUIFrameworkButtonWidget()
{
	FButtonStyle TempStyle = GetStyle();
	TempStyle.NormalPadding = FMargin(0.0f);
	TempStyle.PressedPadding = FMargin(0.0f);
	TempStyle.Normal.DrawAs = ESlateBrushDrawType::NoDrawType;
	TempStyle.Hovered.DrawAs = ESlateBrushDrawType::NoDrawType;
	TempStyle.Pressed.DrawAs = ESlateBrushDrawType::NoDrawType;
	SetStyle(TempStyle);
}

TSharedRef<SWidget> UUIFrameworkButtonWidget::RebuildWidget()
{	
	MyButton = UIFButton = SNew(SUIFrameworkButtonWidget)
		.OnTouchLongPressedDelegate(BIND_UOBJECT_DELEGATE(FOnTouch, SlateHandleTouchLongPress))
		.OnTouchStartedDelegate(BIND_UOBJECT_DELEGATE(FOnTouch, SlateHandleTouchStarted))
		.OnTouchEndedDelegate(BIND_UOBJECT_DELEGATE(FOnTouch, SlateHandleTouchEnded))
		.OnClicked(BIND_UOBJECT_DELEGATE(FOnClicked, SlateHandleClicked))
		.OnPressed(BIND_UOBJECT_DELEGATE(FSimpleDelegate, SlateHandlePressed))
		.OnReleased(BIND_UOBJECT_DELEGATE(FSimpleDelegate, SlateHandleReleased))
		.OnHovered_UObject(this, &ThisClass::SlateHandleHovered)
		.OnUnhovered_UObject(this, &ThisClass::SlateHandleUnhovered)
		.OnReceivedFocus_UObject(this, &ThisClass::SlateHandleOnReceivedFocus)
		.OnLostFocus_UObject(this, &ThisClass::SlateHandleOnLostFocus)
		.OnSlateButtonDragDetected(BIND_UOBJECT_DELEGATE(FOnDragDetected, SlateHandleDragDetected))
		.OnSlateButtonDragEnter(BIND_UOBJECT_DELEGATE(FOnDragEnter, SlateHandleDragEnter))
		.OnSlateButtonDragLeave(BIND_UOBJECT_DELEGATE(FOnDragLeave, SlateHandleDragLeave))
		.OnSlateButtonDragOver(BIND_UOBJECT_DELEGATE(FOnDragOver, SlateHandleDragOver))
		.OnSlateButtonDrop(BIND_UOBJECT_DELEGATE(FOnDrop, SlateHandleDrop))
		.ButtonStyle(&GetStyle())
		.ClickMethod(GetClickMethod())
		.TouchMethod(GetTouchMethod())
		.PressMethod(GetPressMethod())
		.IsFocusable(GetIsFocusable())
		.AllowDragDrop(bAllowDragDrop);

	OnClicked.AddUniqueDynamic(this, &UUIFrameworkButtonWidget::HandleButtonClicked);

	if (GetChildrenCount() > 0)
	{
		Cast<UButtonSlot>(GetContentSlot())->BuildSlot(MyButton.ToSharedRef());
	}

	if (!InputPreProcessor)
	{
		InputPreProcessor = MakeShared<FUIFInputPreProcessor>();
		InputPreProcessor->OnTrackedTouchEnded().BindUObject(this, &UUIFrameworkButtonWidget::HandleTouchEnded);
	}

	if (CVarUIFrameworkButtonInputActionTouchBehavior.GetValueOnGameThread() && TriggeringInputAction && !TouchInputPreProcessor)
	{
		TouchInputPreProcessor = MakeShared<FUIFTouchInputPreProcessor>();
		TouchInputPreProcessor->SetTargetWidget(MyButton.ToWeakPtr());
		TouchInputPreProcessor->SetOwningWidget(this);
		TouchInputPreProcessor->OnTrackedTouchEnded().BindUObject(this, &UUIFrameworkButtonWidget::HandleTouch);
		TouchInputPreProcessor->StartTrackingTouch();
	}

	return UIFButton.ToSharedRef();
}

void UUIFrameworkButtonWidget::OnWidgetRebuilt()
{
	Super::OnWidgetRebuilt();
	if (UWorld* World = GetWorld())
	{
		FTimerManager& TimerManager = World->GetTimerManager();
		TimerManager.SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &UUIFrameworkButtonWidget::BindTriggeringInputActionToClick));
	}
}

void UUIFrameworkButtonWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);

	UnbindTriggeringInputActionToClick();
	UIFButton.Reset();

	if (InputPreProcessor)
	{
		InputPreProcessor->StopTrackingTouch();
		InputPreProcessor->OnTrackedTouchEnded().Unbind();
	}

	InputPreProcessor.Reset();

	if (TouchInputPreProcessor)
	{
		TouchInputPreProcessor->StopTrackingTouch();
		TouchInputPreProcessor->OnTrackedTouchEnded().Unbind();
	}

	TouchInputPreProcessor.Reset();
}

void UUIFrameworkButtonWidget::HandleButtonClicked()
{
	const bool bActiveTriggeringInputAction = IsTriggeringInputActionActive();

	if (!CVarUIFrameworkButtonInputActionTouchBehavior.GetValueOnGameThread() || !bActiveTriggeringInputAction)
	{
		// No active IA to fire HandleEnhancedInputTriggered for us; broadcast here
		OnTriggered.Broadcast();
	}

	if (!CVarUIFrameworkButtonInputActionTouchBehavior.GetValueOnGameThread() || bActiveTriggeringInputAction)
	{
		// IA-bound path: inject the action. HandleEnhancedInputTriggered will broadcast OnTriggered when the IA fires.
		ExecuteTriggeredInput();
	}
}

void UUIFrameworkButtonWidget::HandleUIActionBindingFired()
{
	if (!CVarUIFrameworkButtonInputActionTouchBehavior.GetValueOnGameThread())
	{
		OnTriggered.Broadcast();
	}

	ExecuteTriggeredInput();	
}

void UUIFrameworkButtonWidget::ExecuteTriggeredInput()
{
	// Fire all the bound input action events
	if (TriggeringInputAction)
	{
		if (APlayerController* PlayerController = GetOwningPlayer())
		{
			if (ULocalPlayer* LocalPlayer = PlayerController->GetLocalPlayer())
			{
				if (UEnhancedInputLocalPlayerSubsystem* EnhancedInputLocalPlayerSubsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
				{
					if (const UEnhancedPlayerInput* const PlayerInput = EnhancedInputLocalPlayerSubsystem->GetPlayerInput())
					{
						// Confirm that this input action is active before injecting it
						if (PlayerInput->FindActionInstanceData(TriggeringInputAction.Get()))
						{
							FInputActionValue RawValue = FInputActionValue(true);
							CommonUI::InjectEnhancedInputForAction(LocalPlayer, TriggeringInputAction.Get(), RawValue);
						}
					}
				}
			}
		}
	}
}

void UUIFrameworkButtonWidget::BindTriggeringInputActionToClick()
{
	if (!TriggeringInputAction)
	{
		return;
	}

	if (!TriggeringBindingHandle.IsValid())
	{
		if (APlayerController* PlayerController = GetOwningPlayer())
		{
			TSharedPtr<SWidget> CurWidget = GetCachedWidget();
			ULocalPlayer* LocalPlayer = PlayerController->GetLocalPlayer();

			if (!LocalPlayer || !CurWidget)
			{
				return;
			}

			// Register a UI Action Binding for the input action so that it can be triggered in Menu mode
			if (const UCommonActivatableWidget* ActivatableWidget = UCommonUIActionRouterBase::FindOwningActivatable(CurWidget, LocalPlayer))
			{
				if (UCommonUIActionRouterBase* ActionRouter = UCommonUIActionRouterBase::Get(*ActivatableWidget))
				{
					FBindUIActionArgs BindArgs(TriggeringInputAction.Get(), false, FSimpleDelegate::CreateUObject(this, &UUIFrameworkButtonWidget::HandleUIActionBindingFired));
					BindArgs.bConsumeInput = TriggeringInputAction->bConsumeInput;
					BindArgs.PriorityWithinCollection = 1;

					// This is a bit of a hack to enforce Pressed trigger if it is the only trigger in an input action.
					// We need this to be able to consume and block other actions
					const bool bHasPressedTrigger = TriggeringInputAction->Triggers.ContainsByPredicate(
						[](const UInputTrigger* Trigger)
						{
							return Cast<UInputTriggerPressed>(Trigger) != nullptr;
						}
					);
					bool ShouldConsumePressed = TriggeringInputAction->bConsumesActionAndAxisMappings && bHasPressedTrigger && TriggeringInputAction->Triggers.Num() == 1;

					BindArgs.KeyEvent = GetClickMethod() == EButtonClickMethod::MouseDown || ShouldConsumePressed ? IE_Pressed : IE_Released;
					TriggeringBindingHandle = ActionRouter->RegisterUIActionBinding(*this, BindArgs);
				}
			}
		}
	}

	if (CVarUIFrameworkButtonInputActionTouchBehavior.GetValueOnGameThread() && EnhancedInputBindingHandle == 0)
	{
		if (APlayerController* PlayerController = GetOwningPlayer())
		{
			if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerController->InputComponent))
			{
				const FEnhancedInputActionEventBinding& Binding = EnhancedInputComponent->BindAction(
					TriggeringInputAction.Get(),
					ETriggerEvent::Triggered,
					this,
					&UUIFrameworkButtonWidget::HandleEnhancedInputTriggered);
				EnhancedInputBindingHandle = Binding.GetHandle();
			}
		}
	}
}

APlayerController* UUIFrameworkButtonWidget::GetOwningPlayer() const
{
	if (APlayerController* PlayerController = Super::GetOwningPlayer())
	{
		return PlayerController;
	}
	else if (UUIFrameworkWidget* FrameworkWidget = Cast<UUIFrameworkWidget>(GetOuter()))
	{
		return FrameworkWidget->GetPlayerController();
	}

	return nullptr;
}

void UUIFrameworkButtonWidget::UnbindTriggeringInputActionToClick()
{
	if (TriggeringBindingHandle.IsValid())
	{
		TriggeringBindingHandle.Unregister();
	}

	if (EnhancedInputBindingHandle != 0)
	{
		if (APlayerController* PlayerController = GetOwningPlayer())
		{
			if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerController->InputComponent))
			{
				EnhancedInputComponent->RemoveBindingByHandle(EnhancedInputBindingHandle);
			}
		}
		EnhancedInputBindingHandle = 0;
	}
}

void UUIFrameworkButtonWidget::SetTriggeringEnhancedInputAction(UInputAction* InInputAction)
{
	if (TriggeringInputAction != InInputAction)
	{
		UnbindTriggeringInputActionToClick();

		TriggeringInputAction = InInputAction;

		if (!IsDesignTime())
		{
			BindTriggeringInputActionToClick();

			if (CVarUIFrameworkButtonInputActionTouchBehavior.GetValueOnGameThread())
			{
				// Touch preprocessor is gated on TriggeringInputAction != null. Sync registration
				// when the action toggles between null and non-null at runtime.
				if (TriggeringInputAction && !TouchInputPreProcessor && MyButton.IsValid())
				{
					TouchInputPreProcessor = MakeShared<FUIFTouchInputPreProcessor>();
					TouchInputPreProcessor->SetTargetWidget(MyButton.ToWeakPtr());
					TouchInputPreProcessor->SetOwningWidget(this);
					TouchInputPreProcessor->OnTrackedTouchEnded().BindUObject(this, &UUIFrameworkButtonWidget::HandleTouch);
					TouchInputPreProcessor->StartTrackingTouch();
				}
				else if (!TriggeringInputAction && TouchInputPreProcessor)
				{
					TouchInputPreProcessor->StopTrackingTouch();
					TouchInputPreProcessor->OnTrackedTouchEnded().Unbind();
					TouchInputPreProcessor.Reset();
				}
			}
		}
	}
}

FReply UUIFrameworkButtonWidget::SlateHandleTouchLongPress(const FPointerEvent& PointerEvent)
{
	if (!UIFButton)
	{
		return FReply::Unhandled();
	}
	
	if (CVarUIFrameworkButtonInputActionTouchBehavior.GetValueOnGameThread())
	{
		APlayerController* PlayerController = GetOwningPlayer();
		ULocalPlayer* LocalPlayer = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
		TSharedPtr<SWidget> CurWidget = GetCachedWidget();

		if (!LocalPlayer || !CurWidget)
		{
			return FReply::Unhandled();
		}

		const UCommonActivatableWidget* OwningActivatable = UCommonUIActionRouterBase::FindOwningActivatable(CurWidget, LocalPlayer);
		if (!OwningActivatable)
		{
			return FReply::Unhandled();
		}

		UCommonUIActionRouterBase* ActionRouter = UCommonUIActionRouterBase::Get(*OwningActivatable);
		if (!ActionRouter || ActionRouter->GetActiveInputMode() != ECommonInputMode::Menu)
		{
			return FReply::Unhandled();
		}
	}

	bLongPressActive = true;
	OnTouchLongPress.ExecuteIfBound();
	return FReply::Handled();
}

FReply UUIFrameworkButtonWidget::SlateHandleTouchStarted(const FPointerEvent& PointerEvent)
{
	bTouchStarted = true;
	StartTrackingTouch(PointerEvent.GetPointerIndex());
	OnTouchStarted.ExecuteIfBound();

	return FReply::Unhandled();	// let the button content process the mouse down event too.
}

FReply UUIFrameworkButtonWidget::SlateHandleTouchEnded(const FPointerEvent& PointerEvent)
{
	return HandleTouchEnded() ? FReply::Handled() : FReply::Unhandled();
}

bool UUIFrameworkButtonWidget::HandleTouchEnded()
{
	const bool bShouldPreventClick = bLongPressActive;
	bTouchStarted = false;
	StopTrackingTouch();
	if (bLongPressActive)
	{
		OnTouchEnded.ExecuteIfBound();
		bLongPressActive = false;
	}
	return bShouldPreventClick;
}

void UUIFrameworkButtonWidget::StartTrackingTouch(int32 PointerIndex)
{
	if (InputPreProcessor)
	{
		InputPreProcessor->StartTrackingTouch(PointerIndex);
	}
}

void UUIFrameworkButtonWidget::StopTrackingTouch()
{
	if (InputPreProcessor)
	{
		InputPreProcessor->StopTrackingTouch();
	}
}

bool FUIFInputPreProcessor::HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetPointerIndex() == TrackedTouchIndex && MouseEvent.IsTouchEvent() && OnTrackedTouchEndedDelegate.IsBound())
	{
		return OnTrackedTouchEndedDelegate.Execute();
	}
	return false;
}

void FUIFInputPreProcessor::StartTrackingTouch(int32 Index)
{
	TrackedTouchIndex = Index;
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().RegisterInputPreProcessor(AsShared());
	}
}

void FUIFInputPreProcessor::StopTrackingTouch()
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(AsShared());
	}
	TrackedTouchIndex = INDEX_NONE;
}

bool UUIFrameworkButtonWidget::HandleTouch()
{
	if (!TriggeringInputAction || !IsTriggeringInputActionActive())
	{
		return false;
	}

	HandleButtonClicked();
	return true;
}

bool UUIFrameworkButtonWidget::IsTriggeringInputActionActive() const
{
	if (!TriggeringInputAction)
	{
		return false;
	}

	APlayerController* PlayerController = GetOwningPlayer();
	ULocalPlayer* LocalPlayer = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
	if (!LocalPlayer)
	{
		return false;
	}

	UEnhancedInputLocalPlayerSubsystem* EnhancedInputSubsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	const UEnhancedPlayerInput* PlayerInput = EnhancedInputSubsystem ? EnhancedInputSubsystem->GetPlayerInput() : nullptr;
	if (!PlayerInput)
	{
		return false;
	}

	// Action instance data only exists when the action is mapped to a key by a currently-applied mapping context.
	return PlayerInput->FindActionInstanceData(TriggeringInputAction.Get()) != nullptr;
}

void UUIFrameworkButtonWidget::HandleEnhancedInputTriggered(const FInputActionValue& Value)
{
	if (!Value.IsNonZero())
	{
		// Returning the value to neutral; not a real press
		return;
	}
	OnTriggered.Broadcast();
}

FUIFTouchInputPreProcessor::FUIFTouchInputPreProcessor()
{
	WidgetClassesToIgnore.Reserve(4);

	WidgetClassesToIgnore.Add(FSoftObjectPath(
		TEXT("/Game/Athena/HUD/Bacchus/FortInWorldInteractionLayer.FortInWorldInteractionLayer_C")));
	WidgetClassesToIgnore.Add(FSoftObjectPath(
		TEXT("/Game/Athena/HUD/Bacchus/BacchusInteractionLayer.BacchusInteractionLayer_C")));
	WidgetClassesToIgnore.Add(FSoftObjectPath(
		TEXT("/FortniteCoreUI/HUD/Bacchus/AthenaTouchControlRegion.AthenaTouchControlRegion_C")));
	WidgetClassesToIgnore.Add(FSoftObjectPath(
		TEXT("/Game/Athena/HUD/Bacchus/WBP_TouchMoveStickCanvas.WBP_TouchMoveStickCanvas_C")));
}

FUIFTouchInputPreProcessor::~FUIFTouchInputPreProcessor()
{
	ReleaseAllTouchClaims();
}

void FUIFTouchInputPreProcessor::Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor)
{
	if (TouchClaimedPointerIndices.IsEmpty())
	{
		return;
	}

	// Safety net: Don't keep a claim if Slate doesn't have it
	const UWidget* Owner = OwningWidget.Get();
	const APlayerController* PlayerController = Owner ? Owner->GetOwningPlayer() : nullptr;
	const ULocalPlayer* LocalPlayer = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
	TSharedPtr<const FSlateUser> SlateUser = LocalPlayer ? LocalPlayer->GetSlateUser() : nullptr;

	for (int32 Index = TouchClaimedPointerIndices.Num() - 1; Index >= 0; --Index)
	{
		const int32 PointerIndex = TouchClaimedPointerIndices[Index];

		// Considered stale unless we can confirm it still present in Slate
		bool bStale = true;
		if (SlateUser.IsValid())
		{
			const FVector2f PointerPosition = SlateUser->GetPointerPosition(PointerIndex);
			bStale = PointerPosition == FVector2f::ZeroVector;
		}

		if (bStale)
		{
			SetTouchClaim(PointerIndex, false);
			TouchClaimedPointerIndices.RemoveAt(Index);
		}
	}
}

bool FUIFTouchInputPreProcessor::HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	// Observe-only: never consumes the event and never mutates the hit-test grid
	if (!CVarUIFrameworkButtonInputActionTouchBehavior.GetValueOnGameThread() || !MouseEvent.IsTouchEvent())
	{
		return false;
	}

	const TSharedPtr<SWidget> PinnedTargetWidget = TargetWidget.Pin();
	if (!PinnedTargetWidget.IsValid())
	{
		return false;
	}

	const int32 PointerIndex = MouseEvent.GetPointerIndex();
	if (!TouchClaimedPointerIndices.Contains(PointerIndex) && PinnedTargetWidget->GetTickSpaceGeometry().IsUnderLocation(MouseEvent.GetScreenSpacePosition()))
	{
		TouchClaimedPointerIndices.Add(PointerIndex);
		SetTouchClaim(PointerIndex, true);
	}

	return false;
}

bool FUIFTouchInputPreProcessor::HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	const int32 PointerIndex = MouseEvent.GetPointerIndex();
	if (TouchClaimedPointerIndices.Remove(PointerIndex) > 0)
	{
		SetTouchClaim(PointerIndex, false);
	}

	if (!TargetWidget.IsValid())
	{
		return false;
	}

	if (MouseEvent.IsTouchEvent() && IsInputHittingWidget(SlateApp, MouseEvent) && OnTrackedTouchEndedDelegate.IsBound())
	{
		return OnTrackedTouchEndedDelegate.Execute();
	}

	return false;
}

void FUIFTouchInputPreProcessor::SetTargetWidget(TWeakPtr<SWidget> InWidget)
{
	TargetWidget = InWidget;
}

void FUIFTouchInputPreProcessor::SetOwningWidget(const UWidget* InWidget)
{
	OwningWidget = InWidget;
}

void FUIFTouchInputPreProcessor::StartTrackingTouch()
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().RegisterInputPreProcessor(AsShared());
	}
}

void FUIFTouchInputPreProcessor::StopTrackingTouch()
{
	// Make sure we aren't keeping a hold on pointer index
	ReleaseAllTouchClaims();

	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(AsShared());
	}
}

void FUIFTouchInputPreProcessor::SetTouchClaim(int32 PointerIndex, bool bClaimed) const
{
	FUIFrameworkModule::OnTouchClaimChanged().Broadcast(PointerIndex, bClaimed);
}

void FUIFTouchInputPreProcessor::ReleaseAllTouchClaims()
{
	if (TouchClaimedPointerIndices.IsEmpty())
	{
		return;
	}

	for (int32 PointerIndex : TouchClaimedPointerIndices)
	{
		SetTouchClaim(PointerIndex, false);
	}

	TouchClaimedPointerIndices.Reset();
}

bool FUIFTouchInputPreProcessor::IsInputHittingWidget(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	TSharedPtr<SWidget> PinnedTargetWidget = TargetWidget.Pin();
	if (!PinnedTargetWidget.IsValid())
		return false;

	const FGeometry& ButtonGeometry = PinnedTargetWidget->GetTickSpaceGeometry();
	const FVector2f TouchPosition = MouseEvent.GetScreenSpacePosition();

	// Do not even start the search if we don't click inside the widget
	if (!ButtonGeometry.IsUnderLocation(TouchPosition))
	{
		return false;
	}

	// Get the path to the top interactable widget
	// In the case of touch this will go to the bacchus interaction layers
	FWidgetPath TopWidgetPath =
		SlateApp.LocateWindowUnderMouse(TouchPosition, SlateApp.GetInteractiveTopLevelWindows());

	// There is nothing on top so we do not need to do all the other stuff
	if (TopWidgetPath.ContainsWidget(PinnedTargetWidget.Get()))
	{
		return true;
	}

	// Get HittestGrid to do our custom test ignoring the bacchus layers
	FHittestGrid& Grid = TopWidgetPath.GetWindow()->GetHittestGrid();

	// Helper function to remove since WidgetClassesToIgnore could have hittable children (SImage, STutorialHighlight, etc)
	TFunction<void(SWidget*)> RemoveFromHittestGrid = [&Grid, &RemoveFromHittestGrid](SWidget* InWidget)
	{
		if (!InWidget)
		{
			return;
		}
		Grid.RemoveWidget(InWidget);
		FChildren* Children = InWidget->GetAllChildren();
		if (Children)
		{
			const int32 NumChildren = Children->Num();
			for (int32 ChildIndex = 0; ChildIndex < NumChildren; ++ChildIndex)
			{
				RemoveFromHittestGrid(&Children->GetChildAt(ChildIndex).Get());
			}
		}
	};

	TArray<TWeakPtr<SWidget>> AllRemovedRoots;
	bool bButtonHit = false;
	SWidget* NextIgnoredHit = nullptr;
	do
	{
		// Calculate the HitPath without the interaction layers
		TArray<FWidgetAndPointer> HitPath = Grid.GetBubblePath(TouchPosition, 0.0f, false);

		// Try to find the Widget in this path, if it is in this path then a child (or the widget itself) got the input
		bButtonHit = Algo::FindLastByPredicate(HitPath, [&](const FWidgetAndPointer& Entry) { return Entry.Widget == PinnedTargetWidget; }) != nullptr;
		if (bButtonHit)
		{
			break;
		}

		// Find the leaf-most SObjectWidget whose UMG class is in the ignore list.
		NextIgnoredHit = nullptr;
		FWidgetAndPointer* Found = Algo::FindLastByPredicate(HitPath, [this](const FWidgetAndPointer& Entry)
			{
				TSharedRef<SWidget> Widget = Entry.Widget;
				if (Widget->GetWidgetClass().GetWidgetType() != SObjectWidget::StaticWidgetClass().GetWidgetType())
				{
					return false;
				}
				const TSharedRef<SObjectWidget> ObjectWidget = StaticCastSharedRef<SObjectWidget>(Widget);
				const UUserWidget* UMGWidget = ObjectWidget->GetWidgetObject();
				return IsValid(UMGWidget) && WidgetClassesToIgnore.Contains(FSoftObjectPath(UMGWidget->GetClass()));
			});
		if (Found)
		{
			NextIgnoredHit = &Found->Widget.Get();
		}

		if (NextIgnoredHit)
		{
			RemoveFromHittestGrid(NextIgnoredHit);
			AllRemovedRoots.Add(NextIgnoredHit->AsShared().ToWeakPtr());
		}
	}
	while (NextIgnoredHit);

	for (TWeakPtr<SWidget>& Widget : AllRemovedRoots)
	{
		if (TSharedPtr<SWidget> WidgetPtr = Widget.Pin())
		{
			WidgetPtr->Invalidate(EInvalidateWidgetReason::Paint);
		}
	}

	return bButtonHit;
}