// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NeuralMorphTrainingModel.h"
#include "DetailPoseTrainingModel.generated.h"

/**
 * The Training Model for the Detail Pose Model.
 * Even though this is an empty class we still need it, as we inherit from it inside the 
 * Python code. This allows us to separate it from the Neural Morph Model that we inherited from.
 * We basically find an object of this class type and call the Train method on that in Python.
 */
UCLASS(Blueprintable)
class DETAILPOSEMODELEDITOR_API UDetailPoseTrainingModel
	: public UNeuralMorphTrainingModel
{
	GENERATED_BODY()
};
