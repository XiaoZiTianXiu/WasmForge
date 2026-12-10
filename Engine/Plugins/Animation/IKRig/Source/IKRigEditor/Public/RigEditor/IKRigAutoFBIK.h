// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Rig/IKRigDefinition.h"

class UIKRigController;

// what was the outcome of trying to automatically setup FBIK?
enum class EAutoFBIKResult
{
	AllOk,
	MissingMesh,
	UnknownSkeletonType,
	MissingChains,
	MissingPelvisBone
};


// the results of auto characterizing an input skeletal mesh
struct FAutoFBIKResults
{
	FAutoFBIKResults() : Outcome(EAutoFBIKResult::AllOk) {};
	
	EAutoFBIKResult Outcome;
	TArray<FName> MissingChains;
};

// given an IK Rig, will automatically generate an FBIK setup for use with retargeting
struct FAutoFBIKCreator
{
	FAutoFBIKCreator() = default;

	// call this function with any IK Rig controller to automatically create a FBIK setup
	void CreateFBIKSetup(const UIKRigController& IKRigController, FAutoFBIKResults& Results) const;
};
