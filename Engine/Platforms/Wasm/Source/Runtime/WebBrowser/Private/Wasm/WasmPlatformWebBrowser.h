// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "WasmWebBrowserProvider.h"
#include "Widgets/SViewport.h"

// Selected by WebBrowserSingleton only on Wasm. The optional plugin owns the backend.
class FWebBrowserWindow : public IWebBrowserWindow, public TSharedFromThis<FWebBrowserWindow>
{
public:
	FWebBrowserWindow(const FString& URL, const TOptional<FString>& Contents, bool bShowErrorMessage, bool bThumbMouseButtonNavigation, bool bTransparent);
	TSharedRef<SViewport> CreateWidget();
	TSharedPtr<IWebBrowserWindow> GetInnerWindow() const { return Inner; }
	virtual void CheckTickActivity() override { Inner->CheckTickActivity(); }
	virtual void LoadURL(FString NewURL) override { Inner->LoadURL(NewURL); }
	virtual void LoadString(FString Contents, FString DummyURL) override { Inner->LoadString(Contents, DummyURL); }
	virtual void SetViewportSize(FIntPoint WindowSize, FIntPoint WindowPos = FIntPoint::NoneValue) override { Inner->SetViewportSize(WindowSize, WindowPos); }
	virtual FIntPoint GetViewportSize() const override { return Inner->GetViewportSize(); }
	virtual FSlateShaderResource* GetTexture(bool bIsPopup = false) override { return Inner->GetTexture(bIsPopup); }
	virtual bool IsValid() const override { return Inner->IsValid(); }
	virtual bool IsInitialized() const override { return Inner->IsInitialized(); }
	virtual bool IsClosing() const override { return Inner->IsClosing(); }
	virtual EWebBrowserDocumentState GetDocumentLoadingState() const override { return Inner->GetDocumentLoadingState(); }
	virtual FString GetTitle() const override { return Inner->GetTitle(); }
	virtual FString GetUrl() const override { return Inner->GetUrl(); }
	virtual void GetSource(TFunction<void (const FString&)> Callback) const override { Inner->GetSource(MoveTemp(Callback)); }
	virtual bool OnKeyDown(const FKeyEvent& InKeyEvent) override { return Inner->OnKeyDown(InKeyEvent); }
	virtual bool OnKeyUp(const FKeyEvent& InKeyEvent) override { return Inner->OnKeyUp(InKeyEvent); }
	virtual bool OnKeyChar(const FCharacterEvent& InCharacterEvent) override { return Inner->OnKeyChar(InCharacterEvent); }
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, bool bIsPopup) override { return Inner->OnMouseButtonDown(MyGeometry, MouseEvent, bIsPopup); }
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, bool bIsPopup) override { return Inner->OnMouseButtonUp(MyGeometry, MouseEvent, bIsPopup); }
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, bool bIsPopup) override { return Inner->OnMouseButtonDoubleClick(MyGeometry, MouseEvent, bIsPopup); }
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, bool bIsPopup) override { return Inner->OnMouseMove(MyGeometry, MouseEvent, bIsPopup); }
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override { Inner->OnMouseLeave(MouseEvent); }
	virtual void SetSupportsMouseWheel(bool bValue) override { Inner->SetSupportsMouseWheel(bValue); }
	virtual bool GetSupportsMouseWheel() const override { return Inner->GetSupportsMouseWheel(); }
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, bool bIsPopup) override { return Inner->OnMouseWheel(MyGeometry, MouseEvent, bIsPopup); }
	virtual FReply OnTouchGesture(const FGeometry& MyGeometry, const FPointerEvent& GestureEvent, bool bIsPopup) override { return Inner->OnTouchGesture(MyGeometry, GestureEvent, bIsPopup); }
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) override { return Inner->OnCursorQuery(MyGeometry, CursorEvent); }
	virtual void OnFocus(bool SetFocus, bool bIsPopup) override { Inner->OnFocus(SetFocus, bIsPopup); }
	virtual void OnCaptureLost() override { Inner->OnCaptureLost(); }
	virtual void OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override { Inner->OnDragEnter(MyGeometry, DragDropEvent); }
	virtual FReply OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override { return Inner->OnDragOver(MyGeometry, DragDropEvent); }
	virtual void OnDragLeave(const FDragDropEvent& DragDropEvent) override { Inner->OnDragLeave(DragDropEvent); }
	virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override { return Inner->OnDrop(MyGeometry, DragDropEvent); }
	virtual bool CanGoBack() const override { return Inner->CanGoBack(); }
	virtual void GoBack() override { Inner->GoBack(); }
	virtual bool CanGoForward() const override { return Inner->CanGoForward(); }
	virtual void GoForward() override { Inner->GoForward(); }
	virtual bool IsLoading() const override { return Inner->IsLoading(); }
	virtual void Reload() override { Inner->Reload(); }
	virtual void StopLoad() override { Inner->StopLoad(); }
	virtual void ExecuteJavascript(const FString& Script) override { Inner->ExecuteJavascript(Script); }
	virtual void CloseBrowser(bool bForce, bool bBlockTillClosed = false) override { Inner->CloseBrowser(bForce, bBlockTillClosed); }
	virtual void BindUObject(const FString& Name, UObject* Object, bool bIsPermanent = true) override { Inner->BindUObject(Name, Object, bIsPermanent); }
	virtual void UnbindUObject(const FString& Name, UObject* Object, bool bIsPermanent = true) override { Inner->UnbindUObject(Name, Object, bIsPermanent); }
	virtual int GetLoadError() override { return Inner->GetLoadError(); }
	virtual void SetIsDisabled(bool bValue) override { Inner->SetIsDisabled(bValue); }
	virtual TSharedPtr<class SWindow> GetParentWindow() const override { return Inner->GetParentWindow(); }
	virtual void SetParentWindow(TSharedPtr<class SWindow> Window) override { Inner->SetParentWindow(Window); }
	virtual void ShowFloatingCloseButton(bool bShow, bool bDraggable) override { Inner->ShowFloatingCloseButton(bShow, bDraggable); }
	virtual FOnDocumentStateChanged& OnDocumentStateChanged() override { return Inner->OnDocumentStateChanged(); }
	virtual FOnTitleChanged& OnTitleChanged() override { return Inner->OnTitleChanged(); }
	virtual FOnUrlChanged& OnUrlChanged() override { return Inner->OnUrlChanged(); }
	virtual FOnToolTip& OnToolTip() override { return Inner->OnToolTip(); }
	virtual FOnNeedsRedraw& OnNeedsRedraw() override { return Inner->OnNeedsRedraw(); }
	virtual FOnBeforeBrowse& OnBeforeBrowse() override { return Inner->OnBeforeBrowse(); }
	virtual FOnLoadUrl& OnLoadUrl() override { return Inner->OnLoadUrl(); }
	virtual FOnBeforePopupDelegate& OnBeforePopup() override { return Inner->OnBeforePopup(); }
	virtual FOnBeforeResourceLoadDelegate& OnBeforeResourceLoad() override { return Inner->OnBeforeResourceLoad(); }
	virtual FOnResourceLoadCompleteDelegate& OnResourceLoadComplete() override { return Inner->OnResourceLoadComplete(); }
	virtual FOnConsoleMessageDelegate& OnConsoleMessage() override { return Inner->OnConsoleMessage(); }
	virtual FOnCreateWindow& OnCreateWindow() override { return Inner->OnCreateWindow(); }
	virtual FOnCloseWindow& OnCloseWindow() override { return Inner->OnCloseWindow(); }
	virtual FOnFloatingCloseButtonPressed& OnFloatingCloseButtonPressed() override { return Inner->OnFloatingCloseButtonPressed(); }
	virtual FOnShowPopup& OnShowPopup() override { return Inner->OnShowPopup(); }
	virtual FOnDismissPopup& OnDismissPopup() override { return Inner->OnDismissPopup(); }
	virtual FOnShowDialog& OnShowDialog() override { return Inner->OnShowDialog(); }
	virtual FOnDismissAllDialogs& OnDismissAllDialogs() override { return Inner->OnDismissAllDialogs(); }
	virtual FOnSuppressContextMenu& OnSuppressContextMenu() override { return Inner->OnSuppressContextMenu(); }
	virtual FOnUnhandledKeyDown& OnUnhandledKeyDown() override { return Inner->OnUnhandledKeyDown(); }
	virtual FOnUnhandledKeyUp& OnUnhandledKeyUp() override { return Inner->OnUnhandledKeyUp(); }
	virtual FOnUnhandledKeyChar& OnUnhandledKeyChar() override { return Inner->OnUnhandledKeyChar(); }
	virtual FOnDragWindow& OnDragWindow() override { return Inner->OnDragWindow(); }

private:
	TSharedPtr<IWebBrowserWindow> Inner;
	bool bUseTransparency;
};
