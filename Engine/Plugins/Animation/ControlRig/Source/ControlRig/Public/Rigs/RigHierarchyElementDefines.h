// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigHierarchyComponents.h"
#include "RigHierarchyMetadata.h"
#include "RigConnectionRules.h"
#include "RigReusableElementStorage.h"
#include "Containers/StaticArray.h"
#include "RigHierarchyElementDefines.generated.h"

#define UE_API CONTROLRIG_API


struct FRigElementKey;
struct FRigVMExecuteContext;
struct FRigBaseElement;
struct FRigControlElement;
struct FRigHierarchyStorage;
class URigHierarchy;
class FRigElementKeyRedirector;
template<typename T, typename InAllocatorType>
struct TReusableStorage;

typedef TArray<FRigBaseElement*, TInlineAllocator<3>> FRigBaseElementChildrenArray;
typedef TArray<FRigBaseElement*, TInlineAllocator<1>> FRigBaseElementParentArray;

DECLARE_DELEGATE_TwoParams(FRigElementMetadataChangedDelegate, const FRigElementKey& /* Key */, const FName& /* Name */);
DECLARE_DELEGATE_ThreeParams(FRigElementMetadataTagChangedDelegate, const FRigElementKey& /* Key */, const FName& /* Tag */, bool /* AddedOrRemoved */);

UENUM()
namespace ERigTransformType
{
	enum Type : int
	{
		InitialLocal,
		CurrentLocal,
		InitialGlobal,
		CurrentGlobal,
		NumTransformTypes
	};
}

namespace ERigTransformType
{
	inline ERigTransformType::Type SwapCurrentAndInitial(const Type InTransformType)
	{
		switch(InTransformType)
		{
			case CurrentLocal:
			{
				return InitialLocal;
			}
			case CurrentGlobal:
			{
				return InitialGlobal;
			}
			case InitialLocal:
			{
				return CurrentLocal;
			}
			case InitialGlobal:
			{
				return CurrentGlobal;
			}
			default:
			{
				checkNoEntry();
				break;
			}
		}
		return CurrentGlobal;
	}

	inline Type SwapLocalAndGlobal(const Type InTransformType)
	{
		switch(InTransformType)
		{
			case CurrentLocal:
			{
				return CurrentGlobal;
			}
			case CurrentGlobal:
			{
				return CurrentLocal;
			}
			case InitialLocal:
			{
				return InitialGlobal;
			}
			case InitialGlobal:
			{
				return InitialLocal;
			}
			default:
			{
				checkNoEntry();
				break;
			}
		}
		return InitialLocal;
	}

	inline Type MakeLocal(const Type InTransformType)
	{
		switch(InTransformType)
		{
			case CurrentLocal:
			case CurrentGlobal:
			{
				return CurrentLocal;
			}
			default:
			{
				break;
			}
		}
		return InitialLocal;
	}

	inline Type MakeGlobal(const Type InTransformType)
	{
		switch(InTransformType)
		{
			case CurrentLocal:
			case CurrentGlobal:
			{
				return CurrentGlobal;
			}
			default:
			{
				break;
			}
		}
		return InitialGlobal;
	}

	inline Type MakeInitial(const Type InTransformType)
	{
		switch(InTransformType)
		{
			case CurrentLocal:
			case InitialLocal:
			{
				return InitialLocal;
			}
			default:
			{
				break;
			}
		}
		return InitialGlobal;
	}

	inline Type MakeCurrent(const Type InTransformType)
	{
		switch(InTransformType)
		{
			case CurrentLocal:
			case InitialLocal:
			{
				return CurrentLocal;
			}
			default:
			{
				break;
			}
		}
		return CurrentGlobal;
	}

	inline bool IsLocal(const Type InTransformType)
	{
		switch(InTransformType)
		{
			case CurrentLocal:
			case InitialLocal:
			{
				return true;
			}
			default:
			{
				break;
			}
		}
		return false;
	}

	inline bool IsGlobal(const Type InTransformType)
	{
		switch(InTransformType)
		{
			case CurrentGlobal:
			case InitialGlobal:
			{
				return true;
			}
			default:
			{
				break;
			}
		}
		return false;
	}

	inline bool IsInitial(const Type InTransformType)
	{
		switch(InTransformType)
		{
			case InitialLocal:
			case InitialGlobal:
			{
				return true;
			}
			default:
			{
				break;
			}
		}
		return false;
	}

	inline bool IsCurrent(const Type InTransformType)
	{
		switch(InTransformType)
		{
			case CurrentLocal:
			case CurrentGlobal:
			{
				return true;
			}
			default:
			{
				break;
			}
		}
		return false;
	}
}

UENUM()
namespace ERigTransformStorageType
{
	enum Type : int
	{
		Pose,
		Offset,
		Shape,
		NumStorageTypes
	};
}

class FRigCompactTransform
{
public:
	UE_API FRigCompactTransform(FTransform& InTransform);

	enum ERepresentation : uint8
	{
		Float_Zero_Identity_One = 0,
		Float_Zero_Identity_Uniform = 1,
		Float_Zero_Identity_NonUniform = 2,
		Float_Zero_Quat_One = 3,
		Float_Zero_Quat_Uniform = 4,
		Float_Zero_Quat_NonUniform = 5,
		Float_Position_Identity_One = 6,
		Float_Position_Identity_Uniform = 7,
		Float_Position_Identity_NonUniform = 8,
		Float_Position_Quat_One = 9,
		Float_Position_Quat_Uniform = 10,
		Float_Position_Quat_NonUniform = 11,
		Double_Complete = 12,
		Last = Double_Complete,
		Max = Last + 1 
	};

	UE_API void Serialize(FArchive& Ar, const FRigHierarchySerializationSettings& InSettings, ERepresentation* OutRepresentation = nullptr);
	UE_API void Save(FArchive& Ar, const FRigHierarchySerializationSettings& InSettings, ERepresentation* OutRepresentation = nullptr);
	UE_API void Load(FArchive& Ar, const FRigHierarchySerializationSettings& InSettings, ERepresentation* OutRepresentation = nullptr);

private:

	FTransform& Transform;
};

USTRUCT(BlueprintType)
struct FRigTransformDirtyState
{
public:
	GENERATED_BODY()

	FRigTransformDirtyState()
	: StorageIndex(INDEX_NONE)
	{
	}

	const bool& Get(const FRigHierarchyStorage& InStorage) const;
	bool& Get(FRigHierarchyStorage& InStorage);
	UE_API bool Set(FRigHierarchyStorage& InStorage, bool InDirty);
	
	UE_API FRigTransformDirtyState& CopyFrom(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, const FRigTransformDirtyState& InOther);

	FRigTransformDirtyState& operator =(const FRigTransformDirtyState& InOther) = default;

	int32 GetStorageIndex() const
	{
		return StorageIndex;
	}
	int32& GetStorageIndexRef()
	{
		return StorageIndex;
	}
	void SetStorageIndex(int32 InStorageIndex)
	{
		StorageIndex = InStorageIndex;
	}

private:

	int32 StorageIndex;

	friend struct FRigLocalAndGlobalDirtyState;
	friend class URigHierarchy;
	friend class URigHierarchyController;
	friend class FRigHierarchyPoseAdapter;
	friend struct FRigReusableElementStorage<bool>;
	friend struct FRigTransformElement;
	friend struct FRigControlElement;
	friend class FControlRigHierarchyRelinkElementStorage;
};

