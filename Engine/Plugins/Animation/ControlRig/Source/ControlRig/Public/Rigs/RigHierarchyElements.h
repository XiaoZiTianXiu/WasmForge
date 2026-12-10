// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigHierarchyComponents.h"
#include "RigHierarchyMetadata.h"
#include "Rigs/RigHierarchyElementDefines.h"
#include "Rigs/RigTopologyDefines.h"
#include "RigHierarchyElements.generated.h"

#define UE_API CONTROLRIG_API


struct FRigVMExecuteContext;
struct FRigBaseElement;
struct FRigTransformElement;
struct FRigControlElement;
struct FRigHierarchyTopology;
struct FRigHierarchyStorage;
struct FRigCurrentAndInitialTransform;
struct FRigCurrentAndInitialDirtyState;
class URigHierarchy;
class FRigElementKeyRedirector;


#define DECLARE_RIG_ELEMENT_METHODS(ElementType) \
virtual UScriptStruct* GetScriptStruct() const override { return ElementType::StaticStruct(); } \
template<typename T> \
friend const T* Cast(const ElementType* InElement) \
{ \
	return Cast<T>((const FRigBaseElement*) InElement); \
} \
template<typename T> \
friend T* Cast(ElementType* InElement) \
{ \
	return Cast<T>((FRigBaseElement*) InElement); \
} \
template<typename T> \
friend const T* CastChecked(const ElementType* InElement) \
{ \
	return CastChecked<T>((const FRigBaseElement*) InElement); \
} \
template<typename T> \
friend T* CastChecked(ElementType* InElement) \
{ \
	return CastChecked<T>((FRigBaseElement*) InElement); \
} \
static bool IsClassOf(const FRigBaseElement* InElement) \
{ \
	return InElement->GetScriptStruct()->IsChildOf(StaticStruct()); \
} \
UE_DEPRECATED(5.9, "Use FRigBaseElement::GetType() to query the element type as ERigElementType.") \
virtual int32 GetElementTypeIndex() const override \
{ \
	PRAGMA_DISABLE_DEPRECATION_WARNINGS \
	return (int32)ElementType::ElementTypeIndex; \
	PRAGMA_ENABLE_DEPRECATION_WARNINGS \
}

////////////////////////////////////////////////////////////////////////////////
//  FRigBaseElement
////////////////////////////////////////////////////////////////////////////////

USTRUCT(BlueprintType)
struct FRigBaseElement
{
	GENERATED_BODY()

public:
	FRigBaseElement() = default;
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FRigBaseElement(const FRigBaseElement& InOther) = default;
	FRigBaseElement(FRigBaseElement&& InOther) = default;
	virtual ~FRigBaseElement() = default;
	FRigBaseElement& operator=(const FRigBaseElement& InOther) = default;
	FRigBaseElement& operator=(FRigBaseElement&& InOther) = default;
PRAGMA_ENABLE_DEPRECATION_WARNINGS


	virtual int32 GetTransformIndex(ERigTransformStorageType::Type InStorageType, ERigTransformType::Type InTransformType) const { return INDEX_NONE; };

	virtual UScriptStruct* GetScriptStruct() const { return FRigBaseElement::StaticStruct(); }

	UE_API void Serialize(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings);

	UE_API virtual void Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings);
	UE_API virtual void Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings);

	const FName& GetFName() const { return Key.Name; }
	const FString& GetName() const
	{
		if(CachedNameString.IsEmpty() && !Key.Name.IsNone())
		{
			CachedNameString = Key.Name.ToString();
		}
		return CachedNameString;
	}
	
	virtual const FName& GetDisplayName() const { return GetFName(); }
	ERigElementType GetType() const { return Key.Type; }
	uint32 GetTypeFlags() const { return (uint32)Key.Type; }
	const FRigElementKey& GetKey() const { return Key; }
	FRigElementKeyAndIndex GetKeyAndIndex() const { return {Key, Index}; }
	int32 GetIndex() const { return Index; }
	int32 GetSubIndex() const { return SubIndex; }

	int32 GetCreatedAtInstructionIndex() const { return CreatedAtInstructionIndex; }
	int32 GetSpawnIndex() const { return SpawnIndex; }

	/** Returns the index into the owning topology's spawn keys, or INDEX_NONE where the run could not name the spawn. */
	int32 GetSpawnKeyIndex() const { return SpawnKeyIndex; }

	bool IsProcedural() const { return CreatedAtInstructionIndex != INDEX_NONE; }


	// Metadata

	virtual int32 GetNumTransforms() const { return 0; }
	virtual int32 GetNumCurves() const { return 0; }

	bool IsA(const UScriptStruct* InScriptStruct) const
	{
		return GetScriptStruct()->IsChildOf(InScriptStruct);
	}

	template<typename T>
	bool IsA() const { return T::IsClassOf(this); }

	bool IsTypeOf(ERigElementType InElementType) const
	{
		return Key.IsTypeOf(InElementType);
	}

	template<typename T>
    friend const T* Cast(const FRigBaseElement* InElement)
	{
		if(InElement)
		{
			if(InElement->IsA<T>())
			{
				return static_cast<const T*>(InElement);
			}
		}
		return nullptr;
	}

	template<typename T>
    friend T* Cast(FRigBaseElement* InElement)
	{
		if(InElement)
		{
			if(InElement->IsA<T>())
			{
				return static_cast<T*>(InElement);
			}
		}
		return nullptr;
	}

	template<typename T>
    friend const T* CastChecked(const FRigBaseElement* InElement)
	{
		const T* Element = Cast<T>(InElement);
		check(Element);
		return Element;
	}

	template<typename T>
    friend T* CastChecked(FRigBaseElement* InElement)
	{
		T* Element = Cast<T>(InElement);
		check(Element);
		return Element;
	}

	virtual void CopyPose(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, FRigBaseElement* InOther, bool bCurrent, bool bInitial, bool bWeights) {}

	// After the element base is initialized, the derived classes data is copied and inter-element dependencies can be set
	UE_API virtual void CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement);

