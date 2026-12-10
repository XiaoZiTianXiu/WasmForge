// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioThread.h"
#include "Misc/ScopedCVar.h"

namespace AudioDeviceAzimuthTest
{
	// The angle from forward is the unsigned angle from straight ahead (0 to 180), and counts elevation.
	// The azimuth is the horizontal bearing, clockwise from straight ahead: 0 front, 90 right, 180 behind,
	// 270 left, and ignores elevation. The axis cases are the ones that matter for the azimuth: their other
	// component is exactly zero.
	struct FCase
	{
		const TCHAR* Name;
		FVector SoundLocation;
		float ExpectedAngleFromForward;
		float ExpectedAzimuth;

		// What au.UseLegacyAzimuth=1 gives where it differs from the expected values above. Unset means it agrees.
		TOptional<float> LegacyAngleFromForward;
		TOptional<float> LegacyAzimuth;
	};

	// The legacy results differ in exactly the cases it got wrong: the azimuth of a source exactly to the left or
	// behind, and of a source with no horizontal direction (at the listener, or directly above or below), which
	// it put to the right. At the listener it also put the angle from forward to the side.
	const FCase Cases[] =
	{
		{ TEXT("Front"),           FVector( 1000.0,     0.0,     0.0),   0.0f,   0.0f },
		{ TEXT("FrontRight"),      FVector( 1000.0,  1000.0,     0.0),  45.0f,  45.0f },
		{ TEXT("Right"),           FVector(    0.0,  1000.0,     0.0),  90.0f,  90.0f },
		{ TEXT("BackRight"),       FVector(-1000.0,  1000.0,     0.0), 135.0f, 135.0f },
		{ TEXT("Back"),            FVector(-1000.0,     0.0,     0.0), 180.0f, 180.0f, {}, 0.0f },
		{ TEXT("BackLeft"),        FVector(-1000.0, -1000.0,     0.0), 135.0f, 225.0f },
		{ TEXT("Left"),            FVector(    0.0, -1000.0,     0.0),  90.0f, 270.0f, {}, 90.0f },
		{ TEXT("FrontLeft"),       FVector( 1000.0, -1000.0,     0.0),  45.0f, 315.0f },
		// Elevated sources. Only the angle from forward sees the elevation: the azimuth is the bearing
		// of the horizontal part, which is none at all for a source directly above or below.
		{ TEXT("Above"),           FVector(    0.0,     0.0,  1000.0),  90.0f,   0.0f, {}, 90.0f },
		{ TEXT("Below"),           FVector(    0.0,     0.0, -1000.0),  90.0f,   0.0f, {}, 90.0f },
		{ TEXT("FrontAbove"),      FVector( 1000.0,     0.0,  1000.0),  45.0f,   0.0f },
		{ TEXT("BackBelow"),       FVector(-1000.0,     0.0, -1000.0), 135.0f, 180.0f, {}, 0.0f },
		{ TEXT("RightAbove"),      FVector(    0.0,  1000.0,  1000.0),  90.0f,  90.0f },
		{ TEXT("LeftBelow"),       FVector(    0.0, -1000.0, -1000.0),  90.0f, 270.0f, {}, 90.0f },
		// The angle between (1, 1, 1) and the forward axis is acos(1 / sqrt(3)).
		{ TEXT("FrontRightAbove"), FVector( 1000.0,  1000.0,  1000.0),  54.7356f,  45.0f },
		// No direction at all: treat as straight ahead rather than favoring a side.
		{ TEXT("AtListener"),      FVector::ZeroVector,                  0.0f,   0.0f, 90.0f, 90.0f },
	};

	// A private non-realtime device keeps its listener at the identity transform:
	// at the origin, facing +X, with +Y to the right and +Z up.
	FAudioDeviceHandle CreateTestDevice(FAutomationTestBase& Test, FAudioDeviceManager& DeviceManager)
	{
		FAudioDeviceParams Params;
		Params.Scope = EAudioDeviceScope::Unique;
		Params.RenderMode = Audio::EDeviceRenderMode::NonRealtime;
		FAudioDeviceHandle Device = DeviceManager.RequestAudioDevice(Params);
		Test.TestTrue(TEXT("Created a non-realtime audio device"), Device.IsValid());
		return Device;
	}

