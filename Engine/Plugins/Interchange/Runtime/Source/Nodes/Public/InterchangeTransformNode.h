// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Nodes/InterchangeBaseNode.h"

#include "InterchangeTransformNode.generated.h"

#define UE_API INTERCHANGENODES_API

class UInterchangeBaseNodeContainer;
enum class EInterchangeAnimationPayLoadType : uint8;

//Interchange namespace
namespace UE
{
	namespace Interchange
	{
		struct FTransformNodeStaticData : public FBaseNodeStaticData
		{
			static UE_API const FString& GetCurveAnimationTypesKey();
		};

	}//ns Interchange
}//ns UE


UCLASS(MinimalAPI, BlueprintType, Abstract)
class UInterchangeTransformNode : public UInterchangeBaseNode
{
	GENERATED_BODY()

public:
	UE_API UInterchangeTransformNode();

	virtual void RebuildMapCaches()
	{
		CurveAnimationTypes.RebuildCache();
	}

	virtual void Serialize(FArchive& Ar) override
	{
		Super::Serialize(Ar);

		if (Ar.IsLoading() && bIsInitialized)
		{
			CurveAnimationTypes.RebuildCache();
		}
	}

	/**
	* Return the node type name of the class. This is used when reporting errors.
	*/
	UE_API virtual FString GetTypeName() const override;

	/**
	 * Get the default scene node local transform.
	 * The default transform is the local transform of the node (no bind pose, no time evaluation).
	 */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node")
	UE_API bool GetCustomLocalTransform(FTransform& AttributeValue) const;

	/**
	 * Set the default scene node local transform.
	 * The default transform is the local transform of the node (no bind pose, no time evaluation).
	 */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node")
	UE_API bool SetCustomLocalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& AttributeValue);

	/** Get the default scene node global transform. This value is computed from the local transforms of all parent scene nodes. */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node")
	UE_API bool GetCustomGlobalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& GlobalOffsetTransform, FTransform& AttributeValue) const;

	/** Sets the Animation Curve Type for the given CurveName (StepCurve or Curve). (Mostly used for tracking Custom Attributes' Animation Types) */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node")
	UE_API bool SetAnimationCurveTypeForCurveName(const FString& CurveName, const EInterchangeAnimationPayLoadType& AnimationCurveType);

	/** Gets the Animation Curve Type for the given CurveName. */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node")
	UE_API bool GetAnimationCurveTypeForCurveName(const FString& CurveName, EInterchangeAnimationPayLoadType& OutCurveAnimationType) const;


	/** This static function ensures all the global transform caches are reset for all the UInterchangeTransformNode nodes in the UInterchangeBaseNodeContainer. */
	static UE_API void ResetAllGlobalTransformCaches(const UInterchangeBaseNodeContainer* BaseNodeContainer);

	/** This static function ensures all the global transform caches are reset for all the UInterchangeTransformNode nodes children in the UInterchangeBaseNodeContainer. */
	static UE_API void ResetGlobalTransformCachesOfNodeAndAllChildren(const UInterchangeBaseNodeContainer* BaseNodeContainer, const UInterchangeBaseNode* ParentNode);

	/******************************************
	* Moved over deprecated functions
	*/
	UE_DEPRECATED(5.8, "Use the overload without the bResetCache parameter; it is no longer needed.")
	UE_API bool SetCustomLocalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& AttributeValue, bool bResetCache);
	
	UE_DEPRECATED(5.8, "Use the overload without the bForceRecache parameter; it is no longer needed.")
	UE_API bool GetCustomGlobalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& GlobalOffsetTransform, FTransform& AttributeValue, bool bForceRecache) const;

protected:
	UE_API bool GetGlobalTransformWithOffsetInternal(const UE::Interchange::FAttributeKey LocalTransformKey
		, const UInterchangeBaseNodeContainer* BaseNodeContainer
		, const FTransform& GlobalOffsetTransform
		, FTransform& OutAttributeValue) const;

	UE_API void ResetGlobalTransformCacheInternal(const UInterchangeBaseNodeContainer* BaseNodeContainer, const UE::Interchange::FAttributeKey LocalTransformKey) const;

private:
	UE_API bool GetGlobalTransformInternal(const UE::Interchange::FAttributeKey LocalTransformKey
		, const UInterchangeBaseNodeContainer* BaseNodeContainer
		, FTransform& OutAttributeValue) const;

	//Local transforms.
	IMPLEMENT_NODE_ATTRIBUTE_KEY(LocalTransform);

	//A scene node can have Attributes defining Curves. (Mostly used for tracking Custom Attributes' Animation Types).
	UE::Interchange::TMapAttributeHelper<FString, EInterchangeAnimationPayLoadType> CurveAnimationTypes;

protected:

	//Depending on its usage, A Node can be part of multiple spaces (transform, time zero (Joint only), and bind pose (Joint only))
	// Local
	// Geometric
	// Pivot
	// T0
	// BindPose
	//We want to be able to cache any global transform calculated for any space
	mutable TMap<UE::Interchange::FAttributeKey, FTransform> GlobalTransformCache;
};

#undef UE_API
