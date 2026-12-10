// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rigs/RigHierarchyTopology.h"
#include "Rigs/RigHierarchyStorage.h"
#include "Rigs/RigHierarchy.h"
#include "Units/RigUnitContext.h"
#include "AutoRTFM.h"

FRigHierarchyTopology::FRigHierarchyTopology()
{
}

FRigHierarchyTopology::~FRigHierarchyTopology()
{
	COW_TRACE("Destroyed topo=0x%p", this);
	Empty();
}

void FRigHierarchyTopology::Empty()
{
	ResetStateImpl(false); // dtors only; memory freed in bulk by LocalAllocator below

	Elements.Empty();
	Components.Empty();
	ComponentIndicesStorage.Empty();

	BoneElements.Empty();
	NullElements.Empty();
	ControlElements.Empty();
	CurveElements.Empty();
	ReferenceElements.Empty();
	ConnectorElements.Empty();
	SocketElements.Empty();

	ElementIndexLookup.Empty();
	ComponentIndexLookup.Empty();
	KeyCollectionCache.Empty();
	SpawnKeys.Empty();
	SpawnKeyIndexLookup.Empty();

	// Destructors were called without individual frees in ResetStateImpl;
	// bulk-free the allocator here to release all memory at once.
	LocalAllocator.Empty(0);
}

void FRigHierarchyTopology::Reset()
{
	ResetStateImpl(false); // dtors only; memory freed in bulk by LocalAllocator below

	Elements.Reset();
	Components.Reset();
	ComponentIndicesStorage.Reset();

	BoneElements.Reset();
	NullElements.Reset();
	ControlElements.Reset();
	CurveElements.Reset();
	ReferenceElements.Reset();
	ConnectorElements.Reset();
	SocketElements.Reset();

	ElementIndexLookup.Reset();
	ComponentIndexLookup.Reset();
	KeyCollectionCache.Reset();
	SpawnKeys.Reset();
	SpawnKeyIndexLookup.Reset();

	if (LocalAllocator.GetAllocatedSize() > 0)
	{
		// Destructors were called without individual frees in ResetStateImpl;
		// bulk-reset the allocator here to mark all memory available at once.
		LocalAllocator.Reset(LocalAllocator.GetAllocatedSize());
	}
}

bool FRigHierarchyTopology::IsEqualTo(const FRigHierarchyTopology& Other) const
{
	return Other.GetTopologyVersion() == GetTopologyVersion();
}

void FRigHierarchyTopology::CopyFrom(URigHierarchy* InOwner, const URigHierarchy* InOtherOwner, const FRigHierarchyTopology& InOther)
{
	if (&InOther == this)
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(FRigHierarchyTopology::CopyFrom);
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Topology);

	// Pre-size the local allocator to fit all element instances in one block,
	// avoiding per-element reallocation on each AllocateElement call.
	const uint32 NewBlockSize = InOther.GetElementsInfo().GetTopologyRequiredMemory();
	Reset();
	LocalAllocator.Reset(NewBlockSize);

	TopologyVersion = InOther.TopologyVersion;
	StorageLayoutVersion = InOther.StorageLayoutVersion;
	// Do not copy InOther's lazy cache: InOther may be held by other readers mid-recompute,
	// so a (hash, version) pair sampled here can be inconsistent across threads. Leave the
	// destination's cache empty and let the next GetTopologyHash() recompute lazily.
	UE_AUTORTFM_OPEN
	{
		CachedContentHash.store(0);
		CachedAtTopologyVersion.store(INDEX_NONE);
	};
	KeyCollectionCache = InOther.KeyCollectionCache;
	NextSpawnIndex = InOther.NextSpawnIndex;

	// Element array positions and spawn indices are copied verbatim below, so the dense indices the
	// elements record stay valid and the tables have to travel with them
	SpawnKeys = InOther.SpawnKeys;
	SpawnKeyIndexLookup = InOther.SpawnKeyIndexLookup;

	Components = InOther.Components;
	ComponentIndicesStorage = InOther.ComponentIndicesStorage;

	ElementsInfo = InOther.ElementsInfo;
	
	const int32 NumElements = InOther.Elements.Num();
	Elements.AddUninitialized(NumElements);

	BoneElements.Reset(InOther.BoneElements.Max());
	for (const FRigBoneElement* SourceElement : InOther.BoneElements)
	{
		FRigBoneElement* NewElement = AllocateElement<FRigBoneElement>();
		BoneElements.Add(NewElement);
		Elements[SourceElement->GetIndex()] = NewElement;
		NewElement->InitializeFrom(this, InOtherOwner, SourceElement);
	}

	NullElements.Reset(InOther.NullElements.Max());
	for (const FRigNullElement* SourceElement : InOther.NullElements)
	{
		FRigNullElement* NewElement = AllocateElement<FRigNullElement>();
		NullElements.Add(NewElement);
		Elements[SourceElement->GetIndex()] = NewElement;
		NewElement->InitializeFrom(this, InOtherOwner, SourceElement);
	}

	ControlElements.Reset(InOther.ControlElements.Max());
	for (const FRigControlElement* SourceElement : InOther.ControlElements)
	{
		FRigControlElement* NewElement = AllocateElement<FRigControlElement>();
		ControlElements.Add(NewElement);
		Elements[SourceElement->GetIndex()] = NewElement;
		NewElement->InitializeFrom(this, InOtherOwner, SourceElement);
	}

	CurveElements.Reset(InOther.CurveElements.Max());
	for (const FRigCurveElement* SourceElement : InOther.CurveElements)
	{
		FRigCurveElement* NewElement = AllocateElement<FRigCurveElement>();
		CurveElements.Add(NewElement);
		Elements[SourceElement->GetIndex()] = NewElement;
		NewElement->InitializeFrom(this, InOtherOwner, SourceElement);
	}

	ReferenceElements.Reset(InOther.ReferenceElements.Max());
	for (const FRigReferenceElement* SourceElement : InOther.ReferenceElements)
	{
		FRigReferenceElement* NewElement = AllocateElement<FRigReferenceElement>();
		ReferenceElements.Add(NewElement);
		Elements[SourceElement->GetIndex()] = NewElement;
		NewElement->InitializeFrom(this, InOtherOwner, SourceElement);
	}

	ConnectorElements.Reset(InOther.ConnectorElements.Max());
	for (const FRigConnectorElement* SourceElement : InOther.ConnectorElements)
	{
		FRigConnectorElement* NewElement = AllocateElement<FRigConnectorElement>();
		ConnectorElements.Add(NewElement);
		Elements[SourceElement->GetIndex()] = NewElement;
		NewElement->InitializeFrom(this, InOtherOwner, SourceElement);
	}

	SocketElements.Reset(InOther.SocketElements.Max());
	for (const FRigSocketElement* SourceElement : InOther.SocketElements)
	{
		FRigSocketElement* NewElement = AllocateElement<FRigSocketElement>();
		SocketElements.Add(NewElement);
		Elements[SourceElement->GetIndex()] = NewElement;
		NewElement->InitializeFrom(this, InOtherOwner, SourceElement);
	}

	ElementIndexLookup = InOther.ElementIndexLookup;
	ComponentIndexLookup = InOther.ComponentIndexLookup;

	for (int32 ElemIndex = 0; ElemIndex < NumElements; ElemIndex++)
	{
		const FRigBaseElement* SourceElement = InOther.GetElement(ElemIndex);
		FRigBaseElement* TargetElement = GetElement(ElemIndex);
		TargetElement->CopyFrom(this, &InOtherOwner->GetRigHierarchyTopology(), SourceElement);
	}

}


