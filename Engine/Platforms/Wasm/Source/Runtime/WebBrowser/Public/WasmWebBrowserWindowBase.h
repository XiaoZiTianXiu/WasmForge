// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "IWebBrowserWindow.h"

// Defaults for features a texture provider does not implement. Unsupported operations
// report through the standard console delegate rather than pretending to execute.
class FWasmWebBrowserWindowBase : public IWebBrowserWindow
{
public:
	virtual ~FWasmWebBrowserWindowBase() = default;
	virtual void LoadURL(FString NewURL) override { Unsupported(TEXT("LoadURL")); }
	virtual void LoadString(FString Contents, FString DummyURL) override { Unsupported(TEXT("LoadString")); }
	virtual void SetViewportSize(FIntPoint WindowSize, FIntPoint WindowPos = FIntPoint::NoneValue) override {}
	virtual FIntPoint GetViewportSize() const override { return FIntPoint::ZeroValue; }
	virtual FSlateShaderResource* GetTexture(bool bIsPopup = false) override { return nullptr; }
	virtual bool IsValid() const override { return false; }
	virtual bool IsInitialized() const override { return false; }
	virtual bool IsClosing() const override { return false; }
	virtual EWebBrowserDocumentState GetDocumentLoadingState() const override { return EWebBrowserDocumentState::Error; }
	virtual FString GetTitle() const override { return {}; }
	virtual FString GetUrl() const override { return {}; }
	virtual void GetSource(TFunction<void (const FString&)> Callback) const override { Callback(FString()); Unsupported(TEXT("GetSource")); }
	virtual bool OnKeyDown(const FKeyEvent& InKeyEvent) override { return false; }
	virtual bool OnKeyUp(const FKeyEvent& InKeyEvent) override { return false; }
	virtual bool OnKeyChar(const FCharacterEvent& InCharacterEvent) override { return false; }
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, bool bIsPopup) override { return FReply::Unhandled(); }
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, bool bIsPopup) override { return FReply::Unhandled(); }
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, bool bIsPopup) override { return FReply::Unhandled(); }
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, bool bIsPopup) override { return FReply::Unhandled(); }
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override {}
	virtual void SetSupportsMouseWheel(bool bValue) override {}
	virtual bool GetSupportsMouseWheel() const override { return false; }
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, bool bIsPopup) override { return FReply::Unhandled(); }
	virtual FReply OnTouchGesture(const FGeometry& MyGeometry, const FPointerEvent& GestureEvent, bool bIsPopup) override { return FReply::Unhandled(); }
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) override { return FCursorReply::Unhandled(); }
	virtual void OnFocus(bool SetFocus, bool bIsPopup) override {}
	virtual void OnCaptureLost() override {}
	virtual void OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override {}
	virtual FReply OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override { return FReply::Unhandled(); }
	virtual void OnDragLeave(const FDragDropEvent& DragDropEvent) override {}
	virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override { return FReply::Unhandled(); }
	virtual bool CanGoBack() const override { return false; }
	virtual void GoBack() override { Unsupported(TEXT("GoBack")); }
	virtual bool CanGoForward() const override { return false; }
	virtual void GoForward() override { Unsupported(TEXT("GoForward")); }
	virtual bool IsLoading() const override { return false; }
	virtual void Reload() override { Unsupported(TEXT("Reload")); }
	virtual void StopLoad() override {}
	virtual void ExecuteJavascript(const FString& Script) override { Unsupported(TEXT("ExecuteJavascript")); }
	virtual void CloseBrowser(bool bForce, bool bBlockTillClosed = false) override {}
	virtual void BindUObject(const FString& Name, UObject* Object, bool bIsPermanent = true) override { Unsupported(TEXT("BindUObject")); }
	virtual void UnbindUObject(const FString& Name, UObject* Object, bool bIsPermanent = true) override { Unsupported(TEXT("UnbindUObject")); }
	virtual int GetLoadError() override { return -1; }
	virtual void SetIsDisabled(bool bValue) override {}
	virtual TSharedPtr<class SWindow> GetParentWindow() const override { return {}; }
	virtual void SetParentWindow(TSharedPtr<class SWindow> Window) override {}
	virtual void ShowFloatingCloseButton(bool bShow, bool bDraggable) override {}
	virtual FOnDocumentStateChanged& OnDocumentStateChanged() override { return OnDocumentStateChangedDelegate; }
	virtual FOnTitleChanged& OnTitleChanged() override { return OnTitleChangedDelegate; }
	virtual FOnUrlChanged& OnUrlChanged() override { return OnUrlChangedDelegate; }
	virtual FOnToolTip& OnToolTip() override { return OnToolTipDelegate; }
	virtual FOnNeedsRedraw& OnNeedsRedraw() override { return OnNeedsRedrawDelegate; }
	virtual FOnBeforeBrowse& OnBeforeBrowse() override { return OnBeforeBrowseDelegate; }
	virtual FOnLoadUrl& OnLoadUrl() override { return OnLoadUrlDelegate; }
	virtual FOnBeforePopupDelegate& OnBeforePopup() override { return OnBeforePopupDelegate; }
	virtual FOnBeforeResourceLoadDelegate& OnBeforeResourceLoad() override { return OnBeforeResourceLoadDelegate; }
	virtual FOnResourceLoadCompleteDelegate& OnResourceLoadComplete() override { return OnResourceLoadCompleteDelegate; }
	virtual FOnConsoleMessageDelegate& OnConsoleMessage() override { return OnConsoleMessageDelegate; }
	virtual FOnCreateWindow& OnCreateWindow() override { return OnCreateWindowDelegate; }
	virtual FOnCloseWindow& OnCloseWindow() override { return OnCloseWindowDelegate; }
	virtual FOnFloatingCloseButtonPressed& OnFloatingCloseButtonPressed() override { return OnFloatingCloseButtonPressedDelegate; }
	virtual FOnShowPopup& OnShowPopup() override { return OnShowPopupDelegate; }
	virtual FOnDismissPopup& OnDismissPopup() override { return OnDismissPopupDelegate; }
	virtual FOnShowDialog& OnShowDialog() override { return OnShowDialogDelegate; }
	virtual FOnDismissAllDialogs& OnDismissAllDialogs() override { return OnDismissAllDialogsDelegate; }
	virtual FOnSuppressContextMenu& OnSuppressContextMenu() override { return OnSuppressContextMenuDelegate; }
	virtual FOnUnhandledKeyDown& OnUnhandledKeyDown() override { return OnUnhandledKeyDownDelegate; }
	virtual FOnUnhandledKeyUp& OnUnhandledKeyUp() override { return OnUnhandledKeyUpDelegate; }
	virtual FOnUnhandledKeyChar& OnUnhandledKeyChar() override { return OnUnhandledKeyCharDelegate; }
	virtual FOnDragWindow& OnDragWindow() override { return OnDragWindowDelegate; }