protected:
	// Only derived types should be able to construct this one.
	explicit FRigBaseElement(ERigElementType InElementType, const FName& InName)
		: Key(InName, InElementType)
	{
	}

	static bool IsClassOf(const FRigBaseElement* InElement)
	{
		return true;
	}

	// Used to initialize this base element during URigHierarchy::CopyHierarchy.
	UE_API virtual void InitializeFrom(FRigHierarchyTopology* InTopology, const URigHierarchy* InOtherHierarchy, const FRigBaseElement* InOtherElement);

	UE_API virtual void AllocateStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage);
	UE_API virtual void ReleaseStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage);

	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = RigElement, meta = (AllowPrivateAccess = "true"))
	FRigElementKey Key;

	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = RigElement,
		meta = (AllowPrivateAccess = "true", DeprecatedProperty, DeprecationMessage = "Index cannot be used directly. Storage indices are invalidated on hierarchy reconstruction. Use the Get Index node (URigHierarchy::GetIndex) with the element's Key instead."))
	int32 Index = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = RigElement,
		meta = (AllowPrivateAccess = "true", DeprecatedProperty, DeprecationMessage = "SubIndex cannot be used directly. Storage indices are invalidated on hierarchy reconstruction. Use the Get Local Index node (URigHierarchy::GetLocalIndex) with the element's Key instead."))
	int32 SubIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Transient, Category = RigElement, meta = (AllowPrivateAccess = "true"))
	int32 CreatedAtInstructionIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Transient, Category = RigElement, meta = (AllowPrivateAccess = "true"))
	int32 SpawnIndex = INDEX_NONE;

	// Index into the owning FRigHierarchyTopology::SpawnKeys, valid only beside that table.
	int32 SpawnKeyIndex = INDEX_NONE;

	// Index into the child cache offset and count table in URigHierarchy.
	int32 ChildCacheIndex = INDEX_NONE;

	mutable FString CachedNameString;

	// Index into FRigHierarchyTopology::ComponentStorage; INDEX_NONE when this element has no components.
	int32 ComponentStorageIndex = INDEX_NONE;

	friend class FControlRigBaseEditor;
	friend class URigHierarchy;
	friend class URigHierarchyController;
	friend struct FRigHierarchyTopology;
	friend struct FRigElementKeyAndIndex;
	friend class UControlRigWrapperObject;

