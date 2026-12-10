// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FabAuthentication.h"

#include "FabBrowser.h"
#include "FabLog.h"
#include "FabSettings.h"
#include "IEOSSDKManager.h"

#include "Async/Async.h"

#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Templates/UniquePtr.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FabAuthentication)

namespace FabAuthentication
{
	/**
	* How long EnsureLoggedIn waits for a login attempt to settle.
	*
	* EOS owns the callback, so a login that never completes - no persisted credential and no
	* exchange code on the command line - would otherwise leave a waiting caller hanging.
	*
	* Covers two sequential EOS round trips, not one: when no persisted credential exists,
	* PersistLoginCompleteCallbackFn does not end the attempt but starts an exchange-code login,
	* and only that second callback reports the outcome. A budget sized for a single round trip
	* expires mid-chain on a slow network and reports "not signed in" for a login that then
	* succeeds moments later.
	*/
	constexpr float LoginTimeoutSeconds = 30.0f;

	/**
	* How long a silent login may stay in flight before a new caller starts another.
	*
	* Longer than LoginTimeoutSeconds, because a caller that timed out does not end the login: a slow
	* one still running is joined rather than raced. Past this it is taken to be lost - EOS never
	* called back - so that one dropped callback cannot fail every later sign-in in the session.
	*/
	constexpr double SilentLoginAbandonSeconds = 2.0 * LoginTimeoutSeconds;

	namespace
	{
		/** A caller of EnsureLoggedIn, waiting on the shared silent login. */
		struct FLoginWaiter
		{
			TFunction<void(bool)> OnReady;
			FTSTicker::FDelegateHandle TimeoutHandle;
		};

		/**
		* The one silent login every EnsureLoggedIn caller waits on.
		*
		* Shared so that overlapping callers start one EOS login rather than one each: each extra chain
		* would replay the same single-use exchange code and fail. Its ticket tags this login's EOS
		* calls, so that only its own failure settles its waiters - not one from a login started
		* elsewhere, nor one abandoned earlier. A success from any login settles them.
		*/
		struct FSilentLogin
		{
			bool bIsInFlight = false;
			void* Ticket = nullptr;
			double StartedAtSeconds = 0.0;
			TArray<TSharedRef<FLoginWaiter>> Waiters;
		};

		FSilentLogin SilentLogin;

		/** What a sign-out carries through its two EOS callbacks. */
		struct FSignOut
		{
			/**
			* The platform the logout started on, held until the delete has run. Init() may replace it
			* meanwhile, and a released platform never calls back, which would leave its credential on disk.
			*/
			IEOSPlatformHandlePtr Platform;
		};

		/** See IsSignInEnabled(). */
		bool bIsSignInEnabled = false;

		/** The last ticket issued. Every EOS login carries its own ticket as ClientData. */
		UPTRINT LastLoginTicket = 0;

		/** The first ticket issued on the current platform. */
		UPTRINT FirstTicketOnCurrentPlatform = 1;

		/** The first ticket issued since the last sign-out. */
		UPTRINT FirstTicketSinceSignOut = 1;

		/** A new ticket for an EOS login. Never null: tickets start at 1. */
		void* IssueLoginTicket()
		{
			return reinterpret_cast<void*>(++LastLoginTicket);
		}

		/**
		* Whether a login callback comes from a platform that Init() has since replaced.
		*
		* A sign-out keeps the old platform alive until its delete has run, so a login started on it can
		* still call back. PlatformHandle names the new platform by then, so acting on that result would
		* touch the wrong platform - a failed persist login would even spend the single-use exchange
		* code on it.
		*/
		bool IsFromReplacedPlatform(const void* ClientData)
		{
			return reinterpret_cast<UPTRINT>(ClientData) < FirstTicketOnCurrentPlatform;
		}

		bool IsCurrentSilentLogin(const void* ClientData)
		{
			return SilentLogin.bIsInFlight && ClientData == SilentLogin.Ticket;
		}

		void SettleWaiters(bool bSuccess)
		{
			// Moved out first: an OnReady can call EnsureLoggedIn again, which must start a fresh wait
			// rather than join the list being walked.
			const TArray<TSharedRef<FLoginWaiter>> Settled = MoveTemp(SilentLogin.Waiters);
			SilentLogin.Waiters.Reset();

			for (const TSharedRef<FLoginWaiter>& Waiter : Settled)
			{
				FTSTicker::GetCoreTicker().RemoveTicker(Waiter->TimeoutHandle);

				// Re-read, because a success from another login - an account-portal sign-in that
				// landed while this one ran - is a session all the same.
				Waiter->OnReady(bSuccess || IsLoggedIn());
			}
		}

