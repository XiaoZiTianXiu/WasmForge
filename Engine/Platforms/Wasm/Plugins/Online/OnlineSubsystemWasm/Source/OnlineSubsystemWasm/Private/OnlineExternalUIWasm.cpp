// Copyright Epic Games, Inc. All Rights Reserved.

#include "OnlineExternalUIWasm.h"
#include "OnlineSubsystemWasm.h"
#include "OnlineIdentityWasm.h"
#include "Bridge/OnlineAuthBridgeWasm.h"

FOnlineExternalUIWasm::FOnlineExternalUIWasm(FOnlineSubsystemWasm* InSubsystem)
	: WasmSubsystem(InSubsystem)
{
}

FOnlineExternalUIWasm::~FOnlineExternalUIWasm()
{
	if (bWebUrlOpen)
	{
		wasm_auth_close_web_url();
		bWebUrlOpen = false;
	}
}

bool FOnlineExternalUIWasm::ShowLoginUI(const int ControllerIndex, bool bShowOnlineOnly, bool bShowSkipButton, const FOnLoginUIClosedDelegate& Delegate)
{
	(void)bShowOnlineOnly;
	(void)bShowSkipButton;

	FOnlineIdentityWasmPtr Identity = WasmSubsystem->GetWasmIdentity();
	if (!Identity.IsValid())
	{
		Delegate.ExecuteIfBound(nullptr, ControllerIndex, FOnlineError(EOnlineErrorResult::MissingInterface));
		return false;
	}

	TriggerOnExternalUIChangeDelegates(true);

	TWeakPtr<FOnlineExternalUIWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	const bool bStarted = Identity->StartInteractiveLoginUI(
		ControllerIndex,
		[WeakThis, ControllerIndex, Delegate](FUniqueNetIdPtr SignedInUserId, const FOnlineError& Error)
		{
			if (TSharedPtr<FOnlineExternalUIWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnExternalUIChangeDelegates(false);
			}
			Delegate.ExecuteIfBound(SignedInUserId, ControllerIndex, Error);
		});

	if (!bStarted)
	{
		TriggerOnExternalUIChangeDelegates(false);
	}
	return bStarted;
}

bool FOnlineExternalUIWasm::ShowAccountCreationUI(const int ControllerIndex, const FOnAccountCreationUIClosedDelegate& Delegate)
{
	WasmSubsystem->ExecuteNextTick([ControllerIndex, Delegate]()
	{
		Delegate.ExecuteIfBound(ControllerIndex, FOnlineAccountCredentials(), FOnlineError(EOnlineErrorResult::NotImplemented));
	});
	return false;
}

bool FOnlineExternalUIWasm::ShowFriendsUI(int32 LocalUserNum)
{
	(void)LocalUserNum;
	return false;
}

bool FOnlineExternalUIWasm::ShowInviteUI(int32 LocalUserNum, FName SessionName)
{
	(void)LocalUserNum;
	(void)SessionName;
	return false;
}

bool FOnlineExternalUIWasm::ShowAchievementsUI(int32 LocalUserNum)
{
	(void)LocalUserNum;
	return false;
}

bool FOnlineExternalUIWasm::ShowLeaderboardUI(const FString& LeaderboardName)
{
	(void)LeaderboardName;
	return false;
}

bool FOnlineExternalUIWasm::ShowWebURL(const FString& Url, const FShowWebUrlParams& ShowParams, const FOnShowWebUrlClosedDelegate& Delegate)
{
	(void)ShowParams;
	if (Url.IsEmpty())
	{
		return false;
	}

	if (bWebUrlOpen)
	{
		CloseWebURL();
	}

	if (wasm_auth_open_web_url(TCHAR_TO_UTF8(*Url)) == 0)
	{
		return false;
	}

	bWebUrlOpen = true;
	ActiveWebUrl = Url;
	ActiveWebUrlClosedDelegate = Delegate;
	TriggerOnExternalUIChangeDelegates(true);
	return true;
}

bool FOnlineExternalUIWasm::CloseWebURL()
{
	if (!bWebUrlOpen)
	{
		return false;
	}

	wasm_auth_close_web_url();
	bWebUrlOpen = false;
	const FString FinalUrl = MoveTemp(ActiveWebUrl);
	FOnShowWebUrlClosedDelegate ClosedDelegate = MoveTemp(ActiveWebUrlClosedDelegate);
	ActiveWebUrl.Empty();
	ActiveWebUrlClosedDelegate.Unbind();

	TriggerOnExternalUIChangeDelegates(false);
	ClosedDelegate.ExecuteIfBound(FinalUrl);
	return true;
}

bool FOnlineExternalUIWasm::ShowProfileUI(const FUniqueNetId& Requestor, const FUniqueNetId& Requestee, const FOnProfileUIClosedDelegate& Delegate)
{
	(void)Requestor;
	(void)Requestee;
	WasmSubsystem->ExecuteNextTick([Delegate]()
	{
		Delegate.ExecuteIfBound();
	});
	return false;
}

bool FOnlineExternalUIWasm::ShowAccountUpgradeUI(const FUniqueNetId& UniqueId)
{
	(void)UniqueId;
	return false;
}

bool FOnlineExternalUIWasm::ShowStoreUI(int32 LocalUserNum, const FShowStoreParams& ShowParams, const FOnShowStoreUIClosedDelegate& Delegate)
{
	(void)LocalUserNum;
	(void)ShowParams;
	WasmSubsystem->ExecuteNextTick([Delegate]()
	{
		Delegate.ExecuteIfBound(false);
	});
	return false;
}

bool FOnlineExternalUIWasm::ShowSendMessageUI(int32 LocalUserNum, const FShowSendMessageParams& ShowParams, const FOnShowSendMessageUIClosedDelegate& Delegate)
{
	(void)LocalUserNum;
	(void)ShowParams;
	WasmSubsystem->ExecuteNextTick([Delegate]()
	{
		Delegate.ExecuteIfBound(false);
	});
	return false;
}

void FOnlineExternalUIWasm::Tick(float DeltaTime)
{
	(void)DeltaTime;
	if (bWebUrlOpen && wasm_auth_is_web_url_open() == 0)
	{
		bWebUrlOpen = false;
		const FString FinalUrl = MoveTemp(ActiveWebUrl);
		FOnShowWebUrlClosedDelegate ClosedDelegate = MoveTemp(ActiveWebUrlClosedDelegate);
		ActiveWebUrl.Empty();
		ActiveWebUrlClosedDelegate.Unbind();

		TriggerOnExternalUIChangeDelegates(false);
		ClosedDelegate.ExecuteIfBound(FinalUrl);
	}
}
