// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"

#include "EngineLogs.h"
#include "Serialization/Archive.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

namespace UE::UAF
{
	// Grants the clone path the child management a node keeps protected: rebuilding a tree from a buffer
	// is the one case where something outside a node decides its children
	struct FUAFAnimNodeCloneAccess
	{
		static void ReserveChildren(FUAFAnimNode& Node, int32 Capacity) { Node.ReserveChildren(Capacity); }
		static int32 AddChild(FUAFAnimNode& Node, FUAFAnimNodePtr&& Child) { return Node.AddChild(MoveTemp(Child)); }
		static void ResetChildren(FUAFAnimNode& Node) { Node.ResetChildren(); }
	};

	bool IsPlausibleSnapshotCount(FArchive& Ar, int64 Count)
	{
		if (!Ar.IsLoading())
		{
			return true;
		}

		if (Count < 0)
		{
			return false;
		}

		const int64 TotalSize = Ar.TotalSize();
		if (TotalSize < 0)
		{
			// An archive that cannot report its size cannot bound anything, so this stops being a check
			return true;
		}

		return Count <= TotalSize - Ar.Tell();
	}

	namespace Private
	{
		// An id carries the string it was hashed from outside shipping, which is the only thing that makes
		// a mismatch or a collision readable
		static FString DescribeTypeId(FUAFAnimNodeTypeId InTypeId)
		{
#if !UE_BUILD_SHIPPING
			return FString::Printf(TEXT("%s (%u)"), InTypeId.GetDebugName(), InTypeId.GetUID());
#else
			return FString::Printf(TEXT("%u"), InTypeId.GetUID());
#endif
		}

		// Walks a node and its children, reading or writing depending on the archive, so that the layout
		// cannot drift between the two directions
		static bool SerializeAnimNodeState(FUAFNetArchive& NetAr, FUAFAnimNode& Node)
		{
			FUAFMemoryArchive& Ar = NetAr;

			// A buffer that has already run out leaves every read below untouched, so the checks against the
			// live tree would be comparing each value against itself and would all pass
			if (Ar.IsLoading() && Ar.IsError())
			{
				return false;
			}

			const FUAFAnimNodeTypeId NodeTypeId = Node.GetTypeId();

			FFConstExprUIDRaw ArchivedNodeTypeId = NodeTypeId.GetUID();
			Ar << ArchivedNodeTypeId;

			if (Ar.IsLoading() && ArchivedNodeTypeId != NodeTypeId.GetUID())
			{
				UE_LOGF(LogAnimation, Error, "Anim node snapshot holds node type %u where the live tree holds '%ls'. The snapshot does not describe this tree.", ArchivedNodeTypeId, *DescribeTypeId(NodeTypeId));
				return false;
			}

			const int32 NumChildren = Node.GetNumChildren();

			int32 ArchivedNumChildren = NumChildren;
			Ar << ArchivedNumChildren;

			if (Ar.IsLoading() && ArchivedNumChildren != NumChildren)
			{
				UE_LOGF(LogAnimation, Error, "Anim node snapshot holds %d children for '%ls' where the live tree holds %d. Restoring state cannot change topology.", ArchivedNumChildren, *DescribeTypeId(NodeTypeId), NumChildren);
				return false;
			}

			Node.NetSerialize(NetAr);

			// A node reads its own fields, so this is where a buffer that ran out, or one whose string or
			// container count was refused, first becomes visible to the walk
			if (Ar.IsLoading() && Ar.IsError())
			{
				UE_LOGF(LogAnimation, Error, "Anim node snapshot ran out of data or was rejected while reading the state of '%ls'.", *DescribeTypeId(NodeTypeId));
				return false;
			}

			for (const FUAFAnimNodePtr& Child : Node.GetChildren())
			{
				// A node is allowed to hold empty child slots, and which slots are empty is topology
				const bool bHasChild = Child.IsValid();

				bool bArchivedHasChild = bHasChild;
				Ar << bArchivedHasChild;

				// A failed read leaves the flag holding the live value, so the comparison below would pass, and
				// an empty slot never recurses into the check at the top of this function
				if (Ar.IsLoading() && Ar.IsError())
				{
					UE_LOGF(LogAnimation, Error, "Anim node snapshot ran out of data while reading which children of '%ls' are present.", *DescribeTypeId(NodeTypeId));
					return false;
				}

				if (Ar.IsLoading() && bArchivedHasChild != bHasChild)
				{
					UE_LOGF(LogAnimation, Error, "Anim node snapshot disagrees with the live tree on whether a child of '%ls' is present.", *DescribeTypeId(NodeTypeId));
					return false;
				}

				if (bHasChild && !SerializeAnimNodeState(NetAr, *Child))
				{
					return false;
				}
			}

			return true;
		}