		void FinishSilentLogin(bool bSuccess)
		{
			SilentLogin.bIsInFlight = false;
			SettleWaiters(bSuccess);
		}

		/** Forgets every waiter without calling it back, and takes their timeouts off Core's ticker. */
		void DropWaiters()
		{
			for (const TSharedRef<FLoginWaiter>& Waiter : SilentLogin.Waiters)
			{
				FTSTicker::GetCoreTicker().RemoveTicker(Waiter->TimeoutHandle);
			}

			SilentLogin.Waiters.Reset();
			SilentLogin.bIsInFlight = false;
		}

		bool StartExchangeCodeLogin(FString ExchangeCode, void* ClientData);
		bool StartPersistLogin(void* ClientData);
		void SignOutAccount(EOS_EpicAccountId AccountId);

		/**
		* Signs out again an account that a login started before the last sign-out has just signed in,
		* and says whether it did. Ignoring the callback alone is not enough: EOS holds the session either way.
		*/
		bool UndoLoginFromBeforeSignOut(const EOS_Auth_LoginCallbackInfo* Data)
		{
			if (reinterpret_cast<UPTRINT>(Data->ClientData) >= FirstTicketSinceSignOut)
			{
				return false;
			}

			FAB_LOG("Signing out an account that a login started before the last sign-out signed in.");
			SignOutAccount(Data->LocalUserId);
			return true;
		}

		/** Starts the silent login, or joins the one already running. */
		bool StartOrJoinSilentLogin()
		{
			const bool bIsJoinable = SilentLogin.bIsInFlight
				&& FPlatformTime::Seconds() - SilentLogin.StartedAtSeconds < SilentLoginAbandonSeconds;
			if (bIsJoinable)
			{
				return true;
			}

			SilentLogin.bIsInFlight = true;
			SilentLogin.Ticket = IssueLoginTicket();
			SilentLogin.StartedAtSeconds = FPlatformTime::Seconds();
			if (!StartPersistLogin(SilentLogin.Ticket))
			{
				FinishSilentLogin(false);
				return false;
			}

			return true;
		}
	}