const FRigHierarchyElementsInfo& FRigHierarchyTopology::GetElementsInfo() const
{
	return ElementsInfo;
}

FRigHierarchyElementsInfo& FRigHierarchyTopology::GetElementsInfo()
{
	return ElementsInfo;
}

void FRigHierarchyTopology::Initialize(const FRigHierarchyElementsInfo& InRigHierarchyElementsInfo)
{
	Reset();
	if (InRigHierarchyElementsInfo.GetNumElements() == 0)
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(FRigHierarchyTopology::Initialize);
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Topology);
	UE_LOGF(LogHierarchy, Verbose, "FRigHierarchyTopology::Initialize -- %d elements (Bones: %d, Controls: %d, Nulls: %d, Curves: %d)",
		InRigHierarchyElementsInfo.GetNumElements(), InRigHierarchyElementsInfo.GetNumBones(),
		InRigHierarchyElementsInfo.GetNumControls(), InRigHierarchyElementsInfo.GetNumNulls(),
		InRigHierarchyElementsInfo.GetNumCurves());

	LocalAllocator.Reset(InRigHierarchyElementsInfo.GetTopologyRequiredMemory());

	const int32 NumElements = InRigHierarchyElementsInfo.GetNumElements();
	const int32 NumBones = InRigHierarchyElementsInfo.GetNumBones();
	const int32 NumMultiparentElements = InRigHierarchyElementsInfo.GetNumControls() + InRigHierarchyElementsInfo.GetNumNulls();
	const int32 NumNulls = InRigHierarchyElementsInfo.GetNumNulls();
	const int32 NumControls = InRigHierarchyElementsInfo.GetNumControls();
	const int32 NumCurves = InRigHierarchyElementsInfo.GetNumCurves();
	const int32 NumReferences = 1 + InRigHierarchyElementsInfo.GetNumReferences();
	const int32 NumConnectors = InRigHierarchyElementsInfo.GetNumConnectors();
	const int32 NumSockets = InRigHierarchyElementsInfo.GetNumSockets();
	const int32 NumComponents = InRigHierarchyElementsInfo.GetNumComponents();

	// Storage for the elements
	Elements.Reserve(NumElements);

	Components.Reserve(NumComponents);
	if (NumComponents > 0)
	{
		ComponentIndicesStorage.Reserve(NumElements);
	}

	BoneElements.Reserve(NumBones);
	NullElements.Reserve(NumNulls);
	ControlElements.Reserve(NumControls);
	CurveElements.Reserve(NumCurves);
	ReferenceElements.Reserve(NumReferences);
	ConnectorElements.Reserve(NumConnectors);
	SocketElements.Reserve(NumSockets);


	// Managed lookup from Element Key to Index
	ElementIndexLookup.Reserve(NumElements);

	// Managed lookup from Component Key to Index
	ComponentIndexLookup.Reserve(NumComponents);
}

FRigBaseElement* FRigHierarchyTopology::MakeElement(ERigElementType InElementType, int32* OutStructureSize)
{
	FRigBaseElement* Element = nullptr;
	switch(InElementType)
	{
		case ERigElementType::Bone:
		{
			if(OutStructureSize)
			{
				*OutStructureSize = sizeof(FRigBoneElement);
			}
			Element = AllocateElement<FRigBoneElement>();
			break;
		}
		case ERigElementType::Null:
		{
			if(OutStructureSize)
			{
				*OutStructureSize = sizeof(FRigNullElement);
			}
			Element = AllocateElement<FRigNullElement>();
			break;
		}
		case ERigElementType::Control:
		{
			if(OutStructureSize)
			{
				*OutStructureSize = sizeof(FRigControlElement);
			}
			Element = AllocateElement<FRigControlElement>();
			break;
		}
		case ERigElementType::Curve:
		{
			if(OutStructureSize)
			{
				*OutStructureSize = sizeof(FRigCurveElement);
			}
			Element = AllocateElement<FRigCurveElement>();
			break;
		}
		case ERigElementType::Reference:
		{
			if(OutStructureSize)
			{
				*OutStructureSize = sizeof(FRigReferenceElement);
			}
			Element = AllocateElement<FRigReferenceElement>();
			break;
		}
		case ERigElementType::Connector:
		{
			if(OutStructureSize)
			{
				*OutStructureSize = sizeof(FRigConnectorElement);
			}
			Element = AllocateElement<FRigConnectorElement>();
			break;
		}
		case ERigElementType::Socket:
		{
			if(OutStructureSize)
			{
				*OutStructureSize = sizeof(FRigSocketElement);
			}
			Element = AllocateElement<FRigSocketElement>();
			break;
		}
		default:
		{
			check(false);
			break;
		}
	}

	return Element;
}

