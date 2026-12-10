// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeSceneNode.h"
#include "InterchangeNodeLog.h"
#include "Nodes/InterchangeBaseNodeContainer.h"
#include "Nodes/InterchangeUserDefinedAttribute.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeSceneNode)

DEFINE_LOG_CATEGORY(LogInterchangeNode);

//Interchange namespace
namespace UE
{
	namespace Interchange
	{

		const FAttributeKey& FSceneNodeStaticData::GetNodeSpecializeTypeBaseKey()
		{
			static const FAttributeKey SceneNodeSpecializeType_BaseKey(TEXT("SceneNodeSpecializeType"));
			return SceneNodeSpecializeType_BaseKey;
		}

		const FAttributeKey& FSceneNodeStaticData::GetMaterialDependencyUidsBaseKey()
		{
			static const FAttributeKey MaterialDependencyUids_BaseKey(TEXT("__MaterialDependencyUidsBaseKey__"));
			return MaterialDependencyUids_BaseKey;
		}

		const FString& FSceneNodeStaticData::GetJointSpecializeTypeString()
		{
			static const FString JointSpecializeTypeString(TEXT("Joint"));
			return JointSpecializeTypeString;
		}

		const FString& FSceneNodeStaticData::GetLodGroupSpecializeTypeString()
		{
			static const FString LodGroupSpecializeTypeString(TEXT("LodGroup"));
			return LodGroupSpecializeTypeString;
		}

		const FString& FSceneNodeStaticData::GetSlotMaterialDependenciesString()
		{
			static const FString SlotMaterialDependenciesString(TEXT("__SlotMaterialDependencies__"));
			return SlotMaterialDependenciesString;
		}

		const FString& FSceneNodeStaticData::GetMeshToGlobalBindPoseReferencesString()
		{
			static const FString MeshToGlobalBindPoseReferncesString(TEXT("__MeshToGlobalBindPoseReferences__"));
			return MeshToGlobalBindPoseReferncesString;
		}

		const FString& FSceneNodeStaticData::GetMorphTargetCurveWeightsKey()
		{
			static const FString MorphTargetCurvesKey(TEXT("__MorphTargetCurveWeights__Key"));
			return MorphTargetCurvesKey;
		}

		const FString& FSceneNodeStaticData::GetLayerNamesKey()
		{
			static const FString LayerNamesKey(TEXT("__LayerNames__Key"));
			return LayerNamesKey;
		}

		const FString& FSceneNodeStaticData::GetTagsKey()
		{
			static const FString TagsKey(TEXT("__Tags__Key"));
			return TagsKey;
		}

		const FString& FSceneNodeStaticData::GetCurveAnimationTypesKey()
		{
			static const FString CurveAnimationTypesKey(TEXT("__CurveAnimationTypes__Key"));
			return CurveAnimationTypesKey;
		}

		const FString& FSceneNodeStaticData::GetComponentUidsKey()
		{
			static const FString ComponentsUidsKey(TEXT("__ComponentUids__Key"));
			return ComponentsUidsKey;
		}
	}//ns Interchange
}//ns UE

UInterchangeSceneNode::UInterchangeSceneNode()
{
	NodeSpecializeTypes.Initialize(Attributes, UE::Interchange::FSceneNodeStaticData::GetNodeSpecializeTypeBaseKey().ToString());
	MorphTargetCurveWeights.Initialize(Attributes.ToSharedRef(), UE::Interchange::FSceneNodeStaticData::GetMorphTargetCurveWeightsKey());
	LayerNames.Initialize(Attributes, UE::Interchange::FSceneNodeStaticData::GetLayerNamesKey());
	Tags.Initialize(Attributes, UE::Interchange::FSceneNodeStaticData::GetTagsKey());
	ComponentUids.Initialize(Attributes.ToSharedRef(), UE::Interchange::FSceneNodeStaticData::GetComponentUidsKey());
	SlotMaterialDependencies.Initialize(Attributes.ToSharedRef(), UE::Interchange::FSceneNodeStaticData::GetSlotMaterialDependenciesString());
}