	void Init()
	{
		bIsSignInEnabled = true;

		// Whatever the old platform still owes a caller is ignored from here on, so its wait ends now.
		FirstTicketOnCurrentPlatform = LastLoginTicket + 1;
		FinishSilentLogin(false);

		IEOSSDKManager* SDKManager = IEOSSDKManager::Get();
		if (SDKManager && SDKManager->IsInitialized())
		{
			const UFabSettings* FabSettings = GetDefault<UFabSettings>();
			FString ProductId;
			FString SandboxId;
			FString DeploymentId;
			FString ClientId;
			FString ClientSecret;
			FString EncryptionKey;
			const UEosConstants* const Constants = Cast<UEosConstants>(FSoftObjectPath("/Fab/Data/FabEos.FabEos").TryLoad());
			switch (FabSettings->Environment)
			{
			case EFabEnvironment::Prod:
				{
					ProductId = Constants->Prod.ProductId;
					SandboxId = Constants->Prod.SandboxId;
					DeploymentId = Constants->Prod.DeploymentId;
					ClientId = Constants->Prod.ClientCredentialsId;
					ClientSecret = Constants->Prod.ClientCredentialsSecret;
					EncryptionKey = Constants->Prod.EncryptionKey;
					break;
				}
			case EFabEnvironment::Gamedev:
				{
					ProductId = Constants->GameDev.ProductId;
					SandboxId = Constants->GameDev.SandboxId;
					DeploymentId = Constants->GameDev.DeploymentId;
					ClientId = Constants->GameDev.ClientCredentialsId;
					ClientSecret = Constants->GameDev.ClientCredentialsSecret;
					EncryptionKey = Constants->GameDev.EncryptionKey;
					break;
				}
			default:
				{
					ProductId = Constants->Prod.ProductId;
					SandboxId = Constants->Prod.SandboxId;
					DeploymentId = Constants->Prod.DeploymentId;
					ClientId = Constants->Prod.ClientCredentialsId;
					ClientSecret = Constants->Prod.ClientCredentialsSecret;
					EncryptionKey = Constants->Prod.EncryptionKey;
				}
			}

			const FTCHARToUTF8 Utf8ProductId(*ProductId);
			const FTCHARToUTF8 Utf8SandboxId(*SandboxId);
			const FTCHARToUTF8 Utf8ClientId(*ClientId);
			const FTCHARToUTF8 Utf8ClientSecret(*ClientSecret);
			const FTCHARToUTF8 Utf8EncryptionKey(*EncryptionKey);
			const FTCHARToUTF8 Utf8DeploymentId(*DeploymentId);
			//const FTCHARToUTF8 Utf8CacheDirectory(*CacheDirectory);

			EOS_Platform_Options PlatformOptions = {};
			PlatformOptions.ApiVersion = EOS_PLATFORM_OPTIONS_API_LATEST;

			PlatformOptions.ClientCredentials.ClientId = Utf8ClientId.Get();
			PlatformOptions.ClientCredentials.ClientSecret = Utf8ClientSecret.Get();
			PlatformOptions.ProductId = Utf8ProductId.Get();
			PlatformOptions.DeploymentId = Utf8DeploymentId.Get();
			PlatformOptions.SandboxId = Utf8SandboxId.Get();
			PlatformOptions.EncryptionKey = Utf8EncryptionKey.Get();
			// PlatformOptions.CacheDirectory = Utf8CacheDirectory.Get();
			PlatformOptions.bIsServer = EOS_FALSE;
			PlatformOptions.Flags = 0;
			PlatformOptions.Flags |= EOS_PF_DISABLE_OVERLAY;
			PlatformOptions.Reserved = nullptr;
			PlatformOptions.TickBudgetInMilliseconds = 0;
			PlatformOptions.IntegratedPlatformOptionsContainerHandle = nullptr;

			if (FabSettings->Environment == EFabEnvironment::Gamedev)
			{
				static struct FReservedOptions
				{
					int32_t ApiVersion;
					const char* BackendEnvironment;
				}
					ReservedOptions = {1, "GameDev"};
				PlatformOptions.Reserved = &ReservedOptions;
			}

			PlatformHandle = SDKManager->CreatePlatform(PlatformOptions);
		}
		else
		{
			FAB_LOG_ERROR("EOS is not initialized.");
		}
	}

	void Shutdown()
	{
		bIsSignInEnabled = false;
		FirstTicketOnCurrentPlatform = LastLoginTicket + 1;
		PlatformHandle.Reset();

		// Dropped, not settled. A waiter left behind would keep its timeout on Core's ticker, and its
		// caller's completion with it, past this module's end. But at editor exit this runs after
		// the UObjects are purged, and a completion can end at one - a tool's async result - so
		// calling it back here would touch a destroyed object.
		DropWaiters();
	}

	void EOS_CALL ExchangeCodeLoginCompleteCallbackFn(const EOS_Auth_LoginCallbackInfo* Data)
	{
		if (IsFromReplacedPlatform(Data->ClientData))
		{
			FAB_LOG("Ignoring an exchange code login result from a replaced EOS platform.");
			return;
		}

		if (Data->ResultCode == EOS_EResult::EOS_Success)
		{
			if (UndoLoginFromBeforeSignOut(Data))
			{
				return;
			}

			FAB_LOG("User logged in");
			LoggedIn();
			if (IsCurrentSilentLogin(Data->ClientData))
			{
				FinishSilentLogin(IsLoggedIn());
			}
			return;
		}
		else if (Data->ResultCode == EOS_EResult::EOS_Auth_PinGrantCode)
		{
			FAB_LOG_ERROR("Login pin grant code");
		}
		else if (Data->ResultCode == EOS_EResult::EOS_Auth_MFARequired)
		{
			FAB_LOG_ERROR("Login MFA required");
		}
		else if (Data->ResultCode == EOS_EResult::EOS_InvalidUser)
		{
			FAB_LOG_ERROR("Invalid user");
		}
		else if (Data->ResultCode == EOS_EResult::EOS_Auth_AccountFeatureRestricted)
		{
			FAB_LOG_ERROR("Login failed, account is restricted");
		}
		else
		{
			const FString Code = EOS_EResult_ToString(Data->ResultCode);
			FAB_LOG_ERROR("Login failed - error code: %s", *Code);
		}

		// Pin-grant and MFA are continuations rather than outcomes: EOS calls this back again with
		// the real result. Ending the silent login on one would settle its waiters as failed while
		// the login is still running.
		if (EOS_EResult_IsOperationComplete(Data->ResultCode) == EOS_FALSE)
		{
			return;
		}

		if (IsCurrentSilentLogin(Data->ClientData))
		{
			FinishSilentLogin(false);
		}
	}

