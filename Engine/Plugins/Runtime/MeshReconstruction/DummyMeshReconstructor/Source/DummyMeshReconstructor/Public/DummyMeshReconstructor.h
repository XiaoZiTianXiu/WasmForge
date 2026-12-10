// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MeshReconstructorBase.h"

#include "DummyMeshReconstructor.generated.h"

class FDummyMeshReconstructor;

UCLASS(BlueprintType, meta = (Experimental))
class DUMMYMESHRECONSTRUCTOR_API UDummyMeshReconstructor : public UMeshReconstructorBase
{
	GENERATED_BODY()

public:
	//~ UMeshReconstructorBase
	virtual void StartReconstruction() override;
	
	virtual void StopReconstruction() override;
	
	virtual void PauseReconstruction() override;
	
	virtual bool IsReconstructionStarted() const override;
	
	virtual bool IsReconstructionPaused() const override;

	virtual void ConnectMRMesh(UMRMeshComponent* Mesh) override;

	virtual void DisconnectMRMesh() override;
	//~ UMeshReconstructorBase

private:
	void EnsureImplExists();
	TSharedPtr<FDummyMeshReconstructor> ReconstructorImpl;
};