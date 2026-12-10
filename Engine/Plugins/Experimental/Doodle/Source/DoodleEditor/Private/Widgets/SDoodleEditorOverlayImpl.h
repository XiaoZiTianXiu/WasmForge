// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Delegates/IDelegateInstance.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"
#include "Widgets/SDoodleEditorOverlay.h"

class FUICommandList;
class FWeakWidgetPath;
class FWidgetPath;
class SBox;
struct FFocusEvent;

namespace UE::Doodle
{

class FEditorToolbox;
struct FViewRect;

/** Implementation of the SEditorOverlay */
class SEditorOverlayImpl : public SEditorOverlay
{
public:
	using Super = SEditorOverlay;

	using Super::CastActiveMode;
	using Super::FindMode;
	using Super::FindOrCreateMode;

	SEditorOverlayImpl();
	virtual ~SEditorOverlayImpl() override;

	//~ Begin SEditorOverlay
	virtual void Construct(const FArguments& InArgs) override;
	virtual TSharedRef<IEditorContext> GetOverlayContext() const override;
	virtual UObject* FindContextObject(UClass* InContextObjectClass) const override;
	virtual TSharedPtr<FMode> GetActiveMode() const override;
	virtual TSharedPtr<FMode> ActivateMode(FName InModeName) override;
	virtual void CycleMode() override;
	virtual TSharedPtr<FMode> CastActiveMode(FName InModeName) const override;
	virtual TSharedPtr<FMode> FindMode(FName InModeName) const override;
	virtual TSharedPtr<FMode> FindOrCreateMode(FName InModeName) override;
	virtual void RequestKeyboardFocus() override;
	//~ End SEditorOverlay

	//~ Begin SWidget
	virtual bool SupportsKeyboardFocus() const override;
	virtual FReply OnKeyChar(const FGeometry& InGeometry, const FCharacterEvent& InCharacterEvent) override;
	virtual FReply OnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnAnalogValueChanged(const FGeometry& InGeometry, const FAnalogInputEvent& InAnalogInputEvent) override;
	virtual FReply OnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& InCaptureLostEvent) override;
	virtual FReply OnTouchGesture(const FGeometry& MyGeometry, const FPointerEvent& GestureEvent) override;
	virtual FReply OnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InTouchEvent) override;
	virtual FReply OnTouchMoved(const FGeometry& InGeometry, const FPointerEvent& InTouchEvent) override;
	virtual FReply OnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InTouchEvent) override;
	virtual FReply OnTouchForceChanged(const FGeometry& InGeometry, const FPointerEvent& InTouchEvent) override;
	virtual FReply OnTouchFirstMove(const FGeometry& InGeometry, const FPointerEvent& InTouchEvent) override;
	virtual FReply OnMotionDetected(const FGeometry& InGeometry, const FMotionEvent& InMotionEvent) override;
	//~ End SWidget

private:
	/** Returns the reply of the active mode for unhandled inputs */
	FReply GetDefaultReply() const;

	/** Returns true if the event is pan input and the context asks to let it through */
	bool ShouldPassMouseEvent(const FPointerEvent& InMouseEvent) const;

	/** Zooms the drawings around the cursor by the wheel event. Does nothing when the overlay has a host. */
	void ZoomDefaultView(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent);

	/** Moves the drawings as far as the cursor moved since the last pan event. Does nothing when the overlay has a host. */
	void PanDefaultView(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent);

	/** Activates the mode with the given mode name, creating it if needed, and saves it as the host's last mode if asked. Null if the mode is not supported. */
	TSharedPtr<FMode> ActivateModeInternal(FName InModeName, bool bInSaveAsLastMode);

	/** Exits the active mode, then shows the content, commands and toolbox of the given mode and enters it */
	void SetActiveMode(TSharedRef<FMode> InMode);

	/** Exits the active mode, if any, and leaves the overlay with no content and only its own commands */
	void ClearActiveMode();

	/** Makes a new command list with the overlay commands and the active mode's commands */
	void RebuildCommandList();

	/** Rebuilds the toolbox */
	void RebuildToolboxWidget();

	/** Switches away from a mode whose type got unregistered and drops its instance, while the mode's code is still loaded */
	void HandleModeUnregistered(FName InModeName);

	/** Gives keyboard focus to the overlay if no widget has it */
	EActiveTimerReturnType RestoreKeyboardFocus(double InCurrentTime, float InDeltaTime);

	/** Takes keyboard focus back when it is cleared while the cursor is over the overlay, as Esc does when it closes a toolbox menu */
	void HandleFocusChanging(const FFocusEvent& InFocusEvent, const FWeakWidgetPath& InOldFocusPath, const TSharedPtr<SWidget>& InOldFocusedWidget, const FWidgetPath& InNewFocusPath, const TSharedPtr<SWidget>& InNewFocusedWidget);

	/** Commands for the overlay and the active mode, rebuilt per mode */
	TSharedRef<FUICommandList> CommandList;

	/** Toolbox toolbar generator */
	TSharedRef<FEditorToolbox> Toolbox;

	/** Host of the overlay, handed to every mode */
	TSharedPtr<IEditorContext> OverlayContext;

	/** The rect of the overlay's own context. The context owns it. It is null when the overlay has a host. */
	TWeakPtr<FViewRect> DefaultViewRectWeak;

	/** The cursor position at the last pan event, in local space. It is unset when no pan is in progress. */
	TOptional<FVector2f> LastPanPosition;

	/** Mode providing the content and tools of the overlay */
	TSharedPtr<FMode> ActiveMode;

	/** Every mode created so far, by mode name */
	TMap<FName, TSharedRef<FMode>> Modes;

	/** Called to request exit of this tool */
	TDelegate<void(TSharedRef<SEditorOverlay>)> OnRequestExitDelegate;

	/** Holds the content widget of the active mode */
	TSharedPtr<SBox> ContentBox;

	/** Holds the toolbox widget, regenerated per mode */
	TSharedPtr<SBox> ToolboxBox;

	/** Subscription to the mode registry, to drop instances of unregistered modes */
	FDelegateHandle OnModeUnregisteredHandle;

	/** Subscription to Slate's focus changes, to take focus back after a menu clears it */
	FDelegateHandle OnFocusChangingHandle;
};

} // UE::Doodle