	void EOS_CALL PersistLoginCompleteCallbackFn(const EOS_Auth_LoginCallbackInfo* Data)
	{
		if (IsFromReplacedPlatform(Data->ClientData))
		{
			FAB_LOG("Ignoring a persist login result from a replaced EOS platform.");
			return;
		}

		if (Data->ResultCode == EOS_EResult::EOS_Success)
		{
			if (UndoLoginFromBeforeSignOut(Data))
			{
				return;
			}

			FAB_LOG("User logged in");
			LoggedIn();
			if (IsCurrentSilentLogin(Data->ClientData))
			{
				FinishSilentLogin(IsLoggedIn());
			}
			return;
		}
		else if (Data->ResultCode == EOS_EResult::EOS_Auth_PinGrantCode)
		{
			FAB_LOG_ERROR("Login pin grant code");
		}
		else if (Data->ResultCode == EOS_EResult::EOS_Auth_MFARequired)
		{
			FAB_LOG_ERROR("Login MFA required");
		}
		else if (Data->ResultCode == EOS_EResult::EOS_InvalidUser)
		{
			FAB_LOG_ERROR("Invalid user");
		}
		else if (Data->ResultCode == EOS_EResult::EOS_Auth_AccountFeatureRestricted)
		{
			FAB_LOG_ERROR("Login failed, account is restricted");
		}
		else
		{
			const FString Code = EOS_EResult_ToString(Data->ResultCode);
			FAB_LOG_ERROR("Login failed - error code: %s", *Code);
		}

		// Pin-grant and MFA are continuations rather than outcomes: EOS calls this back again with
		// the real result. Falling back on one would start a second login while the first is still
		// running.
		if (EOS_EResult_IsOperationComplete(Data->ResultCode) == EOS_FALSE)
		{
			return;
		}

		// Only the silent login still being waited on falls back, and only while nobody is signed in. A
		// stale one - abandoned, or ended by a sign-out - would spend the single-use exchange code, and
		// after an account-portal sign-in a fallback could sign in a second account.
		if (!IsCurrentSilentLogin(Data->ClientData))
		{
			return;
		}

		if (IsLoggedIn())
		{
			FinishSilentLogin(true);
			return;
		}

		// Fallback login using exchange code
		// Sending empty code reads from commandline. The ClientData goes along, so that the
		// fallback's outcome counts as the silent login's. It cannot fail to start: a callback from a
		// platform that has since gone returned above.
		StartExchangeCodeLogin(TEXT(""), Data->ClientData);
	}

	void EOS_CALL AccountPortalLoginCompleteCallbackFn(const EOS_Auth_LoginCallbackInfo* Data)
	{
		if (IsFromReplacedPlatform(Data->ClientData))
		{
			FAB_LOG("Ignoring an account portal login result from a replaced EOS platform.");
			return;
		}

		if (Data->ResultCode == EOS_EResult::EOS_Success)
		{
			if (UndoLoginFromBeforeSignOut(Data))
			{
				return;
			}

			FAB_LOG("User logged in");
			LoggedIn();
			return;
		}
		else if (Data->ResultCode == EOS_EResult::EOS_Auth_PinGrantCode)
		{
			FAB_LOG_ERROR("Login pin grant code");
		}
		else if (Data->ResultCode == EOS_EResult::EOS_Auth_MFARequired)
		{
			FAB_LOG_ERROR("Login MFA required");
		}
		else if (Data->ResultCode == EOS_EResult::EOS_InvalidUser)
		{
			FAB_LOG_ERROR("Invalid user");
		}
		else if (Data->ResultCode == EOS_EResult::EOS_Auth_AccountFeatureRestricted)
		{
			FAB_LOG_ERROR("Login failed, account is restricted");
		}
		else
		{
			const FString Code = EOS_EResult_ToString(Data->ResultCode);
			FAB_LOG_ERROR("Login failed - error code: %s", *Code);
		}
	}