USTRUCT(BlueprintType)
struct FRigLocalAndGlobalDirtyState
{
	GENERATED_BODY()

public:
	
	FRigLocalAndGlobalDirtyState()
	{
	}

	UE_API FRigLocalAndGlobalDirtyState& CopyFrom(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, const FRigLocalAndGlobalDirtyState& InOther);

	FRigLocalAndGlobalDirtyState& operator =(const FRigLocalAndGlobalDirtyState& InOther) = default;

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "DirtyState")
	FRigTransformDirtyState Local;

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "DirtyState")
	FRigTransformDirtyState Global;

private:
	friend struct FRigCurrentAndInitialDirtyState;
};

USTRUCT(BlueprintType)
struct FRigCurrentAndInitialDirtyState
{
	GENERATED_BODY()

public:
	
	FRigCurrentAndInitialDirtyState()
	{
	}

	// ERigTransformType bit encoding: bit 0 = Current(1)/Initial(0), bit 1 = Global(1)/Local(0)
	bool& GetDirtyFlag(FRigHierarchyStorage& InStorage, const ERigTransformType::Type InTransformType)
	{
		check((uint32)InTransformType < (uint32)ERigTransformType::NumTransformTypes);
		FRigLocalAndGlobalDirtyState& CurrOrInit = (InTransformType & 1) ? Current : Initial;
		return ((InTransformType & 2) ? CurrOrInit.Global : CurrOrInit.Local).Get(InStorage);
	}

	const bool& GetDirtyFlag(const FRigHierarchyStorage& InStorage, const ERigTransformType::Type InTransformType) const
	{
		check((uint32)InTransformType < (uint32)ERigTransformType::NumTransformTypes);
		const FRigLocalAndGlobalDirtyState& CurrOrInit = (InTransformType & 1) ? Current : Initial;
		return ((InTransformType & 2) ? CurrOrInit.Global : CurrOrInit.Local).Get(InStorage);
	}

	bool IsDirty(const FRigHierarchyStorage& InStorage, const ERigTransformType::Type InTransformType) const
	{
		return GetDirtyFlag(InStorage, InTransformType);
	}

	void MarkDirty(FRigHierarchyStorage& InStorage, const ERigTransformType::Type InTransformType)
	{
		ensure(!(GetDirtyFlag(InStorage, ERigTransformType::SwapLocalAndGlobal(InTransformType))));
		GetDirtyFlag(InStorage, InTransformType) = true;
	}

	void MarkClean(FRigHierarchyStorage& InStorage, const ERigTransformType::Type InTransformType)
	{
		GetDirtyFlag(InStorage, InTransformType) = false;
	}

	TStaticArray<int32, ERigTransformType::NumTransformTypes> GetIndices() const
	{
		return {
			Initial.Local.GetStorageIndex(),
			Current.Local.GetStorageIndex(),
			Initial.Global.GetStorageIndex(),
			Current.Global.GetStorageIndex()
		};
	}

	void SetIndices(TConstArrayView<int32> InIndices)
	{
		Initial.Local.SetStorageIndex(InIndices[ERigTransformType::InitialLocal]);
		Current.Local.SetStorageIndex(InIndices[ERigTransformType::CurrentLocal]);
		Initial.Global.SetStorageIndex(InIndices[ERigTransformType::InitialGlobal]);
		Current.Global.SetStorageIndex(InIndices[ERigTransformType::CurrentGlobal]);
	}

	UE_API FRigCurrentAndInitialDirtyState& CopyFrom(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, const FRigCurrentAndInitialDirtyState& InOther);

	FRigCurrentAndInitialDirtyState& operator =(const FRigCurrentAndInitialDirtyState& InOther) = default;

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "DirtyState")
	FRigLocalAndGlobalDirtyState Current;

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "DirtyState")
	FRigLocalAndGlobalDirtyState Initial;

private:

	friend class URigHierarchy;
	friend class URigHierarchyController;
	friend struct FRigTransformElement;
	friend struct FRigControlElement;
};

USTRUCT(BlueprintType)
struct FRigComputedTransform
{
	GENERATED_BODY()

public:
	
	FRigComputedTransform()
	: StorageIndex(INDEX_NONE)
	{}

	UE_API void Save(FArchive& Ar, FRigHierarchyStorage& InStorage, const FRigHierarchySerializationSettings& InSettings, const FRigTransformDirtyState& InDirtyState);
	UE_API void Load(FArchive& Ar, FRigHierarchyStorage& InStorage, const FRigHierarchySerializationSettings& InSettings, FRigTransformDirtyState& InDirtyState);
	
	const FTransform& Get(const FRigHierarchyStorage& InStorage) const;
	FTransform& Get(FRigHierarchyStorage& InStorage);

	UE_API void Set(FRigHierarchyStorage& InStorage, const FTransform& InTransform);

	static bool Equals(const FTransform& A, const FTransform& B, const float InTolerance = 0.0001f)
	{
		return (A.GetTranslation() - B.GetTranslation()).IsNearlyZero(InTolerance) &&
			A.GetRotation().Equals(B.GetRotation(), InTolerance) &&
			(A.GetScale3D() - B.GetScale3D()).IsNearlyZero(InTolerance);
	}

	bool operator == (const FRigComputedTransform& Other) const = default;

	FRigComputedTransform& CopyFrom(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, const FRigComputedTransform& InOther);

	FRigComputedTransform& operator = (const FRigComputedTransform& InOther) = default;

	int32 GetStorageIndex() const
	{
		return StorageIndex;
	}
	int32& GetStorageIndexRef()
	{
		return StorageIndex;
	}
	void SetStorageIndex(int32 InStorageIndex)
	{
		StorageIndex = InStorageIndex;
	}

private:

	int32 StorageIndex;

	friend struct FRigLocalAndGlobalTransform;
	friend class URigHierarchy;
	friend class URigHierarchyController;
	friend class FRigHierarchyPoseAdapter;
	friend struct FRigReusableElementStorage<FTransform>;
	friend struct FRigTransformElement;
	friend struct FRigControlElement;
	friend class FControlRigHierarchyRelinkElementStorage;
};

USTRUCT(BlueprintType)
struct FRigLocalAndGlobalTransform
{
	GENERATED_BODY()

public:
	
	FRigLocalAndGlobalTransform()
    : Local()
    , Global()
	{}

	UE_API void Save(FArchive& Ar, FRigHierarchyStorage& InStorage, const FRigHierarchySerializationSettings& InSettings, const FRigLocalAndGlobalDirtyState& InDirtyState);
	UE_API void Load(FArchive& Ar, FRigHierarchyStorage& InStorage, const FRigHierarchySerializationSettings& InSettings, FRigLocalAndGlobalDirtyState& OutDirtyState);

