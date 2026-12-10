// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFOffsetRootBoneNode.h"

#include "Module/UAFMeshTransformComponent.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

namespace UE::UAF
{

FUAFAnimNodePtr FUAFOffsetRootBoneNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FUAFOffsetRootBoneNode>(Context, *this);
}

FUAFOffsetRootBoneNode::FUAFOffsetRootBoneNode(FUAFAnimGraphUpdateContext& Context, const FUAFOffsetRootBoneNodeDesc& InData, const FUAFAnimNodePtr& Child)
	: FUAFModifierAnimNode(Context)
	, Data(InData)
{
	InitializeAs<FUAFOffsetRootBoneNode>(Context);
	InitializeModifier(Context, InData, Child);

	// Copy non-latent (constant) properties from data to AnimOp
	OffsetRootBoneAnimOp.bClampToTranslationVelocity = InData.bClampToTranslationVelocity;
	OffsetRootBoneAnimOp.bClampToRotationVelocity = InData.bClampToRotationVelocity;
	OffsetRootBoneAnimOp.TranslationSpeedRatio = InData.TranslationSpeedRatio;
	OffsetRootBoneAnimOp.RotationSpeedRatio = InData.RotationSpeedRatio;
	OffsetRootBoneAnimOp.TeleportDistanceThreshold = InData.TeleportDistanceThreshold;
	OffsetRootBoneAnimOp.bResetOnTeleport = InData.bResetOnTeleport;

	SetPostAnimOp(&OffsetRootBoneAnimOp);
}

#if UAF_TRACE_ENABLED
FString FUAFOffsetRootBoneNode::GetDebugName() const
{
	static FString Name(TEXT("OffsetRootBone"));
	return Name;
}

UStruct* FUAFOffsetRootBoneNode::GetDebugStruct() const
{
	return FUAFOffsetRootBoneNodeDesc::StaticStruct();
}
#endif // UAF_TRACE_ENABLED

void FUAFOffsetRootBoneNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	OffsetRootBoneAnimOp.DeltaTime = Context.GetDeltaTime();

	// Resolve bindable values
	FUAFAssetInstance* VarOwner = Context.GetVariablesOwner();
	OffsetRootBoneAnimOp.Alpha = Data.Alpha.GetValue(VarOwner);
	OffsetRootBoneAnimOp.MeshComponentTransformWorld = GetMeshTransformWorld(GetCachedComponent<FUAFMeshTransformComponent>());
	OffsetRootBoneAnimOp.TranslationMode = Data.TranslationMode.GetValue<EUAFOffsetRootBoneNodeMode>(VarOwner);
	OffsetRootBoneAnimOp.RotationMode = Data.RotationMode.GetValue<EUAFOffsetRootBoneNodeMode>(VarOwner);
	OffsetRootBoneAnimOp.TranslationSmoothingTime = Data.TranslationSmoothingTime.GetValue(VarOwner);
	OffsetRootBoneAnimOp.RotationSmoothingTime = Data.RotationSmoothingTime.GetValue(VarOwner);
	OffsetRootBoneAnimOp.MaxTranslationError = Data.MaxTranslationError.GetValue(VarOwner);
	OffsetRootBoneAnimOp.MaxRotationErrorDegrees = Data.MaxRotationErrorDegrees.GetValue(VarOwner);
	OffsetRootBoneAnimOp.bOnGround = Data.bOnGround.GetValue(VarOwner);
	OffsetRootBoneAnimOp.AnimatedGroundNormal = Data.AnimatedGroundNormal.GetValue(VarOwner);
	
	// The simulation consumes this frame's evaluated root motion, so the subtree sees last frame's root.
	RootOffsetScope.RootTransformWorld = OffsetRootBoneAnimOp.GetSimulatedRootTransformWorld();
	Context.PushScoped(&RootOffsetScope);

	FUAFAnimNode::PreUpdate(Context);
}

void FUAFOffsetRootBoneNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
{
	Context.PopScoped(&RootOffsetScope);

	FUAFAnimNode::PostUpdate(Context);
}

} // namespace UE::UAF