public:
	enum EElementIndex
	{
		BaseElement,
		TransformElement,
		SingleParentElement,
		MultiParentElement,
		BoneElement,
		NullElement,
		ControlElement,
		CurveElement,
		ReferenceElement,
		ConnectorElement,
		SocketElement,

		Max
	};

	UE_DEPRECATED(5.9, "Use FRigBaseElement::GetType() to query the element type as ERigElementType.")
	static UE_API const EElementIndex ElementTypeIndex;

	UE_DEPRECATED(5.9, "Use FRigBaseElement::GetType() to query the element type as ERigElementType.")
	virtual int32 GetElementTypeIndex() const { return INDEX_NONE; }
	UE_DEPRECATED(5.9, "Use URigHierarchy::Num(ERigElementType) to count elements by type.")
	static int32 GetElementTypeCount() { return 0; }

	UE_DEPRECATED(5.9, "IsSelected has been deprecated, please use the hierarchy IsSelected(FRigBaseElement*) function.")
	bool IsSelected() const { ensureMsgf(false, TEXT("IsSelected() is deprecated. Use URigHierarchy::IsSelected(FRigBaseElement*).")); return false; }

	UE_DEPRECATED(5.9, "GetOwner has been deprecated. Access hierarchy context through the owning URigHierarchy directly.")
	const URigHierarchy* GetOwner() const { ensureMsgf(false, TEXT("GetOwner() is deprecated.")); return nullptr; }
	UE_DEPRECATED(5.9, "GetOwner has been deprecated. Access hierarchy context through the owning URigHierarchy directly.")
	URigHierarchy* GetOwner() { ensureMsgf(false, TEXT("GetOwner() is deprecated.")); return nullptr; }

	UE_DEPRECATED(5.9, "GetOwnerHierarchy has been deprecated.")
	const URigHierarchy* GetOwnerHierarchy() const { ensureMsgf(false, TEXT("GetOwnerHierarchy() is deprecated.")); return nullptr; }
	UE_DEPRECATED(5.9, "GetOwnerHierarchy has been deprecated.")
	URigHierarchy* GetOwnerHierarchy() { ensureMsgf(false, TEXT("GetOwnerHierarchy() is deprecated.")); return nullptr; }

	UE_DEPRECATED(5.9, "GetMetadata has been deprecated. Please use URigHierarchy::FindOrCreateMetadataForElement instead.")
	FRigBaseMetadata* GetMetadata(const FName& InName, ERigMetadataType InType = ERigMetadataType::Invalid) { ensureMsgf(false, TEXT("GetMetadata() is deprecated. Use URigHierarchy::FindOrCreateMetadataForElement.")); return nullptr; }
	UE_DEPRECATED(5.9, "GetMetadata has been deprecated. Please use URigHierarchy::FindOrCreateMetadataForElement instead.")
	const FRigBaseMetadata* GetMetadata(const FName& InName, ERigMetadataType InType) const { ensureMsgf(false, TEXT("GetMetadata() is deprecated. Use URigHierarchy::FindOrCreateMetadataForElement.")); return nullptr; }
	UE_DEPRECATED(5.9, "SetMetadata has been deprecated. Please use URigHierarchy::SetMetadata<T> instead.")
	bool SetMetadata(const FName& InName, ERigMetadataType InType, const void* InData, int32 InSize) { ensureMsgf(false, TEXT("SetMetadata() is deprecated. Use URigHierarchy::SetMetadata<T>.")); return false; }
	UE_DEPRECATED(5.9, "SetupValidMetadata has been deprecated. Please use URigHierarchy::FindOrCreateMetadataForElement instead.")
	FRigBaseMetadata* SetupValidMetadata(const FName& InName, ERigMetadataType InType) { ensureMsgf(false, TEXT("SetupValidMetadata() is deprecated. Use URigHierarchy::FindOrCreateMetadataForElement.")); return nullptr; }
	UE_DEPRECATED(5.9, "RemoveMetadata has been deprecated. Please use URigHierarchy::RemoveMetadataForElement instead.")
	bool RemoveMetadata(const FName& InName) { ensureMsgf(false, TEXT("RemoveMetadata() is deprecated. Use URigHierarchy::RemoveMetadataForElement.")); return false; }
	UE_DEPRECATED(5.9, "RemoveAllMetadata has been deprecated. Please use URigHierarchy::RemoveAllMetadataForElement instead.")
	bool RemoveAllMetadata() { ensureMsgf(false, TEXT("RemoveAllMetadata() is deprecated. Use URigHierarchy::RemoveAllMetadataForElement.")); return false; }

	UE_DEPRECATED(5.9, "NotifyMetadataTagChanged has been deprecated. Please use URigHierarchy::OnMetadataTagChanged instead.")
	void NotifyMetadataTagChanged(const FName& InTag, bool bAdded) { ensureMsgf(false, TEXT("NotifyMetadataTagChanged() is deprecated. Use URigHierarchy::OnMetadataTagChanged.")); }

	// Components
	UE_DEPRECATED(5.9, "GetComponentIndices has been deprecated. Please use Hierarchy GetComponentIndices instead.")
	const TArray<int32>& GetComponentIndices() const { static const TArray<int32> Dummy; ensureMsgf(false, TEXT("GetComponentIndices() is deprecated. Use URigHierarchy::GetComponentIndices.")); return Dummy; }

	UE_DEPRECATED(5.9, "NumComponents has been deprecated. Please use Hierarchy NumComponents instead.")
	int32 NumComponents() const { ensureMsgf(false, TEXT("NumComponents() is deprecated. Use URigHierarchy::NumComponents.")); return 0; }
	UE_DEPRECATED(5.9, "GetComponent has been deprecated. Please use Hierarchy GetComponent instead.")
	const FRigBaseComponent* GetComponent(const FRigHierarchyStorage& InStorage, int32 InIndex) const { ensureMsgf(false, TEXT("GetComponent() is deprecated. Use URigHierarchy::GetComponent.")); return nullptr; }
	UE_DEPRECATED(5.9, "GetComponent has been deprecated. Please use Hierarchy GetComponent instead.")
	FRigBaseComponent* GetComponent(FRigHierarchyStorage& InStorage, int32 InIndex) { ensureMsgf(false, TEXT("GetComponent() is deprecated. Use URigHierarchy::GetComponent.")); return nullptr; }
	UE_DEPRECATED(5.9, "FindComponent has been deprecated. Please use Hierarchy FindComponent instead.")
	const FRigBaseComponent* FindComponent(const FRigHierarchyStorage& InStorage, const FName& InName) const { ensureMsgf(false, TEXT("FindComponent() is deprecated. Use URigHierarchy::FindComponent.")); return nullptr; }
	UE_DEPRECATED(5.9, "FindComponent has been deprecated. Please use Hierarchy FindComponent instead.")
	FRigBaseComponent* FindComponent(FRigHierarchyStorage& InStorage, const FName& InName) { ensureMsgf(false, TEXT("FindComponent() is deprecated. Use URigHierarchy::FindComponent.")); return nullptr; }
	UE_DEPRECATED(5.9, "GetFirstComponent has been deprecated. Please use Hierarchy GetFirstComponent instead.")
	const FRigBaseComponent* GetFirstComponent(const FRigHierarchyStorage& InStorage, const UScriptStruct* InComponentStruct) const { ensureMsgf(false, TEXT("GetFirstComponent() is deprecated. Use URigHierarchy::GetFirstComponent.")); return nullptr; }
	UE_DEPRECATED(5.9, "GetFirstComponent has been deprecated. Please use Hierarchy GetFirstComponent instead.")
	FRigBaseComponent* GetFirstComponent(FRigHierarchyStorage& InStorage, const UScriptStruct* InComponentStruct) { ensureMsgf(false, TEXT("GetFirstComponent() is deprecated. Use URigHierarchy::GetFirstComponent.")); return nullptr; }
	UE_DEPRECATED(5.9, "GetComponentKeys has been deprecated. Please use Hierarchy GetComponentKeys instead.")
	TArray<FRigComponentKey> GetComponentKeys(const FRigHierarchyStorage& InStorage) const { ensureMsgf(false, TEXT("GetComponentKeys() is deprecated. Use URigHierarchy::GetComponentKeys.")); return TArray<FRigComponentKey>(); }

	template<typename T>
	UE_DEPRECATED(5.9, "GetFirstComponent has been deprecated. Please use Hierarchy GetFirstComponent instead.")
	const T* GetFirstComponent(const FRigHierarchyStorage& InStorage) const { ensureMsgf(false, TEXT("GetFirstComponent<T>() is deprecated. Use URigHierarchy::GetFirstComponent.")); return nullptr; }

	template<typename T>
	UE_DEPRECATED(5.9, "GetFirstComponent has been deprecated. Please use Hierarchy GetFirstComponent instead.")
	T* GetFirstComponent(const FRigHierarchyStorage& InStorage) { ensureMsgf(false, TEXT("GetFirstComponent<T>() is deprecated. Use URigHierarchy::GetFirstComponent.")); return nullptr; }

	UE_DEPRECATED(5.9, "Pass URigHierarchy* as the second argument.")
	void Serialize(FArchive& Ar, const FRigHierarchySerializationSettings& InSettings)
	{ ensureMsgf(false, TEXT("Serialize(FArchive, FRigHierarchySerializationSettings) is deprecated -- pass URigHierarchy* as second argument.")); }

	UE_DEPRECATED(5.9, "Pass URigHierarchy* as the second argument.")
	virtual void Save(FArchive& Ar, const FRigHierarchySerializationSettings& InSettings)
	{ ensureMsgf(false, TEXT("Save(FArchive, FRigHierarchySerializationSettings) is deprecated -- pass URigHierarchy* as second argument.")); }

	UE_DEPRECATED(5.9, "Pass URigHierarchy* as the second argument.")
	virtual void Load(FArchive& Ar, const FRigHierarchySerializationSettings& InSettings)
	{ ensureMsgf(false, TEXT("Load(FArchive, FRigHierarchySerializationSettings) is deprecated -- pass URigHierarchy* as second argument.")); }
};