	UE_DEPRECATED(5.9, "Save now requires FRigHierarchyStorage -- use Save(Ar, InStorage, InSettings, InDirtyState).")
	void Save(FArchive& Ar, const FRigHierarchySerializationSettings& InSettings, const FRigLocalAndGlobalDirtyState& InDirtyState)
	{
		ensureMsgf(false, TEXT("Save without FRigHierarchyStorage is deprecated."));
	}
	UE_DEPRECATED(5.9, "Load now requires FRigHierarchyStorage -- use Load(Ar, InStorage, InSettings, OutDirtyState).")
	void Load(FArchive& Ar, const FRigHierarchySerializationSettings& InSettings, FRigLocalAndGlobalDirtyState& OutDirtyState)
	{
		ensureMsgf(false, TEXT("Load without FRigHierarchyStorage is deprecated."));
	}

	FRigLocalAndGlobalTransform& operator =(const FRigLocalAndGlobalTransform& InOther) = default;

	bool operator == (const FRigLocalAndGlobalTransform& Other) const = default;

	FRigLocalAndGlobalTransform& CopyFrom(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, const FRigLocalAndGlobalTransform& InOther);

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Pose")
	FRigComputedTransform Local;

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Pose")
	FRigComputedTransform Global;

private:
	
	friend struct FRigCurrentAndInitialTransform;
};

USTRUCT(BlueprintType)
struct FRigCurrentAndInitialTransform
{
	GENERATED_BODY()

public:
	
	FRigCurrentAndInitialTransform()
    : Current()
    , Initial()
	{}

	// ERigTransformType bit encoding: bit 0 = Current(1)/Initial(0), bit 1 = Global(1)/Local(0)
	const FRigComputedTransform& operator[](const ERigTransformType::Type InTransformType) const
	{
		check((uint32)InTransformType < (uint32)ERigTransformType::NumTransformTypes);
		const FRigLocalAndGlobalTransform& CurrOrInit = (InTransformType & 1) ? Current : Initial;
		return (InTransformType & 2) ? CurrOrInit.Global : CurrOrInit.Local;
	}

	FRigComputedTransform& operator[](const ERigTransformType::Type InTransformType)
	{
		check((uint32)InTransformType < (uint32)ERigTransformType::NumTransformTypes);
		FRigLocalAndGlobalTransform& CurrOrInit = (InTransformType & 1) ? Current : Initial;
		return (InTransformType & 2) ? CurrOrInit.Global : CurrOrInit.Local;
	}

	const FTransform& Get(const FRigHierarchyStorage& InStorage, const ERigTransformType::Type InTransformType) const
	{
		return operator[](InTransformType).Get(InStorage);
	}

	void Set(FRigHierarchyStorage& InStorage, const ERigTransformType::Type InTransformType, const FTransform& InTransform)
	{
		operator[](InTransformType).Set(InStorage, InTransform);
	}

	TStaticArray<int32, ERigTransformType::NumTransformTypes> GetIndices() const
	{
		return {
			Initial.Local.GetStorageIndex(),
			Current.Local.GetStorageIndex(),
			Initial.Global.GetStorageIndex(),
			Current.Global.GetStorageIndex()
		};
	}

	void SetIndices(TConstArrayView<int32> InIndices)
	{
		Initial.Local.SetStorageIndex(InIndices[ERigTransformType::InitialLocal]);
		Current.Local.SetStorageIndex(InIndices[ERigTransformType::CurrentLocal]);
		Initial.Global.SetStorageIndex(InIndices[ERigTransformType::InitialGlobal]);
		Current.Global.SetStorageIndex(InIndices[ERigTransformType::CurrentGlobal]);
	}

	UE_API void Save(FArchive& Ar, FRigHierarchyStorage& InStorage, const FRigHierarchySerializationSettings& InSettings, const FRigCurrentAndInitialDirtyState& InDirtyState);
	UE_API void Load(FArchive& Ar, FRigHierarchyStorage& InStorage, const FRigHierarchySerializationSettings& InSettings, FRigCurrentAndInitialDirtyState& OutDirtyState);

	UE_DEPRECATED(5.9, "Save now requires FRigHierarchyStorage -- use Save(Ar, InStorage, InSettings, InDirtyState).")
	void Save(FArchive& Ar, const FRigHierarchySerializationSettings& InSettings, const FRigCurrentAndInitialDirtyState& InDirtyState)
	{
		ensureMsgf(false, TEXT("Save without FRigHierarchyStorage is deprecated."));
	}
	UE_DEPRECATED(5.9, "Load now requires FRigHierarchyStorage -- use Load(Ar, InStorage, InSettings, OutDirtyState).")
	void Load(FArchive& Ar, const FRigHierarchySerializationSettings& InSettings, FRigCurrentAndInitialDirtyState& OutDirtyState)
	{
		ensureMsgf(false, TEXT("Load without FRigHierarchyStorage is deprecated."));
	}

	bool operator == (const FRigCurrentAndInitialTransform& Other) const = default;

	FRigCurrentAndInitialTransform& CopyFrom(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, const FRigCurrentAndInitialTransform& InOther);

	FRigCurrentAndInitialTransform& operator =(const FRigCurrentAndInitialTransform& InOther) = default;

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Pose")
	FRigLocalAndGlobalTransform Current;

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Pose")
	FRigLocalAndGlobalTransform Initial;
	
private:
	
	friend class URigHierarchy;
	friend class URigHierarchyController;
	friend struct FRigTransformElement;
	friend struct FRigControlElement;
};

USTRUCT(BlueprintType)
struct FRigPreferredEulerAngles
{
	GENERATED_BODY()

	static constexpr EEulerRotationOrder DefaultRotationOrder = EEulerRotationOrder::YZX;

	FRigPreferredEulerAngles()
	: RotationOrder(DefaultRotationOrder) // default for rotator
	, Current(FVector::ZeroVector)
	, Initial(FVector::ZeroVector)
	{}

	UE_API void Save(FArchive& Ar);
	UE_API void Load(FArchive& Ar);

	bool operator == (const FRigPreferredEulerAngles& Other) const
	{
		return RotationOrder == Other.RotationOrder &&
			Current == Other.Current &&
			Initial == Other.Initial;
	}

	UE_API void Reset();
	FVector& Get(bool bInitial = false)
	{
		return bInitial ? Initial : Current;
	}
	const FVector& Get(bool bInitial = false) const
	{
		return bInitial ? Initial : Current;
	}
	UE_API FRotator GetRotator(bool bInitial = false) const;
	UE_API FRotator SetRotator(const FRotator& InValue, bool bInitial = false, bool bFixEulerFlips = false);
	UE_API FVector GetAngles(bool bInitial = false, EEulerRotationOrder InRotationOrder = DefaultRotationOrder) const;
	UE_API void SetAngles(const FVector& InValue, bool bInitial = false, EEulerRotationOrder InRotationOrder = DefaultRotationOrder, bool bFixEulerFlips = false);
	UE_API void SetRotationOrder(EEulerRotationOrder InRotationOrder);


	UE_API FRotator GetRotatorFromQuat(const FQuat& InQuat) const;
	UE_API FQuat GetQuatFromRotator(const FRotator& InRotator) const;
	
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Pose")
	EEulerRotationOrder RotationOrder;

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Pose")
	FVector Current;

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Pose")
	FVector Initial;
};


struct FRigElementHandle
{
public:

	FRigElementHandle()
		: Hierarchy(nullptr)
		, Key()
	{}

	UE_API FRigElementHandle(URigHierarchy* InHierarchy, const FRigElementKey& InKey);
	UE_API FRigElementHandle(URigHierarchy* InHierarchy, const FRigBaseElement* InElement);