	// Checks the angles for every case, either the current ones or the legacy ones.
	void TestCases(FAutomationTestBase& Test, const FAudioDevice& Device, bool bLegacy)
	{
		const FSoundAttenuationSettings AttenuationSettings;
		constexpr float ToleranceDegrees = 0.01f;

		for (const FCase& Case : Cases)
		{
			const float ExpectedAngleFromForward = bLegacy ? Case.LegacyAngleFromForward.Get(Case.ExpectedAngleFromForward) : Case.ExpectedAngleFromForward;
			const float ExpectedAzimuth = bLegacy ? Case.LegacyAzimuth.Get(Case.ExpectedAzimuth) : Case.ExpectedAzimuth;

			const FAttenuationListenerData ListenerData = FAttenuationListenerData::Create(Device, 0, FTransform(Case.SoundLocation), AttenuationSettings);

			float AngleFromForward = -1.0f;
			float Azimuth = -1.0f;
			Device.GetListenerRelativeAngles(ListenerData, AngleFromForward, Azimuth);

			Test.TestNearlyEqual(*FString::Printf(TEXT("%s: angle from forward"), Case.Name), AngleFromForward, ExpectedAngleFromForward, ToleranceDegrees);
			Test.TestNearlyEqual(*FString::Printf(TEXT("%s: azimuth"), Case.Name), Azimuth, ExpectedAzimuth, ToleranceDegrees);

			// The deprecated function returns the same two angles, in the same order.
			float DeprecatedAngleFromForward = -1.0f;
			float DeprecatedAzimuth = -1.0f;
PRAGMA_DISABLE_DEPRECATION_WARNINGS
			Device.GetAzimuth(ListenerData, DeprecatedAngleFromForward, DeprecatedAzimuth);
PRAGMA_ENABLE_DEPRECATION_WARNINGS

			Test.TestEqual(*FString::Printf(TEXT("%s: deprecated GetAzimuth angle from forward"), Case.Name), DeprecatedAngleFromForward, AngleFromForward);
			Test.TestEqual(*FString::Printf(TEXT("%s: deprecated GetAzimuth azimuth"), Case.Name), DeprecatedAzimuth, Azimuth);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeviceAzimuthTest,
	"Audio.Engine.AudioDevice.Azimuth",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAudioDeviceAzimuthTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeviceAzimuthTest;

	FAudioDeviceManager* DeviceManager = FAudioDeviceManager::Get();
	if (!DeviceManager)
	{
		AddInfo(TEXT("Audio is disabled in this process; skipping."));
		return true;
	}

	// Creating and tearing down devices touches state that belongs to the audio thread, so it stays suspended for as
	// long as this test holds a device.
	FAudioThreadSuspendContext AudioThreadSuspend;

	// Make sure the current behavior is under test, whatever the cvar is set to.
	const FScopedCVar<int32> UseLegacyAzimuth(TEXT("au.UseLegacyAzimuth"), 0);

	const FAudioDeviceHandle Device = CreateTestDevice(*this, *DeviceManager);
	if (!Device.IsValid())
	{
		return false;
	}

	TestCases(*this, *Device, /*bLegacy*/ false);
	return true;
}

// The rollback cvar has to keep giving the old results, which agree with the current ones except where the old ones were wrong.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeviceAzimuthLegacyTest,
	"Audio.Engine.AudioDevice.AzimuthLegacy",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAudioDeviceAzimuthLegacyTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeviceAzimuthTest;

	FAudioDeviceManager* DeviceManager = FAudioDeviceManager::Get();
	if (!DeviceManager)
	{
		AddInfo(TEXT("Audio is disabled in this process; skipping."));
		return true;
	}

	// See FAudioDeviceAzimuthTest.
	FAudioThreadSuspendContext AudioThreadSuspend;

	const FScopedCVar<int32> UseLegacyAzimuth(TEXT("au.UseLegacyAzimuth"), 1);

	const FAudioDeviceHandle Device = CreateTestDevice(*this, *DeviceManager);
	if (!Device.IsValid())
	{
		return false;
	}

	TestCases(*this, *Device, /*bLegacy*/ true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