////////////////////////////////////////////////////////////////////////////////
//  FRigTransformElement
////////////////////////////////////////////////////////////////////////////////

USTRUCT(BlueprintType)
struct FRigTransformElement : public FRigBaseElement
{
	GENERATED_BODY()
	DECLARE_RIG_ELEMENT_METHODS(FRigTransformElement)

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FRigTransformElement() = default;
	FRigTransformElement(const FRigTransformElement& InOther) = default;
	FRigTransformElement(FRigTransformElement&& InOther) = default;
	virtual ~FRigTransformElement() override = default;
	FRigTransformElement& operator=(const FRigTransformElement& InOther) = default;
	FRigTransformElement& operator=(FRigTransformElement&& InOther) = default;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	UE_API virtual void Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;
	UE_API virtual void Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;

	UE_API virtual void CopyPose(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, FRigBaseElement* InOther, bool bCurrent, bool bInitial, bool bWeights) override;

	// Current and Initial, both in Local and Global
	virtual int32 GetNumTransforms() const override { return 4; }
	
	const FRigCurrentAndInitialTransform& GetTransform() const
	{
		return PoseStorage;
	}
	FRigCurrentAndInitialTransform& GetTransform()
	{
		return PoseStorage;
	}
	const FRigCurrentAndInitialDirtyState& GetDirtyState() const
	{
		return PoseDirtyState;
	}
	FRigCurrentAndInitialDirtyState& GetDirtyState()
	{
		return PoseDirtyState;
	}

	UE_API virtual int32 GetTransformIndex(ERigTransformStorageType::Type InStorageType, ERigTransformType::Type InTransformType) const override;

	UE_API virtual void CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement) override;

protected:
	
	FRigTransformElement(const ERigElementType InType, const FName& InName) :
		FRigBaseElement(InType, InName)
	{}

	// Pose storage for this element.
	FRigCurrentAndInitialTransform PoseStorage;

	// Dirty state storage for this element.
	FRigCurrentAndInitialDirtyState PoseDirtyState;
	
	struct FElementToDirty
	{
		FElementToDirty()
			: Element(nullptr)
			, HierarchyDistance(INDEX_NONE)
		{}

		FElementToDirty(FRigTransformElement* InElement, int32 InHierarchyDistance = INDEX_NONE)
			: Element(InElement)
			, HierarchyDistance(InHierarchyDistance)
		{}

		bool operator ==(const FElementToDirty& Other) const
		{
			return Element == Other.Element;
		}

		bool operator !=(const FElementToDirty& Other) const
		{
			return Element != Other.Element;
		}
		
		FRigTransformElement* Element;
		int32 HierarchyDistance;
	};

	typedef TArray<FElementToDirty> FElementsToDirtyArray;
	FElementsToDirtyArray ElementsToDirty;

	UE_API virtual void AllocateStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage);
	UE_API virtual void ReleaseStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage);


	friend class URigHierarchy;
	friend class URigHierarchyController;
	friend struct FRigHierarchyTopology;
	friend struct FRigBaseElement;
	friend class FControlRigBaseEditor;

public:
	UE_DEPRECATED(5.9, "Use FRigBaseElement::GetType() to query the element type as ERigElementType.")
	static UE_API const EElementIndex ElementTypeIndex;

	UE_DEPRECATED(5.9, "Use URigHierarchy::IsElementDirtyForPropagation instead.")
	UE_API virtual bool IsElementDirty(const FRigHierarchyStorage& InStorage, ERigTransformType::Type InTransformType) const;
	UE_DEPRECATED(5.9, "Use URigHierarchy::MarkElementDirtyForPropagation instead.")
	UE_API virtual void MarkElementDirty(FRigHierarchyStorage& InStorage, ERigTransformType::Type InTransformType);
};

////////////////////////////////////////////////////////////////////////////////
//  FRigSingleParentElement
////////////////////////////////////////////////////////////////////////////////