	bool IsValid() const { return Get() != nullptr; }
	operator bool() const { return IsValid(); }
	
	const URigHierarchy* GetHierarchy() const { return Hierarchy.Get(); }
	URigHierarchy* GetHierarchy() { return Hierarchy.Get(); }
	const FRigElementKey& GetKey() const { return Key; }

	UE_API const FRigBaseElement* Get() const;
	UE_API FRigBaseElement* Get();

	template<typename T>
	T* Get()
	{
		return Cast<T>(Get());
	}

	template<typename T>
	const T* Get() const
	{
		return Cast<T>(Get());
	}

	template<typename T>
	T* GetChecked()
	{
		return CastChecked<T>(Get());
	}

	template<typename T>
	const T* GetChecked() const
	{
		return CastChecked<T>(Get());
	}

private:

	TWeakObjectPtr<URigHierarchy> Hierarchy;
	FRigElementKey Key;
};

struct FRigComponentHandle
{
public:

	FRigComponentHandle()
		: Key()
	{
	}

	UE_API FRigComponentHandle(URigHierarchy* InHierarchy, const FRigComponentKey& InKey);
	UE_API FRigComponentHandle(URigHierarchy* InHierarchy, const FRigBaseComponent* InComponent);

	bool IsValid() const { return Get() != nullptr; }
	operator bool() const { return IsValid(); }
	
	const URigHierarchy* GetHierarchy() const { return Hierarchy.Get(); }
	URigHierarchy* GetHierarchy() { return Hierarchy.Get(); }
	const FRigElementKey& GetElementKey() const { return Key.ElementKey; }
	const FRigComponentKey& GetComponentKey() const { return Key; }
	const FName& GetComponentName() const { return Key.Name; }

	UE_API const FRigBaseComponent* Get() const;
	UE_API FRigBaseComponent* Get();

	template<typename T>
	T* Get()
	{
		return Cast<T>(Get());
	}

	template<typename T>
	const T* Get() const
	{
		return Cast<T>(Get());
	}

	template<typename T>
	T* GetChecked()
	{
		return CastChecked<T>(Get());
	}

	template<typename T>
	const T* GetChecked() const
	{
		return CastChecked<T>(Get());
	}

private:

	TWeakObjectPtr<URigHierarchy> Hierarchy;
	FRigComponentKey Key;
};

USTRUCT(BlueprintType)
struct FRigElementWeight
{
public:
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Weight)
	float Location = 1.f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Weight)
	float Rotation = 1.f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Weight)
	float Scale = 1.f;

	FRigElementWeight() = default;

	FRigElementWeight(float InWeight)
		: Location(InWeight)
		, Rotation(InWeight)
		, Scale(InWeight)
	{}

	FRigElementWeight(float InLocation, float InRotation, float InScale)
		: Location(InLocation)
		, Rotation(InRotation)
		, Scale(InScale)
	{}

	friend FArchive& operator <<(FArchive& Ar, FRigElementWeight& Weight)
	{
		Ar << Weight.Location;
		Ar << Weight.Rotation;
		Ar << Weight.Scale;
		return Ar;
	}

	bool AffectsLocation() const
	{
		return Location > SMALL_NUMBER;
	}

	bool AffectsRotation() const
	{
		return Rotation > SMALL_NUMBER;
	}

	bool AffectsScale() const
	{
		return Scale > SMALL_NUMBER;
	}

	bool IsAlmostZero() const
	{
		return !AffectsLocation() && !AffectsRotation() && !AffectsScale();
	}

	friend FRigElementWeight operator *(FRigElementWeight InWeight, float InScale)
	{
		return FRigElementWeight(InWeight.Location * InScale, InWeight.Rotation * InScale, InWeight.Scale * InScale);
	}

	friend FRigElementWeight operator *(float InScale, FRigElementWeight InWeight)
	{
		return FRigElementWeight(InWeight.Location * InScale, InWeight.Rotation * InScale, InWeight.Scale * InScale);
	}
};

USTRUCT()
struct UE_DEPRECATED(5.9, "FRigElementParentConstraint has been deprecated, please use Hierarchy to obtain Constraint Topology data or full list of ConstraintRef elements.") FRigElementParentConstraint
{
	GENERATED_BODY()

	FRigElementKey ParentElementKey;
	UE_DEPRECATED(5.9, "ParentElement pointer has been deprecated, please use ParentElementKey instead")
	FRigTransformElement* ParentElement_DEPRECATED = nullptr;
	FRigElementWeight Weight;
	FRigElementWeight InitialWeight;
	FName DisplayLabel = NAME_None;
	mutable FTransform Cache = FTransform::Identity;
	mutable bool bCacheIsDirty = true;
		
	FRigElementParentConstraint() = default;

	const FRigElementWeight& GetWeight(bool bInitial = false) const
	{
		return bInitial ? InitialWeight : Weight;
	}

	void CopyPose(const FRigElementParentConstraint& InOther, bool bCurrent, bool bInitial)
	{
		if(bCurrent)
		{
			Weight = InOther.Weight;
		}
		if(bInitial)
		{
			InitialWeight = InOther.InitialWeight;
		}
		bCacheIsDirty = true;
	}
};

struct FRigTransformElement;

/**
 * Topology side of a multi-parent constraint: identifies the parent element and its
 * display label. Stored on the multi-parent element itself and contributes to the
 * topology hash. Pair with FRigElementParentConstraintData for runtime weights/cache.
 */
USTRUCT()
struct FRigElementParentConstraintTopology
{
	GENERATED_BODY()

	FRigElementParentConstraintTopology() = default;

	FRigElementParentConstraintTopology(FRigTransformElement* InParent, const FName& InDisplayLabel);

	const FRigTransformElement* GetParent() const
	{
		return const_cast<FRigElementParentConstraintTopology*>(this)->GetParent();
	}

	FRigTransformElement* GetParent() { return Parent; }

	void SetParent(FRigTransformElement* InParent) { Parent = InParent; }

	UE_API FRigElementKey GetParentElementKey() const;

	const FName& GetDisplayLabel() const { return DisplayLabel; }
	void SetDisplayLabel(const FName& InDisplayLabel) { DisplayLabel = InDisplayLabel; }

	UE_API void Save(FArchive& Ar);
	UE_API void Load(FArchive& Ar, URigHierarchy* OwnerHierarchy);

private:
	FRigTransformElement* Parent = nullptr;
	FName DisplayLabel = NAME_None;

	friend struct FRigMultiParentElement;
	friend struct FRigElementParentConstraintRef;
};

/**
 * Runtime side of a multi-parent constraint: weights, cached blended transform, and
 * dirty flag. Stored separately from FRigElementParentConstraintTopology so weight
 * changes do not bump the topology hash or invalidate shared topology copies.
 */
USTRUCT()
struct FRigElementParentConstraintData
{
	GENERATED_BODY()

	
	FRigElementParentConstraintData() = default;

	explicit FRigElementParentConstraintData(const FRigElementWeight& InInitialWeight)
		: InitialWeight(InInitialWeight)
		, CurrentWeight(InInitialWeight)
	{}
	FRigElementParentConstraintData(const FRigElementWeight& InInitialWeight, const FRigElementWeight& InCurrentWeight)
		: InitialWeight(InInitialWeight)
		, CurrentWeight(InCurrentWeight)
	{}

