// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanIdentityErrorCode.generated.h"

UENUM()
enum class EIdentityErrorCode : uint8
{
	None = 0,
	MLRig,
	CreateRigFromDNA,
	LoadBrows,
	NoDNA,
	NoTemplate,
	CreateDebugFolder,
	CalculatePCAModel,
	Initialization,
	CameraParameters,
	ScanInput,
	DepthInput,
	TeethSource,
	FitRigid,
	FitPCA,
	FitTeethFailed,
	TeethDepthDelta,
	UpdateRigWithTeeth,
	InvalidDNA,
	ApplyDeltaDNA,
	RefineTeeth,
	ApplyScaleToDNA,
	NoPart,
	InCompatibleDNA,
	CaptureDataInvalid,
	SolveFailed,
	BrowsFailed,
	NoPose,
	FitEyesFailed,
	BadInputMeshTopology,
	BrowsProjectionWarning
};

// a helper function which distinguishes warnings from errors for the enum above
constexpr bool IsIdentityErrorCodeWarningOnly(EIdentityErrorCode InIdentityErrorOrWarning)
{
	return InIdentityErrorOrWarning == EIdentityErrorCode::BrowsProjectionWarning;
}

UENUM()
enum class EAutoRigIdentityValidationError : uint8
{
	None = 0,
	BodyNotSelected,
	BodyIndexInvalid,
	EmptyConformalMesh,
	MeshNotConformed,
	NoFacePart
};