USTRUCT(BlueprintType)
struct FRigSingleParentElement : public FRigTransformElement
{
	GENERATED_BODY()
	DECLARE_RIG_ELEMENT_METHODS(FRigSingleParentElement)

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FRigSingleParentElement() = default;
	FRigSingleParentElement(const FRigSingleParentElement& InOther) = default;
	FRigSingleParentElement(FRigSingleParentElement&& InOther) = default;
	virtual ~FRigSingleParentElement() override = default;
	FRigSingleParentElement& operator=(const FRigSingleParentElement& InOther) = default;
	FRigSingleParentElement& operator=(FRigSingleParentElement&& InOther) = default;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	UE_API virtual void Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;
	UE_API virtual void Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;

	UE_API virtual void CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement) override;

	/** Returns true if this element has a parent transform element in the hierarchy. */
	bool HasParent() const
	{
		return ParentTransformElement != nullptr;
	}
	/** Returns the parent transform element, or nullptr if this element has no parent. */
	const FRigTransformElement* GetParent() const
	{
		return ParentTransformElement;
	}
	/** Returns the parent transform element, or nullptr if this element has no parent. */
	FRigTransformElement* GetParent()
	{
		return ParentTransformElement;
	}
	/** Returns the key of the parent element, or an invalid key if this element has no parent. */
	const FRigElementKey GetParentKey() const
	{
		return ParentTransformElement != nullptr ? ParentTransformElement->GetKey() : FRigElementKey();
	}

protected:
	explicit FRigSingleParentElement(ERigElementType InType, const FName& InName)
		: FRigTransformElement(InType, InName)
	{}

	/** Sets the parent transform element. Only valid to call from hierarchy topology operations. */
	void SetParent(FRigTransformElement* InParent)
	{
		ParentTransformElement = InParent;
	}

	friend class URigHierarchy;
	friend struct FRigHierarchyTopology;
	friend struct FRigBaseElement;

public:
	UE_DEPRECATED(5.9, "Use FRigBaseElement::GetType() to query the element type as ERigElementType.")
	static UE_API const EElementIndex ElementTypeIndex;
#if WITH_EDITORONLY_DATA
	UE_DEPRECATED(5.9, "ParentElement has been deprecated, please use GetParent() on FRigSingleParentElement instead.")
	FRigTransformElement* ParentElement = nullptr;
#endif // WITH_EDITORONLY_DATA

private:
	FRigTransformElement* ParentTransformElement = nullptr;
};

////////////////////////////////////////////////////////////////////////////////
//  FRigMultiParentElement
////////////////////////////////////////////////////////////////////////////////

USTRUCT(BlueprintType)
struct FRigMultiParentElement : public FRigTransformElement
{
	GENERATED_BODY()
	DECLARE_RIG_ELEMENT_METHODS(FRigMultiParentElement)

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FRigMultiParentElement() = default;
	FRigMultiParentElement(const FRigMultiParentElement& InOther) = default;
	FRigMultiParentElement(FRigMultiParentElement&& InOther) = default;
	virtual ~FRigMultiParentElement() override = default;
	FRigMultiParentElement& operator=(const FRigMultiParentElement& InOther) = default;
	FRigMultiParentElement& operator=(FRigMultiParentElement&& InOther) = default;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	UE_API virtual void Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;
	UE_API virtual void Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;

	UE_API virtual void CopyPose(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, FRigBaseElement* InOther, bool bCurrent, bool bInitial, bool bWeights) override;
	
	const TArray<FRigElementParentConstraintTopology>& GetParentConstraintsTopology() const { return ParentConstraintsTopologyStorage; }
	TArray<FRigElementParentConstraintTopology>& GetParentConstraintsTopology() { return ParentConstraintsTopologyStorage; }

	const TMap<FRigElementKey, int32>& GetParentIndexLookup() const { return ParentIndexLookup; }
	TMap<FRigElementKey, int32>& GetParentIndexLookup() { return ParentIndexLookup; }

	UE_API virtual void CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement) override;

protected:
	explicit FRigMultiParentElement(ERigElementType InElementType, const FName& InName)
		: FRigTransformElement(InElementType, InName)
	{}

	UE_API virtual void AllocateStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage);
	UE_API virtual void ReleaseStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage);

	const int32 GetConstraintsDataStorageIndex() const { return ConstraintsDataStorageIndex; }

private:
	TArray<FRigElementParentConstraintTopology> ParentConstraintsTopologyStorage;
	TMap<FRigElementKey, int32> ParentIndexLookup;
	int32 ConstraintsDataStorageIndex = INDEX_NONE;

	friend class URigHierarchy;
	friend struct FRigHierarchyTopology;
	friend struct FRigBaseElement;

public:
	UE_DEPRECATED(5.9, "Use FRigBaseElement::GetType() to query the element type as ERigElementType.")
	static UE_API const EElementIndex ElementTypeIndex;
#if WITH_EDITORONLY_DATA
	UE_DEPRECATED(5.9, "ParentConstraints has been deprecated, please use Hierarchy functions to obtain parent constraints.")
	FRigElementParentConstraintArray ParentConstraints;
	UE_DEPRECATED(5.9, "IndexLookup has been deprecated, please use Hierarchy functions to get it.")
	TMap<FRigElementKey, int32> IndexLookup;
