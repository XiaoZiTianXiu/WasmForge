// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"

#include "MetasoundChannelAgnosticDataSchemas.generated.h"

namespace Metasound
{
	UE_EXPERIMENTAL(5.8, "Channel Angostic Types are Experimental")
	METASOUNDFRONTEND_API TArray<FName> LoadChannelAgnosticDataSchemas(const FString& InContentPath);
	
	UE_EXPERIMENTAL(5.8, "Channel Angostic Types are Experimental")
	METASOUNDFRONTEND_API void UnloadChannelAgnosticDataSchemas(const TArray<FName>&);

	// Idempotently loads the channel-agnostic data schemas (from the MetasoundExperimental
	// plugin content) exactly once. Safe to call from both the experimental module startup and
	// the lazy default-format path (EnsureDefaultTypesRegistered). The JSON schemas are the
	// single source of truth for the concrete CAT formats, so loading once avoids the
	// order-dependent double-registration that otherwise trips the channel-type asserts.
	UE_EXPERIMENTAL(5.8, "Channel Angostic Types are Experimental")
	METASOUNDFRONTEND_API void EnsureChannelAgnosticDataSchemasLoaded();

	// Unloads any schemas previously loaded by EnsureChannelAgnosticDataSchemasLoaded().
	UE_EXPERIMENTAL(5.8, "Channel Angostic Types are Experimental")
	METASOUNDFRONTEND_API void UnloadAllChannelAgnosticDataSchemas();

	// Put these here for now.
	UE_EXPERIMENTAL(5.8, "Channel Angostic Types are Experimental")
	METASOUNDFRONTEND_API FName AddNamespaceToName(const FName InDatatype, const FName InNamespace);

	UE_EXPERIMENTAL(5.8, "Channel Angostic Types are Experimental")	
	METASOUNDFRONTEND_API FName AddCatNamespaceToName(const FName InDatatype);
}

USTRUCT()
struct UE_EXPERIMENTAL(5.8, "Channel Angostic Types are Experimental") FCatDataTypeSchema
{
	GENERATED_BODY()

	UPROPERTY()
	FName Name;

	UPROPERTY()
	FName BaseType;

	UPROPERTY()
	FName FamilyType;

	UPROPERTY()
	FString FriendlyName;

	UPROPERTY()
	bool bIsAbstract = false;

	UPROPERTY()
	bool bIsParentsDefault = false;
};

USTRUCT()
struct UE_EXPERIMENTAL(5.8, "Channel Angostic Types are Experimental") FCatSoundfieldDataSchema : public FCatDataTypeSchema
{
	GENERATED_BODY()

	UPROPERTY()
	int32 NumOrders = 1;
};

USTRUCT()
struct UE_EXPERIMENTAL(5.8, "Channel Angostic Types are Experimental") FCatDiscreteChannel
{
	GENERATED_BODY()

	UPROPERTY()
	float ElevationDegrees = 0;			// In Degrees. +180 to -180

	UPROPERTY()
	float AzimuthDegrees = 0;			// -180 to 180 azimuth.

	UPROPERTY()
	FName ID;							// ID of the Speaker. This could be unique ID or match the Short form of the Speaker ID. 

	UPROPERTY()
	bool bIsSpatialized = true;			// If this is off, azimuth+degrees do nothing. (for excluding from panner). 
};

UENUM()
enum class UE_EXPERIMENTAL(5.8, "Channel Angostic Types are Experimental") ECatDiscreteOrderPolicy : uint32
{
	ChannelEnum,					// Format uses the order of the AudioMixerChannel (which is the same as WavFormatEx) 
	Explicit,						// If explicit, use the Order[] array here to define it. 
};

USTRUCT()
struct UE_EXPERIMENTAL(5.8, "Channel Angostic Types are Experimental") FCatDiscreteDataSchema : public FCatDataTypeSchema
{
	GENERATED_BODY()

	UPROPERTY()
	ECatDiscreteOrderPolicy OrderPolicy = ECatDiscreteOrderPolicy::ChannelEnum;
	
	UPROPERTY()
	TArray<FName> Order;
	
	UPROPERTY()
	TArray<FCatDiscreteChannel> Speakers;
};

USTRUCT()
struct UE_EXPERIMENTAL(5.8, "Channel Angostic Types are Experimental") FCatCompositeDataSchema : public FCatDataTypeSchema
{
	GENERATED_BODY()
};