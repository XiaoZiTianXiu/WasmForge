// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "WasmWebBrowserWindowBase.h"
#include "Features/IModularFeature.h"

class UObject;
class UTexture;

enum class EWasmWebBrowserMode : uint8
{
	Auto,
	DomIframe2D,
	TextureCapture3D
};

struct FWasmBrowserWindowCreateParams
{
	FString InitialURL;
	TOptional<FString> ContentsToLoad;
	bool bShowErrorMessage = true;
	bool bThumbMouseButtonNavigation = false;
	bool bUseTransparency = false;
	EWasmWebBrowserMode Mode = EWasmWebBrowserMode::Auto;
};

// Scoped creation hint allowing UWebBrowser to pass mode/3D preferences and capture
// the underlying Wasm window handle without altering shared SWebBrowser headers.
struct WEBBROWSER_API FWasmWebBrowserCreateScope
{
	explicit FWasmWebBrowserCreateScope(EWasmWebBrowserMode InMode);
	~FWasmWebBrowserCreateScope();

	FWasmWebBrowserCreateScope(const FWasmWebBrowserCreateScope&) = delete;
	FWasmWebBrowserCreateScope& operator=(const FWasmWebBrowserCreateScope&) = delete;

	EWasmWebBrowserMode Mode = EWasmWebBrowserMode::Auto;
	TWeakPtr<IWebBrowserWindow> CreatedInnerWindow;
	FWasmWebBrowserCreateScope* PreviousScope = nullptr;

	static FWasmWebBrowserCreateScope* GetActiveScope();
};

// The WebBrowser module does not depend on the optional plugin or its JS payload.
class IWasmWebBrowserProvider : public IModularFeature
{
public:
	static FName FeatureName() { return TEXT("WasmWebBrowserProvider"); }
	virtual TSharedRef<IWebBrowserWindow> Create(const FString& URL, const TOptional<FString>& Contents) = 0;

	virtual TSharedRef<IWebBrowserWindow> Create(const FWasmBrowserWindowCreateParams& Params)
	{
		return Create(Params.InitialURL, Params.ContentsToLoad);
	}

	virtual void SetBrowserMode(const TSharedPtr<IWebBrowserWindow>& Window, EWasmWebBrowserMode Mode) {}
	virtual EWasmWebBrowserMode GetBrowserMode(const TSharedPtr<IWebBrowserWindow>& Window) const { return EWasmWebBrowserMode::Auto; }
	virtual void SetOverlayGeometry(const TSharedPtr<IWebBrowserWindow>& Window, bool bVisible, float X, float Y, float Width, float Height, float DPIScale) {}
	virtual UTexture* GetOrCreateBrowserTexture(const TSharedPtr<IWebBrowserWindow>& Window, UObject* Outer) { return nullptr; }
	virtual UTexture* CreateBrowserTexture(UObject* Outer) { return nullptr; }
	virtual void BindBrowserTexture(const TSharedPtr<IWebBrowserWindow>& Window, UTexture* Texture) {}
};
