// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GenericPlatform/GenericApplication.h"
#include "GenericPlatform/ICursor.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

namespace UE::UnrealCanvasBridge::WindowShare
{
	/**
	 * The cursor of an offscreen editor, keeping the shape Slate sets: the null application's cursor throws it away.
	 * Position and everything else go to the wrapped cursor, so whatever reads that one still agrees.
	 */
	class FShareCursor final : public ICursor
	{
	public:
		explicit FShareCursor(const TSharedRef<ICursor>& InWrapped);

		virtual FVector2D GetPosition() const override;
		virtual void SetPosition(const int32 X, const int32 Y) override;
		virtual void SetType(const EMouseCursor::Type InNewCursor) override;
		virtual EMouseCursor::Type GetType() const override;
		virtual void GetSize(int32& Width, int32& Height) const override;
		virtual void Show(bool bShow) override;
		virtual void Lock(const RECT* const Bounds) override;
		virtual void SetTypeShape(EMouseCursor::Type InCursorType, void* CursorHandle) override;

	private:
		TSharedRef<ICursor> Wrapped;
		EMouseCursor::Type Type = EMouseCursor::Default;
	};

	/**
	 * Stands in for an offscreen editor's platform application (FNullApplication) while windows are shared, as Pixel
	 * Streaming's input wrapper does. It forwards everything except what an OS would answer and the null application
	 * cannot:
	 * - The work area. A popup (menu, combo list, tooltip) anchored inside a shared window is placed and clamped within
	 *   that window, as on a monitor of its own, instead of within the whole virtual desktop.
	 * - The modifier keys held, for code that asks Slate rather than reading its event.
	 * - The cursor shape (FShareCursor).
	 */
	class FShareApplication final : public GenericApplication
	{
	public:
		/** The area a popup anchored at Rect's top left belongs to; false for the wrapped application's. Game thread. */
		using FFindWorkArea = TFunction<bool(const FPlatformRect& /*Rect*/, FPlatformRect& /*OutArea*/)>;

		FShareApplication(const TSharedRef<GenericApplication>& InWrapped, FFindWorkArea InFindWorkArea);

		const TSharedRef<GenericApplication>& GetWrapped() const
		{
			return Wrapped;
		}

		/** The shape Slate last set for the cursor. */
		EMouseCursor::Type GetCursorType() const;

		void SetModifierKeys(const FModifierKeysState& InModifierKeys)
		{
			ModifierKeys = InModifierKeys;
		}

		virtual void SetMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler) override;
#if WITH_ACCESSIBILITY
		virtual void SetAccessibleMessageHandler(const TSharedRef<FGenericAccessibleMessageHandler>& InAccessibleMessageHandler) override;
#endif
		virtual void PollGameDeviceState(const float TimeDelta) override;
		virtual void PumpMessages(const float TimeDelta) override;
		virtual void ProcessDeferredEvents(const float TimeDelta) override;
		virtual void Tick(const float TimeDelta) override;
		virtual TSharedRef<FGenericWindow> MakeWindow() override;
		virtual void InitializeWindow(const TSharedRef<FGenericWindow>& Window, const TSharedRef<FGenericWindowDefinition>& InDefinition,
			const TSharedPtr<FGenericWindow>& InParent, const bool bShowImmediately) override;
		virtual void SetCapture(const TSharedPtr<FGenericWindow>& InWindow) override;
		virtual void* GetCapture() const override;
		virtual FModifierKeysState GetModifierKeys() const override;
		virtual bool IsCursorDirectlyOverSlateWindow() const override;
		virtual TSharedPtr<FGenericWindow> GetWindowUnderCursor() override;
		virtual bool IsMinimized() const override;
		virtual void SetHighPrecisionMouseMode(const bool Enable, const TSharedPtr<FGenericWindow>& InWindow) override;
		virtual bool IsUsingHighPrecisionMouseMode() const override;
		virtual bool IsUsingTrackpad() const override;
		virtual bool IsMouseAttached() const override;
		virtual bool IsGamepadAttached() const override;
		virtual void RegisterConsoleCommandListener(const FOnConsoleCommandListener& InListener) override;
		virtual void AddPendingConsoleCommand(const FString& InCommand) override;
		virtual FPlatformRect GetWorkArea(const FPlatformRect& CurrentWindow) const override;
		virtual bool TryCalculatePopupWindowPosition(const FPlatformRect& InAnchor, const FVector2D& InSize, const FVector2D& ProposedPlacement,
			const EPopUpOrientation::Type Orientation, FVector2D* const CalculatedPopUpPosition) const override;
		virtual void GetInitialDisplayMetrics(FDisplayMetrics& OutDisplayMetrics) const override;
		virtual EWindowTitleAlignment::Type GetWindowTitleAlignment() const override;
		virtual EWindowTransparency GetWindowTransparencySupport() const override;
		virtual void DestroyApplication() override;
		virtual IInputInterface* GetInputInterface() override;
		virtual void AddExternalInputDevice(TSharedPtr<IInputDevice> InputDevice) override;
		virtual ITextInputMethodSystem* GetTextInputMethodSystem() override;
		virtual void SendAnalytics(IAnalyticsProvider* Provider) override;
		virtual bool SupportsSystemHelp() const override;
		virtual bool RequiresPerWindowTooltips() const override;
		virtual void ShowSystemHelp() override;
		virtual bool ApplicationLicenseValid(FPlatformUserId PlatformUser = PLATFORMUSERID_NONE) override;
		virtual bool IsAllowedToRender() const override;
		virtual void FinishedInputThisFrame() override;

	private:
		TSharedRef<GenericApplication> Wrapped;
		FFindWorkArea FindWorkArea;
		FModifierKeysState ModifierKeys;
	};
}