FRigBaseElement* FRigHierarchyTopology::AllocateElement(ERigElementType InElementType, const FName& InName)
{
	FRigBaseElement* Element = nullptr;
	switch(InElementType)
	{
		case ERigElementType::Bone:
		{
			Element = AllocateElement<FRigBoneElement>(InName);
			break;
		}
		case ERigElementType::Null:
		{
			Element = AllocateElement<FRigNullElement>(InName);
			break;
		}
		case ERigElementType::Control:
		{
			Element = AllocateElement<FRigControlElement>(InName);
			break;
		}
		case ERigElementType::Curve:
		{
			Element = AllocateElement<FRigCurveElement>(InName);
			break;
		}
		case ERigElementType::Reference:
		{
			Element = AllocateElement<FRigReferenceElement>(InName);
			break;
		}
		case ERigElementType::Connector:
		{
			Element = AllocateElement<FRigConnectorElement>(InName);
			break;
		}
		case ERigElementType::Socket:
		{
			Element = AllocateElement<FRigSocketElement>(InName);
			break;
		}
		default:
		{
			check(false);
			break;
		}
	}

	return Element;
}

void FRigHierarchyTopology::FreeElement(FRigBaseElement* InElement, bool bFreeMemory)
{
	switch(InElement->GetType())
	{
		case ERigElementType::Bone:
		{
			FreeElement<FRigBoneElement>(Cast<FRigBoneElement>(InElement), bFreeMemory);
			break;
		}
		case ERigElementType::Null:
		{
			FreeElement<FRigNullElement>(Cast<FRigNullElement>(InElement), bFreeMemory);
			break;
		}
		case ERigElementType::Control:
		{
			FreeElement<FRigControlElement>(Cast<FRigControlElement>(InElement), bFreeMemory);
			break;
		}
		case ERigElementType::Curve:
		{
			FreeElement<FRigCurveElement>(Cast<FRigCurveElement>(InElement), bFreeMemory);
			break;
		}
		case ERigElementType::Reference:
		{
			FreeElement<FRigReferenceElement>(Cast<FRigReferenceElement>(InElement), bFreeMemory);
			break;
		}
		case ERigElementType::Connector:
		{
			FreeElement<FRigConnectorElement>(Cast<FRigConnectorElement>(InElement), bFreeMemory);
			break;
		}
		case ERigElementType::Socket:
		{
			FreeElement<FRigSocketElement>(Cast<FRigSocketElement>(InElement), bFreeMemory);
			break;
		}
		default:
		{
			check(false);
			break;
		}
	}
}

int32 FRigHierarchyTopology::AddElement(FRigBaseElement* NewElement, const FRigElementKey& InParentKey)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Topology);
	const int32 ElementIndex = Elements.Add(NewElement);
	NewElement->Index = ElementIndex;
	switch (NewElement->GetType())
	{
		case ERigElementType::Bone:
		{
			NewElement->SubIndex = BoneElements.Add(static_cast<FRigBoneElement*>(NewElement));
			break;
		}
		case ERigElementType::Null:
		{
			NewElement->SubIndex = NullElements.Add(static_cast<FRigNullElement*>(NewElement));
			break;
		}
		case ERigElementType::Control:
		{
			NewElement->SubIndex = ControlElements.Add(static_cast<FRigControlElement*>(NewElement));
			break;
		}
		case ERigElementType::Curve:
		{
			NewElement->SubIndex = CurveElements.Add(static_cast<FRigCurveElement*>(NewElement));
			break;
		}
		case ERigElementType::Reference:
		{
			NewElement->SubIndex = ReferenceElements.Add(static_cast<FRigReferenceElement*>(NewElement));
			break;
		}
		case ERigElementType::Connector:
		{
			NewElement->SubIndex = ConnectorElements.Add(static_cast<FRigConnectorElement*>(NewElement));
			break;
		}
		case ERigElementType::Socket:
		{
			NewElement->SubIndex = SocketElements.Add(static_cast<FRigSocketElement*>(NewElement));
			break;
		}
		default:
		{
			check(false);
			break;
		}
	}

	NewElement->CachedNameString.Reset();
	// Monotonic counter avoids collisions when elements or components are removed and re-added.
	// GetNumElements() + GetNumComponents() would reissue an index already assigned to a surviving
	// entity, causing ModularRig spawn-range checks to misclassify it.
	NewElement->SpawnIndex = NextSpawnIndex++;

	ElementsInfo.AddElementsType(NewElement->GetType(), 1);

	ElementIndexLookup.Add(NewElement->GetKey(), NewElement->GetIndex());

	return ElementIndex;
}

void FRigHierarchyTopology::RemoveElement(int32 InElementIndex)
{
	if (FRigBaseElement* Element = GetElement(InElementIndex))
	{
		RemoveElement(Element);
	}
}

