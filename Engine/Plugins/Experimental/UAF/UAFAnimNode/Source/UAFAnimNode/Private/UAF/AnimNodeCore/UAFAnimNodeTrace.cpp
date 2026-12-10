// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAnimNodeTrace.h"

#include "ObjectAsTraceIdProxyArchive.h"
#include "ObjectTrace.h"
#include "Serialization/MemoryWriter.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/Class.h"
#include "UAFAssetInstance.h"
#include "UAF/AnimOpCore/UAFInstancedAnimOpList.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimStructDebugProperties.h"
#include "Animation/AnimTrace.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"

#if UAF_TRACE_ENABLED

UE_TRACE_EVENT_BEGIN(UAFAnimNode, AnimOpList)
	UE_TRACE_EVENT_FIELD(uint64, Cycle)
	UE_TRACE_EVENT_FIELD(double, RecordingTime)
	UE_TRACE_EVENT_FIELD(uint64, OuterObjectId)
	UE_TRACE_EVENT_FIELD(uint64, InstanceId)
	UE_TRACE_EVENT_FIELD(uint64[], OpList)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(UAFAnimNode, AnimNodeUpdate)
	UE_TRACE_EVENT_FIELD(uint64, Cycle)
	UE_TRACE_EVENT_FIELD(double, RecordingTime)
	UE_TRACE_EVENT_FIELD(uint64, RootGraphId)
	UE_TRACE_EVENT_FIELD(uint64, ParentNodeId)
	UE_TRACE_EVENT_FIELD(uint64, NodeId)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(UAFAnimNode, AssetInfo)
	UE_TRACE_EVENT_FIELD(uint64, Cycle)
	UE_TRACE_EVENT_FIELD(double, RecordingTime)
	UE_TRACE_EVENT_FIELD(uint64, RootGraphId)
	UE_TRACE_EVENT_FIELD(uint64, InstanceId)
	UE_TRACE_EVENT_FIELD(uint64, AssetId)
	UE_TRACE_EVENT_FIELD(uint32, PropertyNameId)
	UE_TRACE_EVENT_FIELD(float, Weight)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(UAFAnimNode, AnimNodeValue)
	UE_TRACE_EVENT_FIELD(uint64, Cycle)
	UE_TRACE_EVENT_FIELD(double, RecordingTime)
	UE_TRACE_EVENT_FIELD(uint64, RootGraphId)
	UE_TRACE_EVENT_FIELD(uint64, NodeId)
	UE_TRACE_EVENT_FIELD(uint32, NameId)
	UE_TRACE_EVENT_FIELD(uint8, Type)
	UE_TRACE_EVENT_FIELD(uint64, StructType)
	UE_TRACE_EVENT_FIELD(uint8[], Value)
UE_TRACE_EVENT_END()



namespace UE::UAF
{


	// Traces the raw list of an update. It holds the AnimOps that a FUAFSkipAnimOp jumps over too, without a mark,
	// so the Rewind Debugger shows them as if they ran. The skip AnimOp itself shows with its count
	void TraceAnimOps(FUAFAnimGraphUpdateContext& Context, const TArray<FUAFAnimOp*>& AnimOps)
	{
		const FUAFAnimDebugContext& DebugContext = Context.GetDebugContext();
		UObject* OuterObject = Context.GetHostObject();

		TArray<uint64> OpIdList;
		OpIdList.Reserve(AnimOps.Num());
		for (const FUAFAnimOp* Op : AnimOps)
		{
			OpIdList.Add(Op->GetDebugInstanceId());
		}

		UE_TRACE_LOG(UAFAnimNode, AnimOpList, UAFChannel)
			<< AnimOpList.Cycle(FPlatformTime::Cycles64())
			<< AnimOpList.RecordingTime(DebugContext.RecordingTime)
			<< AnimOpList.OpList(OpIdList.GetData(), OpIdList.Num())
			<< AnimOpList.OuterObjectId(FObjectTrace::GetObjectId(OuterObject))
			<< AnimOpList.InstanceId(DebugContext.OuterGraphId);


		for (FUAFAnimOp* Op : AnimOps)
		{
			UScriptStruct* Struct = const_cast<UScriptStruct*>(Op->GetStruct());
			TRACE_INSTANCE(OuterObject, Op->GetDebugInstanceId(), DebugContext.OuterGraphId, Struct, Struct->GetName());
		}
	}