/**
* Return the node type name of the class. This is used when reporting errors.
*/
FString UInterchangeSceneNode::GetTypeName() const
{
	static const FString TypeName = TEXT("SceneNode");
	return TypeName;
}

#if WITH_EDITOR

FString UInterchangeSceneNode::GetKeyDisplayName(const UE::Interchange::FAttributeKey& NodeAttributeKey) const
{
	FString KeyDisplayName = NodeAttributeKey.ToString();
	const FString NodeAttributeKeyString = KeyDisplayName;
	if (NodeAttributeKey == UE::Interchange::FSceneNodeStaticData::GetNodeSpecializeTypeBaseKey())
	{
		KeyDisplayName = TEXT("Specialized type count");
		return KeyDisplayName;
	}
	else if (NodeAttributeKeyString.StartsWith(UE::Interchange::FSceneNodeStaticData::GetNodeSpecializeTypeBaseKey().ToString()))
	{
		return KeyDisplayName = UE::Interchange::BuildDisplayNameForArrayKey(TEXT("Specialized type index "), NodeAttributeKeyString);
	}
	return Super::GetKeyDisplayName(NodeAttributeKey);
}

FString UInterchangeSceneNode::GetAttributeCategory(const UE::Interchange::FAttributeKey& NodeAttributeKey) const
{
	if (NodeAttributeKey == Macro_CustomAssetInstanceUidKey)
	{
		return FString(TEXT("Scene"));
	}

	const FString NodeAttributeKeyString = NodeAttributeKey.ToString();

	if (NodeAttributeKeyString.StartsWith(UE::Interchange::FSceneNodeStaticData::GetNodeSpecializeTypeBaseKey().ToString()))
	{
		return FString(TEXT("SpecializeType"));
	}
	
	return Super::GetAttributeCategory(NodeAttributeKey);
}

#endif //WITH_EDITOR

FName UInterchangeSceneNode::GetIconName() const
{
	FString SpecializedType;
	GetSpecializedType(0, SpecializedType);
	if (SpecializedType.IsEmpty())
	{
		return NAME_None;
	}
	SpecializedType = TEXT("SceneGraphIcon.") + SpecializedType;
	return FName(*SpecializedType);
}

bool UInterchangeSceneNode::IsSpecializedTypeContains(const FString& SpecializedType) const
{
	TArray<FString> SpecializedTypes;
	GetSpecializedTypes(SpecializedTypes);
	for (const FString& SpecializedTypeRef : SpecializedTypes)
	{
		if (SpecializedTypeRef.Equals(SpecializedType))
		{
			return true;
		}
	}
	return false;
}

int32 UInterchangeSceneNode::GetSpecializedTypeCount() const
{
	return NodeSpecializeTypes.GetCount();
}

void UInterchangeSceneNode::GetSpecializedType(const int32 Index, FString& OutSpecializedType) const
{
	NodeSpecializeTypes.GetItem(Index, OutSpecializedType);
}

void UInterchangeSceneNode::GetSpecializedTypes(TArray<FString>& OutSpecializedTypes) const
{
	NodeSpecializeTypes.GetItems(OutSpecializedTypes);
}

bool UInterchangeSceneNode::AddSpecializedType(const FString& SpecializedType)
{
	return NodeSpecializeTypes.AddItem(SpecializedType);
}

bool UInterchangeSceneNode::RemoveSpecializedType(const FString& SpecializedType)
{
	return NodeSpecializeTypes.RemoveItem(SpecializedType);
}

bool UInterchangeSceneNode::GetCustomComponentVisibility(bool& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(ComponentVisibility, bool);
}

bool UInterchangeSceneNode::SetCustomComponentVisibility(bool AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(ComponentVisibility, bool);
}

bool UInterchangeSceneNode::GetCustomActorVisibility(bool& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(ActorVisibility, bool);
}