#endif // WITH_EDITORONLY_DATA

	UE_DEPRECATED_OVERRIDE(5.9, "Use URigHierarchy::IsElementDirtyForPropagation instead.")
	UE_API virtual bool IsElementDirty(const FRigHierarchyStorage& InStorage, ERigTransformType::Type InTransformType) const override;
	UE_DEPRECATED_OVERRIDE(5.9, "Use URigHierarchy::MarkElementDirtyForPropagation instead.")
	UE_API virtual void MarkElementDirty(FRigHierarchyStorage& InStorage, ERigTransformType::Type InTransformType) override;
};

////////////////////////////////////////////////////////////////////////////////
//  FRigBoneElement
////////////////////////////////////////////////////////////////////////////////

USTRUCT(BlueprintType)
struct FRigBoneElement : public FRigSingleParentElement
{
public:
	
	GENERATED_BODY()
	DECLARE_RIG_ELEMENT_METHODS(FRigBoneElement)

	FRigBoneElement() = default;
	FRigBoneElement(const FRigBoneElement& InOther) = default;
	FRigBoneElement(FRigBoneElement&& InOther) = default;
	virtual ~FRigBoneElement() override = default;
	FRigBoneElement& operator=(const FRigBoneElement& InOther) = default;
	FRigBoneElement& operator=(FRigBoneElement&& InOther) = default;

	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = RigElement)
	ERigBoneType BoneType = ERigBoneType::User;

	UE_API virtual void Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;
	UE_API virtual void Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;

	UE_API virtual void CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement) override;

protected:
	FRigBoneElement(const FName& InName)
		: FRigSingleParentElement(ERigElementType::Bone, InName)
	{}

private:
	friend class URigHierarchy;
	friend struct FRigHierarchyTopology;
	friend struct FRigBaseElement;

public:
	UE_DEPRECATED(5.9, "Use FRigBaseElement::GetType() to query the element type as ERigElementType.")
	static UE_API const EElementIndex ElementTypeIndex;
};

////////////////////////////////////////////////////////////////////////////////
//  FRigNullElement
////////////////////////////////////////////////////////////////////////////////

USTRUCT(BlueprintType)
struct FRigNullElement final : public FRigMultiParentElement
{
public:
	
	GENERATED_BODY()
	DECLARE_RIG_ELEMENT_METHODS(FRigNullElement)

	FRigNullElement() = default;
	FRigNullElement(const FRigNullElement& InOther) = default;
	FRigNullElement(FRigNullElement&& InOther) = default;
	virtual ~FRigNullElement() override = default;
	FRigNullElement& operator=(const FRigNullElement& InOther) = default;
	FRigNullElement& operator=(FRigNullElement&& InOther) = default;

private:
	FRigNullElement(const FName& InName)
		: FRigMultiParentElement(ERigElementType::Null, InName)
	{}

	friend class URigHierarchy;
	friend struct FRigHierarchyTopology;
	friend struct FRigBaseElement;

public:
	UE_DEPRECATED(5.9, "Use FRigBaseElement::GetType() to query the element type as ERigElementType.")
	static UE_API const EElementIndex ElementTypeIndex;
};

////////////////////////////////////////////////////////////////////////////////
//  FRigControlElement
////////////////////////////////////////////////////////////////////////////////

USTRUCT(BlueprintType)
struct FRigControlElement final : public FRigMultiParentElement
{
public:
	GENERATED_BODY()
	DECLARE_RIG_ELEMENT_METHODS(FRigControlElement)

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FRigControlElement() = default;
	FRigControlElement(const FRigControlElement& InOther) = default;
	FRigControlElement(FRigControlElement&& InOther) = default;
	virtual ~FRigControlElement() override = default;
	FRigControlElement& operator=(const FRigControlElement& InOther) = default;
	FRigControlElement& operator=(FRigControlElement&& InOther) = default;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	ERigControlType GetControlType() const
	{
		return TopologyControlSettings.ControlType;
	}

	// Current and Initial, both in Local and Global, for Pose, Offset and Shape
	virtual int32 GetNumTransforms() const override { return 12; }
	
	UE_API virtual int32 GetTransformIndex(ERigTransformStorageType::Type InStorageType, ERigTransformType::Type InTransformType) const override;

	const FRigCurrentAndInitialTransform& GetOffsetTransform() const
	{
		return OffsetStorage;
	}
	FRigCurrentAndInitialTransform& GetOffsetTransform()
	{
		return OffsetStorage;
	}
	const FRigCurrentAndInitialDirtyState& GetOffsetDirtyState() const
	{
		return OffsetDirtyState;
	}
	FRigCurrentAndInitialDirtyState& GetOffsetDirtyState()
	{
		return OffsetDirtyState;
	}
	const FRigCurrentAndInitialTransform& GetShapeTransform() const
	{
		return ShapeStorage;
	}
	FRigCurrentAndInitialTransform& GetShapeTransform()
	{
		return ShapeStorage;
	}
	const FRigCurrentAndInitialDirtyState& GetShapeDirtyState() const
	{
		return ShapeDirtyState;
	}
	FRigCurrentAndInitialDirtyState& GetShapeDirtyState()
	{
		return ShapeDirtyState;
	}

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = RigElement)
	FRigPreferredEulerAngles PreferredEulerAngles;

	UE_API virtual const FName& GetDisplayName() const override;

	bool IsAnimationChannel() const { return TopologyControlSettings.AnimationType == ERigControlAnimationType::AnimationChannel; }

	bool CanDriveControls() const { return TopologyControlSettings.AnimationType == ERigControlAnimationType::ProxyControl || TopologyControlSettings.AnimationType == ERigControlAnimationType::AnimationControl; }

	bool CanTreatAsAdditive() const
	{
		if (!TypeAllowsAdditiveValues())
		{
			return false;
		}

		if (TopologyControlSettings.LayeredCombineMode == ERigControlLayeredCombineMode::Override)
		{
			return false;
		}
		return true;
	}

	bool TypeAllowsAdditiveValues() const
	{
		return TopologyControlSettings.TypeAllowsAdditiveValues();
	}

	UE_API virtual void Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;
	UE_API virtual void Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;

	UE_API virtual void CopyPose(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, FRigBaseElement* InOther, bool bCurrent, bool bInitial, bool bWeights) override;

	UE_API virtual void CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement) override;

