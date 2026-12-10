// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Optional.h"

enum class EMTFBackend : uint8;
class UModularTestSuite;

namespace UE::MTF::E2E
{
	enum class EMTFBackendApplicability : uint8
	{
		NoConcept,
		Agnostic,
		Requires
	};

	struct FMTFBackendRequirement
	{
		EMTFBackendApplicability Applicability = EMTFBackendApplicability::NoConcept;
		TOptional<EMTFBackend> RequiredBackend;

		// The two members are one answer, and reading them apart is what lets a caller dereference a backend the applicability never promised.
		bool RequiresBackend(EMTFBackend& OutBackend) const
		{
			if (Applicability != EMTFBackendApplicability::Requires || !RequiredBackend.IsSet())
			{
				return false;
			}

			OutBackend = RequiredBackend.GetValue();

			return true;
		}
	};

	// Classifies which backend a suite can run under. NoConcept is a suite with no backend axis at all; Agnostic is an E2E suite that runs under either, so only NoConcept means the choice cannot apply.
	MODULARTESTFRAMEWORK_API FMTFBackendRequirement ComputeBackendRequirement(const UModularTestSuite* Suite);
}
