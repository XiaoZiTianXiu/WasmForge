// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MoverTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "UserDefinedStructSupport.generated.h"

class UUserDefinedStruct;


#define UE_API MOVER_API

/** Wrapper class that's used to add User-Defined Struct instances to Mover Data Collections (input or state).
 * This allows devs to add custom data to inputs and/or state without requiring native code.
 * Note that these are typically less efficient than natively-defined structs, and the logic of operations
 * like interpolation, merging, and serialization may be simplistic for a project's needs.
 * At present:
 * - any differences between any struct contents will trigger reconciliation, even small floating point number differences
 * - only boolean values can be merged
 * - interpolation will take the entire struct instance from the highest weight frame
 *
 * Every live instance keeps its User-Defined Struct type reachable by GC. Instances are often owned by native containers
 * (simulation working state, Network Prediction frame buffers) that are only released by C++ destructors during the GC purge.
 * Without this, the type could be freed earlier in that same purge, and destroying StructInstance would then read the freed type.
 */
USTRUCT()
struct FMoverUserDefinedDataStruct : public FMoverDataStructBase
{
	GENERATED_BODY()

public:
	UE_API FMoverUserDefinedDataStruct();
	UE_API FMoverUserDefinedDataStruct(const FMoverUserDefinedDataStruct& Other);
	UE_API FMoverUserDefinedDataStruct(FMoverUserDefinedDataStruct&& Other);
	UE_API virtual ~FMoverUserDefinedDataStruct() override;

	FMoverUserDefinedDataStruct& operator=(const FMoverUserDefinedDataStruct& Other) = default;
	UE_API FMoverUserDefinedDataStruct& operator=(FMoverUserDefinedDataStruct&& Other);

	UPROPERTY()
	FInstancedStruct StructInstance;	// this always represents a User-Defined Struct from Blueprint

	// Implementation of FMoverDataStructBase
	virtual bool ShouldReconcile(const FMoverDataStructBase& AuthorityState) const override;
	virtual void Interpolate(const FMoverDataStructBase& From, const FMoverDataStructBase& To, float LerpFactor) override;
	virtual void Merge(const FMoverDataStructBase& From) override;
	virtual FMoverDataStructBase* Clone() const override;
	virtual bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess) override;
	virtual void ToString(FAnsiStringBuilderBase& Out) const override;

	// Note: this is the FMoverUserDefinedDataStruct type, NOT the User-Defined Struct type
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	// This returns the User-Defined Struct type
	virtual const UScriptStruct* GetDataScriptStruct() const override;

	static bool NetSerializeUserDefinedStruct(FInstancedStruct& UDSStructInstance, FArchive& Ar, UPackageMap* Map);
};

// Instances register their own address with GC tracking, so they must never be relocated with a raw memory copy: keep them
// heap-allocated, as FMoverDataCollection does via TSharedPtr. Marking the type as not trivially relocatable only makes UE
// containers (TArray, TSet, TMap, etc.) warn at compile time when instantiated with it by value. It does not prevent
// relocation, and reflection-driven arrays get no warning at all.
template <>
struct TIsTriviallyRelocatable<FMoverUserDefinedDataStruct>
{
	static inline constexpr bool Value = false;
};

namespace UE::Mover::Private
{
	/** Starts / stops reporting the User-Defined Struct types of live FMoverUserDefinedDataStruct instances to GC. Called by FMoverModule. */
	void RegisterUserDefinedDataStructTypeRetainer();
	void UnregisterUserDefinedDataStructTypeRetainer();

	/** Number of FMoverUserDefinedDataStruct instances currently alive. */
	int32 GetNumLiveUserDefinedDataStructs();
}


#undef UE_API
