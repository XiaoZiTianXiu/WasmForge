// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FrameAnimationData.h"
#include "MetaHumanCoreCustomVersion.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FrameAnimationData)


bool FFrameAnimationData::ContainsData() const
{
	return ContainsData(EFrameAnimationDataType::Face);
}

bool FFrameAnimationData::ContainsData(EFrameAnimationDataType InDataType) const
{
	bool bContainsData = false;

	if (EnumHasAnyFlags(InDataType, EFrameAnimationDataType::Face))
	{
		bContainsData |= !AnimationData.IsEmpty();
	}

	if (EnumHasAnyFlags(InDataType, EFrameAnimationDataType::Body))
	{
		bContainsData |= !SMPLFNPose.IsEmpty();
	}

	return bContainsData;
}

void FFrameAnimationData::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FMetaHumanCoreCustomVersion::GUID);

	Ar << Pose;
	Ar << AnimationData;
	Ar << AnimationQuality;

	if (Ar.CustomVer(FMetaHumanCoreCustomVersion::GUID) >= FMetaHumanCoreCustomVersion::AddAudioProcessingTypeToFrameData)
	{
		Ar << AudioProcessingMode;
	}

	const int32 Version = Ar.CustomVer(FMetaHumanCoreCustomVersion::GUID);

	if (Version >= FMetaHumanCoreCustomVersion::ReplaceBodyAnimationWithSMPLFN)
	{
		Ar << SMPLFNShape;
		Ar << SMPLFNPose;
		Ar << SMPLFNTranslation;
	}
	else if (Version >= FMetaHumanCoreCustomVersion::AddBodyAnimationToFrameData)
	{
		// the older body formats are read past to keep the archive aligned, then discarded
		TMap<FString, FTransform> LegacyBodyAnimation;
		Ar << LegacyBodyAnimation;

		if (Version >= FMetaHumanCoreCustomVersion::AddRawBodyAnimationSMPLXToFrameData && !LegacyBodyAnimation.IsEmpty())
		{
			TArray<float> LegacyShape;
			TArray<float> LegacyPose;
			FVector LegacyTranslation;
			TMap<FString, FTransform> LegacyBones;
			Ar << LegacyShape;
			Ar << LegacyPose;
			Ar << LegacyTranslation;
			Ar << LegacyBones;
		}

		bDiscardedLegacyBody = !LegacyBodyAnimation.IsEmpty();
	}
}