	bool LoginUsingExchangeCode(FString ExchangeCode)
	{
		return StartExchangeCodeLogin(MoveTemp(ExchangeCode), IssueLoginTicket());
	}

	bool LoginUsingPersist()
	{
		// Shared with EnsureLoggedIn, so that a Fab tab opening while a tool call signs in does not
		// start a second chain that spends the same single-use exchange code.
		return StartOrJoinSilentLogin();
	}

	namespace
	{
		bool StartExchangeCodeLogin(FString ExchangeCode, void* ClientData)
		{
			FAB_LOG("Logging in using exchange code");

			if (!PlatformHandle)
			{
				FAB_LOG_ERROR("Invalid EOS platform handle.");
				return false;
			}

			if (ExchangeCode.IsEmpty()) // Read exchange code from commandline if it is not passed in
			{
				FAB_LOG("Reading exchange code from commandline");
				FString AuthType;
				if (FParse::Value(FCommandLine::Get(), TEXT("AUTH_TYPE="), AuthType) && AuthType == TEXT("exchangecode"))
				{
					FParse::Value(FCommandLine::Get(), TEXT("AUTH_PASSWORD="), ExchangeCode);
				}
			}

			EOS_Auth_Credentials Credentials = {0};
			Credentials.ApiVersion = EOS_AUTH_CREDENTIALS_API_LATEST;

			Credentials.Type = EOS_ELoginCredentialType::EOS_LCT_ExchangeCode;
			Credentials.Id = "";

			const FTCHARToUTF8 UTF8Token(*ExchangeCode);
			Credentials.Token = UTF8Token.Get();

			EOS_Auth_LoginOptions LoginOptions = {0};
			LoginOptions.ApiVersion = EOS_AUTH_LOGIN_API_LATEST;
			LoginOptions.Credentials = &Credentials;

			EOS_Auth_Login(GetAuthInterface(), &LoginOptions, ClientData, ExchangeCodeLoginCompleteCallbackFn);

			return true;
		}

		bool StartPersistLogin(void* ClientData)
		{
			FAB_LOG("Logging in using persist");

			if (!PlatformHandle)
			{
				FAB_LOG_ERROR("Invalid EOS platform handle.");
				return false;
			}

			EOS_Auth_Credentials Credentials = {0};
			Credentials.ApiVersion = EOS_AUTH_CREDENTIALS_API_LATEST;

			Credentials.Type = EOS_ELoginCredentialType::EOS_LCT_PersistentAuth;

			EOS_Auth_LoginOptions LoginOptions = {0};
			LoginOptions.ApiVersion = EOS_AUTH_LOGIN_API_LATEST;
			LoginOptions.Credentials = &Credentials;

			EOS_Auth_Login(GetAuthInterface(), &LoginOptions, ClientData, PersistLoginCompleteCallbackFn);

			return true;
		}

	}

	bool LoginUsingAccountPortal()
	{
		FAB_LOG("Logging in using account portal");

		if (!PlatformHandle)
		{
			FAB_LOG_ERROR("Invalid EOS platform handle.");
			return false;
		}

		EOS_Auth_Credentials Credentials = {0};
		Credentials.ApiVersion = EOS_AUTH_CREDENTIALS_API_LATEST;

		Credentials.Type = EOS_ELoginCredentialType::EOS_LCT_AccountPortal;

		EOS_Auth_LoginOptions LoginOptions = {0};
		LoginOptions.ApiVersion = EOS_AUTH_LOGIN_API_LATEST;
		LoginOptions.Credentials = &Credentials;

		EOS_Auth_Login(GetAuthInterface(), &LoginOptions, IssueLoginTicket(), AccountPortalLoginCompleteCallbackFn);

		return true;
	}

	void EOS_CALL DeletePersistentAuthCompleteCallbackFn(const EOS_Auth_DeletePersistentAuthCallbackInfo* Data)
	{
		// Taken back from EOS, which held it since DeletePersistentAuth. Dropping the platform from
		// inside its own callback is safe: the SDK manager defers the release to its next tick.
		const TUniquePtr<FSignOut> SignOut(static_cast<FSignOut*>(Data->ClientData));

		if (Data->ResultCode == EOS_EResult::EOS_Success)
		{
			FAB_LOG("Persistent auth deleted");
		}
		else if (Data->ResultCode == EOS_EResult::EOS_NotFound)
		{
			FAB_LOG("Persistent auth not found - unable to delete");
		}
		else
		{
			FAB_LOG_ERROR("Unable to delete persistent auth");
		}
	}

