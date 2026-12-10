// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SampleBufferIOPrivate.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSampleBufferIOSoundWavePackageNameTest,
	"Audio.Engine.SampleBufferIO.SoundWavePackageName",
	EAutomationTestFlags::EngineFilter | EAutomationTestFlags_ApplicationContextMask)

bool FSampleBufferIOSoundWavePackageNameTest::RunTest(const FString& Parameters)
{
	using Audio::SampleBufferIOPrivate::MakeSoundWavePackageName;

	TestEqual(TEXT("A long package path is used as given"), MakeSoundWavePackageName(TEXT("/Game/Recordings"), TEXT("Take")), FString(TEXT("/Game/Recordings/Take")));
	TestEqual(TEXT("Any mount point can be used"), MakeSoundWavePackageName(TEXT("/Engine/Recordings"), TEXT("Take")), FString(TEXT("/Engine/Recordings/Take")));
	TestEqual(TEXT("A relative path is under /Game"), MakeSoundWavePackageName(TEXT("Recordings"), TEXT("Take")), FString(TEXT("/Game/Recordings/Take")));
	TestEqual(TEXT("A leading slash on a folder that isn't a mount point is still under /Game"), MakeSoundWavePackageName(TEXT("/Recordings"), TEXT("Take")), FString(TEXT("/Game/Recordings/Take")));
	TestEqual(TEXT("A nested relative path is under /Game"), MakeSoundWavePackageName(TEXT("Audio/Recordings"), TEXT("Take")), FString(TEXT("/Game/Audio/Recordings/Take")));
	TestEqual(TEXT("An empty path is the Content root"), MakeSoundWavePackageName(FString(), TEXT("Take")), FString(TEXT("/Game/Take")));
	TestEqual(TEXT("A trailing slash is dropped"), MakeSoundWavePackageName(TEXT("/Game/Recordings/"), TEXT("Take")), FString(TEXT("/Game/Recordings/Take")));
	TestEqual(TEXT("Backslashes become slashes"), MakeSoundWavePackageName(TEXT("\\Game\\Recordings"), TEXT("Take")), FString(TEXT("/Game/Recordings/Take")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