bool UInterchangeSceneNode::SetCustomActorVisibility(bool AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(ActorVisibility, bool);
}

bool UInterchangeSceneNode::SetMorphTargetCurveWeight(const FString& MorphTargetName, const float& Weight)
{
	return MorphTargetCurveWeights.SetKeyValue(MorphTargetName, Weight);
}

void UInterchangeSceneNode::GetMorphTargetCurveWeights(TMap<FString, float>& OutMorphTargetCurveWeights) const
{
	OutMorphTargetCurveWeights = MorphTargetCurveWeights.ToMap();
}

void UInterchangeSceneNode::GetLayerNames(TArray<FString>& OutLayerNames) const
{
	LayerNames.GetItems(OutLayerNames);
}

bool UInterchangeSceneNode::AddLayerName(const FString& LayerName)
{
	return LayerNames.AddItem(LayerName);
}

bool UInterchangeSceneNode::RemoveLayerName(const FString& LayerName)
{
	return LayerNames.RemoveItem(LayerName);
}

void UInterchangeSceneNode::GetTags(TArray<FString>& OutTags) const
{
	Tags.GetItems(OutTags);
}

bool UInterchangeSceneNode::AddTag(const FString& Tag)
{
	return Tags.AddItem(Tag);
}

bool UInterchangeSceneNode::RemoveTag(const FString& Tag)
{
	return Tags.RemoveItem(Tag);
}

bool UInterchangeSceneNode::AddComponentUid(const FString& ComponentUid)
{
	return ComponentUids.AddItem(ComponentUid);
}

void UInterchangeSceneNode::GetComponentUids(TArray<FString>& OutComponentUids) const
{
	ComponentUids.GetItems(OutComponentUids);
}

bool UInterchangeSceneNode::SetCustomIsSceneRoot(const bool& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(IsSceneRoot, bool);
}

bool UInterchangeSceneNode::GetCustomIsSceneRoot(bool& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(IsSceneRoot, bool);
}

bool UInterchangeSceneNode::GetCustomDoNotInstantiateInLevel(bool& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(DoNotInstantiateInLevel, bool);
}

/** Sets whether the scene node was part of a Named LOD Group, indicating if it should show up in the scene or not. */
bool UInterchangeSceneNode::SetCustomDoNotInstantiateInLevel(bool AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(DoNotInstantiateInLevel, bool);
}

void UInterchangeSceneNode::CopySceneNodeProperties(
	const UInterchangeSceneNode* Source,
	UInterchangeSceneNode* Destination,
	const FString& OverrideAnimationAssetUidToPlay)
{
	if (!Source || !Destination)
	{
		return;
	}

	bool bVisible;
	if (Source->GetCustomActorVisibility(bVisible))     { Destination->SetCustomActorVisibility(bVisible); }
	if (Source->GetCustomComponentVisibility(bVisible)) { Destination->SetCustomComponentVisibility(bVisible); }

	TArray<FString> ComponentUids;
	Source->GetComponentUids(ComponentUids);
	for (const FString& ComponentUid : ComponentUids)
	{
		Destination->AddComponentUid(ComponentUid);
	}

	TArray<FString> Tags;
	Source->GetTags(Tags);
	for (const FString& Tag : Tags)
	{
		Destination->AddTag(Tag);
	}

	TArray<FString> LayerNames;
	Source->GetLayerNames(LayerNames);
	for (const FString& LayerName : LayerNames)
	{
		Destination->AddLayerName(LayerName);
	}

	TMap<FString, float> MorphTargetCurveWeights;
	Source->GetMorphTargetCurveWeights(MorphTargetCurveWeights);
	for (const TPair<FString, float>& MorphTarget : MorphTargetCurveWeights)
	{
		Destination->SetMorphTargetCurveWeight(MorphTarget.Key, MorphTarget.Value);
	}

	TMap<FString, FString> MaterialDependencies;
	Source->GetSlotMaterialDependencies(MaterialDependencies);
	for (const TPair<FString, FString>& Dependency : MaterialDependencies)
	{
		Destination->SetSlotMaterialDependencyUid(Dependency.Key, Dependency.Value);
	}

	UInterchangeUserDefinedAttributesAPI::DuplicateAllUserDefinedAttribute(Source, Destination, /*bAddSourceNodeName=*/false);

	if (!OverrideAnimationAssetUidToPlay.IsEmpty())
	{
		Destination->SetCustomAnimationAssetUidToPlay(OverrideAnimationAssetUidToPlay);
	}
	else
	{
		FString SourceAnimationAssetUidToPlay;
		if (Source->GetCustomAnimationAssetUidToPlay(SourceAnimationAssetUidToPlay))
		{
			Destination->SetCustomAnimationAssetUidToPlay(SourceAnimationAssetUidToPlay);
		}
	}
}


