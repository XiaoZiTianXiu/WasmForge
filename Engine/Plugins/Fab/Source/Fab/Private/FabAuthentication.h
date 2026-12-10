// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "eos_auth.h"
#include "eos_common.h"
#include "eos_sdk.h"

#include "Engine/DataAsset.h"

#include "FabAuthentication.generated.h"

USTRUCT()
struct FEosConstantsGameDev
{
	GENERATED_BODY()

	/** The product id for the running application, found on the dev portal */
	UPROPERTY()
	FString ProductId;

	/** The sandbox id for the running application, found on the dev portal */
	UPROPERTY()
	FString SandboxId;

	/** The deployment id for the running application, found on the dev portal */
	UPROPERTY()
	FString DeploymentId;

	/** Client id of the service permissions entry, found on the dev portal */
	UPROPERTY()
	FString ClientCredentialsId;

	/** Client secret for accessing the set of permissions, found on the dev portal */
	UPROPERTY()
	FString ClientCredentialsSecret;

	/** Game name */
	UPROPERTY()
	FString GameName;

	/** Encryption key. */
	UPROPERTY()
	FString EncryptionKey;

	/** Product Version. */
	UPROPERTY()
	FString ProductVersion;
};

USTRUCT()
struct FEosConstantsProd
{
	GENERATED_BODY()

	/** The product id for the running application, found on the dev portal */
	UPROPERTY()
	FString ProductId;

	/** The sandbox id for the running application, found on the dev portal */
	UPROPERTY()
	FString SandboxId;

	/** The deployment id for the running application, found on the dev portal */
	UPROPERTY()
	FString DeploymentId;

	/** Client id of the service permissions entry, found on the dev portal */
	UPROPERTY()
	FString ClientCredentialsId;

	/** Client secret for accessing the set of permissions, found on the dev portal */
	UPROPERTY()
	FString ClientCredentialsSecret;

	/** Game name */
	UPROPERTY()
	FString GameName;

	/** Encryption key. */
	UPROPERTY()
	FString EncryptionKey;

	/** Product Version. */
	UPROPERTY()
	FString ProductVersion;
};

UCLASS()
class UEosConstants : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FEosConstantsGameDev GameDev;

	UPROPERTY()
	FEosConstantsProd Prod;
};

using IEOSPlatformHandlePtr = TSharedPtr<class IEOSPlatformHandle>;

/**
* Manages all user authentication
*/
namespace FabAuthentication
{
	inline IEOSPlatformHandlePtr PlatformHandle;

	void Init();
	void Shutdown();

	bool LoginUsingExchangeCode(FString ExchangeCode);
	bool LoginUsingAccountPortal();
	bool LoginUsingPersist();

	/**
	* Whether an Epic account is signed in through EOS.
	*
	* Says nothing about whether a Fab API request can be authenticated: a CustomAuthToken needs no
	* EOS session. To decide that, call GetApiAuthTokenForUrl() with the request's url and check for
	* an empty result.
	*/
	bool IsLoggedIn();

	/** The platform's first signed-in Epic account, or null when nothing is signed in. */
	EOS_EpicAccountId GetLoggedInAccountId();

	/** The current EOS platform's auth interface, or null when there is no platform. */
	EOS_HAuth GetAuthInterface();

	/**
	* Whether the EOS platform exists, which every way of signing in needs.
	*
	* False when the module skipped EOS at startup - Emporium editors and commandlets - or the
	* platform could not be created. No sign-in can succeed then, so a caller should report Fab
	* sign-in as unavailable rather than ask the user to sign in.
	*/
	bool IsInitialized();

	/**
	* Whether this editor signs in to Fab at all: Init() has run and Shutdown() has not.
	*
	* Unlike IsInitialized(), true when Init() ran but could not create the platform. That tells a
	* failed platform, which another Init() may fix, from an editor that skips EOS on purpose -
	* Emporium editors and commandlets.
	*/
	bool IsSignInEnabled();