protected:
	FRigControlElement(const FName& InName)
		: FRigMultiParentElement(ERigElementType::Control, InName)
	{}

	FControlSettingsTopology& GetControlSettingsTopology()
	{
		return TopologyControlSettings;
	}
	const FControlSettingsTopology& GetControlSettingsTopology() const
	{
		return const_cast<FRigControlElement*>(this)->GetControlSettingsTopology();
	}

	UE_API virtual void AllocateStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage);
	UE_API virtual void ReleaseStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage);


	int32 GetControlSettingsDataStorageIndex() const
	{
		return ControlSettingsDataStorageIndex;
	}

	// Settings that are part of the topology
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Control)
	FControlSettingsTopology TopologyControlSettings;

	// Offset storage for this element.
	FRigCurrentAndInitialTransform OffsetStorage;
	FRigCurrentAndInitialDirtyState OffsetDirtyState;

	// Shape storage for this element.
	FRigCurrentAndInitialTransform ShapeStorage;
	FRigCurrentAndInitialDirtyState ShapeDirtyState;

	int32 ControlSettingsDataStorageIndex = INDEX_NONE;

	friend class URigHierarchy;
	friend class URigHierarchyController;
	friend struct FRigHierarchyTopology;
	friend struct FRigBaseElement;
	friend class FControlRigBaseEditor;
public:
	UE_DEPRECATED(5.9, "Use FRigBaseElement::GetType() to query the element type as ERigElementType.")
	static UE_API const EElementIndex ElementTypeIndex;

	UE_DEPRECATED_OVERRIDE(5.9, "Use URigHierarchy::IsElementDirtyForPropagation instead.")
	UE_API virtual bool IsElementDirty(const FRigHierarchyStorage& InStorage, ERigTransformType::Type InTransformType) const override;
	UE_DEPRECATED_OVERRIDE(5.9, "Use URigHierarchy::MarkElementDirtyForPropagation instead.")
	UE_API virtual void MarkElementDirty(FRigHierarchyStorage& InStorage, ERigTransformType::Type InTransformType) override;

#if WITH_EDITORONLY_DATA
	UE_DEPRECATED(5.9, "Settings has been deprecated. C++: use URigHierarchy::GetControlSettingsTopology(Element) for topology fields (AnimationType, ControlType, limits, channels), URigHierarchy::GetControlSettingsData(Element) for shape/customization/driven controls (or GetControlSettingsShapeData for just the shape), or URigHierarchy::MakeControlSettings(Element) when you need a combined FRigControlSettings copy. Blueprint: use the Get Control Settings node (URigHierarchy::GetControlSettings).")
	FRigControlSettings Settings;
#endif

};

////////////////////////////////////////////////////////////////////////////////
//  FRigCurveElement
////////////////////////////////////////////////////////////////////////////////

USTRUCT(BlueprintType)
struct FRigCurveElement final : public FRigBaseElement
{
	GENERATED_BODY()
	DECLARE_RIG_ELEMENT_METHODS(FRigCurveElement)

	FRigCurveElement() = default;
	FRigCurveElement(const FRigCurveElement& InOther) = default;
	FRigCurveElement(FRigCurveElement&& InOther) = default;
	virtual ~FRigCurveElement() override = default;
	FRigCurveElement& operator=(const FRigCurveElement& InOther) = default;
	FRigCurveElement& operator=(FRigCurveElement&& InOther) = default;

	virtual int32 GetNumCurves() const override { return NUM_CURVES; }

	UE_API virtual void Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;
	UE_API virtual void Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;

	UE_API virtual void CopyPose(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, FRigBaseElement* InOther, bool bCurrent, bool bInitial, bool bWeights) override;

	UE_API const float& Get(const FRigHierarchyStorage& InStorage) const;
	UE_API void Set(FRigHierarchyStorage& InStorage, const float& InValue, bool bInValueIsSet = true);

	UE_API bool IsValueSet(const FRigHierarchyStorage& InStorage) const;
	UE_API void SetValueIsSet(FRigHierarchyStorage& InStorage, bool bInValueSet);

	int32 GetStorageIndex() const
	{
		return StorageIndex;
	}

	UE_API virtual void CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement) override;

protected:
	FRigCurveElement(const FName& InName)
		: FRigBaseElement(ERigElementType::Curve, InName)
	{}

	UE_API virtual void AllocateStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage);
	UE_API virtual void ReleaseStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage);
	
private:
	static constexpr const int32 NUM_CURVES = 1;
	int32 StorageIndex = INDEX_NONE;

	friend class URigHierarchy;
	friend class URigHierarchyController;
	friend struct FRigHierarchyTopology;
	friend struct FRigBaseElement;
	friend class FRigHierarchyPoseAdapter;
	friend class FControlRigHierarchyRelinkElementStorage;
	template<typename T, typename InAllocatorType>
	friend struct TReusableStorage;

public:
	UE_DEPRECATED(5.9, "Use FRigBaseElement::GetType() to query the element type as ERigElementType.")
	static UE_API const EElementIndex ElementTypeIndex;
};

////////////////////////////////////////////////////////////////////////////////
//  FRigReferenceElement
////////////////////////////////////////////////////////////////////////////////

