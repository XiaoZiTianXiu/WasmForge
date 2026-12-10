// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MoverTypes.h"
#include "NetworkPredictionReplicationProxy.h"
#include "Containers/StringFwd.h"
#include "Serialization/Archive.h"
#include "UObject/ObjectMacros.h"
#include "HAL/Platform.h"
#include "UObject/Interface.h"
#include "UObject/StructOpsTypeTraits.h"
#include "UObject/ObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "MoverInputCmdContext.generated.h"

class UClass;
class UScriptStruct;

/**
 * The client generates this representation of "input" to the simulated actor for one simulation frame. This can be direct mapping
 * of controls, or more abstract data. It is composed of a collection of typed structs that can be customized per project.
 */
USTRUCT(BlueprintType)
struct FMoverInputCmdContext
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = Mover)
	FMoverDataCollection InputCollection;

	UScriptStruct* GetStruct() const
	{
		return StaticStruct();
	}

	void NetSerialize(const FNetSerializeParams& P)
	{
		bool bIgnoredResult(false);
		InputCollection.NetSerialize(P.Ar, P.Map, bIgnoredResult);
	}

	// UScriptStruct-level NetSerialize (TStructOpsTypeTraits::WithNetSerializer), so property replication systems
	// serialize the non-reflected InputCollection contents instead of walking UPROPERTYs.
	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
	{
		NetSerialize(FNetSerializeParams(Ar, Map));
		bOutSuccess = !Ar.IsError();
		return true;
	}

	void ToString(FAnsiStringBuilderBase& Out) const
	{
		InputCollection.ToString(Out);
	}

	void Interpolate(const FMoverInputCmdContext* From, const FMoverInputCmdContext* To, float Pct)
	{
		InputCollection.Interpolate(From->InputCollection, To->InputCollection, Pct);
	}

	void Reset()
	{
		InputCollection.Empty();
	}
};

template<>
struct TStructOpsTypeTraits<FMoverInputCmdContext> : public TStructOpsTypeTraitsBase2<FMoverInputCmdContext>
{
	enum
	{
		WithNetSerializer = true,
	};
};

UINTERFACE(MinimalAPI, BlueprintType)
class UMoverInputProducerInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * MoverInputProducerInterface: API for any object that can produce input for a Mover simulation frame
 */
class IMoverInputProducerInterface : public IInterface
{
	GENERATED_BODY()

public:
	/** Contributes additions to the input cmd for this simulation frame. Typically this is translating accumulated user input (or AI state) into parameters that affect movement. */
	UFUNCTION(BlueprintNativeEvent)
	MOVER_API void ProduceInput(int32 SimTimeMs, FMoverInputCmdContext& InputCmdResult);
};