		// Walks a node and its children the way SerializeAnimNodeState does, so that every desc a node hands to
		// CollectDescriptor has an index before any record refers to it. Nothing is written.
		static void CollectAnimNodeDescriptors(FUAFNetArchive& NetAr, const FUAFAnimNode& Node)
		{
			Node.NetCollectDescriptors(NetAr);

			for (const FUAFAnimNodePtr& Child : Node.GetChildren())
			{
				if (Child.IsValid())
				{
					CollectAnimNodeDescriptors(NetAr, *Child);
				}
			}
		}
	}

	void SaveAnimNodeState(FUAFNetArchive& NetAr, FUAFAnimNode& RootNode)
	{
		FUAFMemoryArchive& Ar = NetAr;

		checkf(Ar.IsSaving(), TEXT("SaveAnimNodeState requires a saving archive."));

		// The version leads, so a reader rejects a stale buffer before it parses anything laid out after it
		uint32 Version = UAFAnimNodeSnapshotVersion;
		Ar << Version;

		Private::CollectAnimNodeDescriptors(NetAr, RootNode);
		NetAr.SerializeDescriptors();

		Private::SerializeAnimNodeState(NetAr, RootNode);
	}

	namespace Private
	{
		// Reads what SaveAnimNodeState writes ahead of the node records: the version, then the desc table
		static bool LoadSnapshotHeader(FUAFNetArchive& NetAr, TArray<TInstancedStruct<FUAFAnimNodeDesc>>& OutDescs)
		{
			FUAFMemoryArchive& Ar = NetAr;

			uint32 Version = 0;
			Ar << Version;

			if (Version != UAFAnimNodeSnapshotVersion)
			{
				UE_LOGF(LogAnimation, Error, "Anim node snapshot is version %u, expected %u.", Version, UAFAnimNodeSnapshotVersion);
				return false;
			}

			return NetAr.LoadDescriptors(OutDescs);
		}
	}

	bool LoadAnimNodeState(FUAFNetArchive& NetAr, FUAFAnimNode& RootNode, TArray<TInstancedStruct<FUAFAnimNodeDesc>>& OutDescs)
	{
		FUAFMemoryArchive& Ar = NetAr;

		checkf(Ar.IsLoading(), TEXT("LoadAnimNodeState requires a loading archive."));

		if (!Private::LoadSnapshotHeader(NetAr, OutDescs))
		{
			return false;
		}

		return Private::SerializeAnimNodeState(NetAr, RootNode);
	}

	void ReportAnimNodeStateNotPortable(const TCHAR* InAnimNodeName)
	{
		UE_LOGF(LogAnimation, Warning, "Anim node '%ls' serializes state that only means something where it was written. A snapshot of a tree containing it can be restored into the tree that produced it, but reading the same buffer in another process, on another machine, or in a build configured differently restores this node wrongly rather than failing, so treat the snapshot as process local.", InAnimNodeName);
	}

	namespace Private
	{
		// Registrars run during static initialisation, so the map is a function local static: a namespace
		// scope one might not be constructed yet when the first registrar runs.
		static TMap<FUAFAnimNodeTypeId, FUAFAnimNodeCloneFactory>& GetCloneFactories()
		{
			static TMap<FUAFAnimNodeTypeId, FUAFAnimNodeCloneFactory> CloneFactories;
			return CloneFactories;
		}

