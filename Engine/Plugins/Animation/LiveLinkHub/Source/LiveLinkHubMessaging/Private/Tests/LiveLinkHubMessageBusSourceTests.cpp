// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Features/IModularFeatures.h"
#include "ILiveLinkClient.h"
#include "IMessageContext.h"
#include "LiveLinkHubMessageBusSource.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::LiveLinkHub::Tests::Private
{
	/** Exposes the protected source API so tests can drive the connect and shutdown paths directly. */
	class FTestLiveLinkHubMessageBusSource : public FLiveLinkHubMessageBusSource
	{
	public:
		using FLiveLinkHubMessageBusSource::FLiveLinkHubMessageBusSource;
		using FLiveLinkHubMessageBusSource::ReceiveClient;
		using FLiveLinkHubMessageBusSource::RequestSourceShutdown;
		using FLiveLinkHubMessageBusSource::SendConnectMessage;

		bool HasMessageEndpoint() const
		{
			return MessageEndpoint.IsValid();
		}
	};

	// Discovery protocol V1 gives the source its own control channel, whose endpoint stays null when the source endpoint never builds.
	constexpr int32 DiscoveryProtocolV1 = 1;

	TSharedRef<FTestLiveLinkHubMessageBusSource> MakeTestSource()
	{
		return MakeShared<FTestLiveLinkHubMessageBusSource>(FText::FromString(TEXT("TestProvider")), FText::FromString(TEXT("TestMachine")), FMessageAddress::NewAddress(), 0.0, DiscoveryProtocolV1);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLiveLinkHubMessageBusSourceSendConnectWithoutEndpointTest, "LiveLinkHub.MessageBusSource.SendConnectWithoutEndpoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLiveLinkHubMessageBusSourceSendConnectWithoutEndpointTest::RunTest(const FString& Parameters)
{
	using namespace UE::LiveLinkHub::Tests::Private;

	// Matches a source created after the default message bus was released on exit: valid provider address, no endpoint.
	TSharedRef<FTestLiveLinkHubMessageBusSource> Source = MakeTestSource();
	if (!TestFalse(TEXT("Source starts without a message endpoint"), Source->HasMessageEndpoint()))
	{
		return false;
	}

	Source->SendConnectMessage();
	TestFalse(TEXT("Source is not valid after a skipped connect"), Source->IsSourceStillValid());
	TestTrue(TEXT("Source shuts down without a message endpoint"), Source->RequestSourceShutdown());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLiveLinkHubMessageBusSourceSendConnectAfterShutdownTest, "LiveLinkHub.MessageBusSource.SendConnectAfterShutdown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLiveLinkHubMessageBusSourceSendConnectAfterShutdownTest::RunTest(const FString& Parameters)
{
	using namespace UE::LiveLinkHub::Tests::Private;

	IModularFeatures& ModularFeatures = IModularFeatures::Get();
	if (!ModularFeatures.IsModularFeatureAvailable(ILiveLinkClient::ModularFeatureName))
	{
		AddError(TEXT("No LiveLink client is available"));
		return false;
	}
	ILiveLinkClient* Client = &ModularFeatures.GetModularFeature<ILiveLinkClient>(ILiveLinkClient::ModularFeatureName);

	// The source is initialized against the client without being added to it, so the client never ticks or owns it.
	TSharedRef<FTestLiveLinkHubMessageBusSource> Source = MakeTestSource();
	Source->ReceiveClient(Client, FGuid::NewGuid());
	if (!TestTrue(TEXT("Source builds a message endpoint while the message bus is alive"), Source->HasMessageEndpoint()))
	{
		Source->RequestSourceShutdown();
		return false;
	}

	// Shutdown resets the endpoint, so a late connect attempt (ie. from Update's discovery branch) must not touch it.
	TestTrue(TEXT("Source shuts down"), Source->RequestSourceShutdown());
	TestFalse(TEXT("Source endpoint is released by shutdown"), Source->HasMessageEndpoint());

	Source->SendConnectMessage();

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
