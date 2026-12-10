// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Particles/SubUVAnimation.h"
#include "Engine/Texture2D.h"
#include "ParticleHelper.h"
#include "Particles/ParticleSystemComponent.h"
#if WITH_EDITORONLY_DATA
#include "DerivedDataCacheInterface.h"
#endif
#include "ComponentReregisterContext.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SubUVAnimation)

USubUVAnimation::USubUVAnimation(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SubImages_Horizontal = 8;
	SubImages_Vertical = 8;
	BoundingMode = BVC_EightVertices;
}

void USubUVAnimation::PostInitProperties()
{
	Super::PostInitProperties();

	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		BoundingGeometryBuffer = new FSubUVBoundingGeometryBuffer(&DerivedData.BoundingGeometry);
	}
}

void USubUVAnimation::Serialize(FStructuredArchive::FRecord Record)
{
	FArchive& UnderlyingArchive = Record.GetUnderlyingArchive();

	Super::Serialize(Record);

	bool bCooked = UnderlyingArchive.IsCooking();

	// Save a bool indicating whether this is cooked data
	// This is needed when loading cooked data, to know to serialize differently
	Record << SA_VALUE(TEXT("bCooked"), bCooked);

	if (FPlatformProperties::RequiresCookedData() && !bCooked && UnderlyingArchive.IsLoading())
	{
		UE_LOGF(LogParticles, Fatal, "This platform requires cooked packages, and this SubUV animation does not contain cooked data %ls.", *GetName());
	}

	if (bCooked)
	{
		DerivedData.Serialize(Record.EnterField(TEXT("DerivedData")));
	}
}

void USubUVAnimation::CacheDerivedData()
{
#if WITH_EDITORONLY_DATA

	if (!SubUVTexture)
	{
		UE_LOGF(LogParticles, Warning, "SubUVAnimation %ls set with a NULL texture, particle geometry will be a quad by default.", *GetName());
	}

	FGuid SubUVGuid = SubUVTexture ? SubUVTexture->Source.GetId() : FGuid(0, 0, 0, 0);
	const FString KeyString = FSubUVDerivedData::GetDDCKeyString(SubUVGuid, SubImages_Horizontal, SubImages_Vertical, (int32)BoundingMode, AlphaThreshold, (int32)OpacitySourceMode);
	TArray<uint8> Data;

	COOK_STAT(auto Timer = SubUVAnimationCookStats::UsageStats.TimeSyncWork());
	if (GetDerivedDataCacheRef().GetSynchronous(*KeyString, Data, GetPathName()))
	{
		COOK_STAT(Timer.AddHit(Data.Num()));
		DerivedData.BoundingGeometry.Empty(Data.Num() / sizeof(FVector2f));
		DerivedData.BoundingGeometry.AddUninitialized(Data.Num() / sizeof(FVector2f));
		FPlatformMemory::Memcpy(DerivedData.BoundingGeometry.GetData(), Data.GetData(), Data.Num() * Data.GetTypeSize());
	}
	else
	{
		DerivedData.Build(SubUVTexture, SubImages_Horizontal, SubImages_Vertical, BoundingMode, AlphaThreshold, OpacitySourceMode);

		Data.Empty(DerivedData.BoundingGeometry.Num() * sizeof(FVector2f));
		Data.AddUninitialized(DerivedData.BoundingGeometry.Num() * sizeof(FVector2f));
		FPlatformMemory::Memcpy(Data.GetData(), DerivedData.BoundingGeometry.GetData(), DerivedData.BoundingGeometry.Num() * DerivedData.BoundingGeometry.GetTypeSize());
		GetDerivedDataCacheRef().Put(*KeyString, Data, GetPathName());
		COOK_STAT(Timer.AddMiss(Data.Num()));
	}
#endif
}

void USubUVAnimation::PostLoad()
{
	Super::PostLoad();

	if (!FPlatformProperties::RequiresCookedData())
	{
		if (SubUVTexture)
		{
			SubUVTexture->ConditionalPostLoad();
		}

		CacheDerivedData();
	}

	// The SRV is only needed for platforms that can render particles with instancing
	BeginInitResource(BoundingGeometryBuffer);
}

#if WITH_EDITOR

void USubUVAnimation::PreEditChange(FProperty* PropertyThatChanged)
{
	Super::PreEditChange(PropertyThatChanged);

	// Particle rendering is reading from this UObject's properties directly, wait until all queued commands are done
	FlushRenderingCommands();
}

void USubUVAnimation::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	SubImages_Horizontal = FMath::Max(SubImages_Horizontal, 1);
	SubImages_Vertical = FMath::Max(SubImages_Vertical, 1);

	TComponentReregisterContext<UParticleSystemComponent> ParticleReregisterContext;
	BeginReleaseResource(BoundingGeometryBuffer);
	// Wait until unregister commands are processed on the RT
	FlushRenderingCommands();

	CacheDerivedData();

	// The SRV is only needed for platforms that can render particles with instancing
	BeginInitResource(BoundingGeometryBuffer);
}

#endif // WITH_EDITOR


void USubUVAnimation::BeginDestroy()
{
	Super::BeginDestroy();

	if (BoundingGeometryBuffer)
	{
		BeginReleaseResource(BoundingGeometryBuffer);
		ReleaseFence.BeginFence();
	}
}

bool USubUVAnimation::IsReadyForFinishDestroy()
{
	bool bReady = Super::IsReadyForFinishDestroy();

	return bReady && ReleaseFence.IsFenceComplete();
}

void USubUVAnimation::FinishDestroy()
{
	delete BoundingGeometryBuffer;

	Super::FinishDestroy();
}