protected:
	void Unsupported(const TCHAR* Operation) const
	{
		const_cast<FWasmWebBrowserWindowBase*>(this)->OnConsoleMessageDelegate.ExecuteIfBound(
			FString::Printf(TEXT("Wasm Web Browser does not support %s in this backend"), Operation),
			TEXT("WasmWebBrowser"), 0, EWebBrowserConsoleLogSeverity::Warning);
	}

	FOnDocumentStateChanged OnDocumentStateChangedDelegate;
	FOnTitleChanged OnTitleChangedDelegate;
	FOnUrlChanged OnUrlChangedDelegate;
	FOnToolTip OnToolTipDelegate;
	FOnNeedsRedraw OnNeedsRedrawDelegate;
	FOnBeforeBrowse OnBeforeBrowseDelegate;
	FOnLoadUrl OnLoadUrlDelegate;
	FOnBeforePopupDelegate OnBeforePopupDelegate;
	FOnBeforeResourceLoadDelegate OnBeforeResourceLoadDelegate;
	FOnResourceLoadCompleteDelegate OnResourceLoadCompleteDelegate;
	FOnConsoleMessageDelegate OnConsoleMessageDelegate;
	FOnCreateWindow OnCreateWindowDelegate;
	FOnCloseWindow OnCloseWindowDelegate;
	FOnFloatingCloseButtonPressed OnFloatingCloseButtonPressedDelegate;
	FOnShowPopup OnShowPopupDelegate;
	FOnDismissPopup OnDismissPopupDelegate;
	FOnShowDialog OnShowDialogDelegate;
	FOnDismissAllDialogs OnDismissAllDialogsDelegate;
	FOnSuppressContextMenu OnSuppressContextMenuDelegate;
	FOnUnhandledKeyDown OnUnhandledKeyDownDelegate;
	FOnUnhandledKeyUp OnUnhandledKeyUpDelegate;
	FOnUnhandledKeyChar OnUnhandledKeyCharDelegate;
	FOnDragWindow OnDragWindowDelegate;
};