		// Reads one node record and everything below it, building nodes as it goes
		static FUAFAnimNodePtr CloneAnimNode(FUAFNetArchive& NetAr, FUAFAnimGraphUpdateContext& Context)
		{
			FUAFMemoryArchive& Ar = NetAr;

			FFConstExprUIDRaw ArchivedNodeTypeId = 0;
			Ar << ArchivedNodeTypeId;

			int32 NumChildren = 0;
			Ar << NumChildren;

			if (Ar.IsError())
			{
				UE_LOGF(LogAnimation, Error, "Anim node snapshot ran out of data before a node record could be read.");
				return nullptr;
			}

			// Unlike the walk that restores onto a live tree, nothing here constrains this count, so it is
			// checked before it sizes anything
			if (!IsPlausibleSnapshotCount(Ar, NumChildren))
			{
				UE_LOGF(LogAnimation, Error, "Anim node snapshot holds a child count of %d, which the rest of the buffer cannot describe.", NumChildren);
				Ar.SetError();
				return nullptr;
			}

			const FUAFAnimNodeTypeId NodeTypeId(ArchivedNodeTypeId);

			const FUAFAnimNodeCloneFactory* Factory = GetCloneFactories().Find(NodeTypeId);
			if (Factory == nullptr)
			{
				UE_LOGF(LogAnimation, Error, "Anim node snapshot names node type %u, which has not declared UAF_IMPLEMENT_ANIMNODE_CLONE. The tree cannot be rebuilt without it.", ArchivedNodeTypeId);
				return nullptr;
			}

			// Matches MakeAnimNode: a node is born holding one reference already
			constexpr bool bAddRef = false;
			FUAFAnimNodePtr Node((*Factory)(), bAddRef);
			if (!Node.IsValid())
			{
				UE_LOGF(LogAnimation, Error, "Clone factory for node type %u produced nothing.", ArchivedNodeTypeId);
				return nullptr;
			}

			Node->NetSerialize(NetAr);

			// A node reads its own fields, so this is where a buffer that ran out, or one whose string or
			// container count was refused, first becomes visible to the walk
			if (Ar.IsError())
			{
				UE_LOGF(LogAnimation, Error, "Anim node snapshot ran out of data or was rejected while reading the state of '%ls'.", *DescribeTypeId(NodeTypeId));
				return nullptr;
			}

			FUAFAnimNodeCloneAccess::ReserveChildren(*Node, NumChildren);
			for (int32 ChildIndex = 0; ChildIndex < NumChildren; ++ChildIndex)
			{
				bool bHasChild = false;
				Ar << bHasChild;

				// A failed read leaves the flag false, which would quietly turn every missing child into an empty slot
				if (Ar.IsError())
				{
					UE_LOGF(LogAnimation, Error, "Anim node snapshot ran out of data while reading which children of '%ls' are present.", *DescribeTypeId(NodeTypeId));
					return nullptr;
				}

				// An empty slot is topology too, so it is kept rather than collapsed away
				FUAFAnimNodePtr Child;
				if (bHasChild)
				{
					Child = CloneAnimNode(NetAr, Context);
					if (!Child.IsValid())
					{
						return nullptr;
					}
				}

				FUAFAnimNodeCloneAccess::AddChild(*Node, MoveTemp(Child));
			}

			// After the children, so a node wiring itself up can see the tree it ended up with
			Node->PostNetSerialize(Context);

			return Node;
		}
	}

	FUAFAnimNodeCloneRegistrar::FUAFAnimNodeCloneRegistrar(FUAFAnimNodeTypeId InTypeId, FUAFAnimNodeCloneFactory InFactory)
	{
		// Ids are hashed from the type name, so two node types sharing an unqualified name would otherwise
		// overwrite each other here and clone as the wrong type. Say so instead.
		if (const FUAFAnimNodeCloneFactory* Existing = Private::GetCloneFactories().Find(InTypeId))
		{
			checkf(*Existing == InFactory, TEXT("Two anim node types hash to the same id (%s). Give one of them an explicit name with UAF_DECLARE_ANIMNODE_WITH_ID."), *Private::DescribeTypeId(InTypeId));
			return;
		}

		Private::GetCloneFactories().Add(InTypeId, InFactory);
	}

	FUAFAnimNodePtr CloneAnimNodeTree(FUAFNetArchive& NetAr, FUAFAnimGraphUpdateContext& Context, TArray<TInstancedStruct<FUAFAnimNodeDesc>>& OutDescs)
	{
		FUAFMemoryArchive& Ar = NetAr;

		checkf(Ar.IsLoading(), TEXT("CloneAnimNodeTree requires a loading archive."));

		if (!Private::LoadSnapshotHeader(NetAr, OutDescs))
		{
			return nullptr;
		}

		return Private::CloneAnimNode(NetAr, Context);
	}

	namespace Private
	{
		static void IterateDescriptorsInStruct(const UScriptStruct& Struct, const void* StructMemory, const TFunction<void(const FUAFAnimNodeDescKey&)>& ProcessDescriptor);

