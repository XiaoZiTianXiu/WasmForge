// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "UserDefinedStructSupport.h"
#include "StructUtils/UserDefinedStruct.h"
#include "Engine/Engine.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/PackageMapClient.h"
#include "Net/RepLayout.h"
#include "MoverLog.h"
#include "Misc/ScopeLock.h"
#include "Misc/TransactionallySafeCriticalSection.h"
#include "UObject/GCObject.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UserDefinedStructSupport)

#define LOCTEXT_NAMESPACE "MoverUDSInstances"


namespace UE::Mover::Private
{

/**
 * Reports the User-Defined Struct type of every live FMoverUserDefinedDataStruct to GC.
 * The live set is tracked rather than individual types so that any change to StructInstance's type (InitializeAs,
 * assignment, net serialization) is picked up at the next GC without the wrapper having to observe it.
 */
class FUserDefinedDataStructTypeRetainer : public FGCObject
{
public:
	// Leaked on purpose: wrappers can be destroyed during static teardown, after a function-local static would be gone.
	static FUserDefinedDataStructTypeRetainer& Get()
	{
		static FUserDefinedDataStructTypeRetainer* Instance = new FUserDefinedDataStructTypeRetainer();
		return *Instance;
	}

	void AddWrapper(const FMoverUserDefinedDataStruct* Wrapper)
	{
		UE::TScopeLock Lock(LiveWrappersLock);
		LiveWrappers.Add(Wrapper);
	}

	void RemoveWrapper(const FMoverUserDefinedDataStruct* Wrapper)
	{
		UE::TScopeLock Lock(LiveWrappersLock);
		LiveWrappers.Remove(Wrapper);
	}

	/**
	 * Moves Source's instance into Dest, which must be empty. GC reads each wrapper's instance separately while it walks
	 * the live set, so a move between two of those reads could hide the type from both wrappers. Holding the lock makes
	 * the transfer happen entirely before or after a GC scan.
	 */
	void TransferInstance(FInstancedStruct& Dest, FInstancedStruct& Source)
	{
		// Dest is reset first so that no struct is destroyed while the lock is held.
		check(!Dest.IsValid());

		UE::TScopeLock Lock(LiveWrappersLock);
		Dest = MoveTemp(Source);
	}

	int32 GetNumLiveWrappers()
	{
		UE::TScopeLock Lock(LiveWrappersLock);
		return LiveWrappers.Num();
	}

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override
	{
		UE::TScopeLock Lock(LiveWrappersLock);

		for (const FMoverUserDefinedDataStruct* Wrapper : LiveWrappers)
		{
			// Deliberately not synchronized with assignment, initialization or reset of StructInstance; only moves take the lock.
			// None of those can hide a type a wrapper still needs: a copy's source still reports the type, Reset clears the type
			// only after destroying the instance, and AddDataByType callers keep the type referenced for the duration of the call.
			TObjectPtr<const UScriptStruct> StructType = Wrapper->StructInstance.GetScriptStruct();

			if (StructType)
			{
				Collector.AddReferencedObject(StructType);
			}
		}
	}

	virtual FString GetReferencerName() const override
	{
		return TEXT("FMoverUserDefinedDataStruct type retainer");
	}

private:
	// GC registration is left to the module: registering creates a UObject and must not happen during a GC marking pass,
	// and a wrapper can be constructed on any thread at any time.
	FUserDefinedDataStructTypeRetainer()
		: FGCObject(EFlags::RegisterLater)
	{
	}

	FTransactionallySafeCriticalSection LiveWrappersLock;
	TSet<const FMoverUserDefinedDataStruct*> LiveWrappers;
};

void RegisterUserDefinedDataStructTypeRetainer()
{
	FUserDefinedDataStructTypeRetainer::Get().RegisterGCObject();
}

void UnregisterUserDefinedDataStructTypeRetainer()
{
	FUserDefinedDataStructTypeRetainer::Get().UnregisterGCObject();
}

int32 GetNumLiveUserDefinedDataStructs()
{
	return FUserDefinedDataStructTypeRetainer::Get().GetNumLiveWrappers();
}

} // namespace UE::Mover::Private


