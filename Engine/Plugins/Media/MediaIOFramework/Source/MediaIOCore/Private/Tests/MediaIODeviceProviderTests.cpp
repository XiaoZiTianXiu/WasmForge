// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "IMediaIOCoreDeviceProvider.h"

namespace UE::MediaIOTests
{
	inline FMediaIODevice MakeDevice(const TCHAR* InName, int32 InIdentifier)
	{
		FMediaIODevice Device;
		Device.DeviceName = InName;
		Device.DeviceIdentifier = InIdentifier;
		return Device;
	}

	/** A provider without devices, keeping the default device matching. */
	class FTestDeviceProvider : public IMediaIOCoreDeviceProvider
	{
	public:
		virtual FName GetFName() override { return TEXT("Test"); }
		virtual TArray<FMediaIOConnection> GetConnections() const override { return {}; }
		virtual TArray<FMediaIOConfiguration> GetConfigurations() const override { return {}; }
		virtual TArray<FMediaIOConfiguration> GetConfigurations(bool bAllowInput, bool bAllowOutput) const override { return {}; }
		virtual TArray<FMediaIODevice> GetDevices() const override { return {}; }
		virtual TArray<FMediaIOMode> GetModes(const FMediaIODevice& InDevice, bool bInOutput) const override { return {}; }
		virtual TArray<FMediaIOInputConfiguration> GetInputConfigurations() const override { return {}; }
		virtual TArray<FMediaIOOutputConfiguration> GetOutputConfigurations() const override { return {}; }
		virtual TArray<FMediaIOVideoTimecodeConfiguration> GetTimecodeConfigurations() const override { return {}; }
		virtual FMediaIOConfiguration GetDefaultConfiguration() const override { return {}; }
		virtual FMediaIOMode GetDefaultMode() const override { return {}; }
		virtual FMediaIOInputConfiguration GetDefaultInputConfiguration() const override { return {}; }
		virtual FMediaIOOutputConfiguration GetDefaultOutputConfiguration() const override { return {}; }
		virtual FMediaIOVideoTimecodeConfiguration GetDefaultTimecodeConfiguration() const override { return {}; }
	};

	/** A provider whose devices are the same when their names are, as for a provider that numbers devices as it finds them. */
	class FTestNamedDeviceProvider : public FTestDeviceProvider
	{
	public:
		virtual bool IsSameDevice(const FMediaIODevice& InDevice, const FMediaIODevice& InOtherDevice) const override
		{
			return InDevice.DeviceName == InOtherDevice.DeviceName;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaIODeviceProviderDefaultMatchingTest, "Plugins.MediaIO.DeviceProvider.DefaultMatching",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMediaIODeviceProviderDefaultMatchingTest::RunTest(const FString&)
{
	using UE::MediaIOTests::MakeDevice;

	const UE::MediaIOTests::FTestDeviceProvider Provider;
	const TArray<FMediaIODevice> ListedDevices = { MakeDevice(TEXT("Card A"), 1), MakeDevice(TEXT("Card B"), 2) };

	TestTrue(TEXT("devices with the same identifier are the same"), Provider.IsSameDevice(MakeDevice(TEXT("Card A"), 2), MakeDevice(TEXT("Card B"), 2)));
	TestFalse(TEXT("devices with different identifiers are not the same"), Provider.IsSameDevice(MakeDevice(TEXT("Card A"), 1), MakeDevice(TEXT("Card A"), 2)));

	const FMediaIODevice* Found = Provider.FindListedDevice(MakeDevice(TEXT("Saved"), 2), ListedDevices);
	TestTrue(TEXT("the listed device with the saved identifier is found"), Found && Found->DeviceName == FName(TEXT("Card B")));
	TestNull(TEXT("an identifier that is not listed is not found"), Provider.FindListedDevice(MakeDevice(TEXT("Card A"), 3), ListedDevices));

	TestEqual(TEXT("an unused identifier below the listed ones"), UE::MediaIOTests::FTestDeviceProvider::GetUnusedDeviceIdentifier(ListedDevices), 0);
	TestEqual(TEXT("the smallest unused identifier"), UE::MediaIOTests::FTestDeviceProvider::GetUnusedDeviceIdentifier({ MakeDevice(TEXT("A"), 0), MakeDevice(TEXT("B"), 2) }), 1);
	TestEqual(TEXT("an unused identifier with no devices"), UE::MediaIOTests::FTestDeviceProvider::GetUnusedDeviceIdentifier({}), 0);

#if WITH_EDITOR
	TestTrue(TEXT("no device tooltip by default"), Provider.GetDeviceTooltip(MakeDevice(TEXT("Card A"), 1)).IsEmpty());
#endif

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaIODeviceProviderCustomMatchingTest, "Plugins.MediaIO.DeviceProvider.CustomMatching",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMediaIODeviceProviderCustomMatchingTest::RunTest(const FString&)
{
	using UE::MediaIOTests::MakeDevice;

	// The saved device's identifier now belongs to another device, and the saved device has another identifier.
	const UE::MediaIOTests::FTestNamedDeviceProvider Provider;
	const TArray<FMediaIODevice> ListedDevices = { MakeDevice(TEXT("Source B"), 0), MakeDevice(TEXT("Source A"), 1) };

	const FMediaIODevice* Found = Provider.FindListedDevice(MakeDevice(TEXT("Source A"), 0), ListedDevices);
	TestTrue(TEXT("the provider's rule finds the saved device"), Found && Found->DeviceName == FName(TEXT("Source A")));
	TestTrue(TEXT("the found device has its listed identifier"), Found && Found->DeviceIdentifier == 1);

	// A saved device that is gone, whose identifier now belongs to another device.
	TestNull(TEXT("a saved device that is gone is not found"), Provider.FindListedDevice(MakeDevice(TEXT("Source C"), 0), ListedDevices));
	TestEqual(TEXT("an identifier for the gone device that no listed device has"), UE::MediaIOTests::FTestDeviceProvider::GetUnusedDeviceIdentifier(ListedDevices), 2);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
