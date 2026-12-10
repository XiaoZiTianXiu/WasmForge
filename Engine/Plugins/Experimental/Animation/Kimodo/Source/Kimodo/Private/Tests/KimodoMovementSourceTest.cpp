// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "KimodoPoseGenerator.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineVersion.h"
#include "Misc/AutomationTest.h"
#include "Serialization/CustomVersion.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::Kimodo::MovementSourceTests
{
	class FLegacyMovementSourceArchive : public FObjectAndNameAsStringProxyArchive
	{
	public:
		explicit FLegacyMovementSourceArchive(FArchive& InnerArchive)
			: FObjectAndNameAsStringProxyArchive(InnerArchive, false)
		{
			ArNoDelta = true;
			SetPortFlags(PPF_UseDeprecatedProperties);
			SetCustomVersion(UE::AnimGenOffline::FAnimGenOfflineVersion::GUID, UE::AnimGenOffline::FAnimGenOfflineVersion::InitialVersion, FName("Dev-AnimGenOffline"));
			SetShouldSkipUpdateCustomVersion(true);
		}

		virtual bool ShouldSkipProperty(const FProperty* Property) const override
		{
			return Property && Property->GetFName() == UAnimGenOfflinePoseGenerator::GetMovementSourcePropertyName();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoMovementSourceMigrationTest, "Animation.AnimGenOffline.Kimodo.MovementSource.Migration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoMovementSourceMigrationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::Kimodo::MovementSourceTests;
	{
		UClass* GeneratorClass = UKimodoPoseGenerator::StaticClass();
		TStrongObjectPtr<UAnimGenOfflinePoseGenerator> Source(NewObject<UAnimGenOfflinePoseGenerator>(GetTransientPackage(), GeneratorClass));
		TStrongObjectPtr<UAnimGenOfflinePoseGenerator> Restored(NewObject<UAnimGenOfflinePoseGenerator>(GetTransientPackage(), GeneratorClass));
		if (!Source.Get() || !Restored.Get())
		{
			AddError(TEXT("Generator allocation failed"));
			return false;
		}
		FBoolProperty* LegacyProperty = FindFProperty<FBoolProperty>(GeneratorClass, FName("bFollowSequencerTrajectory"));
		if (!LegacyProperty)
		{
			AddError(TEXT("The legacy boolean must remain loadable"));
			return false;
		}
		TestEqual(TEXT("New generators preserve the Sequencer default"), Source->GetMovementSource(), EAnimGenOfflineMovementSource::Sequencer);
		for (const bool bLegacySequencer : {false, true})
		{
			LegacyProperty->SetPropertyValue_InContainer(Source.Get(), bLegacySequencer);
			TArray<uint8> LegacyBytes;
			FMemoryWriter LegacyWriter(LegacyBytes, true);
			FLegacyMovementSourceArchive LegacySave(LegacyWriter);
			Source->Serialize(LegacySave);
			Restored->SetMovementSource(bLegacySequencer
				? EAnimGenOfflineMovementSource::GeneratedAnimation : EAnimGenOfflineMovementSource::Sequencer);
			FMemoryReader LegacyReader(LegacyBytes, true);
			FObjectAndNameAsStringProxyArchive LegacyLoad(LegacyReader, false);
			LegacyLoad.SetCustomVersion(FAnimGenOfflineVersion::GUID, FAnimGenOfflineVersion::InitialVersion, FName("Dev-AnimGenOffline"));
			Restored->Serialize(LegacyLoad);
			const EAnimGenOfflineMovementSource Expected = bLegacySequencer
				? EAnimGenOfflineMovementSource::Sequencer : EAnimGenOfflineMovementSource::GeneratedAnimation;
			TestFalse(TEXT("Legacy archive loads without errors"), LegacyLoad.IsError());
			TestEqual(TEXT("Legacy boolean migrates to the corresponding movement source"), Restored->GetMovementSource(), Expected);

			Restored->SetMovementSource(bLegacySequencer
				? EAnimGenOfflineMovementSource::GeneratedAnimation : EAnimGenOfflineMovementSource::Sequencer);
			FMemoryReader UnversionedReader(LegacyBytes, true);
			FObjectAndNameAsStringProxyArchive UnversionedLoad(UnversionedReader, false);
			UnversionedLoad.SetCustomVersions(FCustomVersionContainer());
			Restored->Serialize(UnversionedLoad);
			TestFalse(TEXT("Unversioned archive loads without errors"), UnversionedLoad.IsError());
			TestEqual(TEXT("Assets without a custom version migrate the legacy boolean"), Restored->GetMovementSource(), Expected);

			LegacyProperty->SetPropertyValue_InContainer(Restored.Get(), !bLegacySequencer);
			TArray<uint8> CurrentBytes;
			FMemoryWriter CurrentWriter(CurrentBytes, true);
			FObjectAndNameAsStringProxyArchive CurrentSave(CurrentWriter, false);
			CurrentSave.ArNoDelta = true;
			Restored->Serialize(CurrentSave);
			Source->SetMovementSource(bLegacySequencer
				? EAnimGenOfflineMovementSource::GeneratedAnimation : EAnimGenOfflineMovementSource::Sequencer);
			LegacyProperty->SetPropertyValue_InContainer(Source.Get(), !bLegacySequencer);
			FMemoryReader CurrentReader(CurrentBytes, true);
			FObjectAndNameAsStringProxyArchive CurrentLoad(CurrentReader, false);
			CurrentLoad.SetCustomVersion(FAnimGenOfflineVersion::GUID, FAnimGenOfflineVersion::LatestVersion, FName("Dev-AnimGenOffline"));
			Source->Serialize(CurrentLoad);
			TestFalse(TEXT("Current archive loads without errors"), CurrentLoad.IsError());
			TestEqual(TEXT("Resaving preserves the enum without remigrating the stale boolean"), Source->GetMovementSource(), Expected);
			TStrongObjectPtr<UAnimGenOfflinePoseGenerator> Duplicate(DuplicateObject<UAnimGenOfflinePoseGenerator>(Source.Get(), GetTransientPackage()));
			if (!Duplicate.Get())
			{
				AddError(TEXT("Generator duplication failed"));
				return false;
			}
			TestEqual(TEXT("Duplication preserves movement source"), Duplicate->GetMovementSource(), Expected);
			TStrongObjectPtr<UAnimGenOfflinePoseGenerator> PIEDuplicate(Cast<UAnimGenOfflinePoseGenerator>(
				StaticDuplicateObject(Source.Get(), GetTransientPackage(), NAME_None, RF_AllFlags,
					GeneratorClass, EDuplicateMode::PIE)));
			UAnimGenOfflinePoseGenerator* DuplicatedGenerator = PIEDuplicate.Get();
			if (DuplicatedGenerator == nullptr)
			{
				AddError(TEXT("PIE generator duplication failed"));
				return false;
			}
			TestEqual(TEXT("PIE duplication preserves movement source"), DuplicatedGenerator->GetMovementSource(), Expected);
		}
	}
	return true;
}

#endif
