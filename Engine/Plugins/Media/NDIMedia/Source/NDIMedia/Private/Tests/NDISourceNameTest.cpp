// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/StringConv.h"
#include "Engine/Engine.h"
#include "MediaPlayer.h"
#include "Misc/Guid.h"
#include "MediaIOCoreDefinitions.h"
#include "NDIDeviceProvider.h"
#include "NDIMediaAPI.h"
#include "NDIMediaModule.h"
#include "NDIMediaSubsystem.h"
#include "NDISourceName.h"
#include "Tests/NDIMediaTestRuntime.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDISourceNameTest, "System.Plugins.NDIMedia.SourceName.FullName", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDISourceNameTest::RunTest(const FString& Parameters)
{
	using UE::NDIMedia::GetFullSourceName;

	TestEqual(TEXT("A stream name gets this machine"), GetFullSourceName(TEXT("Stream"), TEXT("HOST")), FString(TEXT("HOST (Stream)")));
	TestEqual(TEXT("A stream name with spaces gets this machine"), GetFullSourceName(TEXT("UE NDI Test"), TEXT("HOST")), FString(TEXT("HOST (UE NDI Test)")));
	TestEqual(TEXT("A full name is kept"), GetFullSourceName(TEXT("OTHER (UE NDI Test)"), TEXT("HOST")), FString(TEXT("OTHER (UE NDI Test)")));
	TestEqual(TEXT("A full name whose machine has spaces is kept"), GetFullSourceName(TEXT("MY MAC (Stream)"), TEXT("HOST")), FString(TEXT("MY MAC (Stream)")));
	TestEqual(TEXT("A stream name ending in parentheses reads as a full name"), GetFullSourceName(TEXT("Camera (B)"), TEXT("HOST")), FString(TEXT("Camera (B)")));
	TestEqual(TEXT("localhost names this machine"), GetFullSourceName(TEXT("localhost (Camera (B))"), TEXT("HOST")), FString(TEXT("HOST (Camera (B))")));
	TestEqual(TEXT("localhost is matched in any case"), GetFullSourceName(TEXT("LocalHost (Stream)"), TEXT("HOST")), FString(TEXT("HOST (Stream)")));
	TestEqual(TEXT("The machine name is used whole, domain included"), GetFullSourceName(TEXT("Stream"), TEXT("HOST.EXAMPLE.NET")), FString(TEXT("HOST.EXAMPLE.NET (Stream)")));
	TestEqual(TEXT("An empty name stays empty"), GetFullSourceName(FString(), TEXT("HOST")), FString());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDILocalSourceNameTest, "System.Plugins.NDIMedia.SourceName.LocalName", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDILocalSourceNameTest::RunTest(const FString& Parameters)
{
	using UE::NDIMedia::GetFullSourceName;
	using UE::NDIMedia::GetLocalSourceName;

	TestEqual(TEXT("A source on this machine has a local name"), GetLocalSourceName(TEXT("HOST (Stream)"), TEXT("HOST")), FString(TEXT("localhost (Stream)")));
	TestEqual(TEXT("A machine with spaces is matched whole"), GetLocalSourceName(TEXT("MY MAC (Stream)"), TEXT("MY MAC")), FString(TEXT("localhost (Stream)")));
	TestEqual(TEXT("The machine is matched in any case"), GetLocalSourceName(TEXT("HOST.EXAMPLE.NET (Camera (B))"), TEXT("host.example.net")), FString(TEXT("localhost (Camera (B))")));
	TestEqual(TEXT("The machine is matched whole, domain included"), GetLocalSourceName(TEXT("HOST (Stream)"), TEXT("HOST.EXAMPLE.NET")), FString());
	TestEqual(TEXT("A source on another machine has no local name"), GetLocalSourceName(TEXT("OTHER (Stream)"), TEXT("HOST")), FString());
	TestEqual(TEXT("A stream name has no local name"), GetLocalSourceName(TEXT("UE NDI Test"), TEXT("HOST")), FString());
	TestEqual(TEXT("The local name is the same source"), GetFullSourceName(GetLocalSourceName(TEXT("HOST (Camera (B))"), TEXT("HOST")), TEXT("HOST")), FString(TEXT("HOST (Camera (B))")));

	return true;
}

namespace UE::NDIMedia::SourceName::Tests
{
	constexpr float TimeoutSeconds = 10.0f;

	UNDIMediaSubsystem* GetSubsystem()
	{
		return GEngine ? GEngine->GetEngineSubsystem<UNDIMediaSubsystem>() : nullptr;
	}

	TSharedPtr<FNDIDeviceProvider> GetDeviceProvider()
	{
		const FNDIMediaModule* Module = FNDIMediaModule::Get();
		return Module ? Module->GetDeviceProvider() : nullptr;
	}

	TArray<FMediaIODevice> GetDevices()
	{
		const TSharedPtr<FNDIDeviceProvider> DeviceProvider = GetDeviceProvider();
		return DeviceProvider ? DeviceProvider->GetDevices() : TArray<FMediaIODevice>();
	}

	const FMediaIODevice* FindDevice(const TArray<FMediaIODevice>& InDevices, const FString& InName)
	{
		const FName Name(*InName);
		return InDevices.FindByPredicate([&Name](const FMediaIODevice& InDevice) { return InDevice.DeviceName == Name; });
	}

	/** In-process NDI senders and media players, torn down even if the test times out. */
	struct FLocalSenders
	{
		~FLocalSenders()
		{
			for (const TStrongObjectPtr<UMediaPlayer>& MediaPlayer : MediaPlayers)
			{
				MediaPlayer->Close();
			}

			for (NDIlib_send_instance_t Sender : Senders)
			{
				NdiLib->Lib->send_destroy(Sender);
			}
		}

		/** Creates a sender, which the runtime names "MACHINE (InStreamName)". */
		bool AddSender(const FString& InStreamName)
		{
			const FTCHARToUTF8 StreamNameUtf8(*InStreamName);

			NDIlib_send_create_t SendSettings;
			SendSettings.p_ndi_name = StreamNameUtf8.Get();
			SendSettings.clock_video = false;
			SendSettings.clock_audio = false;

			NDIlib_send_instance_t Sender = NdiLib->Lib->send_create(&SendSettings);
			if (!Sender)
			{
				return false;
			}
			Senders.Add(Sender);
			return true;
		}

		TSharedPtr<FNDIMediaRuntimeLibrary> NdiLib;
		TArray<NDIlib_send_instance_t> Senders;
		TArray<TStrongObjectPtr<UMediaPlayer>> MediaPlayers;
	};

	FString MakeStreamName()
	{
		return FString::Printf(TEXT("UE NDIMedia Source Name Test %s"), *FGuid::NewGuid().ToString());
	}

	FString MakeLocalName(const FString& InStreamName)
	{
		return FString::Printf(TEXT("localhost (%s)"), *InStreamName);
	}

	void TestTooltips(FAutomationTestBase& InTest, const FNDIDeviceProvider& InDeviceProvider, const FMediaIODevice& InLocalDevice, const FMediaIODevice& InFullDevice)
	{
#if WITH_EDITOR
		InTest.TestTrue(TEXT("A local name's tooltip gives the source's full name"), InDeviceProvider.GetDeviceTooltip(InLocalDevice).ToString().Contains(InFullDevice.DeviceName.ToString()));
		InTest.TestTrue(TEXT("A full name has no tooltip of its own"), InDeviceProvider.GetDeviceTooltip(InFullDevice).IsEmpty());
#endif
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDISourceNameMachineNameTest, "System.Plugins.NDIMedia.SourceName.MachineName", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDISourceNameMachineNameTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::SourceName::Tests;

	FLocalSenders Local;
	Local.NdiLib = UE::NDIMedia::Tests::GetLoadedRuntimeOrSkip(*this);
	if (!Local.NdiLib)
	{
		return true;
	}

	const FString StreamName = MakeStreamName();
	if (!Local.AddSender(StreamName))
	{
		AddError(TEXT("The NDI runtime did not create a sender."));
		return false;
	}

	const NDIlib_source_t* Source = Local.NdiLib->Lib->send_get_source_name(Local.Senders[0]);
	if (!Source)
	{
		AddError(TEXT("The NDI runtime did not name the sender."));
		return false;
	}

	TestEqual(TEXT("A stream on this machine gets the name the runtime gives its sender"), UE::NDIMedia::GetFullSourceName(StreamName), FString(UTF8_TO_TCHAR(Source->p_ndi_name)));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDISourceNameLocalPlayerTest, "System.Plugins.NDIMedia.SourceName.LocalPlayer", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDISourceNameLocalPlayerTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::SourceName::Tests;

	if (!GetSubsystem())
	{
		AddError(TEXT("The NDI Media subsystem does not exist."));
		return false;
	}

	const TSharedRef<FLocalSenders> Local = MakeShared<FLocalSenders>();
	Local->NdiLib = UE::NDIMedia::Tests::GetLoadedRuntimeOrSkip(*this);
	if (!Local->NdiLib)
	{
		return true;
	}

	const FString StreamName = MakeStreamName();
	if (!Local->AddSender(StreamName))
	{
		AddError(TEXT("The NDI runtime did not create a sender."));
		return false;
	}

	// Neither URL has the machine name the runtime adds to the sender's name.
	for (const FString& LocalName : { StreamName, MakeLocalName(StreamName) })
	{
		TStrongObjectPtr<UMediaPlayer>& MediaPlayer = Local->MediaPlayers.Emplace_GetRef(NewObject<UMediaPlayer>(GetTransientPackage()));
		if (!TestTrue(FString::Printf(TEXT("Player opens \"%s\""), *LocalName), MediaPlayer->OpenUrl(TEXT("ndi://") + LocalName)))
		{
			return false;
		}
	}

	// Sending to the sender only succeeds once a player's receiver has connected to it.
	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[Local]()
		{
			UNDIMediaSubsystem* Subsystem = GetSubsystem();
			if (!Subsystem)
			{
				return false;
			}

			bool bAllConnected = true;
			for (const TStrongObjectPtr<UMediaPlayer>& MediaPlayer : Local->MediaPlayers)
			{
				bAllConnected &= Subsystem->SendMetadataToSender(MediaPlayer.Get(), TEXT("<ue_ndimedia_test_source_name/>"));
			}
			return bAllConnected;
		},
		[this]()
		{
			AddError(TEXT("Timed out waiting for the players to connect to the sender on this machine."));
			return true;
		},
		TimeoutSeconds));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDISourceNameDeviceListTest, "System.Plugins.NDIMedia.SourceName.DeviceList", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDISourceNameDeviceListTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::SourceName::Tests;

	if (!GetDeviceProvider())
	{
		AddError(TEXT("The NDI device provider does not exist."));
		return false;
	}

	const TSharedRef<FLocalSenders> Local = MakeShared<FLocalSenders>();
	Local->NdiLib = UE::NDIMedia::Tests::GetLoadedRuntimeOrSkip(*this);
	if (!Local->NdiLib)
	{
		return true;
	}

	const FString StreamName = MakeStreamName();
	if (!Local->AddSender(StreamName))
	{
		AddError(TEXT("The NDI runtime did not create a sender."));
		return false;
	}

	// The device list offers each sender on this machine a second time, by its local name. The command captures Local, which
	// keeps the sender alive until the test is done.
	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[this, Local, StreamName]()
		{
			const TSharedPtr<FNDIDeviceProvider> DeviceProvider = GetDeviceProvider();
			if (!DeviceProvider)
			{
				return false;
			}

			const TArray<FMediaIODevice> Devices = DeviceProvider->GetDevices();
			const FMediaIODevice* LocalDevice = FindDevice(Devices, MakeLocalName(StreamName));
			const FMediaIODevice* FullDevice = FindDevice(Devices, UE::NDIMedia::GetFullSourceName(StreamName));
			if (!LocalDevice || !FullDevice)
			{
				return false;
			}

			bool bLocalNamesLast = true;
			bool bIdentifiedByPlace = true;
			bool bLocalNameSeen = false;
			for (int32 Index = 0; Index < Devices.Num(); ++Index)
			{
				const bool bLocalName = Devices[Index].DeviceName.ToString().StartsWith(TEXT("localhost ("));
				bLocalNamesLast &= bLocalName || !bLocalNameSeen;
				bIdentifiedByPlace &= Devices[Index].DeviceIdentifier == Index;
				bLocalNameSeen |= bLocalName;
			}
			TestTrue(TEXT("Local names come after every discovered source"), bLocalNamesLast);
			TestTrue(TEXT("Sources are identified by their place in the list"), bIdentifiedByPlace);

			// A saved source is matched by name, since its place in the list changes as other sources come and go.
			FMediaIODevice SavedDevice;
			SavedDevice.DeviceName = LocalDevice->DeviceName;
			SavedDevice.DeviceIdentifier = Devices.Num();
			const FMediaIODevice* ListedDevice = DeviceProvider->FindListedDevice(SavedDevice, Devices);
			TestTrue(TEXT("A saved source is found by its name, whatever its identifier"), ListedDevice && ListedDevice->DeviceName == LocalDevice->DeviceName);

			FMediaIODevice MissingDevice;
			MissingDevice.DeviceName = *MakeLocalName(MakeStreamName());
			MissingDevice.DeviceIdentifier = LocalDevice->DeviceIdentifier;
			TestNull(TEXT("A saved source that isn't listed isn't matched by its identifier"), DeviceProvider->FindListedDevice(MissingDevice, Devices));

			TestTooltips(*this, *DeviceProvider, *LocalDevice, *FullDevice);
			return true;
		},
		[this]()
		{
			AddError(TEXT("Timed out waiting for the device list to offer the sender by its full and local names."));
			return true;
		},
		TimeoutSeconds));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