void FRigHierarchyTopology::RemoveElement(FRigBaseElement* InElement)
{
	const int32 NumElementsRemoved = Elements.Remove(InElement);
	check(NumElementsRemoved == 1);

	ElementsInfo.RemoveElementsType(InElement->GetType(), 1);

	int32 NumTypeElementsRemoved = 0;
	switch (InElement->GetType())
	{
		case ERigElementType::Bone:
		{
			NumTypeElementsRemoved = BoneElements.Remove(static_cast<FRigBoneElement*>(InElement));
			break;
		}
		case ERigElementType::Null:
		{
			NumTypeElementsRemoved = NullElements.Remove(static_cast<FRigNullElement*>(InElement));
			break;
		}
		case ERigElementType::Control:
		{
			NumTypeElementsRemoved = ControlElements.Remove(static_cast<FRigControlElement*>(InElement));
			break;
		}
		case ERigElementType::Curve:
		{
			NumTypeElementsRemoved = CurveElements.Remove(static_cast<FRigCurveElement*>(InElement));
			break;
		}
		case ERigElementType::Reference:
		{
			NumTypeElementsRemoved = ReferenceElements.Remove(static_cast<FRigReferenceElement*>(InElement));
			break;
		}
		case ERigElementType::Connector:
		{
			NumTypeElementsRemoved = ConnectorElements.Remove(static_cast<FRigConnectorElement*>(InElement));
			break;
		}
		case ERigElementType::Socket:
		{
			NumTypeElementsRemoved = SocketElements.Remove(static_cast<FRigSocketElement*>(InElement));
			break;
		}
		default:
		{
			check(false);
			break;
		}
	}
	check(NumTypeElementsRemoved == 1);

	const int32 NumLookupsRemoved = ElementIndexLookup.Remove(InElement->Key);
	check(NumLookupsRemoved == 1);

	for (TPair<FRigElementKey, int32>& Pair : ElementIndexLookup)
	{
		if (Pair.Value > InElement->Index)
		{
			Pair.Value--;
		}
	}

	// update the indices of all other elements
	for (FRigBaseElement* RemainingElement : Elements)
	{
		if (RemainingElement->Index > InElement->Index)
		{
			RemainingElement->Index--;
		}
	}

	if (FRigSingleParentElement* SingleParentElement = Cast<FRigSingleParentElement>(InElement))
	{
		RemoveElementToDirty(SingleParentElement->GetParent(), InElement);
	}

	if (InElement->SubIndex != INDEX_NONE)
	{
		switch (InElement->GetType())
		{
			case ERigElementType::Bone:
			{
				for (FRigBoneElement* Element : BoneElements)
				{
					if (Element->SubIndex > InElement->SubIndex)
					{
						Element->SubIndex--;
					}
				}
				break;
			}
			case ERigElementType::Null:
			{
				for (FRigNullElement* Element : NullElements)
				{
					if (Element->SubIndex > InElement->SubIndex)
					{
						Element->SubIndex--;
					}
				}
				break;
			}
			case ERigElementType::Control:
			{
				for (FRigControlElement* Element : ControlElements)
				{
					if (Element->SubIndex > InElement->SubIndex)
					{
						Element->SubIndex--;
					}
				}
				break;
			}
			case ERigElementType::Curve:
			{
				for (FRigCurveElement* Element : CurveElements)
				{
					if (Element->SubIndex > InElement->SubIndex)
					{
						Element->SubIndex--;
					}
				}
				break;
			}
			case ERigElementType::Reference:
			{
				for (FRigReferenceElement* Element : ReferenceElements)
				{
					if (Element->SubIndex > InElement->SubIndex)
					{
						Element->SubIndex--;
					}
				}
				break;
			}
			case ERigElementType::Connector:
			{
				for (FRigConnectorElement* Element : ConnectorElements)
				{
					if (Element->SubIndex > InElement->SubIndex)
					{
						Element->SubIndex--;
					}
				}
				break;
			}
			case ERigElementType::Socket:
			{
				for (FRigSocketElement* Element : SocketElements)
				{
					if (Element->SubIndex > InElement->SubIndex)
					{
						Element->SubIndex--;
					}
				}
				break;
			}
			default:
			{
				check(false);
				break;
			}
		}
	}
}

int32 FRigHierarchyTopology::GetElementIndex(const FRigElementKey& InRigElementKey) const
{
	int32 ElementIndex = INDEX_NONE;
	if (InRigElementKey.IsValid())
	{
		if (const int32* IndexPtr = ElementIndexLookup.Find(InRigElementKey))
		{
			ElementIndex = *IndexPtr;
		}
	}
	return ElementIndex;
}

const FRigBaseElement* FRigHierarchyTopology::FindElement(const FRigElementKey& InRigElementKey) const
{
	return const_cast<FRigHierarchyTopology*>(this)->FindElement(InRigElementKey);
}

FRigBaseElement* FRigHierarchyTopology::FindElement(const FRigElementKey& InRigElementKey)
{
	const int32 ElementIndex = GetElementIndex(InRigElementKey);
	if (ElementIndex != INDEX_NONE && Elements.IsValidIndex(ElementIndex))
	{
		return Elements[ElementIndex];
	}
	return nullptr;
}


void FRigHierarchyTopology::SetElementParent(FRigSingleParentElement* InSingleParentElement, FRigTransformElement* InTransformParent)
{
	if (ensure(InSingleParentElement != nullptr && InTransformParent != nullptr))
	{
		AddElementToDirty(InTransformParent, InSingleParentElement);
		InSingleParentElement->SetParent(InTransformParent);
		TopologyVersion.IncrementVersion();
	}
}

void FRigHierarchyTopology::RemoveElementParent(FRigSingleParentElement* InSingleParentElement, FRigTransformElement* InTransformParent)
{
	if (ensure(InSingleParentElement != nullptr && InTransformParent != nullptr))
	{
		RemoveElementToDirty(InTransformParent, InSingleParentElement);
		InSingleParentElement->SetParent(nullptr);
		TopologyVersion.IncrementVersion();
	}
}

int32 FRigHierarchyTopology::AddElementConstraint(FRigMultiParentElement* InMultiParentElement, FRigTransformElement* InParentElement, const FName& InDisplayLabel)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Topology);
	check(InMultiParentElement != nullptr);

	TArray<FRigElementParentConstraintTopology>& ParentConstraintsTopology = InMultiParentElement->GetParentConstraintsTopology();
	TMap<FRigElementKey, int32>& IndexLookup = InMultiParentElement->GetParentIndexLookup();

	const int32 ParentIndex = ParentConstraintsTopology.Add(FRigElementParentConstraintTopology(InParentElement, InDisplayLabel));
	IndexLookup.Add(InParentElement->GetKey(), ParentIndex);

	AddElementToDirty(InParentElement, InMultiParentElement);
	TopologyVersion.IncrementVersion();

	return ParentIndex;
}