bool UInterchangeSceneNode::GetCustomGeometricTransform(FTransform& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(GeometricTransform, FTransform);
}

bool UInterchangeSceneNode::SetCustomGeometricTransform(const FTransform& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(GeometricTransform, FTransform);
}

bool UInterchangeSceneNode::GetCustomPivotNodeTransform(FTransform& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(PivotNodeTransform, FTransform);
}

bool UInterchangeSceneNode::SetCustomPivotNodeTransform(const FTransform& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(PivotNodeTransform, FTransform);
}

bool UInterchangeSceneNode::SetCustomAnimationAssetUidToPlay(const FString& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(AnimationAssetUidToPlay, FString);
}
bool UInterchangeSceneNode::GetCustomAnimationAssetUidToPlay(FString& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(AnimationAssetUidToPlay, FString);
}

bool UInterchangeSceneNode::GetCustomAssetInstanceUid(FString& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(AssetInstanceUid, FString);
}

bool UInterchangeSceneNode::SetCustomAssetInstanceUid(const FString& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(AssetInstanceUid, FString);
}


void UInterchangeSceneNode::GetSlotMaterialDependencies(TMap<FString, FString>& OutMaterialDependencies) const
{
	OutMaterialDependencies = SlotMaterialDependencies.ToMap();
}

bool UInterchangeSceneNode::GetSlotMaterialDependencyUid(const FString& SlotName, FString& OutMaterialDependency) const
{
	return SlotMaterialDependencies.GetValue(SlotName, OutMaterialDependency);
}

bool UInterchangeSceneNode::SetSlotMaterialDependencyUid(const FString& SlotName, const FString& MaterialDependencyUid)
{
	return SlotMaterialDependencies.SetKeyValue(SlotName, MaterialDependencyUid);
}

bool UInterchangeSceneNode::RemoveSlotMaterialDependencyUid(const FString& SlotName)
{
	return SlotMaterialDependencies.RemoveKey(SlotName);
}

// Deprecated
bool UInterchangeSceneNode::GetCustomBindPoseLocalTransform(FTransform& AttributeValue) const
{
	UE_LOGF(LogTemp, Error, "GetCustomBindPoseLocalTransform() is deprecated on UInterchangeSceneNode. Use UInterchangeBoneNode::GetBindPoseLocalTransform instead.");

	AttributeValue = FTransform::Identity;
	return false;
}

// Deprecated
bool UInterchangeSceneNode::SetCustomBindPoseLocalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& AttributeValue, bool bResetCache)
{
	UE_LOGF(LogTemp, Error, "SetCustomBindPoseLocalTransform() is deprecated on UInterchangeSceneNode. Use UInterchangeBoneNode::SetBindPoseLocalTransform instead.");
	return false;
}

// Deprecated
bool UInterchangeSceneNode::GetCustomBindPoseGlobalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& GlobalOffsetTransform, FTransform& AttributeValue, bool bForceRecache) const
{
	UE_LOGF(LogTemp, Error, "GetCustomBindPoseGlobalTransform() is deprecated on UInterchangeSceneNode. Use UInterchangeBoneNode::GetBindPoseGlobalTransform instead.");
	AttributeValue = FTransform::Identity;
	return false;
}