	const FRigElementWeight& GetCurrentWeight() const
	{
		return CurrentWeight;
	}
	void SetCurrentWeight(const FRigElementWeight& InValue)
	{
		CurrentWeight = InValue;
	}

	const FRigElementWeight& GetInitialWeight() const
	{
		return InitialWeight;
	}
	void SetInitialWeight(const FRigElementWeight& InValue)
	{
		InitialWeight = InValue;
	}

	const FRigElementWeight& GetWeight(bool bInitial) const
	{
		return bInitial ? InitialWeight : CurrentWeight;
	}
	void SetWeight(const FRigElementWeight& InValue, bool bInitial)
	{
		bInitial ? InitialWeight = InValue : CurrentWeight = InValue;
	}

	const FTransform& GetCache() const
	{
		return Cache;
	}
	void SetCache(const FTransform& InValue) const
	{
		Cache = InValue;
	}

	bool IsCacheDirty() const { return bCacheIsDirty;}
	void SetCacheDirty() const { bCacheIsDirty = true; }
	void ResetCacheDirty() const { bCacheIsDirty = false; }

	FRigElementParentConstraintData(const FRigElementParentConstraintData& InOther)
	{
		CurrentWeight = InOther.CurrentWeight;
		InitialWeight = InOther.InitialWeight;
		SetCacheDirty();
	}

	FRigElementParentConstraintData& operator= (const FRigElementParentConstraintData& InOther)
	{
		CurrentWeight = InOther.CurrentWeight;
		InitialWeight = InOther.InitialWeight;
		SetCacheDirty();

		return *this;
	}

	void CopyPose(const FRigElementParentConstraintData& InOther, bool bCurrent, bool bInitial)
	{
		if (bCurrent)
		{
			CurrentWeight = InOther.CurrentWeight;
		}
		if (bInitial)
		{
			InitialWeight = InOther.InitialWeight;
		}
		SetCacheDirty();
	}

	UE_API void Save(FArchive& Ar);
	UE_API void Load(FArchive& Ar);

	private:
		FRigElementWeight InitialWeight;
		FRigElementWeight CurrentWeight;

		mutable FTransform Cache = FTransform::Identity;
		mutable bool bCacheIsDirty = true;

		friend struct FRigMultiParentElement;
		friend struct FRigElementParentConstraintRef;
};

/**
 * Read/write view that re-binds the topology + data split of a multi-parent constraint
 * back into the single logical record callers expect. Holds references into both
 * FRigElementParentConstraintTopology and FRigElementParentConstraintData -- never owns.
 */
struct FRigElementParentConstraintRef
{
	FRigElementParentConstraintRef(FRigElementParentConstraintTopology& InParentConstraintTopology, FRigElementParentConstraintData& InParentConstraintData)
		: Parent(InParentConstraintTopology.Parent)
		, DisplayLabel(InParentConstraintTopology.DisplayLabel)
		, Weight(InParentConstraintData.CurrentWeight)
		, InitialWeight(InParentConstraintData.InitialWeight)
		, Cache(InParentConstraintData.Cache)
		, bCacheIsDirty(InParentConstraintData.bCacheIsDirty)
	{}

	const FRigElementWeight& GetWeight(bool bInitial = false) const
	{
		return bInitial ? InitialWeight : Weight;
	}

	const FRigTransformElement* GetParent() const { return Parent; }
	FRigTransformElement* GetParent() { return Parent; }
	UE_API FRigElementKey GetParentKey() const;
	const FName& GetDisplayLabel() const { return DisplayLabel; }
	const FRigElementWeight& GetInitialWeight() const { return InitialWeight; }
	const FTransform& GetCache() const { return Cache; }
	bool IsCacheDirty() const { return bCacheIsDirty; }
	void SetCacheDirty(bool bInCacheDirty) { bCacheIsDirty = bInCacheDirty; }
	void UpdateCache(const FTransform& InTransform) { Cache = InTransform; bCacheIsDirty = false; }

private:
	FRigTransformElement*& Parent;
	FName& DisplayLabel;
	FRigElementWeight& Weight;
	FRigElementWeight& InitialWeight;
	FTransform& Cache;
	bool& bCacheIsDirty;
};

struct FRigElementParentConstraints
{
	FRigElementParentConstraints(TArray<FRigElementParentConstraintTopology>& InParentConstraints, TArray<FRigElementParentConstraintData>& InParentConstraintsData, TMap<FRigElementKey, int32>& InIndexLookup)
		: ParentConstraints(InParentConstraints)
		, ParentConstraintsData(InParentConstraintsData)
		, IndexLookup(InIndexLookup)
	{
		check(ParentConstraints.Num() == ParentConstraintsData.Num());
	}

	const FRigElementParentConstraintRef operator[] (int32 Index) const
	{
		check(ParentConstraints.Num() == ParentConstraintsData.Num());
		check(ParentConstraints.IsValidIndex(Index));
		check(ParentConstraintsData.IsValidIndex(Index));
		return FRigElementParentConstraintRef(ParentConstraints[Index], ParentConstraintsData[Index]);
	}

	FRigElementParentConstraintRef operator[] (int32 Index)
	{
		check(ParentConstraints.Num() == ParentConstraintsData.Num());
		check(ParentConstraints.IsValidIndex(Index));
		check(ParentConstraintsData.IsValidIndex(Index));
		return FRigElementParentConstraintRef(ParentConstraints[Index], ParentConstraintsData[Index]);
	}

	int32 Num() const
	{
		check(ParentConstraints.Num() == ParentConstraintsData.Num());
		return ParentConstraints.Num();
	}

	bool IsValidIndex(int32 Index) const
	{
		check(ParentConstraints.Num() == ParentConstraintsData.Num());
		return ParentConstraints.IsValidIndex(Index);
	}

	void RemoveAt(int32 Index)
	{
		check(ParentConstraints.Num() == ParentConstraintsData.Num());
		check(ParentConstraints.IsValidIndex(Index));
		check(ParentConstraintsData.IsValidIndex(Index));
		ParentConstraints.RemoveAt(Index);
		ParentConstraintsData.RemoveAt(Index);
	}

	const TMap<FRigElementKey, int32>& GetIndexLookup() const { return IndexLookup; }
	TMap<FRigElementKey, int32>& GetIndexLookup() { return IndexLookup; }

private:
	TArray<FRigElementParentConstraintTopology>& ParentConstraints;
	TArray<FRigElementParentConstraintData>& ParentConstraintsData;
	TMap<FRigElementKey, int32>& IndexLookup;
};

#if URIGHIERARCHY_ENSURE_CACHE_VALIDITY
typedef TArray<FRigElementParentConstraintRef, TInlineAllocator<8>> FRigElementParentConstraintArray;
#else
typedef TArray<FRigElementParentConstraintRef, TInlineAllocator<1>> FRigElementParentConstraintArray;
#endif

USTRUCT(BlueprintType)
struct FRigElementKeyWithLabel
{
	GENERATED_BODY()

	FRigElementKeyWithLabel()
		: Key()
		, Label(NAME_None)
	{
	}
	