void FRigHierarchyTopology::RemoveElementConstraint(FRigMultiParentElement* InMultiParentElement, FRigTransformElement* InParentElement, int32 InParentIndexInElement)
{
	check(InMultiParentElement != nullptr);
	check(InParentElement != nullptr);

	// remove the previous parent
	RemoveElementToDirty(InParentElement, InMultiParentElement);

	TArray<FRigElementParentConstraintTopology>& ParentConstraintsTopology = InMultiParentElement->GetParentConstraintsTopology();
	const FRigElementKey PreviousParentKey = ParentConstraintsTopology[InParentIndexInElement].GetParentElementKey();
	check(PreviousParentKey == InParentElement->GetKey());
	ParentConstraintsTopology.RemoveAt(InParentIndexInElement);

	TMap<FRigElementKey, int32>& IndexLookup = InMultiParentElement->GetParentIndexLookup();
	IndexLookup.Remove(InParentElement->GetKey());

	for (TPair<FRigElementKey, int32>& Pair : IndexLookup)
	{
		if (Pair.Value > InParentIndexInElement)
		{
			Pair.Value--;
		}
	}
	TopologyVersion.IncrementVersion();
}

TArrayView<FRigBaseElement*> FRigHierarchyTopology::GetTypedElementArray(ERigElementType InType)
{
	switch (InType)
	{
		case ERigElementType::Bone:
		{
			return TArrayView<FRigBaseElement*>(reinterpret_cast<FRigBaseElement**>(BoneElements.GetData()), BoneElements.Num());
		}
		case ERigElementType::Null:
		{
			return TArrayView<FRigBaseElement*>(reinterpret_cast<FRigBaseElement**>(NullElements.GetData()), NullElements.Num());
		}
		case ERigElementType::Control:
		{
			return TArrayView<FRigBaseElement*>(reinterpret_cast<FRigBaseElement**>(ControlElements.GetData()), ControlElements.Num());
		}
		case ERigElementType::Curve:
		{
			return TArrayView<FRigBaseElement*>(reinterpret_cast<FRigBaseElement**>(CurveElements.GetData()), CurveElements.Num());
		}
		case ERigElementType::Reference:
		{
			return TArrayView<FRigBaseElement*>(reinterpret_cast<FRigBaseElement**>(ReferenceElements.GetData()), ReferenceElements.Num());
		}
		case ERigElementType::Connector:
		{
			return TArrayView<FRigBaseElement*>(reinterpret_cast<FRigBaseElement**>(ConnectorElements.GetData()), ConnectorElements.Num());
		}
		case ERigElementType::Socket:
		{
			return TArrayView<FRigBaseElement*>(reinterpret_cast<FRigBaseElement**>(SocketElements.GetData()), SocketElements.Num());
		}
		default:
		{
			check(false);
			return TArrayView<FRigBaseElement*>();
		}
	}
}

int32 FRigHierarchyTopology::GetNumElementsOfType(ERigElementType InType) const
{
	switch (InType)
	{
		case ERigElementType::Bone:
		{
			return BoneElements.Num();
		}
		case ERigElementType::Null:
		{
			return NullElements.Num();
		}
		case ERigElementType::Control:
		{
			return ControlElements.Num();
		}
		case ERigElementType::Curve:
		{
			return CurveElements.Num();
		}
		case ERigElementType::Reference:
		{
			return ReferenceElements.Num();
		}
		case ERigElementType::Connector:
		{
			return ConnectorElements.Num();
		}
		case ERigElementType::Socket:
		{
			return SocketElements.Num();
		}
		default:
		{
			check(false);
			return 0;
		}
	}
}

void FRigHierarchyTopology::ResetStateImpl(bool bFreeMemory)
{
	for (FRigBaseElement* Element : Elements)
	{
		if (Element)
		{
			FreeElement(Element, bFreeMemory);
		}
	}

	TopologyVersion.ResetVersion();
	StorageLayoutVersion.ResetVersion();

	UE_AUTORTFM_OPEN
	{
		CachedContentHash.store(0);
		CachedAtTopologyVersion.store(INDEX_NONE);
	};
	NextSpawnIndex = 0;

	ElementsInfo.Reset();
}

int32 FRigHierarchyTopology::FindOrAddSpawnKeyIndex(const FRigSpawnKey& InKey)
{
	if (const int32* const ExistingIndex = SpawnKeyIndexLookup.Find(InKey))
	{
		return *ExistingIndex;
	}

	const int32 NewIndex = SpawnKeys.Add(InKey);
	SpawnKeyIndexLookup.Add(InKey, NewIndex);

	return NewIndex;
}

