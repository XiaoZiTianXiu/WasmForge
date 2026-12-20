// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "OnlineError.h"
#include "OnlineSubsystemWasmTypes.h"

class FOnlineSubsystemWasm;

/**
 * Authenticated Wasm user account backed by OIDC / OAuth2 tokens (never logged in plaintext).
 */
class FUserOnlineAccountWasm : public FUserOnlineAccount
{
public:
	explicit FUserOnlineAccountWasm(const FString& InUserId = FString(), const FString& InDisplayName = FString())
		: UserIdPtr(FUniqueNetIdWasm::Create(InUserId))
		, DisplayName(InDisplayName.IsEmpty() ? InUserId : InDisplayName)
		, ExpiresAtUtc(FDateTime::MaxValue())
	{
	}

	virtual ~FUserOnlineAccountWasm()
	{
		AccessToken.Empty();
		AdditionalAuthData.Empty();
	}

	// FOnlineUser
	virtual FUniqueNetIdRef GetUserId() const override { return UserIdPtr; }
	virtual FString GetRealName() const override { return RealName.IsEmpty() ? DisplayName : RealName; }
	virtual FString GetDisplayName(const FString& Platform = FString()) const override { (void)Platform; return DisplayName; }
	virtual bool GetUserAttribute(const FString& AttrName, FString& OutAttrValue) const override;
	virtual bool SetUserLocalAttribute(const FString& AttrName, const FString& InAttrValue) override;

	// FUserOnlineAccount
	virtual FString GetAccessToken() const override { return AccessToken; }
	virtual bool HasAccessTokenExpired(const FDateTime& Time) const override { return Time >= ExpiresAtUtc; }
	virtual bool GetAuthAttribute(const FString& AttrName, FString& OutAttrValue) const override;
	virtual bool SetUserAttribute(const FString& AttrName, const FString& AttrValue) override;

	FUniqueNetIdWasmRef UserIdPtr;
	FString DisplayName;
	FString RealName;
	FString AccessToken;
	FDateTime ExpiresAtUtc;
	bool bExpiryNotified = false;
	bool bRefreshInFlight = false;
	TMap<FString, FString> AdditionalAuthData;
	TMap<FString, FString> UserAttributes;
};

/**
 * Browser OAuth2 Authorization Code + PKCE (S256) & pre-authenticated host token Identity implementation.
 */
class FOnlineIdentityWasm : public IOnlineIdentity, public TSharedFromThis<FOnlineIdentityWasm, ESPMode::ThreadSafe>
{
public:
	using FPopupLoginCompletion = TFunction<void(FUniqueNetIdPtr, const FOnlineError&)>;

	explicit FOnlineIdentityWasm(FOnlineSubsystemWasm* InSubsystem);
	virtual ~FOnlineIdentityWasm();

	// IOnlineIdentity
	virtual bool Login(int32 LocalUserNum, const FOnlineAccountCredentials& AccountCredentials) override;
	virtual bool Logout(int32 LocalUserNum) override;
	virtual bool AutoLogin(int32 LocalUserNum) override;
	virtual TSharedPtr<FUserOnlineAccount> GetUserAccount(const FUniqueNetId& UserId) const override;
	virtual TArray<TSharedPtr<FUserOnlineAccount>> GetAllUserAccounts() const override;
	virtual FUniqueNetIdPtr GetUniquePlayerId(int32 LocalUserNum) const override;
	virtual FUniqueNetIdPtr CreateUniquePlayerId(uint8* Bytes, int32 Size) override;
	virtual FUniqueNetIdPtr CreateUniquePlayerId(const FString& Str) override;
	virtual ELoginStatus::Type GetLoginStatus(int32 LocalUserNum) const override;
	virtual ELoginStatus::Type GetLoginStatus(const FUniqueNetId& UserId) const override;
	virtual FString GetPlayerNickname(int32 LocalUserNum) const override;
	virtual FString GetPlayerNickname(const FUniqueNetId& UserId) const override;
	virtual FString GetAuthToken(int32 LocalUserNum) const override;
	virtual void RevokeAuthToken(const FUniqueNetId& LocalUserId, const FOnRevokeAuthTokenCompleteDelegate& Delegate) override;
	virtual void ClearCachedAuthToken(const FUniqueNetId& UserId) override;
	virtual void GetUserPrivilege(const FUniqueNetId& LocalUserId, EUserPrivileges::Type Privilege, const FOnGetUserPrivilegeCompleteDelegate& Delegate, EShowPrivilegeResolveUI ShowResolveUI = EShowPrivilegeResolveUI::Default) override;
	virtual FPlatformUserId GetPlatformUserIdFromUniqueNetId(const FUniqueNetId& UniqueNetId) const override;
	virtual FString GetAuthType() const override;

	void Tick(float DeltaTime);
	bool StartInteractiveLoginUI(int32 LocalUserNum, FPopupLoginCompletion OnUiClosed);

private:
	FOnlineIdentityWasm() = delete;

	struct FPendingPkceFlow
	{
		int32 RequestId = 0;
		int32 LocalUserNum = 0;
		double StartedAtSeconds = 0.0;
		FPopupLoginCompletion UiCallback;
	};

	struct FPendingRefreshLookup
	{
		int32 RequestId = 0;
		int32 LocalUserNum = 0;
		bool bAllowGuestFallbackOnMiss = false;
	};

	bool TryLoginFromHostToken(int32 LocalUserNum, FPopupLoginCompletion UiCallback = nullptr);
	bool StartPkceAuthorization(int32 LocalUserNum, bool bOpenPopup, FPopupLoginCompletion UiCallback = nullptr);
	void ExchangeAuthorizationCode(int32 LocalUserNum, const FString& Code, const FString& CodeVerifier, const FString& RedirectUri, FPopupLoginCompletion UiCallback);
	void ExchangeRefreshToken(int32 LocalUserNum, const FString& RefreshToken, bool bSilentRefresh, FPopupLoginCompletion UiCallback = nullptr);
	void FetchUserInfoAndFinalize(int32 LocalUserNum, const FString& AccessToken, const FString& IdToken, const FString& RefreshToken, double ExpiresInSeconds, const FString& FallbackUserId, const FString& FallbackDisplayName, bool bSilentRefresh, FPopupLoginCompletion UiCallback);
	void FinalizeLoginSuccess(int32 LocalUserNum, const FString& SubUserId, const FString& DisplayName, const FString& AccessToken, const FString& IdToken, const FString& RefreshToken, double ExpiresInSeconds, const TMap<FString, FString>& ExtraUserAttrs, bool bSilentRefresh, FPopupLoginCompletion UiCallback);
	void FinalizeLoginFailure(int32 LocalUserNum, const FString& SafeErrorReason, bool bWasCancelled, FPopupLoginCompletion UiCallback);
	bool CompleteOfflineGuestLogin(int32 LocalUserNum, const FString& RequestedId, FPopupLoginCompletion UiCallback = nullptr);

	FOnlineSubsystemWasm* WasmSubsystem;
	TMap<int32, FUniqueNetIdPtr> UserIds;
	TUniqueNetIdMap<TSharedRef<FUserOnlineAccountWasm>> UserAccounts;

	FPendingPkceFlow PendingPkce;
	FPendingRefreshLookup PendingRefreshLookup;
};
