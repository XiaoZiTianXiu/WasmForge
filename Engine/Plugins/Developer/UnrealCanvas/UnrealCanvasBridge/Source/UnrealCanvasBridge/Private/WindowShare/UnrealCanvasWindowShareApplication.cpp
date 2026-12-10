// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WindowShare/UnrealCanvasWindowShareApplication.h"

#include "GenericPlatform/GenericWindow.h"
#include "GenericPlatform/GenericWindowDefinition.h"

namespace UE::UnrealCanvasBridge::WindowShare
{
	FShareCursor::FShareCursor(const TSharedRef<ICursor>& InWrapped)
		: Wrapped(InWrapped)
	{
	}

	FVector2D FShareCursor::GetPosition() const
	{
		return Wrapped->GetPosition();
	}

	void FShareCursor::SetPosition(const int32 X, const int32 Y)
	{
		Wrapped->SetPosition(X, Y);
	}

	void FShareCursor::SetType(const EMouseCursor::Type InNewCursor)
	{
		Type = InNewCursor;
		Wrapped->SetType(InNewCursor);
	}

	EMouseCursor::Type FShareCursor::GetType() const
	{
		return Type;
	}

	void FShareCursor::GetSize(int32& Width, int32& Height) const
	{
		Wrapped->GetSize(Width, Height);
	}

	void FShareCursor::Show(bool bShow)
	{
		Wrapped->Show(bShow);
	}

	void FShareCursor::Lock(const RECT* const Bounds)
	{
		Wrapped->Lock(Bounds);
	}

	void FShareCursor::SetTypeShape(EMouseCursor::Type InCursorType, void* CursorHandle)
	{
		Wrapped->SetTypeShape(InCursorType, CursorHandle);
	}

	FShareApplication::FShareApplication(const TSharedRef<GenericApplication>& InWrapped, FFindWorkArea InFindWorkArea)
		: GenericApplication(MakeShared<FShareCursor>(InWrapped->Cursor.ToSharedRef()))
		, Wrapped(InWrapped)
		, FindWorkArea(MoveTemp(InFindWorkArea))
	{
		// Slate does not set a handler on an application it is handed with OverridePlatformApplication; code that asks
		// the current application for its handler should still reach Slate.
		GenericApplication::SetMessageHandler(Wrapped->GetMessageHandler());
	}

	EMouseCursor::Type FShareApplication::GetCursorType() const
	{
		return Cursor->GetType();
	}

	void FShareApplication::SetMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler)
	{
		GenericApplication::SetMessageHandler(InMessageHandler);
		Wrapped->SetMessageHandler(InMessageHandler);
	}

#if WITH_ACCESSIBILITY
	void FShareApplication::SetAccessibleMessageHandler(const TSharedRef<FGenericAccessibleMessageHandler>& InAccessibleMessageHandler)
	{
		Wrapped->SetAccessibleMessageHandler(InAccessibleMessageHandler);
	}