uint32 FRigHierarchyTopology::ComputeElementHash(const FRigBaseElement* InElement) const
{
	uint32 Hash = 0;

	Hash = HashCombine(Hash, GetTypeHash(InElement->GetKey()));
	// Index excluded: allocator-assigned position in the elements array, changes with insertion order.
	// SubIndex included: per-type insertion index used to derive canonical storage slot assignments.
	Hash = HashCombine(Hash, GetTypeHash(InElement->GetSubIndex()));

	const uint32 TypeFlag = InElement->GetTypeFlags();

	if ((TypeFlag & ((uint32)ERigElementType::Bone | (uint32)ERigElementType::Reference |
	                 (uint32)ERigElementType::Socket | (uint32)ERigElementType::Null |
	                 (uint32)ERigElementType::Control)) != 0)
	{
		if ((TypeFlag & ((uint32)ERigElementType::Bone | (uint32)ERigElementType::Reference |
		                 (uint32)ERigElementType::Socket)) != 0)
		{
			const FRigSingleParentElement* SingleParentElement = CastChecked<const FRigSingleParentElement>(InElement);
			if (SingleParentElement->HasParent())
			{
				Hash = HashCombine(Hash, GetTypeHash(SingleParentElement->GetParentKey()));
			}

			if ((TypeFlag & (uint32)ERigElementType::Bone) != 0)
			{
				const FRigBoneElement* BoneElement = CastChecked<const FRigBoneElement>(InElement);
				Hash = HashCombine(Hash, GetTypeHash(BoneElement->BoneType));
			}
			else if ((TypeFlag & (uint32)ERigElementType::Socket) != 0)
			{
				const FRigSocketElement* SocketElement = CastChecked<const FRigSocketElement>(InElement);
				Hash = HashCombine(Hash, GetTypeHash(SocketElement->Settings));
			}
		}
		else if ((TypeFlag & ((uint32)ERigElementType::Null | (uint32)ERigElementType::Control)) != 0)
		{
			const FRigMultiParentElement* MultiParentElement = CastChecked<const FRigMultiParentElement>(InElement);
			for (const FRigElementParentConstraintTopology& ParentConstraint : MultiParentElement->GetParentConstraintsTopology())
			{
				Hash = HashCombine(Hash, GetTypeHash(ParentConstraint.GetParentElementKey()));
				Hash = HashCombine(Hash, UE::ControlRig::Private::GetPersistentHash(ParentConstraint.GetDisplayLabel()));
			}

			if ((TypeFlag & (uint32)ERigElementType::Control) != 0)
			{
				const FRigControlElement* ControlElement = CastChecked<const FRigControlElement>(InElement);
				// Storage indices excluded; hash only structural topology settings.
				const FControlSettingsTopology& ControlSettings = ControlElement->GetControlSettingsTopology();
				Hash = HashCombine(Hash, GetTypeHash(ControlSettings));
			}
		}
	}
	else if ((TypeFlag & (uint32)ERigElementType::Connector) != 0)
	{
		const FRigConnectorElement* ConnectorElement = CastChecked<const FRigConnectorElement>(InElement);
		Hash = HashCombine(Hash, GetTypeHash(ConnectorElement->Settings));
	}

	return Hash;
}

uint32 FRigHierarchyTopology::ComputeHash() const
{
	if (Elements.IsEmpty())
	{
		return 0;
	}

	// Build parent-to-children map and collect roots in one pass.
	TMap<FRigElementKey, TArray<const FRigBaseElement*>> ChildrenMap;
	TArray<const FRigBaseElement*> Roots;
	ChildrenMap.Reserve(Elements.Num());

	for (const FRigBaseElement* Element : Elements)
	{
		bool bHasParent = false;
		const uint32 TypeFlag = Element->GetTypeFlags();

		if ((TypeFlag & ((uint32)ERigElementType::Bone | (uint32)ERigElementType::Reference |
		                 (uint32)ERigElementType::Socket)) != 0)
		{
			const FRigSingleParentElement* SingleParent = CastChecked<const FRigSingleParentElement>(Element);
			if (SingleParent->HasParent())
			{
				ChildrenMap.FindOrAdd(SingleParent->GetParentKey()).Add(Element);
				bHasParent = true;
			}
		}
		else if ((TypeFlag & ((uint32)ERigElementType::Null | (uint32)ERigElementType::Control)) != 0)
		{
			const FRigMultiParentElement* MultiParent = CastChecked<const FRigMultiParentElement>(Element);
			const TArray<FRigElementParentConstraintTopology>& Constraints = MultiParent->GetParentConstraintsTopology();
			if (!Constraints.IsEmpty())
			{
				for (const FRigElementParentConstraintTopology& Constraint : Constraints)
				{
					ChildrenMap.FindOrAdd(Constraint.GetParentElementKey()).Add(Element);
				}
				bHasParent = true;
			}
		}

		if (!bHasParent)
		{
			Roots.Add(Element);
		}
	}

	const auto SortByKey = [](const FRigBaseElement& A, const FRigBaseElement& B)
	{
		const FRigElementKey& KA = A.GetKey();
		const FRigElementKey& KB = B.GetKey();
		if (KA.Type != KB.Type)
		{
			return (uint8)KA.Type < (uint8)KB.Type;
		}
		return KA.Name.LexicalLess(KB.Name);
	};
	Roots.Sort(SortByKey);
	for (TPair<FRigElementKey, TArray<const FRigBaseElement*>>& Pair : ChildrenMap)
	{
		Pair.Value.Sort(SortByKey);
	}

	TBitArray<> Visited(false, Elements.Num());
	uint32 Hash = 0;

	struct FWalker
	{
		const FRigHierarchyTopology& Topology;
		const TMap<FRigElementKey, TArray<const FRigBaseElement*>>& ChildrenMap;
		TBitArray<>& Visited;

		uint32 Walk(const FRigBaseElement* Element)
		{
			const int32 Index = Element->GetIndex();
			if (Visited[Index])
			{
				return 0; // Already visited via another parent (multi-parent element).
			}
			Visited[Index] = true;

			uint32 H = Topology.ComputeElementHash(Element);
			if (const TArray<const FRigBaseElement*>* Children = ChildrenMap.Find(Element->GetKey()))
			{
				for (const FRigBaseElement* Child : *Children)
				{
					H = HashCombine(H, Walk(Child));
				}
			}
			return H;
		}
	} Walker{*this, ChildrenMap, Visited};

	for (const FRigBaseElement* Root : Roots)
	{
		Hash = HashCombine(Hash, Walker.Walk(Root));
	}
	Hash = HashCombine(Hash, ComputeComponentsHash());
	return Hash;
}

