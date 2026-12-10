// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CrossRig/RigMapperPoseAuthoringTypes.h"

class URigMapperDefinitionEditorGraph;

/** Fits a frozen input selection, then commits primitives to the graph without saving the definition. */
class FRigMapperPoseMappingService
{
public:
	/**
	 * Fits processor-float source/target samples with double graph arithmetic.
	 * Rejects contradictory complete samples, including neutral. Failure leaves OutProposal unchanged.
	 * Diagnostics describe fit evidence, not confidence or a condition-number estimate.
	 */
	static bool BuildProposal(const FRigMapperPoseAuthoringSession& InSession,
		FRigMapperPoseMappingProposal& OutProposal, FString& OutError,
		const TArray<FString>& InExistingFeatureNames = TArray<FString>());

	/** Rechecks the live graph. Existing generated groups are rejected rather than silently duplicated or overwritten. */
	static bool ApplyProposal(URigMapperDefinitionEditorGraph* InGraph,
		const FRigMapperPoseMappingProposal& InProposal, bool bReplaceExistingOutputs, FString& OutError);
};