	/**
	* Whether a CustomAuthToken is configured in Fab settings.
	*
	* When one is, GetApiAuthToken() sends it in place of the EOS token, so a Fab API request needs
	* no EOS session at all.
	*/
	bool HasCustomAuthToken();

	/**
	* Ensures a session exists, then invokes OnReady with the outcome.
	*
	* Nothing logs in at editor startup: the sign-in is attempted here, on first use, so that
	* editor sessions which never touch Fab never authenticate. Already signed in means OnReady
	* runs immediately; otherwise a silent persistent-credential login is attempted first, and
	* OnReady runs when that settles.
	*
	* OnReady is invoked exactly once, on the game thread, including on timeout - a caller waiting on
	* it is never left hanging while the module runs. Overlapping callers share one silent login rather than
	* starting one each, and only that login's own outcome, a success from any login, the caller's
	* own timeout or a platform change (Init()) settles them. Shutdown() drops them without a call.
	*
	* A false outcome means no session could be set up silently. It has three causes, with different
	* remedies: no EOS platform (check IsInitialized() - no sign-in can succeed then), a silent login
	* that is still running when the timeout fires (a retry may succeed), or no stored credential
	* (only LoginUsingAccountPortal() can recover, through a browser the user must complete).
	*/
	void EnsureLoggedIn(TFunction<void(bool /*bSuccess*/)> OnReady);

	FString GetAuthToken();
	FString GetRefreshToken();

	/**
	* The bearer to send on a Fab API request: the configured CustomAuthToken when one is set,
	* otherwise the EOS token.
	*
	* Use this rather than GetAuthToken() for anything issuing HTTP to Fab. CustomAuthToken exists to
	* bypass EOS against a local or dev Fab, where the EOS identity is not one that backend
	* recognises; a client that reads GetAuthToken() directly sends an EOS token there instead and
	* falls back to anonymous, which is survivable for catalog reads and fatal for anything scoped to
	* the signed-in user.
	*/
	FString GetApiAuthToken();

	/**
	* Whether GetApiAuthTokenForUrl() would give a token for this url: always with a CustomAuthToken,
	* and only for https otherwise, because the EOS token is the user's own Epic credential.
	*/
	bool CanSendAuthTokenTo(const FString& Url);

	/**
	* The bearer for a Fab API request to this url, or empty when none may be sent there.
	*
	* Use this rather than GetApiAuthToken() for a request this module issues itself. A CustomUrl can
	* be plain http, and only a CustomAuthToken - never the EOS token - is sent to one.
	*/
	FString GetApiAuthTokenForUrl(const FString& Url);

	/**
	* Signs out, then deletes any locally stored persistent auth credentials on this device.
	*
	* Both steps are asynchronous and run on the current platform, which this keeps alive until they
	* have finished. Init() may therefore replace the platform straight after this call. The
	* credential is deleted even when nobody is signed in or the logout fails, because it is what
	* outlives the session.
	*
	* A login already in flight cannot restore the session: one that succeeds afterwards is signed
	* out again, and the silent login's waiters are settled now.
	*/
	void DeletePersistentAuth();

	/** Called when successfully logged in */
	void LoggedIn();

	/**
	* Callback that is fired when the login operation completes, either successfully or in error
	*/
	static void EOS_CALL ExchangeCodeLoginCompleteCallbackFn(const EOS_Auth_LoginCallbackInfo* Data);

	/**
	* Callback that is fired when the login operation completes, either successfully or in error
	*/
	static void EOS_CALL AccountPortalLoginCompleteCallbackFn(const EOS_Auth_LoginCallbackInfo* Data);

	/**
	* Callback that is fired when the login operation completes, either successfully or in error
	*/
	static void EOS_CALL PersistLoginCompleteCallbackFn(const EOS_Auth_LoginCallbackInfo* Data);

	/**
	* Callback that is fired when the delete persistent auth operation completes, either successfully or in error
	*/
	static void EOS_CALL DeletePersistentAuthCompleteCallbackFn(const EOS_Auth_DeletePersistentAuthCallbackInfo* Data);

	static void EOS_CALL OnLogoutCallbackFn(const EOS_Auth_LogoutCallbackInfo* Data);
}