uint32 FRigHierarchyTopology::ComputeComponentsHash(bool bIncludeTransientControls) const
{
	if (Components.Num() == 0)
	{
		return 0;
	}

	// Collect valid slots only; FRigReusableElementStorage may have freed entries whose
	// IsValid() returns false (DestroyComponent resets them to default before Deallocate).
	TArray<const FRigBaseComponentTopologyData*> SortedComponents;
	SortedComponents.Reserve(Components.Num());
	for (const FRigBaseComponentTopologyData& Component : Components)
	{
		if (!Component.IsValid())
		{
			continue;
		}
		if (!bIncludeTransientControls)
		{
			// Skip components owned by a transient control. ElementKey may not resolve (e.g.
			// top-level components attached to a sentinel) -- in that case the owner isn't
			// a control element, and the component is included.
			if (const FRigBaseElement* OwningElement = FindElement(Component.GetKey().ElementKey))
			{
				if (const FRigControlElement* ControlElement = Cast<FRigControlElement>(OwningElement))
				{
					if (ControlElement->GetControlSettingsTopology().bIsTransientControl)
					{
						continue;
					}
				}
			}
		}
		SortedComponents.Add(&Component);
	}

	// Sort by (owning element type, owning element name, component name). Mirrors the
	// element-side comparator style and sidesteps FRigComponentKey::operator< / FRigElementKey::operator<.
	SortedComponents.Sort([](const FRigBaseComponentTopologyData& A, const FRigBaseComponentTopologyData& B)
	{
		const FRigComponentKey& KA = A.GetKey();
		const FRigComponentKey& KB = B.GetKey();
		if (KA.ElementKey.Type != KB.ElementKey.Type)
		{
			return (uint8)KA.ElementKey.Type < (uint8)KB.ElementKey.Type;
		}
		if (KA.ElementKey.Name != KB.ElementKey.Name)
		{
			return KA.ElementKey.Name.LexicalLess(KB.ElementKey.Name);
		}
		return KA.Name.LexicalLess(KB.Name);
	});

	uint32 Hash = 0;
	for (const FRigBaseComponentTopologyData* Component : SortedComponents)
	{
		Hash = HashCombine(Hash, GetTypeHash(Component->GetKey()));
		Hash = HashCombine(Hash, Component->GetStructHash());
	}
	return Hash;
}

uint32 FRigHierarchyTopology::GetTopologyHash(bool bIncludeTransientControls) const
{
	if (bIncludeTransientControls)
	{
		return GetTopologyHash();
	}

	// Filtered walk: mirrors the pre-5.8 behavior of skipping transient control elements
	// during flat iteration. Transient controls are always leaf nodes, so skipping them
	// here excludes their own contribution without affecting other elements' parent references.
	if (Elements.IsEmpty())
	{
		return 0;
	}

	TMap<FRigElementKey, TArray<const FRigBaseElement*>> ChildrenMap;
	TArray<const FRigBaseElement*> Roots;
	ChildrenMap.Reserve(Elements.Num());

	for (const FRigBaseElement* Element : Elements)
	{
		if (const FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
		{
			if (ControlElement->GetControlSettingsTopology().bIsTransientControl)
			{
				continue;
			}
		}

		bool bHasParent = false;
		const uint32 TypeFlag = Element->GetTypeFlags();

		if ((TypeFlag & ((uint32)ERigElementType::Bone | (uint32)ERigElementType::Reference |
		                 (uint32)ERigElementType::Socket)) != 0)
		{
			const FRigSingleParentElement* SingleParent = CastChecked<const FRigSingleParentElement>(Element);
			if (SingleParent->HasParent())
			{
				ChildrenMap.FindOrAdd(SingleParent->GetParentKey()).Add(Element);
				bHasParent = true;
			}
		}
		else if ((TypeFlag & ((uint32)ERigElementType::Null | (uint32)ERigElementType::Control)) != 0)
		{
			const FRigMultiParentElement* MultiParent = CastChecked<const FRigMultiParentElement>(Element);
			const TArray<FRigElementParentConstraintTopology>& Constraints = MultiParent->GetParentConstraintsTopology();
			if (!Constraints.IsEmpty())
			{
				for (const FRigElementParentConstraintTopology& Constraint : Constraints)
				{
					ChildrenMap.FindOrAdd(Constraint.GetParentElementKey()).Add(Element);
				}
				bHasParent = true;
			}
		}

		if (!bHasParent)
		{
			Roots.Add(Element);
		}
	}

	const auto SortByKey = [](const FRigBaseElement& A, const FRigBaseElement& B)
	{
		const FRigElementKey& KA = A.GetKey();
		const FRigElementKey& KB = B.GetKey();
		if (KA.Type != KB.Type)
		{
			return (uint8)KA.Type < (uint8)KB.Type;
		}
		return KA.Name.LexicalLess(KB.Name);
	};
	Roots.Sort(SortByKey);
	for (TPair<FRigElementKey, TArray<const FRigBaseElement*>>& Pair : ChildrenMap)
	{
		Pair.Value.Sort(SortByKey);
	}

	TBitArray<> Visited(false, Elements.Num());
	uint32 Hash = 0;

	struct FWalker
	{
		const FRigHierarchyTopology& Topology;
		const TMap<FRigElementKey, TArray<const FRigBaseElement*>>& ChildrenMap;
		TBitArray<>& Visited;

		uint32 Walk(const FRigBaseElement* Element)
		{
			const int32 Index = Element->GetIndex();
			if (Visited[Index])
			{
				return 0;
			}
			Visited[Index] = true;

			uint32 H = Topology.ComputeElementHash(Element);
			if (const TArray<const FRigBaseElement*>* Children = ChildrenMap.Find(Element->GetKey()))
			{
				for (const FRigBaseElement* Child : *Children)
				{
					H = HashCombine(H, Walk(Child));
				}
			}
			return H;
		}
	} Walker{*this, ChildrenMap, Visited};

	for (const FRigBaseElement* Root : Roots)
	{
		Hash = HashCombine(Hash, Walker.Walk(Root));
	}
	Hash = HashCombine(Hash, ComputeComponentsHash(bIncludeTransientControls));
	return Hash;
}

void FRigHierarchyTopology::AddElementToDirty(FRigBaseElement* InParent, FRigBaseElement* InElementToAdd, int32 InHierarchyDistance) const
{
	if (InParent == nullptr)
	{
		return;
	}

	FRigTransformElement* ElementToAdd = Cast<FRigTransformElement>(InElementToAdd);
	if (ElementToAdd == nullptr)
	{
		return;
	}

	// Self-dependency would put the element in its own ElementsToDirty list -- PropagateDirtyFlags
	// recurses on each child via that list; a self-loop blows the stack on the bComputeOpposed
	// path (the dirty-bit guard inside the impl only covers bMarkDirty).
	// UE_LOG runs in Test cooks even though ensureMsgf is gated out there.
	if (InParent == InElementToAdd)
	{
		UE_LOGF(LogHierarchy, Warning, "FRigHierarchyTopology::AddElementToDirty: self-dependency on element %ls -- rejecting.", *InElementToAdd->GetKey().ToString());
		return;
	}

	if (FRigTransformElement* TransformParent = Cast<FRigTransformElement>(InParent))
	{
		const FRigTransformElement::FElementToDirty ElementToDirty(ElementToAdd, InHierarchyDistance);
		TransformParent->ElementsToDirty.AddUnique(ElementToDirty);
	}
}

void FRigHierarchyTopology::RemoveElementToDirty(FRigBaseElement* InParent, FRigBaseElement* InElementToRemove)
{
	if (InParent == nullptr)
	{
		return;
	}

	FRigTransformElement* ElementToRemove = Cast<FRigTransformElement>(InElementToRemove);
	if (ElementToRemove == nullptr)
	{
		return;
	}

	if (FRigTransformElement* TransformParent = Cast<FRigTransformElement>(InParent))
	{
		TransformParent->ElementsToDirty.Remove(ElementToRemove);
	}
}

FRigBaseComponentTopologyData* FRigHierarchyTopology::MakeComponent(FRigBaseElement* InElement, const FName& InName, uint32 InScriptStructHash, int32 InCreatedAtInstructionIndex)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Components);
	FRigComponentKey ComponentKey(InElement->GetKey(), InName);

	FRigBaseComponentTopologyData* ComponentTopologyData = nullptr;

	const int32 ComponentIndex = Components.Add(FRigBaseComponentTopologyData(ComponentKey, InScriptStructHash));
	ComponentTopologyData = &Components[ComponentIndex];

	ComponentTopologyData->IndexInHierarchy = ComponentIndex;
	ComponentTopologyData->IndexInElement = GetElementComponentIndices(InElement).Add(ComponentIndex);
	ComponentTopologyData->CreatedAtInstructionIndex = InCreatedAtInstructionIndex;
	ComponentTopologyData->SpawnIndex = NextSpawnIndex++;

	ComponentIndexLookup.Add(ComponentKey, ComponentIndex);

	return ComponentTopologyData;
}