		static void IterateDescriptorsInValue(const FProperty& Property, const void* ValueMemory, const TFunction<void(const FUAFAnimNodeDescKey&)>& ProcessDescriptor)
		{
			if (const FStructProperty* StructProperty = CastField<const FStructProperty>(&Property))
			{
				// Reflection sees every TInstancedStruct as an FInstancedStruct, so this covers a desc held
				// through one whatever base it is declared against
				if (StructProperty->Struct == FInstancedStruct::StaticStruct())
				{
					const FInstancedStruct& InstancedStruct = *static_cast<const FInstancedStruct*>(ValueMemory);
					if (const UScriptStruct* InstancedScriptStruct = InstancedStruct.GetScriptStruct())
					{
						IterateDescriptorsInStruct(*InstancedScriptStruct, InstancedStruct.GetMemory(), ProcessDescriptor);
					}
				}
				else
				{
					IterateDescriptorsInStruct(*StructProperty->Struct, ValueMemory, ProcessDescriptor);
				}
			}
			else if (const FArrayProperty* ArrayProperty = CastField<const FArrayProperty>(&Property))
			{
				FScriptArrayHelper ArrayHelper(ArrayProperty, ValueMemory);
				for (int32 ElementIndex = 0; ElementIndex < ArrayHelper.Num(); ++ElementIndex)
				{
					IterateDescriptorsInValue(*ArrayProperty->Inner, ArrayHelper.GetElementPtr(ElementIndex), ProcessDescriptor);
				}
			}
			else if (const FSetProperty* SetProperty = CastField<const FSetProperty>(&Property))
			{
				FScriptSetHelper SetHelper(SetProperty, ValueMemory);
				for (int32 InternalIndex = 0; InternalIndex < SetHelper.GetMaxIndex(); ++InternalIndex)
				{
					if (SetHelper.IsValidIndex(InternalIndex))
					{
						IterateDescriptorsInValue(*SetProperty->ElementProp, SetHelper.GetElementPtr(InternalIndex), ProcessDescriptor);
					}
				}
			}
			else if (const FMapProperty* MapProperty = CastField<const FMapProperty>(&Property))
			{
				FScriptMapHelper MapHelper(MapProperty, ValueMemory);
				for (int32 InternalIndex = 0; InternalIndex < MapHelper.GetMaxIndex(); ++InternalIndex)
				{
					if (MapHelper.IsValidIndex(InternalIndex))
					{
						IterateDescriptorsInValue(*MapProperty->KeyProp, MapHelper.GetKeyPtr(InternalIndex), ProcessDescriptor);
						IterateDescriptorsInValue(*MapProperty->ValueProp, MapHelper.GetValuePtr(InternalIndex), ProcessDescriptor);
					}
				}
			}
		}

		static void IterateDescriptorsInStruct(const UScriptStruct& Struct, const void* StructMemory, const TFunction<void(const FUAFAnimNodeDescKey&)>& ProcessDescriptor)
		{
			if (StructMemory == nullptr)
			{
				return;
			}

			if (Struct.IsChildOf(FUAFAnimNodeDesc::StaticStruct()))
			{
				const FUAFAnimNodeDesc* Desc = static_cast<const FUAFAnimNodeDesc*>(StructMemory);
				const FUAFAnimNodeDescKey Key(Desc, &Struct);
				ProcessDescriptor(Key);
			}

			for (TFieldIterator<FProperty> It(&Struct); It; ++It)
			{
				const FProperty* Property = *It;
				if (Property->HasAnyPropertyFlags(CPF_EditorOnly))
				{
					continue;
				}

				for (int32 ArrayIndex = 0; ArrayIndex < Property->ArrayDim; ++ArrayIndex)
				{
					IterateDescriptorsInValue(*Property, Property->ContainerPtrToValuePtr<void>(StructMemory, ArrayIndex), ProcessDescriptor);
				}
			}
		}
	}

	void IterateDescriptors(const FUAFAnimNodeDescKey& Key, const TFunction<void(const FUAFAnimNodeDescKey&)>& ProcessDescriptor)
	{
		const FUAFAnimNodeDesc* Desc = Key.Key;
		const UScriptStruct* Struct = Key.Value;
		check(Struct);

		Private::IterateDescriptorsInStruct(*Struct, Desc, ProcessDescriptor);
	}

}