#endif

	void FShareApplication::PollGameDeviceState(const float TimeDelta)
	{
		Wrapped->PollGameDeviceState(TimeDelta);
	}

	void FShareApplication::PumpMessages(const float TimeDelta)
	{
		Wrapped->PumpMessages(TimeDelta);
	}

	void FShareApplication::ProcessDeferredEvents(const float TimeDelta)
	{
		Wrapped->ProcessDeferredEvents(TimeDelta);
	}

	void FShareApplication::Tick(const float TimeDelta)
	{
		Wrapped->Tick(TimeDelta);
	}

	TSharedRef<FGenericWindow> FShareApplication::MakeWindow()
	{
		return Wrapped->MakeWindow();
	}

	void FShareApplication::InitializeWindow(const TSharedRef<FGenericWindow>& Window, const TSharedRef<FGenericWindowDefinition>& InDefinition,
		const TSharedPtr<FGenericWindow>& InParent, const bool bShowImmediately)
	{
		Wrapped->InitializeWindow(Window, InDefinition, InParent, bShowImmediately);
	}

	void FShareApplication::SetCapture(const TSharedPtr<FGenericWindow>& InWindow)
	{
		Wrapped->SetCapture(InWindow);
	}

	void* FShareApplication::GetCapture() const
	{
		return Wrapped->GetCapture();
	}

	FModifierKeysState FShareApplication::GetModifierKeys() const
	{
		return ModifierKeys;
	}

	bool FShareApplication::IsCursorDirectlyOverSlateWindow() const
	{
		return Wrapped->IsCursorDirectlyOverSlateWindow();
	}

	TSharedPtr<FGenericWindow> FShareApplication::GetWindowUnderCursor()
	{
		return Wrapped->GetWindowUnderCursor();
	}

	bool FShareApplication::IsMinimized() const
	{
		return Wrapped->IsMinimized();
	}

	void FShareApplication::SetHighPrecisionMouseMode(const bool Enable, const TSharedPtr<FGenericWindow>& InWindow)
	{
		Wrapped->SetHighPrecisionMouseMode(Enable, InWindow);
	}

	bool FShareApplication::IsUsingHighPrecisionMouseMode() const
	{
		return Wrapped->IsUsingHighPrecisionMouseMode();
	}

	bool FShareApplication::IsUsingTrackpad() const
	{
		return Wrapped->IsUsingTrackpad();
	}

	bool FShareApplication::IsMouseAttached() const
	{
		return Wrapped->IsMouseAttached();
	}

	bool FShareApplication::IsGamepadAttached() const
	{
		return Wrapped->IsGamepadAttached();
	}

	void FShareApplication::RegisterConsoleCommandListener(const FOnConsoleCommandListener& InListener)
	{
		Wrapped->RegisterConsoleCommandListener(InListener);
	}

	void FShareApplication::AddPendingConsoleCommand(const FString& InCommand)
	{
		Wrapped->AddPendingConsoleCommand(InCommand);
	}

	FPlatformRect FShareApplication::GetWorkArea(const FPlatformRect& CurrentWindow) const
	{
		FPlatformRect ShareArea;
		if (FindWorkArea && FindWorkArea(CurrentWindow, ShareArea))
		{
			return ShareArea;
		}
		return Wrapped->GetWorkArea(CurrentWindow);
	}

	bool FShareApplication::TryCalculatePopupWindowPosition(const FPlatformRect& InAnchor, const FVector2D& InSize, const FVector2D& ProposedPlacement,
		const EPopUpOrientation::Type Orientation, FVector2D* const CalculatedPopUpPosition) const
	{
		return Wrapped->TryCalculatePopupWindowPosition(InAnchor, InSize, ProposedPlacement, Orientation, CalculatedPopUpPosition);
	}

	void FShareApplication::GetInitialDisplayMetrics(FDisplayMetrics& OutDisplayMetrics) const
	{
		Wrapped->GetInitialDisplayMetrics(OutDisplayMetrics);
	}

	EWindowTitleAlignment::Type FShareApplication::GetWindowTitleAlignment() const
	{
		return Wrapped->GetWindowTitleAlignment();
	}

	EWindowTransparency FShareApplication::GetWindowTransparencySupport() const
	{
		return Wrapped->GetWindowTransparencySupport();
	}

	void FShareApplication::DestroyApplication()
	{
		Wrapped->DestroyApplication();
	}

	IInputInterface* FShareApplication::GetInputInterface()
	{
		return Wrapped->GetInputInterface();
	}

	void FShareApplication::AddExternalInputDevice(TSharedPtr<IInputDevice> InputDevice)
	{
		Wrapped->AddExternalInputDevice(MoveTemp(InputDevice));
	}

	ITextInputMethodSystem* FShareApplication::GetTextInputMethodSystem()
	{
		return Wrapped->GetTextInputMethodSystem();
	}

	void FShareApplication::SendAnalytics(IAnalyticsProvider* Provider)
	{
		Wrapped->SendAnalytics(Provider);
	}

	bool FShareApplication::SupportsSystemHelp() const
	{
		return Wrapped->SupportsSystemHelp();
	}

	bool FShareApplication::RequiresPerWindowTooltips() const
	{
		return Wrapped->RequiresPerWindowTooltips();
	}

	void FShareApplication::ShowSystemHelp()
	{
		Wrapped->ShowSystemHelp();
	}

	bool FShareApplication::ApplicationLicenseValid(FPlatformUserId PlatformUser)
	{
		return Wrapped->ApplicationLicenseValid(PlatformUser);
	}

	bool FShareApplication::IsAllowedToRender() const
	{
		return Wrapped->IsAllowedToRender();
	}

	void FShareApplication::FinishedInputThisFrame()
	{
		Wrapped->FinishedInputThisFrame();
	}
}