int32 FRigHierarchyTopology::AddComponent(const FRigBaseComponentTopologyData& InTopologyComponent)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Components);
	int32 ComponentIndex = Components.Add(InTopologyComponent);

	FRigBaseComponentTopologyData& ComponentTopologyData = Components[ComponentIndex];
	ComponentTopologyData.IndexInHierarchy = ComponentIndex;
	ComponentTopologyData.SpawnIndex = NextSpawnIndex++;

	ComponentIndexLookup.Add(InTopologyComponent.GetKey(), ComponentIndex);
	ElementsInfo.IncrementComponentCount();

	return ComponentIndex;
}

bool FRigHierarchyTopology::DestroyComponent(const FRigComponentKey& InComponentKey)
{
	if (FRigBaseComponentTopologyData* ComponentTopologyData = FindComponent(InComponentKey))
	{
		return DestroyComponent(ComponentTopologyData);
	}
	return false;
}

bool FRigHierarchyTopology::DestroyComponent(FRigBaseComponentTopologyData* InBaseComponentTopologyData)
{
	check(InBaseComponentTopologyData != nullptr);
	const int32 ComponentIndex = FindComponentIndex(InBaseComponentTopologyData->GetKey());
	if (ComponentIndex != INDEX_NONE)
	{
		check(InBaseComponentTopologyData->GetKey() == Components[ComponentIndex].GetKey());

		ComponentIndexLookup.Remove(InBaseComponentTopologyData->GetKey());
		Components[ComponentIndex] = FRigBaseComponentTopologyData();
		Components.Deallocate(ComponentIndex);

		ElementsInfo.DecrementComponentCount();
		return true;
	}
	return false;
}

FRigBaseComponentTopologyData* FRigHierarchyTopology::FindComponent(const FRigComponentKey& InComponentKey)
{
	if (const int32* ComponentIndexPtr = ComponentIndexLookup.Find(InComponentKey))
	{
		check(Components[*ComponentIndexPtr].GetKey() == InComponentKey);
		return &Components[*ComponentIndexPtr];
	}

	return nullptr;
}

int32 FRigHierarchyTopology::FindComponentIndex(const FRigComponentKey& InComponentKey) const
{
	if (const int32* ComponentIndexPtr = ComponentIndexLookup.Find(InComponentKey))
	{
		check (Components[*ComponentIndexPtr].GetKey() == InComponentKey);
		return *ComponentIndexPtr;
	}

	return INDEX_NONE;
}

FRigElementComponentIndices& FRigHierarchyTopology::GetElementComponentIndices(FRigBaseElement* InElement)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Components);
	check(InElement != nullptr);
	if (InElement->ComponentStorageIndex == INDEX_NONE)
	{
		InElement->ComponentStorageIndex = ComponentIndicesStorage.Add(FRigElementComponentIndices());
	}
	return ComponentIndicesStorage[InElement->ComponentStorageIndex];
}

void FRigHierarchyTopology::CheckMemory() const
{
#if !UE_BUILD_SHIPPING
	LocalAllocator.CheckMemory();
#endif
}

int32 FRigHierarchyTopology::GetNextSpawnIndex() const
{
	return NextSpawnIndex;
}

