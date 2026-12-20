// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "OnlineSubsystemImpl.h"
#include "OnlineSubsystemWasmPackage.h"

class FOnlineIdentityWasm;
class FOnlineSessionWasm;
class FOnlineUserCloudWasm;
class FOnlineTitleFileWasm;
class FOnlineExternalUIWasm;

typedef TSharedPtr<class FOnlineIdentityWasm, ESPMode::ThreadSafe> FOnlineIdentityWasmPtr;
typedef TSharedPtr<class FOnlineSessionWasm, ESPMode::ThreadSafe> FOnlineSessionWasmPtr;
typedef TSharedPtr<class FOnlineUserCloudWasm, ESPMode::ThreadSafe> FOnlineUserCloudWasmPtr;
typedef TSharedPtr<class FOnlineTitleFileWasm, ESPMode::ThreadSafe> FOnlineTitleFileWasmPtr;
typedef TSharedPtr<class FOnlineExternalUIWasm, ESPMode::ThreadSafe> FOnlineExternalUIWasmPtr;

/**
 * Endpoint and OAuth2/OIDC configuration for OnlineSubsystemWasm.
 * Loaded from [OnlineSubsystemWasm] in Engine.ini and merged with optional Module['wasmAuth'] host config.
 */
struct FOnlineWasmEndpointConfig
{
	FString AppId;
	FString BrowserOrigin;
	FString ApiBaseUrl;
	FString SignalingWebSocketUrl;
	FString OAuthAuthorizeUrl;
	FString OAuthTokenUrl;
	FString OAuthUserInfoUrl;
	FString OAuthRevokeUrl;
	FString OAuthClientId;
	FString OAuthRedirectUri;
	FString OAuthScope = TEXT("openid profile");
	bool bAutoLoginAtStartup = false;
	bool bAllowOfflineGuestFallback = true;
	bool bUseBffCredentialsCookie = false;

	FString ResolveHttpUrl(const FString& EndpointOrPath) const;
	FString ResolveWebSocketUrl(const FString& EndpointOrPath) const;
	bool HasOAuthEndpoints() const;
	bool HasRestApiBase() const;
};

/**
 * OnlineSubsystemWasm - Browser-native OnlineSubsystem implementation for Wasm / WebGPU builds.
 */
class ONLINESUBSYSTEMWASM_API FOnlineSubsystemWasm : public FOnlineSubsystemImpl
{
public:
	virtual ~FOnlineSubsystemWasm() = default;

	// IOnlineSubsystem
	virtual IOnlineSessionPtr GetSessionInterface() const override;
	virtual IOnlineFriendsPtr GetFriendsInterface() const override;
	virtual IOnlineUserCloudPtr GetUserCloudInterface() const override;
	virtual IOnlineExternalUIPtr GetExternalUIInterface() const override;
	virtual IOnlineIdentityPtr GetIdentityInterface() const override;
	virtual IOnlineTitleFilePtr GetTitleFileInterface() const override;

	virtual bool Init() override;
	virtual bool Shutdown() override;
	virtual FString GetAppId() const override;
	virtual bool Exec(class UWorld* InWorld, const TCHAR* Cmd, FOutputDevice& Ar) override;
	virtual FText GetOnlineServiceName() const override;
	virtual void ReloadConfigs(const TSet<FString>& ConfigSections) override;

	// FTSTickerObjectBase
	virtual bool Tick(float DeltaTime) override;

	const FOnlineWasmEndpointConfig& GetEndpointConfig() const { return EndpointConfig; }
	FString GetBearerAccessToken(int32 LocalUserNum = 0) const;
	FString GetBearerAccessTokenForUser(const FUniqueNetId& UserId) const;

	FOnlineIdentityWasmPtr GetWasmIdentity() const { return IdentityInterface; }
	FOnlineSessionWasmPtr GetWasmSession() const { return SessionInterface; }

PACKAGE_SCOPE:
	FOnlineSubsystemWasm() = delete;
	explicit FOnlineSubsystemWasm(FName InInstanceName);

	void LoadEndpointConfig();

private:
	FOnlineWasmEndpointConfig EndpointConfig;

	FOnlineIdentityWasmPtr IdentityInterface;
	FOnlineSessionWasmPtr SessionInterface;
	FOnlineUserCloudWasmPtr UserCloudInterface;
	FOnlineTitleFileWasmPtr TitleFileInterface;
	FOnlineExternalUIWasmPtr ExternalUIInterface;
};

typedef TSharedPtr<FOnlineSubsystemWasm, ESPMode::ThreadSafe> FOnlineSubsystemWasmPtr;
