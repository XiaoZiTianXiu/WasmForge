// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if PLATFORM_IOS || PLATFORM_MAC
#include "IWebBrowserCookieManager.h"

@class NSUUID;

#if !PLATFORM_TVOS
@class WKWebsiteDataStore;
#endif

/**
 * Implementation of interface for dealing with a Web Browser cookies for iOS.
 */
class FAppleCookieManager
	: public IWebBrowserCookieManager
	, public TSharedFromThis<FAppleCookieManager>
{
public:
	
#if !PLATFORM_TVOS
	static WKWebsiteDataStore* GetAssiciatedWebsiteDataStore();
#endif
	
	// IWebBrowserCookieManager interface
	
	virtual void SetCookie(const FString& URL, const FCookie& Cookie, TFunction<void(bool)> Completed = nullptr) override;
	virtual void DeleteCookies(const FString& URL = TEXT(""), const FString& CookieName = TEXT(""), TFunction<void(int)> Completed = nullptr) override;
	
	// FAppleCookieManager
	
	FAppleCookieManager();
	virtual ~FAppleCookieManager();

private:	
	// This is a hack for now until I figure out how to persist cookie managers' UUIDs
	static NSUUID *CookieManagerIdentifier;
};
#endif