	void LoggedIn()
	{
		const FString AccessToken = GetAuthToken();
		if (!AccessToken.IsEmpty())
		{
			FFabBrowser::LoggedIn(AccessToken);

			// A session from any login, including an account-portal sign-in, is all a waiter asked for.
			SettleWaiters(true);
		}
	}

	void EnsureLoggedIn(TFunction<void(bool)> OnReady)
	{
		if (IsLoggedIn())
		{
			OnReady(true);
			return;
		}

		if (!PlatformHandle)
		{
			FAB_LOG_ERROR("Cannot sign in to Fab - the EOS platform is not initialized.");
			OnReady(false);
			return;
		}

		const TSharedRef<FLoginWaiter> Waiter = MakeShared<FLoginWaiter>();
		Waiter->OnReady = MoveTemp(OnReady);

		// Each caller keeps its own deadline, the only backstop against waiting forever: EOS owns the
		// callback, and a login that never settles - no persisted credential and no exchange code on
		// the command line - would otherwise leave the tool call hanging with nothing logged. Weak,
		// so that a waiter the login has already settled is not settled a second time.
		const TWeakPtr<FLoginWaiter> WeakWaiter = Waiter;
		Waiter->TimeoutHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda([WeakWaiter](float)
			{
				if (const TSharedPtr<FLoginWaiter> TimedOut = WeakWaiter.Pin())
				{
					SilentLogin.Waiters.Remove(TimedOut.ToSharedRef());

					// Re-read, so that a login landing just before the deadline is not reported as
					// a failure.
					TimedOut->OnReady(IsLoggedIn());
				}
				return false;
			}),
			LoginTimeoutSeconds);

