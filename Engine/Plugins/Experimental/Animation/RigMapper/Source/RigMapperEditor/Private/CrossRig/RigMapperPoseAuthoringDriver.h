// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/GCObject.h"

class FAdvancedPreviewScene;
class UControlRig;
class UDebugSkelMeshComponent;
struct FRigMapperAuthoringRigSettings;
struct FRigMapperAuthoringSide;
class URigHierarchy;

namespace UE::RigMapper::PoseAuthoring
{
	/** Shared by the component driver and asset-independent hierarchy tests. */
	bool GatherControlChannels(URigHierarchy& InHierarchy, FRigMapperAuthoringSide& OutSide, FString& OutWarning);
	bool ApplyControlChannels(URigHierarchy& InHierarchy, FRigMapperAuthoringSide& InOutSide, FString& OutError);
}

/** Independent authoring component. The owning scene must outlive this driver. */
class FRigMapperPoseAuthoringDriver : public FGCObject
{
public:
	FRigMapperPoseAuthoringDriver();
	virtual ~FRigMapperPoseAuthoringDriver() override;

	bool Initialize(FAdvancedPreviewScene& InScene, const FRigMapperAuthoringRigSettings& InSettings,
		FRigMapperAuthoringSide& OutSide, FString& OutError);
	bool ApplyPose(FRigMapperAuthoringSide& InOutSide, FString& OutError);
	bool SampleAnimation(double InTimeSeconds, FRigMapperAuthoringSide& InOutSide, FString& OutError);

	UDebugSkelMeshComponent* GetComponent() const;
	UControlRig* GetControlRig() const;
	FString GetSetupWarning() const;

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;

private:
	struct FState;
	TUniquePtr<FState> State;
};