	void TraceAnimNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode* Node)
	{
		if (UE_TRACE_CHANNELEXPR_IS_ENABLED(UAFChannel))
		{
			const FUAFAnimDebugContext& DebugContext = Context.GetDebugContext();

			// GetDebugInstanceId() lazily allocates the id on first access.
			TRACE_INSTANCE(Context.GetHostObject(), Node->GetDebugInstanceId(), DebugContext.OuterGraphId, Node->GetDebugStruct(), Node->GetDebugName());

			uint64 ParentNodeId = 0;
			if (Node->GetParent())
			{
				ParentNodeId = Node->GetParent()->GetDebugInstanceId();
			}

			UE_TRACE_LOG(UAFAnimNode, AnimNodeUpdate, UAFChannel)
				<< AnimNodeUpdate.Cycle(FPlatformTime::Cycles64())
				<< AnimNodeUpdate.RecordingTime(DebugContext.RecordingTime)
				<< AnimNodeUpdate.NodeId(Node->GetDebugInstanceId())
				<< AnimNodeUpdate.ParentNodeId(ParentNodeId)
				<< AnimNodeUpdate.RootGraphId(DebugContext.OuterGraphId);

			// Trace references to the node's Op instances as properties

			if (FUAFAnimOp* AnimOp = Node->GetPreAnimOp())
			{
				FUAFAnimStructDebugProperties AnimOpDebugProperties;
				AnimOpDebugProperties.Id = static_cast<int64>(AnimOp->GetDebugInstanceId());
				AnimOpDebugProperties.GraphInstanceId = static_cast<int64>(DebugContext.OuterGraphId);
				TraceAnimValue(DebugContext, Node->GetDebugInstanceId(), "PreAnimOp", FStructView::Make(AnimOpDebugProperties));
			}

			if (FUAFAnimOp* AnimOp = Node->GetPostAnimOp())
			{
				FUAFAnimStructDebugProperties AnimOpDebugProperties;
				AnimOpDebugProperties.Id = static_cast<int64>(AnimOp->GetDebugInstanceId());
				AnimOpDebugProperties.GraphInstanceId = static_cast<int64>(DebugContext.OuterGraphId);
				TraceAnimValue(DebugContext, Node->GetDebugInstanceId(), "PostAnimOp", FStructView::Make(AnimOpDebugProperties));
			}

			// Trace references to the child node instances as properties

			int Index = 0;
			for (const FUAFAnimNodePtr& Child : Node->GetChildren())
			{
				if (Child)
				{
					FUAFAnimStructDebugProperties AnimOpDebugProperties;
					AnimOpDebugProperties.Id = static_cast<int64>(Child->GetDebugInstanceId());
					AnimOpDebugProperties.GraphInstanceId = static_cast<int64>(DebugContext.OuterGraphId);
					TraceAnimValue(DebugContext, Node->GetDebugInstanceId(), FName("Child_", Index), FStructView::Make(AnimOpDebugProperties));
					Index++;
				}
			}
		}
	}

	void TraceAssetInfo(FUAFAnimGraphUpdateContext& Context, uint64 InstanceId, const UObject* Asset, float Weight, FName PropertyName)
	{
		if (UE_TRACE_CHANNELEXPR_IS_ENABLED(UAFChannel))
		{
			uint64 AssetId = 0;
			if (Asset)
			{
				TRACE_OBJECT(Asset);
				AssetId = FObjectTrace::GetObjectId(Asset);
			}


			const FUAFAnimDebugContext& DebugContext = Context.GetDebugContext();

			uint32 NameId = FAnimTrace::OutputName(PropertyName);

			UE_TRACE_LOG(UAFAnimNode, AssetInfo, UAFChannel)
				<< AssetInfo.Cycle(FPlatformTime::Cycles64())
				<< AssetInfo.RecordingTime(DebugContext.RecordingTime)
				<< AssetInfo.InstanceId(InstanceId)
				<< AssetInfo.AssetId(AssetId)
				<< AssetInfo.RootGraphId(DebugContext.OuterGraphId)
				<< AssetInfo.PropertyNameId(NameId)
				<< AssetInfo.Weight(Weight);
		}
	}

	// Base TraceAnimValue function does the actual tracing... other functions are convenience wrappers
	void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, EPropertyBagPropertyType Type, const UScriptStruct* StructType, FName PropertyName, TConstArrayView<uint8> Value)
	{
		if (UE_TRACE_CHANNELEXPR_IS_ENABLED(UAFChannel))
		{
			uint32 NameId = FAnimTrace::OutputName(PropertyName);
			uint64 StructId = 0;
			if (StructType)
			{
				TRACE_TYPE(StructType);
				StructId = FObjectTrace::GetObjectId(StructType);
			}

			UE_TRACE_LOG(UAFAnimNode, AnimNodeValue, UAFChannel)
				<< AnimNodeValue.Cycle(FPlatformTime::Cycles64())
				<< AnimNodeValue.RecordingTime(DebugContext.RecordingTime)
				<< AnimNodeValue.NodeId(DebugInstanceId)
				<< AnimNodeValue.RootGraphId(DebugContext.OuterGraphId)
				<< AnimNodeValue.Type(static_cast<uint8>(Type))
				<< AnimNodeValue.StructType(StructId)
				<< AnimNodeValue.NameId(NameId)
				<< AnimNodeValue.Value(Value.GetData(), Value.Num());
		}
	}
	
	
	// utility for tracing POD values 
	template<typename T>
	TConstArrayView<uint8> ValueAsArrayView(const T& Value)
	{
		return TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&Value), sizeof(T));
	}

	// Trace POD values (we could template these, but it wouldn't save much code and we could get unexpected types traced)
	void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, bool Value)
	{
		TraceAnimValue(DebugContext, DebugInstanceId, EPropertyBagPropertyType::Bool, nullptr, PropertyName, ValueAsArrayView(Value));
	}

	void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, double Value)
	{
		TraceAnimValue(DebugContext, DebugInstanceId, EPropertyBagPropertyType::Double, nullptr, PropertyName, ValueAsArrayView(Value));
	}

	void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, int64 Value)
	{
		TraceAnimValue(DebugContext, DebugInstanceId, EPropertyBagPropertyType::Int64, nullptr, PropertyName, ValueAsArrayView(Value));
	}
	
	// Trace Struct value
	void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, const FConstStructView Value)
	{
		if (const UScriptStruct* StructType = Value.GetScriptStruct())
		{
			TArray<uint8> ArchiveData;
			FMemoryWriter WriterArchive(ArchiveData);
			FObjectAsTraceIdProxyArchive Archive(WriterArchive);
			StructType->SerializeBin(Archive, const_cast<uint8*>(Value.GetMemory()));

			TraceAnimValue(DebugContext, DebugInstanceId, EPropertyBagPropertyType::Struct, StructType, PropertyName, ArchiveData);
		}
	}

	// Trace Object reference value
	void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, const UObject* Value)
	{
		TRACE_OBJECT(Value);
		uint64 ObjectId = FObjectTrace::GetObjectId(Value);
		TraceAnimValue(DebugContext, DebugInstanceId, EPropertyBagPropertyType::Object, nullptr, PropertyName, ValueAsArrayView(ObjectId));
	}

	// Trace Enum value
	void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, const UEnum* EnumType, int64 EnumValue)
	{
		// trace Enum values as names (using AnimTrace Name Ids so we only trace once)
		FString EnumString = EnumType ? EnumType->GetNameStringByValue(EnumValue) : FString();
		if (EnumString.IsEmpty())
		{
			EnumString = FString::Printf(TEXT("%lld"), EnumValue);
		}
		uint32 EnumNameId = FAnimTrace::OutputName(FName(EnumString));

		TraceAnimValue(DebugContext, DebugInstanceId, EPropertyBagPropertyType::Enum, nullptr, PropertyName, ValueAsArrayView(EnumNameId));
	}

	// Trace FName value
	void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, FName Value)
	{
		uint32 ValueId = FAnimTrace::OutputName(Value);
		TraceAnimValue(DebugContext, DebugInstanceId, EPropertyBagPropertyType::Name, nullptr, PropertyName, ValueAsArrayView(ValueId));
	}

	// Trace FString value (just wraps FName implementation)
	void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, const FString& Value)
	{
		TraceAnimValue(DebugContext, DebugInstanceId, PropertyName, FName(Value));
	}
}
#endif
