// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ComponentInstanceDataCache.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "IMediaAssetsModule.h"
#include "IMediaBinarySample.h"
#include "MediaMetadataComponent.h"
#include "MediaPlayer.h"
#include "MediaSampleQueue.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MediaAssets::Tests
{
	/** A binary sample with values supplied by the test, standing in for a player's own sample type. */
	class FTestBinarySample : public IMediaBinarySample
	{
	public:
		FTestBinarySample(TArray<uint8> InData, const FTimespan& InTime)
			: Data(MoveTemp(InData))
			, Time(InTime)
		{
		}

		virtual const void* GetData() override
		{
			return Data.GetData();
		}

		virtual FTimespan GetDuration() const override
		{
			return FTimespan::Zero();
		}

		virtual uint32 GetSize() const override
		{
			return Data.Num();
		}

		virtual FMediaTimeStamp GetTime() const override
		{
			return FMediaTimeStamp(Time);
		}

		virtual TOptional<FTimecode> GetTimecode() const override
		{
			return Timecode;
		}

		virtual FGuid GetGUID() const override
		{
			return TypeId;
		}

		TOptional<FTimecode> Timecode;
		FGuid TypeId;

	private:
		TArray<uint8> Data;
		FTimespan Time;
	};

	TArray<uint8> MakePayload(const ANSICHAR* InText)
	{
		TArray<uint8> Payload;
		Payload.Append(reinterpret_cast<const uint8*>(InText), FCStringAnsi::Strlen(InText));
		return Payload;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaMetadataComponentConvertTest, "System.Media.MediaMetadataComponent.Convert", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMediaMetadataComponentConvertTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests;

	const TArray<uint8> Payload = MakePayload("<ndi_tally on_program=\"true\"/>");

	FTestBinarySample Sample(Payload, FTimespan::FromSeconds(2.5));
	Sample.TypeId = FGuid(0x11111111, 0x22222222, 0x33333333, 0x44444444);

	FMediaMetadataSample Converted;
	UMediaMetadataComponent::ConvertSample(Sample, Converted);

	TestEqual(TEXT("Payload is copied verbatim"), Converted.Data, Payload);
	TestEqual(TEXT("Sample time is carried across"), Converted.Time, FTimespan::FromSeconds(2.5));
	TestEqual(TEXT("Producer declared type id is carried across"), Converted.TypeId, Sample.TypeId);
	TestFalse(TEXT("No timecode is reported when the producer supplied none"), Converted.bHasTimecode);

	Sample.Timecode = FTimecode(1, 2, 3, 4, false);

	UMediaMetadataComponent::ConvertSample(Sample, Converted);

	TestTrue(TEXT("Timecode is reported when the producer supplied one"), Converted.bHasTimecode);
	TestEqual(TEXT("Timecode is carried across"), Converted.Timecode, FTimecode(1, 2, 3, 4, false));

	// The same output struct is reused across samples while draining, so a shorter payload must not
	// leave a tail of the previous one behind.
	const TArray<uint8> ShortPayload = MakePayload("<a/>");
	FTestBinarySample ShortSample(ShortPayload, FTimespan::Zero());

	UMediaMetadataComponent::ConvertSample(ShortSample, Converted);

	TestEqual(TEXT("Reused output struct does not retain the previous payload"), Converted.Data, ShortPayload);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaMetadataComponentEmptySampleTest, "System.Media.MediaMetadataComponent.EmptySample", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMediaMetadataComponentEmptySampleTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests;

	FTestBinarySample EmptySample(TArray<uint8>(), FTimespan::Zero());

	FMediaMetadataSample Converted;
	UMediaMetadataComponent::ConvertSample(EmptySample, Converted);

	TestEqual(TEXT("An empty sample converts to an empty payload"), Converted.Data.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaMetadataComponentStringTest, "System.Media.MediaMetadataComponent.String", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMediaMetadataComponentStringTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests;

	FMediaMetadataSample Sample;
	Sample.Data = MakePayload("<ndi_tally on_program=\"true\"/>");
	TestEqual(TEXT("An ASCII payload decodes unchanged"), UMediaMetadataComponent::GetSampleDataAsString(Sample), FString(TEXT("<ndi_tally on_program=\"true\"/>")));

	// "Cam " followed by U+00E9 (e with acute), which UTF-8 encodes in two bytes.
	Sample.Data = { 'C', 'a', 'm', ' ', 0xC3, 0xA9 };
	TestEqual(TEXT("A multi-byte UTF-8 payload decodes to its characters"), UMediaMetadataComponent::GetSampleDataAsString(Sample), FString(TEXT("Cam ")) + TCHAR(0x00E9));

	Sample.Data.Reset();
	TestEqual(TEXT("An empty payload decodes to an empty string"), UMediaMetadataComponent::GetSampleDataAsString(Sample), FString());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaMetadataComponentQueueTest, "System.Media.MediaMetadataComponent.Queue", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMediaMetadataComponentQueueTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests;

	// The component hands this queue type to FMediaPlayerFacade::AddMetadataSampleSink. This covers its order and capacity.
	constexpr int32 MaxSamples = 4;
	FMediaBinarySampleQueue Queue(MaxSamples);

	for (int32 Index = 0; Index < MaxSamples; ++Index)
	{
		const TSharedRef<FTestBinarySample, ESPMode::ThreadSafe> Sample =
			MakeShared<FTestBinarySample, ESPMode::ThreadSafe>(MakePayload("<a/>"), FTimespan::FromSeconds(Index));

		TestTrue(TEXT("Queue accepts samples up to its capacity"), Queue.Enqueue(Sample));
	}

	TestEqual(TEXT("Queue reports everything enqueued"), Queue.Num(), MaxSamples);
	TestFalse(TEXT("Queue rejects samples past its capacity"),
		Queue.Enqueue(MakeShared<FTestBinarySample, ESPMode::ThreadSafe>(MakePayload("<a/>"), FTimespan::FromSeconds(MaxSamples))));

	TSharedPtr<IMediaBinarySample, ESPMode::ThreadSafe> Dequeued;
	int32 DequeuedCount = 0;

	while (Queue.Dequeue(Dequeued))
	{
		TestEqual(TEXT("Samples come back in the order they were enqueued"), Dequeued->GetTime().Time, FTimespan::FromSeconds(DequeuedCount));
		++DequeuedCount;
	}

	TestEqual(TEXT("Draining empties the queue"), DequeuedCount, MaxSamples);
	TestEqual(TEXT("Queue is empty once drained"), Queue.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaMetadataComponentPlayerTest, "System.Media.MediaMetadataComponent.Player", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMediaMetadataComponentPlayerTest::RunTest(const FString& Parameters)
{
	FObjectProperty* MediaPlayerProperty = FindFProperty<FObjectProperty>(UMediaMetadataComponent::StaticClass(), TEXT("MediaPlayer"));
	if (!MediaPlayerProperty)
	{
		AddError(TEXT("UMediaMetadataComponent has no MediaPlayer property."));
		return false;
	}

	const TStrongObjectPtr<UMediaPlayer> PlatePlayer(NewObject<UMediaPlayer>(GetTransientPackage()));
	const TStrongObjectPtr<UMediaPlayer> DesignPlayer(NewObject<UMediaPlayer>(GetTransientPackage()));
	const TStrongObjectPtr<UMediaPlayer> RuntimePlayer(NewObject<UMediaPlayer>(GetTransientPackage()));

	IMediaAssetsModule* MediaAssetsModule = FModuleManager::GetModulePtr<IMediaAssetsModule>("MediaAssets");
	if (!MediaAssetsModule)
	{
		AddError(TEXT("The MediaAssets module is not loaded."));
		return false;
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false);
	if (!World)
	{
		AddError(TEXT("Could not create a world."));
		return false;
	}
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
	};

	AActor* PlateActor = World->SpawnActor<AActor>();
	if (!PlateActor)
	{
		AddError(TEXT("Could not spawn an actor."));
		return false;
	}

	// Stands in for a Media Plate actor, whose module tells MediaAssets the player of each Media Plate the same way.
	const int32 GetPlayerID = MediaAssetsModule->RegisterGetPlayerFromObject(IMediaAssetsModule::FOnGetPlayerFromObject::CreateLambda(
		[WeakActor = TWeakObjectPtr<AActor>(PlateActor), WeakPlayer = TWeakObjectPtr<UMediaPlayer>(PlatePlayer.Get())](UObject* InObject, UObject*& OutPlayerProxy) -> UMediaPlayer*
		{
			return InObject == WeakActor.Get() ? WeakPlayer.Get() : nullptr;
		}));
	ON_SCOPE_EXIT
	{
		MediaAssetsModule->UnregisterGetPlayerFromObject(GetPlayerID);
	};

	const TStrongObjectPtr<UMediaMetadataComponent> Unowned(NewObject<UMediaMetadataComponent>(GetTransientPackage()));
	TestNull(TEXT("No player by default"), Unowned->GetMediaPlayer());

	const TStrongObjectPtr<UMediaMetadataComponent> Component(NewObject<UMediaMetadataComponent>(PlateActor));
	TestEqual(TEXT("The actor's player is used when nothing else is set"), Component->GetMediaPlayer(), PlatePlayer.Get());

	// Set the way loading, editing, undo and instance data restoration set it, without any notification.
	MediaPlayerProperty->SetObjectPropertyValue_InContainer(Component.Get(), DesignPlayer.Get());
	TestEqual(TEXT("The Media Player property takes precedence over the actor's player"), Component->GetMediaPlayer(), DesignPlayer.Get());

	MediaPlayerProperty->SetObjectPropertyValue_InContainer(Component.Get(), nullptr);
	TestEqual(TEXT("Clearing the Media Player property goes back to the actor's player"), Component->GetMediaPlayer(), PlatePlayer.Get());

	MediaPlayerProperty->SetObjectPropertyValue_InContainer(Component.Get(), DesignPlayer.Get());
	Component->SetMediaPlayer(RuntimePlayer.Get());
	TestEqual(TEXT("SetMediaPlayer takes precedence over the Media Player property"), Component->GetMediaPlayer(), RuntimePlayer.Get());

	Component->SetMediaPlayer(nullptr);
	TestNull(TEXT("SetMediaPlayer(nullptr) stops receiving, even with a property and an actor's player"), Component->GetMediaPlayer());

	// Reconstruction restores a component's instance properties onto a component created again from its template.
	const TStrongObjectPtr<UMediaMetadataComponent> Configured(NewObject<UMediaMetadataComponent>(GetTransientPackage()));
	Configured->CreationMethod = EComponentCreationMethod::SimpleConstructionScript;
	MediaPlayerProperty->SetObjectPropertyValue_InContainer(Configured.Get(), DesignPlayer.Get());
	const TStructOnScope<FActorComponentInstanceData> InstanceData = Configured->GetComponentInstanceData();

	const TStrongObjectPtr<UMediaMetadataComponent> Rebuilt(NewObject<UMediaMetadataComponent>(GetTransientPackage()));
	Rebuilt->CreationMethod = EComponentCreationMethod::SimpleConstructionScript;
	InstanceData->ApplyToComponent(Rebuilt.Get(), ECacheApplyPhase::NonConstructionScript);
	TestEqual(TEXT("Restoring instance data restores the player the component receives from"), Rebuilt->GetMediaPlayer(), DesignPlayer.Get());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaMetadataComponentActivationTest, "System.Media.MediaMetadataComponent.Activation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMediaMetadataComponentActivationTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false);
	if (!World)
	{
		AddError(TEXT("Could not create a world."));
		return false;
	}
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
	};

	AActor* Actor = World->SpawnActor<AActor>();
	if (!Actor)
	{
		AddError(TEXT("Could not spawn an actor."));
		return false;
	}

	UMediaMetadataComponent* Component = NewObject<UMediaMetadataComponent>(Actor);
	Component->bAutoActivate = false;
	Component->RegisterComponent();
	TestFalse(TEXT("A component that was never activated does not tick, so it does not receive"), Component->IsComponentTickEnabled());

	Component->Activate();
	TestTrue(TEXT("Activating it starts its tick"), Component->IsComponentTickEnabled());

	Component->Deactivate();
	TestFalse(TEXT("Deactivating it stops its tick"), Component->IsComponentTickEnabled());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
