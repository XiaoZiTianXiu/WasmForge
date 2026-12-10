// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MetaHumanMeshData.h"

#include "FrameAnimationData.generated.h"

#define UE_API METAHUMANCORETECH_API

UENUM()
enum class EFrameAnimationQuality : uint8
{
	Undefined,
	Preview,
	Final,
	PostFiltered,
	Custom1,
	Custom2,
};

UENUM()
enum class EAudioProcessingMode : uint8
{
	Undefined,
	FullFace,
	TongueTracking,
	MouthOnly
};

UENUM(meta = (Bitflags, UseEnumValuesAsMaskValuesInEditor = "true"))
enum class EFrameAnimationDataType : uint8
{
	Face = 1 << 0,
	Body = 1 << 1,

	Any = Face | Body,
};

ENUM_CLASS_FLAGS(EFrameAnimationDataType)

USTRUCT(BlueprintType)
struct FFrameAnimationData
{
	GENERATED_BODY()

	UPROPERTY()
	FTransform Pose = FTransform(FQuat(ForceInitToZero), FVector(ForceInitToZero), FVector(ForceInitToZero));

	UPROPERTY(Transient)
	TArray<float> RawPoseData;

	UPROPERTY(BlueprintReadOnly, Category = "AnimationData")
	TMap<FString, float> AnimationData;

	UPROPERTY(Transient)
	TMap<FString, float> RawAnimationData;

	/** SMPL-FN body shape parameters */
	UPROPERTY(BlueprintReadOnly, Category = "AnimationData")
	TArray<float> SMPLFNShape;

	/** SMPL-FN body pose: 63 joints x 3 rotation parameters, each in its joint's own frame, as SMPL-FN .smpl files store them */
	UPROPERTY(BlueprintReadOnly, Category = "AnimationData")
	TArray<float> SMPLFNPose;

	/** SMPL-FN body translation, metres, +Y up */
	UPROPERTY(BlueprintReadOnly, Category = "AnimationData")
	FVector SMPLFNTranslation = FVector::ZeroVector;

	/** The SMPL-X body the SMPL-FN body was regressed from. Kept in memory for debugging and SMPL-X export, not saved */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "AnimationData")
	TArray<float> RawBodyAnimationSMPLXShape;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "AnimationData")
	TArray<float> RawBodyAnimationSMPLXPose;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "AnimationData")
	FVector RawBodyAnimationSMPLXTranslation = FVector::ZeroVector;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "AnimationData")
	TMap<FString, FTransform> RawBodyAnimationSMPLXData;

	/** Set on load when the frame held body animation in a format from before SMPL-FN, which is discarded */
	UPROPERTY(Transient)
	bool bDiscardedLegacyBody = false;

	UPROPERTY(Transient)
	FMetaHumanMeshData MeshData;

	UPROPERTY()
	EFrameAnimationQuality AnimationQuality = EFrameAnimationQuality::Undefined;

	UPROPERTY()
	EAudioProcessingMode AudioProcessingMode = EAudioProcessingMode::Undefined;

	UE_DEPRECATED(5.8, "ContainsData() is deprecated. Use new ContainsData function which takes the data type as a parameter")
	UE_API bool ContainsData() const;

	UE_API bool ContainsData(EFrameAnimationDataType InDataType) const;

	friend FArchive& operator<<(FArchive& Ar, FFrameAnimationData& P)
	{
		P.Serialize(Ar);
		return Ar;
	}

	UE_API void Serialize(FArchive& Ar);
};

#undef UE_API