	explicit FRigElementKeyWithLabel(const FRigElementKey& InKey, const FName& InLabel = NAME_None)
		: Key(InKey)
		, Label(InLabel)
	{
	}

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Customization, meta=(DisplayName="Item"))
	FRigElementKey Key;

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Customization)
	FName Label;

	const FName& GetLabel() const
	{
		return Label.IsNone() ? Key.Name : Label;
	}

	friend uint32 GetTypeHash(const FRigElementKeyWithLabel& InKeyWithLabel)
	{
		return GetTypeHash(InKeyWithLabel.Key);
	}

	bool operator ==(const FRigElementKeyWithLabel& InOther) const
	{
		return InOther.Key == Key && InOther.Label == Label;
	}

	bool operator ==(const FRigElementKey& InOther) const
	{
		return InOther == Key;
	}

	friend FArchive& operator<<(FArchive& Ar, FRigElementKeyWithLabel& KeyWithLabel)
	{
		Ar << KeyWithLabel.Key;
		Ar << KeyWithLabel.Label;
		return Ar;
	}
};

USTRUCT(BlueprintType)
struct FRigControlElementCustomization
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Customization)
	TArray<FRigElementKeyWithLabel> AvailableSpaces;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Customization)
	TArray<FRigElementKey> RemovedSpaces;
};

UENUM(BlueprintType)
enum class ERigControlTransformChannel : uint8
{
	TranslationX,
	TranslationY,
	TranslationZ,
	Pitch,
	Yaw,
	Roll,
	ScaleX,
	ScaleY,
	ScaleZ
};

USTRUCT(BlueprintType)
struct FRigControlSettings
{
	GENERATED_BODY()

	UE_API FRigControlSettings();

	UE_API void Save(FArchive& Ar);
	UE_API void Load(FArchive& Ar);

	friend uint32 GetTypeHash(const FRigControlSettings& Settings);

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Control)
	ERigControlAnimationType AnimationType;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Control, meta=(DisplayName="Value Type"))
	ERigControlType ControlType;

	/**
	 * How a layered rig combines the sequencer value for this control with the value produced by the
	 * backwards solve. This has no effect unless the rig is layered.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Control, meta=(DisplayName="Layered Combine Mode"))
	ERigControlLayeredCombineMode LayeredCombineMode;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Control)
	FName DisplayName;

	/** the primary axis to use for float controls */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Control)
	ERigControlAxis PrimaryAxis;

	/** If Created from a Curve  Container*/
	UPROPERTY(transient)
	bool bIsCurve;

	/** True if the control has limits. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Limits)
	TArray<FRigControlLimitEnabled> LimitEnabled;

	/**
	 * True if the limits should be drawn in debug.
	 * For this to be enabled you need to have at least one min and max limit turned on.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Limits)
	bool bDrawLimits;

	/** The minimum limit of the control's value */
	UPROPERTY(BlueprintReadWrite, Category = Limits)
	FRigControlValue MinimumValue;

	/** The maximum limit of the control's value */
	UPROPERTY(BlueprintReadWrite, Category = Limits)
	FRigControlValue MaximumValue;

	/** Set to true if the shape is currently visible in 3d */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Shape)
	bool bShapeVisible;

	///** Defines how the shape visibility should be changed */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Shape)
	ERigControlVisibility ShapeVisibility;

	///* This is optional UI setting - this doesn't mean this is always used, but it is optional for manipulation layer to use this*/
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Shape)
	FName ShapeName;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Shape)
	FLinearColor ShapeColor;

	/** If the control is transient and only visible in the control rig editor */
	UPROPERTY(BlueprintReadWrite, Category = Control)
	bool bIsTransientControl;

	/** If the control is integer it can use this enum to choose values */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Control)
	TObjectPtr<UEnum> ControlEnum;

	/**
	 * The User interface customization used for a control
	 * This will be used as the default content for the space picker and other widgets
	 */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Animation, meta = (DisplayName = "Customization"))
	FRigControlElementCustomization Customization;

	/**
	 * The list of driven controls for this proxy control.
	 */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Animation)
	TArray<FRigElementKey> DrivenControls;

	/**
	 * The list of previously driven controls - prior to a procedural change
	 */
	TArray<FRigElementKey> PreviouslyDrivenControls;

	/**
	 * If set to true the animation channel will be grouped with the parent control in sequencer
	 */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Animation)
	bool bGroupWithParentControl;

	/**
	 * Allow to space switch only to the available spaces
	 */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Animation)
	bool bRestrictSpaceSwitching;

	/**
	 * Filtered Visible Transform channels. If this is empty everything is visible
	 */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Animation)
	TArray<ERigControlTransformChannel> FilteredChannels;

	/**
	 * The euler rotation order this control prefers for animation, if we aren't using default UE rotator
	 */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Animation)
	EEulerRotationOrder PreferredRotationOrder;

	/**
	* Whether to use a specified rotation order or just use the default FRotator order and conversion functions
	*/
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Animation)
	bool bUsePreferredRotationOrder;

	/**
	* The euler rotation order this control prefers for animation if it is active. If not set then we use the default UE rotator.
	*/
	TOptional<EEulerRotationOrder> GetRotationOrder() const
	{
		TOptional<EEulerRotationOrder> RotationOrder;
		if (bUsePreferredRotationOrder)
		{
			RotationOrder = PreferredRotationOrder;
		}
		return RotationOrder;
	}

	/**
	*  Set the rotation order if the rotation is set otherwise use default rotator
	*/
	void SetRotationOrder(const TOptional<EEulerRotationOrder>& EulerRotation)
	{
		if (EulerRotation.IsSet())
		{
			bUsePreferredRotationOrder = true;
			PreferredRotationOrder = EulerRotation.GetValue();
		}
		else
		{
			bUsePreferredRotationOrder = false;
		}
	}

#if WITH_EDITORONLY_DATA
	/**
	 * Deprecated properties.
	 */
	UPROPERTY(meta=(DeprecatedProperty, DeprecationMessage = "Use animation_type instead."))
	bool bAnimatable_DEPRECATED = true;
	
	UPROPERTY(meta=(DeprecatedProperty, DeprecationMessage = "Use animation_type or shape_visible instead."))
	bool bShapeEnabled_DEPRECATED = true;
