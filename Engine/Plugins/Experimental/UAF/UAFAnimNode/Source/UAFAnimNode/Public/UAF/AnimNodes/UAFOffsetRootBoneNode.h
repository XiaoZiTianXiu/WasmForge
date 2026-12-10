// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFBindableTypes.h"
#include "Module/UAFMeshTransformComponent.h"
#include "UAF/AnimNodeCore/IUAFNodeComponentCache.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodes/UAFRootTransform.h"
#include "UAF/AnimOps/UAFOffsetRootBoneAnimOp.h"
#include "UAFOffsetRootBoneNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{

/**
 * Adds a procedural offset to the root bone coming from incoming root motion.
 * It can optionally fade this out over time (controlled by EUAFOffsetRootBoneNodeMode).
 *
 * This allows a code-controlled character to still be influenced by root motion,
 * e.g. during plant turns. It can lead to less foot sliding in a motion matching setup.
 *
 * Nodes beneath it read its simulated root from the previous frame as their root bone transform.
 */
USTRUCT(DisplayName = "Offset Root Bone")
struct FUAFOffsetRootBoneNodeDesc : public FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	// Current strength of the skeletal control
	UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
	FBindableFloat Alpha = 1.0f;

	// The translation offset behavior mode
	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableEnum TranslationMode = FBindableEnum(EUAFOffsetRootBoneNodeMode::Interpolate);

	// The rotation offset behavior mode
	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableEnum RotationMode = FBindableEnum(EUAFOffsetRootBoneNodeMode::Interpolate);

	// Controls how fast the translation offset is blended out
	// Values closer to 0 make it faster
	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableFloat TranslationSmoothingTime = 0.1f;

	// Controls how fast the rotation offset is blended out
	// Values closer to 0 make it faster
	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableFloat RotationSmoothingTime = 0.2f;

	// How much the offset can deviate from the mesh component's translation in units
	// Values lower than 0 disable this limit
	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableFloat MaxTranslationError = -1.0f;

	// How much the offset can deviate from the mesh component's rotation in degrees
	// Values lower than 0 disable this limit
	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableFloat MaxRotationErrorDegrees = -1.0f;

	// Whether to limit the offset's translation interpolation speed to the velocity on the incoming motion
	// Enabling this prevents the offset sliding when there's little to no translation speed
	UPROPERTY(EditAnywhere, Category = Properties)
	bool bClampToTranslationVelocity = false;

	// Whether to limit the offset's rotation interpolation speed to the velocity on the incoming motion
	// Enabling this prevents the offset sliding when there's little to no rotation speed
	UPROPERTY(EditAnywhere, Category = Properties)
	bool bClampToRotationVelocity = false;

	// How much the offset can blend out, relative to the incoming translation speed
	// i.e. If root motion is moving at 400cm/s, at 0.5, the offset can blend out at 200cm/s
	UPROPERTY(EditAnywhere, Category = Properties, meta = (EditCondition = bClampToTranslationVelocity, Inline))
	float TranslationSpeedRatio = 0.5f;

	// How much the offset can blend out, relative to the incoming rotation speed
	// i.e. If root motion is rotating at 90 degrees/s, at 0.5, the offset can blend out at 45 degree/s
	UPROPERTY(EditAnywhere, Category = Properties, meta = (EditCondition = bClampToRotationVelocity, Inline))
	float RotationSpeedRatio = 0.5f;

	// Signals whether the offset root bone translation should be projected onto a projected ground plane
	UPROPERTY(EditAnywhere, Category = Properties, DisplayName="On Ground")
	FBindableBool bOnGround = true;

	// Surface normal that the current animation was authored for. Used with the bOnGround flag.
	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableVector AnimatedGroundNormal = FVector(0, 0, 1);

	// Distance threshold used to detect teleports
	UPROPERTY(EditAnywhere, Category = Properties)
	float TeleportDistanceThreshold = 300.0f;

	// If to reset the root bone offset on teleport
	UPROPERTY(EditAnywhere, Category = Properties)
	bool bResetOnTeleport = false;

	virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
};

class FUAFOffsetRootBoneNode : public FUAFModifierAnimNode, public IUAFNodeComponentCaches<FUAFMeshTransformComponent>
{
public:
	UE_API FUAFOffsetRootBoneNode(FUAFAnimGraphUpdateContext& Context, const FUAFOffsetRootBoneNodeDesc& InData, const FUAFAnimNodePtr& Child = nullptr);

	virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
	virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
	virtual FString GetDebugName() const override;
	virtual UStruct* GetDebugStruct() const override;
#endif

protected:
	const FUAFOffsetRootBoneNodeDesc& Data;

	FUAFOffsetRootBoneAnimOp OffsetRootBoneAnimOp;

	FRootOffsetScope RootOffsetScope;
};

} // namespace UE::UAF

#undef UE_API