		SilentLogin.Waiters.Add(Waiter);
		StartOrJoinSilentLogin();
	}

	namespace
	{
		/** Deletes the stored credential on the platform the sign-out started on, handing ownership to EOS until the callback. */
		void DeleteStoredCredential(TUniquePtr<FSignOut> SignOut)
		{
			EOS_Auth_DeletePersistentAuthOptions Options = {};
			Options.ApiVersion = EOS_AUTH_DELETEPERSISTENTAUTH_API_LATEST;

			const EOS_HAuth Auth = EOS_Platform_GetAuthInterface(*SignOut->Platform);
			EOS_Auth_DeletePersistentAuth(Auth, &Options, SignOut.Release(), DeletePersistentAuthCompleteCallbackFn);
		}

		/** Logs AccountId out on the current platform, then deletes the stored credential. Needs a platform. */
		void SignOutAccount(EOS_EpicAccountId AccountId)
		{
			TUniquePtr<FSignOut> SignOut = MakeUnique<FSignOut>();
			SignOut->Platform = PlatformHandle;

			if (AccountId == nullptr)
			{
				// Nobody to log out, but a credential from an earlier session may still be stored.
				DeleteStoredCredential(MoveTemp(SignOut));
				return;
			}

			EOS_Auth_LogoutOptions LogoutOptions = {};
			LogoutOptions.ApiVersion = EOS_AUTH_LOGOUT_API_LATEST;
			LogoutOptions.LocalUserId = AccountId;

			EOS_Auth_Logout(GetAuthInterface(), &LogoutOptions, SignOut.Release(), OnLogoutCallbackFn);
		}
	}

	void EOS_CALL OnLogoutCallbackFn(const EOS_Auth_LogoutCallbackInfo* Data)
	{
		TUniquePtr<FSignOut> SignOut(static_cast<FSignOut*>(Data->ClientData));

		if (Data->ResultCode != EOS_EResult::EOS_Success)
		{
			// The stored credential is deleted all the same: it is what outlives the session, and
			// nothing being signed in is the likeliest reason a logout fails.
			FAB_LOG_ERROR("EOS_Auth_Logout failed");
		}

		if (SignOut)
		{
			DeleteStoredCredential(MoveTemp(SignOut));
		}
	}

	void DeletePersistentAuth()
	{
		FAB_LOG("Delete persist auth");

		// A login already in flight must not sign the user back in once this has signed them out.
		FirstTicketSinceSignOut = LastLoginTicket + 1;
		FinishSilentLogin(false);

		if (GetAuthInterface() == nullptr)
		{
			// No platform, so nothing stored is reachable.
			return;
		}

		SignOutAccount(GetLoggedInAccountId());
	}

	EOS_HAuth GetAuthInterface()
	{
		return PlatformHandle ? EOS_Platform_GetAuthInterface(*PlatformHandle) : nullptr;
	}

	bool IsInitialized()
	{
		return PlatformHandle.IsValid();
	}

	bool IsSignInEnabled()
	{
		return bIsSignInEnabled;
	}

	bool HasCustomAuthToken()
	{
		return !GetDefault<UFabSettings>()->CustomAuthToken.IsEmpty();
	}

	bool IsLoggedIn()
	{
		return GetLoggedInAccountId() != nullptr;
	}

	EOS_EpicAccountId GetLoggedInAccountId()
	{
		const EOS_HAuth Auth = GetAuthInterface();
		if (Auth != nullptr && EOS_Auth_GetLoggedInAccountsCount(Auth) > 0)
		{
			return EOS_Auth_GetLoggedInAccountByIndex(Auth, 0);
		}

		return nullptr;
	}

	FString GetAuthToken()
	{
		const EOS_HAuth Auth = GetAuthInterface();
		const EOS_EpicAccountId AccountId = GetLoggedInAccountId();
		if (Auth == nullptr || AccountId == nullptr)
		{
			// Nobody signed in is an ordinary state - every anonymous catalog request asks - so it
			// is answered quietly. The error below is kept for a session whose token cannot be read.
			return FString();
		}

		EOS_Auth_Token* UserAuthToken = nullptr;

		EOS_Auth_CopyUserAuthTokenOptions CopyTokenOptions = {0};
		CopyTokenOptions.ApiVersion = EOS_AUTH_COPYUSERAUTHTOKEN_API_LATEST;

		if (EOS_Auth_CopyUserAuthToken(Auth, &CopyTokenOptions, AccountId, &UserAuthToken) == EOS_EResult::EOS_Success)
		{
			const FString AccessToken = FString(UserAuthToken->AccessToken);
			EOS_Auth_Token_Release(UserAuthToken);
			return AccessToken;
		}
		else
		{
			FAB_LOG_ERROR("User auth token is invalid - unable to get auth token");
			return "";
		}
	}

	FString GetApiAuthToken()
	{
		if (HasCustomAuthToken())
		{
			// The token itself stays out of the log. Which token is in use is the diagnostic; its
			// value is a credential, and a log file travels with crash reports. Verbose because this
			// runs for every API request.
			FAB_LOG_VERBOSE("Returning the custom auth token configured in Fab settings.");
			return GetDefault<UFabSettings>()->CustomAuthToken;
		}

		return GetAuthToken();
	}

	bool CanSendAuthTokenTo(const FString& Url)
	{
		// The EOS token is the user's own Epic credential, so it travels over https only. A custom
		// token is a developer's stand-in for a local backend, which is often plain http, and goes
		// wherever it is configured to.
		return HasCustomAuthToken() || Url.StartsWith(TEXT("https://"));
	}

	FString GetApiAuthTokenForUrl(const FString& Url)
	{
		return CanSendAuthTokenTo(Url) ? GetApiAuthToken() : FString();
	}

	FString GetRefreshToken()
	{
		// Derived handle and account, for the same reason as GetAuthToken.
		const EOS_HAuth Auth = GetAuthInterface();
		const EOS_EpicAccountId AccountId = GetLoggedInAccountId();
		if (Auth == nullptr || AccountId == nullptr)
		{
			return FString();
		}

		EOS_Auth_Token* UserAuthToken = nullptr;

		EOS_Auth_CopyUserAuthTokenOptions CopyTokenOptions = {0};
		CopyTokenOptions.ApiVersion = EOS_AUTH_COPYUSERAUTHTOKEN_API_LATEST;

		if (EOS_Auth_CopyUserAuthToken(Auth, &CopyTokenOptions, AccountId, &UserAuthToken) == EOS_EResult::EOS_Success)
		{
			const FString RefreshToken = FString(UserAuthToken->RefreshToken);
			EOS_Auth_Token_Release(UserAuthToken);
			return RefreshToken;
		}
		else
		{
			FAB_LOG_ERROR("User auth token is invalid - unable to get refresh token");
			return "";
		}
	}
}