// Deprecated
bool UInterchangeSceneNode::GetCustomTimeZeroLocalTransform(FTransform& AttributeValue) const
{
	UE_LOGF(LogTemp, Error, "GetCustomTimeZeroLocalTransform() is deprecated on UInterchangeSceneNode. Use UInterchangeBoneNode::GetTimeZeroLocalTransform instead.");
	AttributeValue = FTransform::Identity;
	return false;
}

// Deprecated
bool UInterchangeSceneNode::SetCustomTimeZeroLocalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& AttributeValue, bool bResetCache)
{
	UE_LOGF(LogTemp, Error, "SetCustomTimeZeroLocalTransform() is deprecated on UInterchangeSceneNode. Use UInterchangeBoneNode::SetTimeZeroLocalTransform instead.");
	return false;
}

// Deprecated
bool UInterchangeSceneNode::GetCustomTimeZeroGlobalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& GlobalOffsetTransform, FTransform& AttributeValue, bool bForceRecache) const
{
	UE_LOGF(LogTemp, Error, "GetCustomTimeZeroGlobalTransform() is deprecated on UInterchangeSceneNode. Use UInterchangeBoneNode::GetTimeZeroGlobalTransform instead.");
	AttributeValue = FTransform::Identity;
	return false;
}

// Deprecated
bool UInterchangeSceneNode::GetGlobalBindPoseReferenceForMeshUID(const FString& MeshUID, FMatrix& GlobalBindPoseReference) const
{
	UE_LOGF(LogInterchangeNode, Error, "GetGlobalBindPoseReferenceForMeshUID() is deprecated on UInterchangeSceneNode. Use UInterchangeBoneNode instead.");
	GlobalBindPoseReference = FMatrix::Identity;
	return false;
}

// Deprecated
void UInterchangeSceneNode::SetGlobalBindPoseReferenceForMeshUIDs(const TMap<FString, FMatrix>& GlobalBindPoseReferenceForMeshUIDs)
{
	UE_LOGF(LogInterchangeNode, Error, "SetGlobalBindPoseReferenceForMeshUIDs() is deprecated on UInterchangeSceneNode. Use UInterchangeBoneNode instead.");
}

// Deprecated
bool UInterchangeSceneNode::SetCustomHasBindPose(const bool& AttributeValue)
{
	UE_LOGF(LogInterchangeNode, Error, "SetCustomHasBindPose() is deprecated on UInterchangeSceneNode. Use UInterchangeBoneNode::SetHasBindPose instead.");
	return false;
}

// Deprecated
bool UInterchangeSceneNode::GetCustomHasBindPose(bool& AttributeValue) const
{
	UE_LOGF(LogInterchangeNode, Error, "GetCustomHasBindPose() is deprecated on UInterchangeSceneNode. Use UInterchangeBoneNode::GetHasBindPose instead.");
	AttributeValue = false;
	return false;
}

// Deprecated
bool UInterchangeSceneNode::SetCustomGlobalMatrixForT0Rebinding(const FMatrix& AttributeValue)
{
	UE_LOGF(LogInterchangeNode, Error, "SetCustomGlobalMatrixForT0Rebinding() is deprecated on UInterchangeSceneNode. Use UInterchangeBoneNode::SetGlobalMatrixForT0Rebinding instead.");
	return false;
}

// Deprecated
bool UInterchangeSceneNode::GetCustomGlobalMatrixForT0Rebinding(FMatrix& AttributeValue) const
{
	UE_LOGF(LogInterchangeNode, Error, "GetCustomGlobalMatrixForT0Rebinding() is deprecated on UInterchangeSceneNode. Use UInterchangeBoneNode::GetGlobalMatrixForT0Rebinding instead.");
	AttributeValue = FMatrix::Identity;
	return false;
}