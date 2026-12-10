// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AIModelInfo.h"
#include "EHumanOversightLevel.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenance
{
/**
 * What is disclosed about a generative model's part in an action.
 *
 * Recorded as a statement about the content rather than as part of the action, so several actions performed by the same
 * model under the same oversight share one record. Two disclosures that compare equal are one disclosure, which is why
 * this compares by value.
 */
struct FAIUsageDisclosure
{
	/** Which model did the work. */
	FAIModelInfo Model;

	/**
	 * How much a person was involved in what it produced, and Unstated where that was not said.
	 *
	 * The specification makes it optional - both the profile carrying it and the level itself - so a disclosure another
	 * tool wrote may name a model without stating this. Carried as a value of the vocabulary rather than as an optional,
	 * so that "not said" has one spelling everywhere: recorded, compared and read back the same way.
	 */
	EHumanOversightLevel Oversight = EHumanOversightLevel::Unstated;

	FAIUsageDisclosure(FAIModelInfo InModel, EHumanOversightLevel InOversight)
		: Model(MoveTemp(InModel))
		, Oversight(InOversight)
	{}

	friend bool operator==(const FAIUsageDisclosure& InLeft, const FAIUsageDisclosure& InRight)
	{
		return InLeft.Model == InRight.Model && InLeft.Oversight == InRight.Oversight;
	}
};
}