#endif

	/**
	 * Transient storage for overrides when changing the shape transform
	 */
	UPROPERTY(BlueprintReadOnly, Transient, Category = Animation)
	FTransform ShapeTransform;
	
	/** Applies the limits expressed by these settings to a value */
	void ApplyLimits(FRigControlValue& InOutValue) const
	{
		InOutValue.ApplyLimits(LimitEnabled, ControlType, MinimumValue, MaximumValue);
	}

	/** Applies the limits expressed by these settings to a transform */
	void ApplyLimits(FTransform& InOutValue) const
	{
		FRigControlValue Value;
		Value.SetFromTransform(InOutValue, ControlType, PrimaryAxis);
		ApplyLimits(Value);
		InOutValue = Value.GetAsTransform(ControlType, PrimaryAxis);
	}

	FRigControlValue GetIdentityValue() const
	{
		FRigControlValue Value;
		Value.SetFromTransform(FTransform::Identity, ControlType, PrimaryAxis);
		return Value;
	}

	UE_API bool operator == (const FRigControlSettings& InOther) const;

	bool operator != (const FRigControlSettings& InOther) const
	{
		return !(*this == InOther);
	}

	UE_API void SetupLimitArrayForType(bool bLimitTranslation = false, bool bLimitRotation = false, bool bLimitScale = false);

	bool IsAnimatable() const
	{
		return (AnimationType == ERigControlAnimationType::AnimationControl) ||
			(AnimationType == ERigControlAnimationType::AnimationChannel);
	}

	bool ShouldBeGrouped() const
	{
		return IsAnimatable() && bGroupWithParentControl;
	}

	bool SupportsShape() const
	{
		return (AnimationType != ERigControlAnimationType::AnimationChannel) &&
			(ControlType != ERigControlType::Bool);
	}

	bool IsVisible() const
	{
		return SupportsShape() && bShapeVisible;
	}
	
	bool SetVisible(bool bVisible, bool bForce = false)
	{
		if(!bForce)
		{
			if(AnimationType == ERigControlAnimationType::ProxyControl)
			{
				if(ShapeVisibility == ERigControlVisibility::BasedOnSelection)
				{
					return false;
				}
			}
		}
		
		if(SupportsShape())
		{
			if(bShapeVisible == bVisible)
			{
				return false;
			}
			bShapeVisible = bVisible;
		}
		return SupportsShape();
	}

	bool IsSelectable(bool bRespectVisibility = true) const
	{
		return (AnimationType == ERigControlAnimationType::AnimationControl ||
			AnimationType == ERigControlAnimationType::ProxyControl) &&
			(IsVisible() || !bRespectVisibility);
	}

	void SetAnimationTypeFromDeprecatedData(bool bAnimatable, bool bShapeEnabled)
	{
		if(bAnimatable)
		{
			if(bShapeEnabled && (ControlType != ERigControlType::Bool))
			{
				AnimationType = ERigControlAnimationType::AnimationControl;
			}
			else
			{
				AnimationType = ERigControlAnimationType::AnimationChannel;
			}
		}
		else
		{
			AnimationType = ERigControlAnimationType::ProxyControl;
		}
	}
};

USTRUCT(BlueprintType)
struct FRigControlShapeData
{
	GENERATED_BODY()

	UE_API void Save(FArchive& Ar);
	UE_API void Load(FArchive& Ar);

	UE_API bool IsVisible(const FControlSettingsTopology& ControlSettings) const;

	UE_API bool SetVisible(const FControlSettingsTopology& ControlSettings, bool bVisible, bool bForce = false);

	/* This is optional UI setting - this doesn't mean this is always used, but it is optional for manipulation layer to use this*/
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Shape)
	FName ShapeName = NAME_None;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Shape)
	FLinearColor ShapeColor = FLinearColor::Black;

	/**
	 * Transient storage for overrides when changing the shape transform
	 */
	UPROPERTY(BlueprintReadOnly, Transient, Category = Animation)
	FTransform ShapeTransform = FTransform::Identity;

	/** Defines how the shape visibility should be changed */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Shape)
	ERigControlVisibility ShapeVisibility = ERigControlVisibility::UserDefined;

	/** Set to true if the shape is currently visible in 3d */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Shape)
	bool bShapeVisible = false;
};

/**
 * Topology-affecting subset of FRigControlSettings. Splits off the fields that
 * contribute to the topology hash (animation type, control type, limits, axis,
 * filtered channels, rotation order) so changing only the data layer (shape colour,
 * driven controls, customization) does not force a topology copy-on-write.
 */
USTRUCT(BlueprintType)
struct FControlSettingsTopology
{
	GENERATED_BODY()

	FControlSettingsTopology() = default;
	UE_API FControlSettingsTopology(const FRigControlSettings& InSettings);

	UE_API void Save(FArchive& Ar);
	UE_API void Load(FArchive& Ar);

	friend uint32 GetTypeHash(const FControlSettingsTopology& Settings);

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Control)
	ERigControlAnimationType AnimationType = ERigControlAnimationType::AnimationControl;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Control, meta=(DisplayName="Value Type"))
	ERigControlType ControlType = ERigControlType::EulerTransform;

	/**
	 * How a layered rig combines the sequencer value for this control with the value produced by the
	 * backwards solve. This has no effect unless the rig is layered.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Control, meta=(DisplayName="Layered Combine Mode"))
	ERigControlLayeredCombineMode LayeredCombineMode = ERigControlLayeredCombineMode::Default;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Control)
	FName DisplayName = NAME_None;

	/** the primary axis to use for float controls */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Control)
	ERigControlAxis PrimaryAxis = ERigControlAxis::X;

	/** If Created from a Curve  Container*/
	UPROPERTY(transient)
	bool bIsCurve = false;

	/** True if the control has limits. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Limits)
	TArray<FRigControlLimitEnabled> LimitEnabled;

	/**
	 * True if the limits should be drawn in debug.
	 * For this to be enabled you need to have at least one min and max limit turned on.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Limits)
	bool bDrawLimits = true;

	/** The minimum limit of the control's value */
	UPROPERTY(BlueprintReadWrite, Category = Limits)
	FRigControlValue MinimumValue;

	/** The maximum limit of the control's value */
	UPROPERTY(BlueprintReadWrite, Category = Limits)
	FRigControlValue MaximumValue;

	/** Set to true if the shape is currently visible in 3d */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Shape)
	bool bShapeVisible = true;

	/** If the control is transient and only visible in the control rig editor */
	UPROPERTY(BlueprintReadWrite, Category = Control)
	bool bIsTransientControl = false;

	/** If the control is integer it can use this enum to choose values */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Control)
	TObjectPtr<UEnum> ControlEnum;

	/**
	 * If set to true the animation channel will be grouped with the parent control in sequencer
	 */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Animation)
	bool bGroupWithParentControl = false;

	/**
	 * Allow to space switch only to the available spaces
	 */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Animation)
	bool bRestrictSpaceSwitching = false;

	/**
	 * Filtered Visible Transform channels. If this is empty everything is visible
	 */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Animation)
	TArray<ERigControlTransformChannel> FilteredChannels;

	/**
	 * The euler rotation order this control prefers for animation, if we aren't using default UE rotator
	 */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Animation)
	EEulerRotationOrder PreferredRotationOrder = FRigPreferredEulerAngles::DefaultRotationOrder;

	/**
	* Whether to use a specified rotation order or just use the default FRotator order and conversion functions
	*/
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Animation)
	bool bUsePreferredRotationOrder = true;

	/**
	* The euler rotation order this control prefers for animation if it is active. If not set then we use the default UE rotator.
	*/
	UE_API TOptional<EEulerRotationOrder> GetRotationOrder() const;

	/**
	*  Set the rotation order if the rotation is set otherwise use default rotator
	*/
	UE_API void SetRotationOrder(const TOptional<EEulerRotationOrder>& EulerRotation);

	/** Applies the limits expressed by these settings to a value */
	UE_API void ApplyLimits(FRigControlValue& InOutValue) const;

	/** Applies the limits expressed by these settings to a transform */
	UE_API void ApplyLimits(FTransform& InOutValue) const;

	/**
	 * Returns the values of the control enum which are within the enabled limits.
	 * The array is empty if these settings don't restrict an enum at all - that is if the control
	 * is not an integer control with an enum, or if no limit is enabled - and also if the enabled
	 * limits exclude every value of the enum, in which case the limits cannot be satisfied and are
	 * treated as no restriction. Consumers offering the values to the user, such as SEnumComboBox,
	 * offer every value of the enum for an empty array.
	 */
	UE_API TArray<int32> GetLimitedEnumValues() const;

	UE_API FRigControlValue GetIdentityValue() const;

	/**
	 * True when this control's value can compose with the value from a layered rig's backwards solve.
	 * False for bool, enum backed integer and proxy controls, which cannot - so their combine mode is
	 * forced to Override whatever the author set.
	 */
	UE_API bool TypeAllowsAdditiveValues() const;

	UE_API bool operator == (const FControlSettingsTopology& InOther) const;
	UE_API bool operator != (const FControlSettingsTopology& InOther) const;

	// Compares this topology-half against the topology-relevant fields of a unified FRigControlSettings,
	// without materialising a temporary FControlSettingsTopology. Equivalent to:
	//     FControlSettingsTopology Tmp; Tmp.CopyFrom(InSettings); return *this == Tmp;
	// but no stack copy, no TArray heap allocations.
	UE_API bool HasEqualTopologyData(const FRigControlSettings& InSettings) const;

	UE_API void SetupLimitArrayForType(bool bLimitTranslation = false, bool bLimitRotation = false, bool bLimitScale = false);

	UE_API bool IsSelectable(bool bInIsVisible, bool bInRespectVisibility = true) const;

	UE_API bool IsAnimatable() const;

	UE_API bool ShouldBeGrouped() const;

	UE_API bool SupportsShape() const;

	UE_API void CopyFrom(const FRigControlSettings& InSettings);
	UE_API void CopyTo(FRigControlSettings& OutSettings) const;

	UE_DEPRECATED(5.9, "GetShapeName() is not on FControlSettingsTopology. Use URigHierarchy::GetControlSettingsShapeData(Element).ShapeName instead.")
	FName GetShapeName() const { return NAME_None; }

	UE_DEPRECATED(5.9, "GetShapeColor() is not on FControlSettingsTopology. Use URigHierarchy::GetControlSettingsShapeData(Element).ShapeColor instead.")
	FLinearColor GetShapeColor() const { return FLinearColor::Black; }
};