FMoverUserDefinedDataStruct::FMoverUserDefinedDataStruct()
{
	UE::Mover::Private::FUserDefinedDataStructTypeRetainer::Get().AddWrapper(this);
}

FMoverUserDefinedDataStruct::FMoverUserDefinedDataStruct(const FMoverUserDefinedDataStruct& Other)
	: Super(Other)
	, StructInstance(Other.StructInstance)
{
	UE::Mover::Private::FUserDefinedDataStructTypeRetainer::Get().AddWrapper(this);
}

FMoverUserDefinedDataStruct::FMoverUserDefinedDataStruct(FMoverUserDefinedDataStruct&& Other)
	: Super(Other)
{
	UE::Mover::Private::FUserDefinedDataStructTypeRetainer& Retainer = UE::Mover::Private::FUserDefinedDataStructTypeRetainer::Get();
	Retainer.AddWrapper(this);
	Retainer.TransferInstance(StructInstance, Other.StructInstance);
}

FMoverUserDefinedDataStruct& FMoverUserDefinedDataStruct::operator=(FMoverUserDefinedDataStruct&& Other)
{
	if (this != &Other)
	{
		Super::operator=(Other);

		// This wrapper's current type is no longer needed once its instance is destroyed.
		StructInstance.Reset();
		UE::Mover::Private::FUserDefinedDataStructTypeRetainer::Get().TransferInstance(StructInstance, Other.StructInstance);
	}

	return *this;
}

FMoverUserDefinedDataStruct::~FMoverUserDefinedDataStruct()
{
	// Destroy the instance while this wrapper is still reported, so its type cannot become unreachable before
	// DestroyStruct runs on it.
	StructInstance.Reset();

	UE::Mover::Private::FUserDefinedDataStructTypeRetainer::Get().RemoveWrapper(this);
}


// TODO: Consider different rules for interpolation/merging/reconciliation checks. 
// This could be accomplished via cvars / Mover settings / per-type metadata , etc.

bool FMoverUserDefinedDataStruct::ShouldReconcile(const FMoverDataStructBase& AuthorityState) const
{
	const FMoverUserDefinedDataStruct& TypedAuthority = static_cast<const FMoverUserDefinedDataStruct&>(AuthorityState);

	check(TypedAuthority.StructInstance.GetScriptStruct() == this->StructInstance.GetScriptStruct());

	return !StructInstance.Identical(&TypedAuthority.StructInstance, EPropertyPortFlags::PPF_DeepComparison);
}

void FMoverUserDefinedDataStruct::Interpolate(const FMoverDataStructBase& From, const FMoverDataStructBase& To, float LerpFactor)
{
	const FMoverUserDefinedDataStruct& PrimarySource = static_cast<const FMoverUserDefinedDataStruct&>((LerpFactor < 0.5f) ? From : To);

	// copy all properties from the heaviest-weighted source rather than interpolate
	StructInstance = PrimarySource.StructInstance;
}

void FMoverUserDefinedDataStruct::Merge(const FMoverDataStructBase& From)
{
	const FMoverUserDefinedDataStruct& TypedFrom = static_cast<const FMoverUserDefinedDataStruct&>(From);

	check(TypedFrom.StructInstance.GetScriptStruct() == this->StructInstance.GetScriptStruct());

	// Merging is typically only done for inputs. Let's make the assumption that boolean inputs should be OR'd so we never miss any digital inputs.

	if (const UScriptStruct* UdsScriptStruct = TypedFrom.StructInstance.GetScriptStruct())
	{
		uint8* ThisInstanceMemory = StructInstance.GetMutableMemory();
		const uint8* FromInstanceMemory = TypedFrom.StructInstance.GetMemory();

		for (TFieldIterator<FBoolProperty> BoolProperty(UdsScriptStruct); BoolProperty; ++BoolProperty)
		{
			bool bMergedBool = BoolProperty->GetPropertyValue(ThisInstanceMemory);

			if (!bMergedBool)
			{
				bMergedBool |= BoolProperty->GetPropertyValue(FromInstanceMemory);

				if (bMergedBool)
				{
					BoolProperty->SetPropertyValue(ThisInstanceMemory, bMergedBool);
				}
			}
		}
	}
}

