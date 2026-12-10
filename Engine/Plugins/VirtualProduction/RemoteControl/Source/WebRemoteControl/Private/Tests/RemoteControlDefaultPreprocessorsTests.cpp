// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RemoteControlDefaultPreprocessors.h"
#include "Misc/AutomationTest.h"
#include "SocketSubsystem.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRemoteControlForwardedAddressTest, "Plugins.RemoteControl.WebRemoteControl.ForwardedAddress", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRemoteControlForwardedAddressTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<URemoteControlSettings> Settings(NewObject<URemoteControlSettings>());
	Settings->AllowlistedClients.Empty();
	Settings->AllowClient(TEXT("198.51.100.7"));

	struct FForwardedAddressCase
	{
		TArray<FString> FieldLineValues;
		const TCHAR* ExpectedAddress;
		bool bExpectedAllowed;
	};
	const FForwardedAddressCase Cases[] = {
		{{TEXT("203.0.113.9, 198.51.100.7")}, TEXT("198.51.100.7"), true},
		{{TEXT("198.51.100.7, 203.0.113.9")}, TEXT("203.0.113.9"), false},
		{{TEXT("198.51.100.7"), TEXT("203.0.113.9")}, TEXT("203.0.113.9"), false},
		{{TEXT("203.0.113.9"), TEXT(" \t198.51.100.7, ,\t")}, TEXT("198.51.100.7"), true},
		{{TEXT("198.51.100.7"), TEXT(" ,\t")}, TEXT("198.51.100.7"), true},
		{{TEXT("198.51.100.7,")}, TEXT("198.51.100.7"), true},
		{{TEXT("")}, nullptr, false},
	};

	for (const FForwardedAddressCase& TestCase : Cases)
	{
		FString Address;
		const bool bFound = UE::WebRemoteControl::TryGetLastForwardedAddress(TestCase.FieldLineValues, Address);
		TestEqual(TEXT("Forwarded address presence"), bFound, TestCase.ExpectedAddress != nullptr);
		if (bFound && TestCase.ExpectedAddress)
		{
			TestEqual(TEXT("Final forwarded address"), Address, FString(TestCase.ExpectedAddress));
			TestEqual(TEXT("Final forwarded address allowlist decision"), Settings->IsClientAllowed(Address), TestCase.bExpectedAllowed);
		}
	}

	URemoteControlSettings* DefaultSettings = GetMutableDefault<URemoteControlSettings>();
	TGuardValue<bool> RestrictAccessGuard(DefaultSettings->bRestrictServerAccess, true);
	TGuardValue<bool> EnforcePassphraseGuard(DefaultSettings->bEnforcePassphraseForRemoteClients, true);
	TGuardValue<TSet<FRCNetworkAddressRange>> AllowedClientsGuard(DefaultSettings->AllowlistedClients, TSet<FRCNetworkAddressRange>{});
	TGuardValue<TArray<FRCPassphrase>> PassphrasesGuard(DefaultSettings->Passphrases, TArray<FRCPassphrase>{});
	DefaultSettings->AllowClient(TEXT("198.51.100.7"));
	DefaultSettings->Passphrases.AddDefaulted();

	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (SocketSubsystem == nullptr)
	{
		AddError(TEXT("Socket subsystem is unavailable"));
		return false;
	}

	FHttpServerRequest Request;
	Request.PeerAddress = SocketSubsystem->CreateInternetAddr();
	Request.PeerAddress->SetIp(0x7F000001);
	AddExpectedError(TEXT("Remote passphrase enforcement is enabled but no passphrase was specified!"), EAutomationExpectedErrorFlags::Contains, 2);
	for (const FForwardedAddressCase& TestCase : Cases)
	{
		if (TestCase.ExpectedAddress)
		{
			Request.Headers.FindOrAdd(WebRemoteControlInternalUtils::ForwardedIPHeader) = TestCase.FieldLineValues;
			const UE::WebRemoteControl::FPreprocessorResult Result = UE::WebRemoteControl::RemotePassphraseEnforcementPreprocessor(Request);
			TestEqual(TEXT("Final forwarded address preprocessor decision"), Result.Result == UE::WebRemoteControl::EPreprocessorResult::RequestPassthrough, TestCase.bExpectedAllowed);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRemoteControlOriginFieldLinesTest, "Plugins.RemoteControl.WebRemoteControl.OriginFieldLines", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRemoteControlOriginFieldLinesTest::RunTest(const FString& Parameters)
{
	URemoteControlSettings* Settings = GetMutableDefault<URemoteControlSettings>();
	TGuardValue<bool> RestrictAccessGuard(Settings->bRestrictServerAccess, true);
	TGuardValue<FString> AllowedOriginGuard(Settings->AllowedOrigin, TEXT("example.test"));

	struct FOriginCase
	{
		TArray<FString> FieldLineValues;
		bool bExpectedAllowed;
	};
	const FOriginCase Cases[] = {
		{{}, true},
		{{TEXT("https://example.test")}, true},
		{{TEXT("https://other.test")}, false},
		{{TEXT("")}, false},
		{{TEXT(" \t")}, false},
		{{TEXT(""), TEXT("https://example.test")}, false},
		{{TEXT("https://example.test"), TEXT("")}, false},
		{{TEXT("https://example.test"), TEXT("https://example.test")}, false},
		{{TEXT("https://example.test, https://other.test")}, false},
		{{TEXT("https://example.test https://other.test")}, false},
		{{TEXT("https://example.test\thttps://other.test")}, false},
	};

	AddExpectedError(TEXT("Invalid Origin header"), EAutomationExpectedErrorFlags::Contains, 9);
	AddExpectedError(TEXT("does not respect the allowed origin"), EAutomationExpectedErrorFlags::Contains, 1);
	for (const FOriginCase& TestCase : Cases)
	{
		FHttpServerRequest Request;
		if (!TestCase.FieldLineValues.IsEmpty())
		{
			Request.Headers.Add(WebRemoteControlInternalUtils::OriginHeader, TestCase.FieldLineValues);
		}
		const UE::WebRemoteControl::FPreprocessorResult Result = UE::WebRemoteControl::IPValidationPreprocessor(Request);
		TestEqual(TEXT("Origin field-line decision"), Result.Result == UE::WebRemoteControl::EPreprocessorResult::RequestPassthrough, TestCase.bExpectedAllowed);
	}
	Settings->AllowedOrigin = TEXT("*");
	FHttpServerRequest WildcardRequest;
	WildcardRequest.Headers.Add(WebRemoteControlInternalUtils::OriginHeader, {TEXT("")});
	const UE::WebRemoteControl::FPreprocessorResult WildcardResult = UE::WebRemoteControl::IPValidationPreprocessor(WildcardRequest);
	TestEqual(TEXT("Malformed origin with wildcard allowlist"), WildcardResult.Result == UE::WebRemoteControl::EPreprocessorResult::RequestHandled, true);

	return true;
}