/**
 * Runtime/customization subset of FRigControlSettings: shape, driven controls, and
 * UI customization. Mutable without triggering topology comparison or copy-on-write.
 */
USTRUCT(BlueprintType)
struct FControlSettingsData
{
	GENERATED_BODY()

	UE_API void Save(FArchive& Ar);
	UE_API void Load(FArchive& Ar);

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Animation, meta = (DisplayName = "Shape"))
	FRigControlShapeData ShapeSettings;

	/**
	 * The User interface customization used for a control
	 * This will be used as the default content for the space picker and other widgets
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Animation, meta = (DisplayName = "Customization"))
	FRigControlElementCustomization Customization;

	/**
	 * The list of driven controls for this proxy control.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Animation)
	TArray<FRigElementKey> DrivenControls;

	/**
	 * The list of previously driven controls - prior to a procedural change
	 */
	TArray<FRigElementKey> PreviouslyDrivenControls;

	UE_API void CopyFrom(const FRigControlSettings& InSettings);
	UE_API void CopyTo(FRigControlSettings& OutSettings) const;
};

UENUM(BlueprintType)
enum class EConnectorType : uint8
{
	Primary, // Single primary connector, non-optional and always visible. When dropped on another element, this connector will resolve to that element.
	Secondary, // Could be multiple, can auto-solve (visible if not solved), can be optional
};

USTRUCT(BlueprintType)
struct FRigConnectorSettings
{
	GENERATED_BODY()

	UE_API FRigConnectorSettings();
	static UE_API FRigConnectorSettings DefaultSettings();

	UE_API void Save(FArchive& Ar);
	UE_API void Load(FArchive& Ar);

	friend uint32 GetTypeHash(const FRigConnectorSettings& Settings);

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	FString Description;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	EConnectorType Type;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	bool bOptional;

	// by enabling this the connector will be able to connect to more than one target
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	bool bIsArray;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	bool bPostConstruction;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	TArray<FRigConnectionRuleStash> Rules;

	UE_API bool operator == (const FRigConnectorSettings& InOther) const;

	bool operator != (const FRigConnectorSettings& InOther) const
	{
		return !(*this == InOther);
	}

	template<typename T>
	int32 AddRule(const T& InRule)
	{
		return Rules.Emplace(&InRule);
	}

	UE_API uint32 GetRulesHash() const;
};

USTRUCT(BlueprintType)
struct FRigConnectorState
{
	GENERATED_BODY()

	FRigConnectorState()
		: Name(NAME_None)
	{}
	
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	FName Name;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	FRigElementKey ResolvedTarget;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	FRigConnectorSettings Settings;
};

USTRUCT(BlueprintType)
struct FRigSocketSettings
{
	GENERATED_BODY()

	FRigSocketSettings() = default;

	UE_API void Save(FArchive& Ar);
	UE_API void Load(FArchive& Ar);
	friend uint32 GetTypeHash(const FRigSocketSettings& Settings);

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	FName Name = NAME_None;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	FLinearColor Color = FLinearColor::Black;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	FRigElementKey Parent;
};


USTRUCT(BlueprintType)
struct FRigSocketState
{
	GENERATED_BODY()
	
	UE_API FRigSocketState();
	
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	FName Name;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	FRigElementKey Parent;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	FTransform InitialLocalTransform;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	FLinearColor Color;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Connector)
	FString Description;
};

USTRUCT()
struct FRigHierarchyCopyPasteContentPerElement
{
	GENERATED_USTRUCT_BODY()

	UPROPERTY()
	FRigElementKey Key;

	UPROPERTY()
	FString Content;

	UPROPERTY()
	FString ContentData;

	UPROPERTY()
	TArray<FRigElementKeyWithLabel> Parents;

	UPROPERTY()
	TArray<FRigElementWeight> ParentWeights;

	UPROPERTY()
	TArray<FTransform> Poses;

	UPROPERTY()
	TArray<bool> DirtyStates;
};

USTRUCT()
struct FRigHierarchyCopyPasteContent
{
	GENERATED_USTRUCT_BODY()

	UPROPERTY()
	TArray<FRigHierarchyCopyPasteContentPerElement> Elements;

	// Maintain properties below for backwards compatibility pre-5.0
	UPROPERTY()
	TArray<ERigElementType> Types;

	UPROPERTY()
	TArray<FString> Contents;

	UPROPERTY()
	TArray<FTransform> LocalTransforms;

	UPROPERTY()
	TArray<FTransform> GlobalTransforms;
};

/**
 * Opaque handle that wraps an int32 storage index. Aliased as FHierarchyTransformHandle
 * and FHierarchyTransformDirtyStateHandle so call sites read self-documenting even
 * though the underlying type is identical.
 */
struct FHierarchyDataHandle
{
	using HandleType = int32;
	static const HandleType InvalidHandle = INDEX_NONE;

	bool IsValid() const { return Handle != InvalidHandle; }

private:
	HandleType Handle = INDEX_NONE;
};

using FHierarchyTransformHandle = FHierarchyDataHandle;
using FHierarchyTransformDirtyStateHandle = FHierarchyDataHandle;

using FRigElementComponentIndices = TArray<int32>;

#undef UE_API
