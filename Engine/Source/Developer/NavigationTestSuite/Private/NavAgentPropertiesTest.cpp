// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavigationTestTypes.h"
#include "AI/Navigation/NavigationTypes.h"

#define LOCTEXT_NAMESPACE "NavigationTest"

namespace FNavAgentPropertiesTest
{

//----------------------------------------------------------------------//
// FNavAgentProperties: default constructor produces invalid agent
//----------------------------------------------------------------------//
struct FAgent_DefaultIsInvalid : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavAgentProperties Agent;

		AITEST_FALSE("Default-constructed agent should be invalid",
			Agent.IsValid());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FAgent_DefaultIsInvalid, "System.Navigation.Agent.DefaultIsInvalid");

//----------------------------------------------------------------------//
// FNavAgentProperties: constructed with radius/height is valid
//----------------------------------------------------------------------//
struct FAgent_WithDimensionsIsValid : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavAgentProperties Agent(35.0f, 144.0f);

		AITEST_TRUE("Agent with positive radius/height should be valid",
			Agent.IsValid());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FAgent_WithDimensionsIsValid, "System.Navigation.Agent.WithDimensionsIsValid");

//----------------------------------------------------------------------//
// FNavAgentProperties: equivalence with same dimensions
//----------------------------------------------------------------------//
struct FAgent_EquivalenceMatching : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavAgentProperties AgentA(35.0f, 144.0f);
		FNavAgentProperties AgentB(35.0f, 144.0f);

		AITEST_TRUE("Agents with same radius/height should be equivalent",
			AgentA.IsEquivalent(AgentB));

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FAgent_EquivalenceMatching, "System.Navigation.Agent.EquivalenceMatching");

//----------------------------------------------------------------------//
// FNavAgentProperties: non-equivalence with different dimensions
//----------------------------------------------------------------------//
struct FAgent_EquivalenceDifferent : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavAgentProperties AgentA(35.0f, 144.0f);
		FNavAgentProperties AgentB(50.0f, 200.0f);

		AITEST_FALSE("Agents with different dimensions should not be equivalent",
			AgentA.IsEquivalent(AgentB));

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FAgent_EquivalenceDifferent, "System.Navigation.Agent.EquivalenceDifferent");

//----------------------------------------------------------------------//
// FNavAgentProperties: step height override
//----------------------------------------------------------------------//
struct FAgent_StepHeightOverride : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavAgentProperties Agent(35.0f, 144.0f);

		AITEST_FALSE("Agent should not have step height override by default",
			Agent.HasStepHeightOverride());

		Agent.AgentStepHeight = 45.0f;
		AITEST_TRUE("Agent should have step height override after setting positive value",
			Agent.HasStepHeightOverride());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FAgent_StepHeightOverride, "System.Navigation.Agent.StepHeightOverride");

//----------------------------------------------------------------------//
// FNavAgentProperties: equivalence considers step height
//----------------------------------------------------------------------//
struct FAgent_EquivalenceWithStepHeight : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavAgentProperties AgentA(35.0f, 144.0f);
		AgentA.AgentStepHeight = 45.0f;

		FNavAgentProperties AgentB(35.0f, 144.0f);
		AgentB.AgentStepHeight = 45.0f;

		AITEST_TRUE("Agents with same dimensions and step height should be equivalent",
			AgentA.IsEquivalent(AgentB));

		FNavAgentProperties AgentC(35.0f, 144.0f);
		AgentC.AgentStepHeight = 100.0f;

		AITEST_FALSE("Agents with different step heights should not be equivalent",
			AgentA.IsEquivalent(AgentC));

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FAgent_EquivalenceWithStepHeight, "System.Navigation.Agent.EquivalenceWithStepHeight");

//----------------------------------------------------------------------//
// FNavAgentProperties: copy constructor
//----------------------------------------------------------------------//
struct FAgent_CopyConstruct : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavAgentProperties Original(35.0f, 144.0f);
		Original.AgentStepHeight = 45.0f;

		FNavAgentProperties Copy(Original);

		AITEST_TRUE("Copied agent should be equivalent to original",
			Copy.IsEquivalent(Original));
		AITEST_EQUAL("Copied agent radius should match", Copy.AgentRadius, 35.0f);
		AITEST_EQUAL("Copied agent height should match", Copy.AgentHeight, 144.0f);
		AITEST_EQUAL("Copied agent step height should match",
			Copy.AgentStepHeight, 45.0f);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FAgent_CopyConstruct, "System.Navigation.Agent.CopyConstruct");

} // namespace FNavAgentPropertiesTest

#undef LOCTEXT_NAMESPACE
