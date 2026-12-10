// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"

#include "UAFPoseAttributeRequest.generated.h"

#define UE_API UAFANIMNODE_API

/** How a request interacts with an existing request of the same output name. */
UENUM()
enum class EUAFPoseAttributeRequestMode : uint8
{
	// No log / warning if attribute request already exists. Request is expected to be reused.
	GetOrAdd,

	// Implies this pose attribute request should be unique & owned only by us. Logs & rejects request if already exists.
	Add,
};


/**
 * Base for named pose-attribute requests. A node can register requests on FUAFPoseAttributeRequestComponent.
 * Ops who can will then process and fulfill these requests into the value bundle.
 */
USTRUCT()
struct FUAFPoseAttributeRequest
{
	GENERATED_BODY()

	FUAFPoseAttributeRequest() = default;

	// Intended construction path: requests cannot be built without a name.
	UE_API FUAFPoseAttributeRequest(FName InRequestName);

	// Name the result is published under; the single key used for lookup and publication.
	UPROPERTY(EditAnywhere, Category = Request)
	FName RequestName;

	// Sample offset in seconds ahead of the source's current time. Must be > 0; sample the current pose for 0.
	UPROPERTY(EditAnywhere, Category = Request)
	float SampleOffsetTime = 0.0f;

	// Request mode. Used to resolve conflicts when the request is for an existing name.
	UPROPERTY(EditAnywhere, Category = Request)
	EUAFPoseAttributeRequestMode Mode = EUAFPoseAttributeRequestMode::GetOrAdd;
};


/** Samples root motion delta into value bundle (unbound maps). */
USTRUCT()
struct FUAFRootMotionDeltaRequest : public FUAFPoseAttributeRequest
{
	GENERATED_BODY()

	FUAFRootMotionDeltaRequest() = default;
	FUAFRootMotionDeltaRequest(FName InRequestName) : FUAFPoseAttributeRequest(InRequestName) {}
};


/**
 * Samples bone transform into value bundle (unbound maps).
 *
 * Result is in world space with current root transform as origin. To facilitate target position queries.
 * @TODO: Support multiple spaces.
 */
USTRUCT()
struct FUAFBoneAttributeRequest : public FUAFPoseAttributeRequest
{
	GENERATED_BODY()

	FUAFBoneAttributeRequest() = default;
	FUAFBoneAttributeRequest(FName InRequestName) : FUAFPoseAttributeRequest(InRequestName) {}

	// The bone, identified through the abstract skeleton label system.
	UPROPERTY(EditAnywhere, Category = Request)
	FUAFBoneTransformLabelBinding BoneLabel;
};


/** Samples curve float into value bundle (unbound maps). */
USTRUCT()
struct FUAFCurveSampleRequest : public FUAFPoseAttributeRequest
{
	GENERATED_BODY()

	FUAFCurveSampleRequest() = default;
	FUAFCurveSampleRequest(FName InRequestName) : FUAFPoseAttributeRequest(InRequestName) {}

	UPROPERTY(EditAnywhere, Category = Request)
	FName CurveName;
};

#undef UE_API