FMoverDataStructBase* FMoverUserDefinedDataStruct::Clone() const
{
	FMoverUserDefinedDataStruct* CopyPtr = new FMoverUserDefinedDataStruct(*this);
	return CopyPtr;
}

bool FMoverUserDefinedDataStruct::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	bool bSuperSuccess, bStructSuccess;

	Super::NetSerialize(Ar, Map, bSuperSuccess);
	bStructSuccess = NetSerializeUserDefinedStruct(StructInstance, Ar, Map);

	bOutSuccess = bSuperSuccess && bStructSuccess;

	return true;
}


void FMoverUserDefinedDataStruct::ToString(FAnsiStringBuilderBase& Out) const
{
	Super::ToString(Out);

	// TODO: add property-wise concatenated string output
}

const UScriptStruct* FMoverUserDefinedDataStruct::GetDataScriptStruct() const
{
	return StructInstance.GetScriptStruct();
}


bool FMoverUserDefinedDataStruct::NetSerializeUserDefinedStruct(FInstancedStruct& UDSStructInstance, FArchive& Ar, UPackageMap* Map)
{
	UScriptStruct* NonConstScriptStruct = nullptr;	// This is not modified directly, but needed for some non-const function calls

	if (Ar.IsLoading())
	{
		Ar << NonConstScriptStruct;

		// Initialize only if the type changes.
		if (UDSStructInstance.GetScriptStruct() != NonConstScriptStruct)
		{
			UDSStructInstance.InitializeAs(NonConstScriptStruct);
		}

		if (!UDSStructInstance.IsValid())
		{
			NonConstScriptStruct = nullptr;
			UE_LOGF(LogMover, Error, "FMoverUserDefinedDataStruct::NetSerializeUserDefinedStruct: Bad script struct serialized when loading, cannot recover.");
			Ar.SetError();
		}
	}
	else if (Ar.IsSaving())
	{
		NonConstScriptStruct = const_cast<UScriptStruct*>(UDSStructInstance.GetScriptStruct());
		check(::IsValid(NonConstScriptStruct));
		Ar << NonConstScriptStruct;
	}

	// Check ScriptStruct here, as loading might have failed. 
	if (NonConstScriptStruct)
	{
		check((NonConstScriptStruct->StructFlags & STRUCT_NetSerializeNative) == 0);	// We should never have a native netserialize function with User-Defined Structs

		// Note that we are doing this method of net serialization because FInstancedStruct's NetSerialize
		// does not work with Iris yet. We're also able to assume our struct does not have a native NetSerialize
		// because it's a User-Defined Struct.
		UNetDriver* NetDriver = nullptr;

		if (UPackageMapClient* MapClient = Cast<UPackageMapClient>(Map))	// Non-Iris cases provide a pkg map that lets us get the net driver
		{
			if (UNetConnection* NetConnection = MapClient->GetConnection())
			{
				NetDriver = NetConnection->GetDriver();
			}
		}
		else if (UWorld* World = GEngine->GetCurrentPlayWorld())	// Fall back case when Iris is enabled
		{
			NetDriver = World->GetNetDriver();
		}

		check(::IsValid(NetDriver));

		const TSharedPtr<FRepLayout> RepLayout = NetDriver->GetStructRepLayout(NonConstScriptStruct);
		check(RepLayout.IsValid());

		bool bHasUnmapped = false;
		RepLayout->SerializePropertiesForStruct(NonConstScriptStruct, static_cast<FBitArchive&>(Ar), Map, UDSStructInstance.GetMutableMemory(), bHasUnmapped);
		return true;
	}

	return false;
}

#undef LOCTEXT_NAMESPACE