USTRUCT(BlueprintType)
struct FRigReferenceElement final : public FRigSingleParentElement
{
public:
	GENERATED_BODY()
	DECLARE_RIG_ELEMENT_METHODS(FRigReferenceElement)

	FRigReferenceElement() = default;
	FRigReferenceElement(const FRigReferenceElement& InOther) = default;
	FRigReferenceElement(FRigReferenceElement&& InOther) = default;
	virtual ~FRigReferenceElement() override = default;
	FRigReferenceElement& operator=(const FRigReferenceElement& InOther) = default;
	FRigReferenceElement& operator=(FRigReferenceElement&& InOther) = default;


	UE_API virtual void Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;
	UE_API virtual void Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;

protected:
	FRigReferenceElement(const FName& InName)
		: FRigSingleParentElement(ERigElementType::Reference, InName)
	{
	}
	
	UE_API virtual void AllocateStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage);
	UE_API virtual void ReleaseStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage);

private:
	friend class URigHierarchy;
	friend class URigHierarchyController;
	friend struct FRigHierarchyTopology;
	friend struct FRigBaseElement;

public:
	UE_DEPRECATED(5.9, "Use FRigBaseElement::GetType() to query the element type as ERigElementType.")
	static UE_API const EElementIndex ElementTypeIndex;
	UE_DEPRECATED(5.9, "GetReferenceWorldTransform has been deprecated, please use Hierarchy to obtain it.")
	FTransform GetReferenceWorldTransform(const FRigVMExecuteContext* InContext, bool bInitial) const { return FTransform::Identity; }
};

////////////////////////////////////////////////////////////////////////////////
//  FRigConnectorElement
////////////////////////////////////////////////////////////////////////////////

USTRUCT(BlueprintType)
struct FRigConnectorElement final : public FRigBaseElement
{
	GENERATED_BODY()
	DECLARE_RIG_ELEMENT_METHODS(FRigConnectorElement)

	FRigConnectorElement() = default;
	FRigConnectorElement(const FRigConnectorElement& InOther) = default;
	FRigConnectorElement(FRigConnectorElement&& InOther) = default;
	virtual ~FRigConnectorElement() override = default;
	FRigConnectorElement& operator=(const FRigConnectorElement& InOther) = default;
	FRigConnectorElement& operator=(FRigConnectorElement&& InOther) = default;

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Control)
	FRigConnectorSettings Settings;
	
	UE_API virtual void Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;
	UE_API virtual void Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;

	UE_API FRigConnectorState GetConnectorState(const URigHierarchy* InHierarchy) const;

	bool IsPrimary() const { return Settings.Type == EConnectorType::Primary; }
	bool IsSecondary() const { return Settings.Type == EConnectorType::Secondary; }
	bool IsOptional() const { return IsSecondary() && Settings.bOptional; }
	bool IsArrayConnector() const { return IsSecondary() && Settings.bIsArray; }
	bool IsPostConstructionConnector() const { return IsSecondary() && Settings.bPostConstruction; }

	UE_API virtual void CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement) override;

protected:
	FRigConnectorElement(const FName& InName)
		: FRigBaseElement(ERigElementType::Connector, InName)
	{ }
	
private:
	friend class URigHierarchy;
	friend struct FRigHierarchyTopology;
	friend struct FRigBaseElement;

public:
	UE_DEPRECATED(5.9, "Use FRigBaseElement::GetType() to query the element type as ERigElementType.")
	static UE_API const EElementIndex ElementTypeIndex;
};

////////////////////////////////////////////////////////////////////////////////
//  FRigSocketElement
////////////////////////////////////////////////////////////////////////////////

USTRUCT(BlueprintType)
struct FRigSocketElement final : public FRigSingleParentElement
{
	GENERATED_BODY()
	DECLARE_RIG_ELEMENT_METHODS(FRigSocketElement)

	FRigSocketElement() = default;
	FRigSocketElement(const FRigSocketElement& InOther) = default;
	FRigSocketElement(FRigSocketElement&& InOther) = default;
	virtual ~FRigSocketElement() override = default;
	FRigSocketElement& operator=(const FRigSocketElement& InOther) = default;
	FRigSocketElement& operator=(FRigSocketElement&& InOther) = default;

	static UE_API const FName ColorMetaName;
	static UE_API const FName DescriptionMetaName;
	static UE_API const FName DesiredParentMetaName;
	static UE_API const FLinearColor SocketDefaultColor;

	UE_API virtual void Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;
	UE_API virtual void Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings) override;

	UE_API FRigSocketState GetSocketState(const URigHierarchy* InHierarchy) const;

	UE_API FLinearColor GetColor(const URigHierarchy* InHierarchy) const;
	UE_API void SetColor(const FLinearColor& InColor, URigHierarchy* InHierarchy, bool bNotify = true);

	UE_API FString GetDescription(const URigHierarchy* InHierarchy) const;
	UE_API void SetDescription(const FString& InDescription, URigHierarchy* InHierarchy, bool bNotify = true);

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = Connector)
	FRigSocketSettings Settings;

	UE_API virtual void CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement) override;

protected:
	FRigSocketElement(const FName& InName)
		: FRigSingleParentElement(ERigElementType::Socket, InName)
	{ }
	
private:
	friend class URigHierarchy;
	friend struct FRigHierarchyTopology;
	friend struct FRigBaseElement;

public:
	UE_DEPRECATED(5.9, "Use FRigBaseElement::GetType() to query the element type as ERigElementType.")
	static UE_API const EElementIndex ElementTypeIndex;
};

#undef UE_API
