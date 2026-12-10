// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "MovieGraphEditorTestUtilities.h"

#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphTraversalContext.h"
#include "Graph/MovieGraphValueContainer.h"
#include "Graph/Nodes/MovieGraphDeferredPassNode.h"
#include "Graph/Nodes/MovieGraphSubgraphNode.h"
#include "Graph/Nodes/MovieGraphVariableNode.h"
#include "Misc/AutomationTest.h"
#include "MovieJobVariableAssignmentContainer.h"
#include "MoviePipelineQueue.h"
#include "UObject/Package.h"

namespace UE::MovieGraph::Private::Tests
{
namespace
{
constexpr EAutomationTestFlags VariableEvaluationTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

/** The property on the Deferred Renderer node that the tests drive from a variable. */
FName GetWiredPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UMovieGraphDeferredRenderPassNode, SpatialSampleCount);
}

/** A graph with a Deferred Renderer node in its Globals branch, plus a job and a shot that use the graph. */
struct FVariableEvaluationFixture
{
	UMovieGraphConfig* Graph = nullptr;
	UMovieGraphDeferredRenderPassNode* DeferredNode = nullptr;
	UMoviePipelineExecutorJob* Job = nullptr;
	UMoviePipelineExecutorShot* Shot = nullptr;

	bool IsValid() const
	{
		return Graph && DeferredNode && Job && Shot;
	}

	FMovieGraphTraversalContext MakeContext(const bool bWithJob = true, const bool bWithShot = true) const
	{
		FMovieGraphTraversalContext Context;
		Context.RootGraph = Graph;
		Context.Job = bWithJob ? Job : nullptr;
		Context.Shot = bWithShot ? Shot : nullptr;
		Context.ShotCount = 1;
		return Context;
	}
};

UMovieGraphConfig* CreateGraphWithDeferredNode(const FName InGraphName, UMovieGraphDeferredRenderPassNode*& OutDeferredNode)
{
	OutDeferredNode = nullptr;

	UMovieGraphConfig* Graph = CreateNewMovieGraphConfig(InGraphName);
	if (!Graph)
	{
		return nullptr;
	}

	OutDeferredNode = Graph->ConstructRuntimeNode<UMovieGraphDeferredRenderPassNode>();
	if (OutDeferredNode)
	{
		Graph->AddLabeledEdge(OutDeferredNode, FName(), Graph->GetOutputNode(), UMovieGraphNode::GlobalsPinName);
	}

	return Graph;
}

/** Creates a job and a shot. The job only gets InGraph as its preset (and its variable assignments) if bAssignGraphToJob is set. */
void CreateJobAndShot(UMovieGraphConfig* InGraph, const bool bAssignGraphToJob, UMoviePipelineExecutorJob*& OutJob, UMoviePipelineExecutorShot*& OutShot)
{
	OutJob = NewObject<UMoviePipelineExecutorJob>(GetTransientPackage());
	OutShot = NewObject<UMoviePipelineExecutorShot>(OutJob);
	OutJob->ShotInfo.Add(OutShot);

	if (bAssignGraphToJob)
	{
		OutJob->SetGraphPreset(InGraph);
	}
}

FVariableEvaluationFixture MakeFixture(const FName InGraphName)
{
	FVariableEvaluationFixture Fixture;
	Fixture.Graph = CreateGraphWithDeferredNode(InGraphName, Fixture.DeferredNode);
	if (Fixture.Graph)
	{
		constexpr bool bAssignGraphToJob = true;
		CreateJobAndShot(Fixture.Graph, bAssignGraphToJob, Fixture.Job, Fixture.Shot);
	}

	return Fixture;
}

UMovieGraphVariable* AddInt32Variable(UMovieGraphConfig* InGraph, const FName InName, const int32 InDefaultValue)
{
	UMovieGraphVariable* Variable = InGraph->AddVariable(InName);
	if (Variable)
	{
		Variable->SetValueType(EMovieGraphValueType::Int32);
		Variable->SetValueInt32(InDefaultValue);
	}

	return Variable;
}

/** Exposes InPropertyName on InNode as a pin and connects a new variable node for InVariable to it. */
void WireVariableToProperty(UMovieGraphConfig* InGraph, UMovieGraphVariable* InVariable, UMovieGraphNode* InNode, const FName InPropertyName)
{
	InNode->PromotePropertyToPin(InPropertyName);

	UMovieGraphVariableNode* VariableNode = InGraph->ConstructRuntimeNode<UMovieGraphVariableNode>();
	VariableNode->SetVariable(InVariable);
	InGraph->AddLabeledEdge(VariableNode, FName(InVariable->GetMemberName()), InNode, InPropertyName);
}

void SetInt32Override(UMovieJobVariableAssignmentContainer* InAssignments, const UMovieGraphVariable* InVariable, const int32 InValue, const bool bInEnable)
{
	InAssignments->SetValueInt32(InVariable, InValue);
	InAssignments->SetVariableAssignmentEnableState(InVariable, bInEnable);
}

/** Flattens the graph and reports what the tests care about. */
struct FEvaluationResult
{
	FEvaluationResult(FAutomationTestBase& InTest, UMovieGraphConfig* InGraph, const FMovieGraphTraversalContext& InContext)
		: Test(InTest)
	{
		FString FlattenError;
		EvaluatedConfig = InGraph->CreateFlattenedGraph(InContext, FlattenError);
		if (!EvaluatedConfig)
		{
			Test.AddError(FString::Printf(TEXT("Unable to flatten the graph: %s"), *FlattenError));
		}
	}

	UMovieGraphValueContainer* GetVariableValue(const FString& InVariableName) const
	{
		UMovieGraphValueContainer* ValueContainer = nullptr;
		if (!EvaluatedConfig || !EvaluatedConfig->GetVariableValueByName(InVariableName, ValueContainer))
		{
			return nullptr;
		}

		return ValueContainer;
	}

	/** Tests the evaluated value of an int32 variable. */
	void TestVariable(const FString& InWhat, const FString& InVariableName, const int32 InExpectedValue) const
	{
		const UMovieGraphValueContainer* ValueContainer = GetVariableValue(InVariableName);
		int32 Value = 0;
		if (Test.TestTrue(FString::Printf(TEXT("%s: variable '%s' is evaluated as an int32"), *InWhat, *InVariableName), ValueContainer && ValueContainer->GetValueInt32(Value)))
		{
			Test.TestEqual(FString::Printf(TEXT("%s: variable '%s'"), *InWhat, *InVariableName), Value, InExpectedValue);
		}
	}

	/** Tests the value that reached the Deferred Renderer property which a variable is wired into. */
	void TestWiredProperty(const FString& InWhat, const int32 InExpectedValue) const
	{
		constexpr bool bIncludeCDOs = false;
		constexpr bool bExactMatch = true;
		const UMovieGraphDeferredRenderPassNode* EvaluatedNode = EvaluatedConfig
			? Cast<UMovieGraphDeferredRenderPassNode>(EvaluatedConfig->GetSettingForBranch(UMovieGraphDeferredRenderPassNode::StaticClass(), UMovieGraphNode::GlobalsPinName, bIncludeCDOs, bExactMatch))
			: nullptr;
		// Static analysis does not treat TestNotNull() as a null check, so the dereference below is guarded by a plain pointer check
		Test.TestNotNull(FString::Printf(TEXT("%s: the Deferred Renderer node is evaluated"), *InWhat), EvaluatedNode);
		if (EvaluatedNode)
		{
			Test.TestEqual(FString::Printf(TEXT("%s: wired property"), *InWhat), EvaluatedNode->SpatialSampleCount, InExpectedValue);
		}
	}

	/** Tests both the evaluated variable and the property it is wired into. */
	void TestVariableAndWiredProperty(const FString& InWhat, const FString& InVariableName, const int32 InExpectedValue) const
	{
		TestVariable(InWhat, InVariableName, InExpectedValue);
		TestWiredProperty(InWhat, InExpectedValue);
	}

	FAutomationTestBase& Test;
	UMovieGraphEvaluatedConfig* EvaluatedConfig = nullptr;
};
}

/**
* 1) Wire a variable into a node property
* 2) Flatten without a job, with only a job, and with a job and a shot that have no overrides enabled
* 3) Verify the variable's default value is used every time
*/
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariableEvaluationDefaultValueTest, "VirtualProduction.MovieGraph.VariableEvaluation.DefaultValue", VariableEvaluationTestFlags);
bool FVariableEvaluationDefaultValueTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	const FVariableEvaluationFixture Fixture = MakeFixture("VariableEvaluationDefaultValueTest");
	UMovieGraphVariable* Variable = Fixture.IsValid() ? AddInt32Variable(Fixture.Graph, "SampleCount", 3) : nullptr;
	if (!Variable)
	{
		AddError(TEXT("Unable to create the graph, job, shot, or variable."));
		return false;
	}

	WireVariableToProperty(Fixture.Graph, Variable, Fixture.DeferredNode, GetWiredPropertyName());

	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext(false, false)).TestVariableAndWiredProperty(TEXT("No job"), TEXT("SampleCount"), 3);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext(true, false)).TestVariableAndWiredProperty(TEXT("Job only"), TEXT("SampleCount"), 3);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Job and shot"), TEXT("SampleCount"), 3);

	Variable->SetValueInt32(4);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Changed default"), TEXT("SampleCount"), 4);

	return true;
}

/**
* 1) Override a variable on the job, then also on the shot (as an override of the job's graph)
* 2) Verify the shot override wins over the job override, and the job override wins over the default
* 3) Disable the overrides again one at a time and verify evaluation falls back accordingly
*/
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariableEvaluationOverridePrecedenceTest, "VirtualProduction.MovieGraph.VariableEvaluation.OverridePrecedence", VariableEvaluationTestFlags);
bool FVariableEvaluationOverridePrecedenceTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	const FVariableEvaluationFixture Fixture = MakeFixture("VariableEvaluationOverridePrecedenceTest");
	UMovieGraphVariable* Variable = Fixture.IsValid() ? AddInt32Variable(Fixture.Graph, "SampleCount", 3) : nullptr;
	if (!Variable)
	{
		AddError(TEXT("Unable to create the graph, job, shot, or variable."));
		return false;
	}

	WireVariableToProperty(Fixture.Graph, Variable, Fixture.DeferredNode, GetWiredPropertyName());

	constexpr bool bIsForPrimaryOverrides = true;
	UMovieJobVariableAssignmentContainer* JobAssignments = Fixture.Job->GetOrCreateJobVariableAssignmentsForGraph(Fixture.Graph);
	UMovieJobVariableAssignmentContainer* ShotAssignments = Fixture.Shot->GetOrCreateJobVariableAssignmentsForGraph(Fixture.Graph, bIsForPrimaryOverrides);
	if (!TestNotNull(TEXT("Job assignments exist"), JobAssignments) || !TestNotNull(TEXT("Shot assignments exist"), ShotAssignments))
	{
		return false;
	}

	SetInt32Override(JobAssignments, Variable, 5, true);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Job override"), TEXT("SampleCount"), 5);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext(true, false)).TestVariableAndWiredProperty(TEXT("Job override without a shot"), TEXT("SampleCount"), 5);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext(false, false)).TestVariableAndWiredProperty(TEXT("Job override without a job in context"), TEXT("SampleCount"), 3);

	SetInt32Override(ShotAssignments, Variable, 7, true);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Shot override over job override"), TEXT("SampleCount"), 7);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext(true, false)).TestVariableAndWiredProperty(TEXT("Shot override without the shot in context"), TEXT("SampleCount"), 5);

	ShotAssignments->SetVariableAssignmentEnableState(Variable, false);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Shot override disabled"), TEXT("SampleCount"), 5);

	JobAssignments->SetVariableAssignmentEnableState(Variable, false);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Both overrides disabled"), TEXT("SampleCount"), 3);

	// A shot override on its own applies even though the job's override is disabled
	ShotAssignments->SetVariableAssignmentEnableState(Variable, true);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Shot override only"), TEXT("SampleCount"), 7);

	return true;
}

/**
* 1) Set override values on the job and the shot without enabling them
* 2) Verify the overrides report as disabled and that evaluation uses the variable's default
*/
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariableEvaluationDisabledOverrideTest, "VirtualProduction.MovieGraph.VariableEvaluation.DisabledOverride", VariableEvaluationTestFlags);
bool FVariableEvaluationDisabledOverrideTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	const FVariableEvaluationFixture Fixture = MakeFixture("VariableEvaluationDisabledOverrideTest");
	UMovieGraphVariable* Variable = Fixture.IsValid() ? AddInt32Variable(Fixture.Graph, "SampleCount", 3) : nullptr;
	if (!Variable)
	{
		AddError(TEXT("Unable to create the graph, job, shot, or variable."));
		return false;
	}

	WireVariableToProperty(Fixture.Graph, Variable, Fixture.DeferredNode, GetWiredPropertyName());

	constexpr bool bIsForPrimaryOverrides = true;
	UMovieJobVariableAssignmentContainer* JobAssignments = Fixture.Job->GetOrCreateJobVariableAssignmentsForGraph(Fixture.Graph);
	UMovieJobVariableAssignmentContainer* ShotAssignments = Fixture.Shot->GetOrCreateJobVariableAssignmentsForGraph(Fixture.Graph, bIsForPrimaryOverrides);
	if (!TestNotNull(TEXT("Job assignments exist"), JobAssignments) || !TestNotNull(TEXT("Shot assignments exist"), ShotAssignments))
	{
		return false;
	}

	TestTrue(TEXT("Job override value can be set while disabled"), JobAssignments->SetValueInt32(Variable, 5));
	TestTrue(TEXT("Shot override value can be set while disabled"), ShotAssignments->SetValueInt32(Variable, 7));

	bool bIsJobOverrideEnabled = true;
	bool bIsShotOverrideEnabled = true;
	TestTrue(TEXT("Job override has an enable state"), JobAssignments->GetVariableAssignmentEnableState(Variable, bIsJobOverrideEnabled));
	TestTrue(TEXT("Shot override has an enable state"), ShotAssignments->GetVariableAssignmentEnableState(Variable, bIsShotOverrideEnabled));
	TestFalse(TEXT("Job override starts disabled"), bIsJobOverrideEnabled);
	TestFalse(TEXT("Shot override starts disabled"), bIsShotOverrideEnabled);

	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Disabled overrides"), TEXT("SampleCount"), 3);

	int32 StoredJobValue = 0;
	TestTrue(TEXT("Disabled job override keeps its value after evaluation"), JobAssignments->GetValueInt32(Variable, StoredJobValue) && (StoredJobValue == 5));

	return true;
}

/**
* 1) Override bool, float, string and int32 variables on the job
* 2) Verify each evaluated variable has the overridden value in its own type, and that the variables left alone keep their defaults
*/
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariableEvaluationValueTypesTest, "VirtualProduction.MovieGraph.VariableEvaluation.ValueTypes", VariableEvaluationTestFlags);
bool FVariableEvaluationValueTypesTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	const FVariableEvaluationFixture Fixture = MakeFixture("VariableEvaluationValueTypesTest");
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Unable to create the graph, job, or shot."));
		return false;
	}

	UMovieGraphVariable* BoolVariable = Fixture.Graph->AddVariable("BoolVariable");
	BoolVariable->SetValueType(EMovieGraphValueType::Bool);
	BoolVariable->SetValueBool(false);

	UMovieGraphVariable* FloatVariable = Fixture.Graph->AddVariable("FloatVariable");
	FloatVariable->SetValueType(EMovieGraphValueType::Float);
	FloatVariable->SetValueFloat(1.5f);

	UMovieGraphVariable* StringVariable = Fixture.Graph->AddVariable("StringVariable");
	StringVariable->SetValueType(EMovieGraphValueType::String);
	StringVariable->SetValueString(TEXT("Default"));

	UMovieGraphVariable* Int32Variable = AddInt32Variable(Fixture.Graph, "Int32Variable", 3);
	UMovieGraphVariable* UntouchedVariable = AddInt32Variable(Fixture.Graph, "UntouchedVariable", 11);

	UMovieJobVariableAssignmentContainer* JobAssignments = Fixture.Job->GetOrCreateJobVariableAssignmentsForGraph(Fixture.Graph);
	if (!TestNotNull(TEXT("Job assignments exist"), JobAssignments))
	{
		return false;
	}

	TestEqual(TEXT("Every variable has an assignment"), JobAssignments->GetNumAssignments(), 5u);

	TestTrue(TEXT("Bool override is set"), JobAssignments->SetValueBool(BoolVariable, true) && JobAssignments->SetVariableAssignmentEnableState(BoolVariable, true));
	TestTrue(TEXT("Float override is set"), JobAssignments->SetValueFloat(FloatVariable, 4.25f) && JobAssignments->SetVariableAssignmentEnableState(FloatVariable, true));
	TestTrue(TEXT("String override is set"), JobAssignments->SetValueString(StringVariable, TEXT("Overridden")) && JobAssignments->SetVariableAssignmentEnableState(StringVariable, true));
	TestTrue(TEXT("Int32 override is set"), JobAssignments->SetValueInt32(Int32Variable, 5) && JobAssignments->SetVariableAssignmentEnableState(Int32Variable, true));

	const FEvaluationResult Result(*this, Fixture.Graph, Fixture.MakeContext());

	bool bBoolValue = false;
	const UMovieGraphValueContainer* BoolValue = Result.GetVariableValue(TEXT("BoolVariable"));
	TestTrue(TEXT("Bool variable is overridden"), BoolValue && BoolValue->GetValueBool(bBoolValue) && bBoolValue);

	float FloatValue = 0.f;
	const UMovieGraphValueContainer* FloatValueContainer = Result.GetVariableValue(TEXT("FloatVariable"));
	TestTrue(TEXT("Float variable is overridden"), FloatValueContainer && FloatValueContainer->GetValueFloat(FloatValue) && FMath::IsNearlyEqual(FloatValue, 4.25f));

	FString StringValue;
	const UMovieGraphValueContainer* StringValueContainer = Result.GetVariableValue(TEXT("StringVariable"));
	TestTrue(TEXT("String variable is evaluated as a string"), StringValueContainer && StringValueContainer->GetValueString(StringValue));
	TestEqual(TEXT("String variable is overridden"), StringValue, FString(TEXT("Overridden")));

	Result.TestVariable(TEXT("Int32 override"), TEXT("Int32Variable"), 5);
	Result.TestVariable(TEXT("Variable without an enabled override"), TEXT("UntouchedVariable"), 11);
	TestNotNull(TEXT("Untouched variable exists"), UntouchedVariable);

	return true;
}

/**
* 1) Give the shot its own graph preset, separate from the job's graph
* 2) Verify an override in the shot's own assignments applies when the shot's graph is evaluated
* 3) Verify the shot's override of the job's graph is kept separately and does not leak into the shot's own graph
*/
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariableEvaluationShotGraphTest, "VirtualProduction.MovieGraph.VariableEvaluation.ShotGraph", VariableEvaluationTestFlags);
bool FVariableEvaluationShotGraphTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	const FVariableEvaluationFixture Fixture = MakeFixture("VariableEvaluationShotGraphTest_JobGraph");
	UMovieGraphDeferredRenderPassNode* ShotDeferredNode = nullptr;
	UMovieGraphConfig* ShotGraph = CreateGraphWithDeferredNode("VariableEvaluationShotGraphTest_ShotGraph", ShotDeferredNode);
	UMovieGraphVariable* JobVariable = Fixture.IsValid() ? AddInt32Variable(Fixture.Graph, "JobSampleCount", 3) : nullptr;
	UMovieGraphVariable* ShotVariable = (ShotGraph && ShotDeferredNode) ? AddInt32Variable(ShotGraph, "ShotSampleCount", 2) : nullptr;
	if (!JobVariable || !ShotVariable)
	{
		AddError(TEXT("Unable to create the graphs, job, shot, or variables."));
		return false;
	}

	WireVariableToProperty(Fixture.Graph, JobVariable, Fixture.DeferredNode, GetWiredPropertyName());
	WireVariableToProperty(ShotGraph, ShotVariable, ShotDeferredNode, GetWiredPropertyName());
	Fixture.Shot->SetGraphPreset(ShotGraph);

	FMovieGraphTraversalContext ShotGraphContext = Fixture.MakeContext();
	ShotGraphContext.RootGraph = ShotGraph;

	FEvaluationResult(*this, ShotGraph, ShotGraphContext).TestVariableAndWiredProperty(TEXT("Shot graph default"), TEXT("ShotSampleCount"), 2);

	constexpr bool bIsForPrimaryOverrides = true;
	UMovieJobVariableAssignmentContainer* ShotGraphAssignments = Fixture.Shot->GetOrCreateJobVariableAssignmentsForGraph(ShotGraph);
	UMovieJobVariableAssignmentContainer* PrimaryOverrideAssignments = Fixture.Shot->GetOrCreateJobVariableAssignmentsForGraph(Fixture.Graph, bIsForPrimaryOverrides);
	if (!TestNotNull(TEXT("Shot graph assignments exist"), ShotGraphAssignments) || !TestNotNull(TEXT("Primary override assignments exist"), PrimaryOverrideAssignments))
	{
		return false;
	}

	TestNotEqual(TEXT("The shot keeps separate assignments for its own graph and for the job's graph"), ShotGraphAssignments, PrimaryOverrideAssignments);

	SetInt32Override(ShotGraphAssignments, ShotVariable, 9, true);
	FEvaluationResult(*this, ShotGraph, ShotGraphContext).TestVariableAndWiredProperty(TEXT("Shot graph override"), TEXT("ShotSampleCount"), 9);

	SetInt32Override(PrimaryOverrideAssignments, JobVariable, 7, true);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Shot override of the job graph"), TEXT("JobSampleCount"), 7);
	FEvaluationResult(*this, ShotGraph, ShotGraphContext).TestVariableAndWiredProperty(TEXT("Shot graph override is unaffected"), TEXT("ShotSampleCount"), 9);

	// The job can hold assignments for the shot's graph too, but the shot's own assignments take precedence over them
	UMovieJobVariableAssignmentContainer* JobAssignmentsForShotGraph = Fixture.Job->GetOrCreateJobVariableAssignmentsForGraph(ShotGraph);
	if (!TestNotNull(TEXT("Job assignments for the shot's graph exist"), JobAssignmentsForShotGraph))
	{
		return false;
	}

	SetInt32Override(JobAssignmentsForShotGraph, ShotVariable, 4, true);
	FEvaluationResult(*this, ShotGraph, ShotGraphContext).TestVariableAndWiredProperty(TEXT("Shot graph override over a job override"), TEXT("ShotSampleCount"), 9);

	return true;
}

/**
* 1) Override a variable at the shot level, then restrict the variable to the job level
* 2) Verify the shot override stops applying and can no longer be set, while a job override still applies
* 3) Lift the restriction and verify the old shot override does not come back
*/
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariableEvaluationJobRestrictedVariableTest, "VirtualProduction.MovieGraph.VariableEvaluation.JobRestrictedVariable", VariableEvaluationTestFlags);
bool FVariableEvaluationJobRestrictedVariableTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	const FVariableEvaluationFixture Fixture = MakeFixture("VariableEvaluationJobRestrictedVariableTest");
	UMovieGraphVariable* Variable = Fixture.IsValid() ? AddInt32Variable(Fixture.Graph, "SampleCount", 3) : nullptr;
	if (!Variable)
	{
		AddError(TEXT("Unable to create the graph, job, shot, or variable."));
		return false;
	}

	WireVariableToProperty(Fixture.Graph, Variable, Fixture.DeferredNode, GetWiredPropertyName());

	constexpr bool bIsForPrimaryOverrides = true;
	UMovieJobVariableAssignmentContainer* ShotAssignments = Fixture.Shot->GetOrCreateJobVariableAssignmentsForGraph(Fixture.Graph, bIsForPrimaryOverrides);
	if (!TestNotNull(TEXT("Shot assignments exist"), ShotAssignments))
	{
		return false;
	}

	SetInt32Override(ShotAssignments, Variable, 7, true);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Unrestricted shot override"), TEXT("SampleCount"), 7);

	Variable->SetRestrictedToJob(true);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Restricted variable ignores the shot override"), TEXT("SampleCount"), 3);

	ShotAssignments = Fixture.Shot->GetOrCreateJobVariableAssignmentsForGraph(Fixture.Graph, bIsForPrimaryOverrides);
	TestEqual(TEXT("The shot has no assignment for a restricted variable"), ShotAssignments->GetNumAssignments(), 0u);
	TestFalse(TEXT("A restricted variable cannot be enabled at the shot level"), ShotAssignments->SetVariableAssignmentEnableState(Variable, true));

	UMovieJobVariableAssignmentContainer* JobAssignments = Fixture.Job->GetOrCreateJobVariableAssignmentsForGraph(Fixture.Graph);
	if (!TestNotNull(TEXT("Job assignments exist"), JobAssignments))
	{
		return false;
	}

	SetInt32Override(JobAssignments, Variable, 5, true);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Restricted variable uses the job override"), TEXT("SampleCount"), 5);

	Variable->SetRestrictedToJob(false);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Lifting the restriction does not restore the shot override"), TEXT("SampleCount"), 5);

	ShotAssignments = Fixture.Shot->GetOrCreateJobVariableAssignmentsForGraph(Fixture.Graph, bIsForPrimaryOverrides);
	bool bIsShotOverrideEnabled = true;
	TestTrue(TEXT("The shot has an assignment again once the restriction is lifted"), ShotAssignments->GetVariableAssignmentEnableState(Variable, bIsShotOverrideEnabled));
	TestFalse(TEXT("The new shot assignment is disabled"), bIsShotOverrideEnabled);

	return true;
}

/**
* 1) Declare a variable in a subgraph, wire it into a node in that subgraph, and include the subgraph in the job's graph
* 2) Verify the variable is evaluated when the parent graph is flattened
* 3) Verify job and shot overrides made against the subgraph apply, with the same precedence as for the parent graph's variables
*/
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariableEvaluationSubgraphVariableTest, "VirtualProduction.MovieGraph.VariableEvaluation.SubgraphVariable", VariableEvaluationTestFlags);
bool FVariableEvaluationSubgraphVariableTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	UMovieGraphDeferredRenderPassNode* DeferredNode = nullptr;
	UMovieGraphConfig* Subgraph = CreateGraphWithDeferredNode("VariableEvaluationSubgraphVariableTest_Subgraph", DeferredNode);
	UMovieGraphConfig* ParentGraph = CreateNewMovieGraphConfig("VariableEvaluationSubgraphVariableTest_Parent");
	UMovieGraphVariable* SubgraphVariable = (Subgraph && DeferredNode) ? AddInt32Variable(Subgraph, "SubgraphSampleCount", 3) : nullptr;
	UMovieGraphVariable* ParentVariable = ParentGraph ? AddInt32Variable(ParentGraph, "ParentValue", 20) : nullptr;
	UMovieGraphSubgraphNode* SubgraphNode = ParentGraph ? ParentGraph->ConstructRuntimeNode<UMovieGraphSubgraphNode>() : nullptr;
	if (!SubgraphVariable || !ParentVariable || !SubgraphNode)
	{
		AddError(TEXT("Unable to create the graphs, the subgraph node, or the variables."));
		return false;
	}

	WireVariableToProperty(Subgraph, SubgraphVariable, DeferredNode, GetWiredPropertyName());
	SubgraphNode->SetSubGraphAsset(TSoftObjectPtr<UMovieGraphConfig>(Subgraph));
	ParentGraph->AddLabeledEdge(SubgraphNode, UMovieGraphNode::GlobalsPinName, ParentGraph->GetOutputNode(), UMovieGraphNode::GlobalsPinName);

	FVariableEvaluationFixture Fixture;
	Fixture.Graph = ParentGraph;
	Fixture.DeferredNode = DeferredNode;
	constexpr bool bAssignGraphToJob = true;
	CreateJobAndShot(ParentGraph, bAssignGraphToJob, Fixture.Job, Fixture.Shot);

	{
		const FEvaluationResult Result(*this, ParentGraph, Fixture.MakeContext());
		Result.TestVariableAndWiredProperty(TEXT("Subgraph default"), TEXT("SubgraphSampleCount"), 3);
		Result.TestVariable(TEXT("Parent default"), TEXT("ParentValue"), 20);
	}

	TestNotNull(TEXT("Evaluating the parent graph gives the job assignments for the subgraph"), Fixture.Job->FindJobVariableAssignmentsForGraph(Subgraph));

	constexpr bool bIsForPrimaryOverrides = true;
	UMovieJobVariableAssignmentContainer* JobSubgraphAssignments = Fixture.Job->GetOrCreateJobVariableAssignmentsForGraph(Subgraph);
	UMovieJobVariableAssignmentContainer* JobParentAssignments = Fixture.Job->GetOrCreateJobVariableAssignmentsForGraph(ParentGraph);
	UMovieJobVariableAssignmentContainer* ShotSubgraphAssignments = Fixture.Shot->GetOrCreateJobVariableAssignmentsForGraph(Subgraph, bIsForPrimaryOverrides);
	if (!TestNotNull(TEXT("Job subgraph assignments exist"), JobSubgraphAssignments)
		|| !TestNotNull(TEXT("Job parent graph assignments exist"), JobParentAssignments)
		|| !TestNotNull(TEXT("Shot subgraph assignments exist"), ShotSubgraphAssignments))
	{
		return false;
	}

	TestNotEqual(TEXT("Each graph has its own assignments on the job"), JobSubgraphAssignments, JobParentAssignments);
	TestEqual(TEXT("Subgraph assignments only hold the subgraph's variable"), JobSubgraphAssignments->GetNumAssignments(), 1u);
	TestEqual(TEXT("Parent graph assignments only hold the parent graph's variable"), JobParentAssignments->GetNumAssignments(), 1u);

	SetInt32Override(JobSubgraphAssignments, SubgraphVariable, 5, true);
	SetInt32Override(JobParentAssignments, ParentVariable, 25, true);
	{
		const FEvaluationResult Result(*this, ParentGraph, Fixture.MakeContext());
		Result.TestVariableAndWiredProperty(TEXT("Job override of a subgraph variable"), TEXT("SubgraphSampleCount"), 5);
		Result.TestVariable(TEXT("Job override of a parent graph variable"), TEXT("ParentValue"), 25);
	}

	SetInt32Override(ShotSubgraphAssignments, SubgraphVariable, 7, true);
	FEvaluationResult(*this, ParentGraph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Shot override of a subgraph variable"), TEXT("SubgraphSampleCount"), 7);

	return true;
}

/**
* 1) Override a variable on the job, then rename it, add variables, reorder them, change a variable's type and delete a variable
* 2) Re-evaluate after each change
* 3) Verify the override follows its variable through every change and that the assignments match the graph's variables afterwards
*/
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariableEvaluationAssignmentsFollowVariableChangesTest, "VirtualProduction.MovieGraph.VariableEvaluation.AssignmentsFollowVariableChanges", VariableEvaluationTestFlags);
bool FVariableEvaluationAssignmentsFollowVariableChangesTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	const FVariableEvaluationFixture Fixture = MakeFixture("VariableEvaluationAssignmentsFollowVariableChangesTest");
	UMovieGraphVariable* Variable = Fixture.IsValid() ? AddInt32Variable(Fixture.Graph, "SampleCount", 3) : nullptr;
	if (!Variable)
	{
		AddError(TEXT("Unable to create the graph, job, shot, or variable."));
		return false;
	}

	WireVariableToProperty(Fixture.Graph, Variable, Fixture.DeferredNode, GetWiredPropertyName());

	UMovieJobVariableAssignmentContainer* JobAssignments = Fixture.Job->GetOrCreateJobVariableAssignmentsForGraph(Fixture.Graph);
	if (!TestNotNull(TEXT("Job assignments exist"), JobAssignments))
	{
		return false;
	}

	SetInt32Override(JobAssignments, Variable, 5, true);
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Before any change"), TEXT("SampleCount"), 5);

	// Evaluating repeatedly with nothing changed keeps using the same assignments
	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Evaluated again"), TEXT("SampleCount"), 5);
	TestEqual(TEXT("The job still has a single set of assignments"), Fixture.Job->GetGraphVariableAssignments(false).Num(), 1);
	TestEqual(TEXT("The job's assignments are the same object"), Fixture.Job->FindJobVariableAssignmentsForGraph(Fixture.Graph), JobAssignments);

	// Rename
	TestTrue(TEXT("Variable is renamed"), Variable->SetMemberName(TEXT("RenamedSampleCount")));
	{
		const FEvaluationResult Result(*this, Fixture.Graph, Fixture.MakeContext());
		Result.TestVariable(TEXT("After rename"), TEXT("RenamedSampleCount"), 5);
		TestNull(TEXT("After rename: the old name is gone"), Result.GetVariableValue(TEXT("SampleCount")));
	}

	// Add
	UMovieGraphVariable* AddedVariable = AddInt32Variable(Fixture.Graph, "AddedVariable", 11);
	UMovieGraphVariable* RetypedVariable = AddInt32Variable(Fixture.Graph, "RetypedVariable", 13);
	if (!TestNotNull(TEXT("Variables are added"), AddedVariable) || !TestNotNull(TEXT("Variables are added"), RetypedVariable))
	{
		return false;
	}

	{
		const FEvaluationResult Result(*this, Fixture.Graph, Fixture.MakeContext());
		Result.TestVariable(TEXT("After add"), TEXT("RenamedSampleCount"), 5);
		Result.TestVariable(TEXT("After add"), TEXT("AddedVariable"), 11);
		Result.TestVariable(TEXT("After add"), TEXT("RetypedVariable"), 13);
	}

	TestEqual(TEXT("After add: every variable has an assignment"), JobAssignments->GetNumAssignments(), 3u);
	bool bIsAddedOverrideEnabled = true;
	TestTrue(TEXT("After add: the new assignment has an enable state"), JobAssignments->GetVariableAssignmentEnableState(AddedVariable, bIsAddedOverrideEnabled));
	TestFalse(TEXT("After add: the new assignment starts disabled"), bIsAddedOverrideEnabled);
	int32 AddedAssignmentValue = 0;
	TestTrue(TEXT("After add: the new assignment starts at the variable's default"), JobAssignments->GetValueInt32(AddedVariable, AddedAssignmentValue) && (AddedAssignmentValue == 11));

	SetInt32Override(JobAssignments, AddedVariable, 12, true);

	// Reorder
	Fixture.Graph->MoveVariableToIndex(AddedVariable, 0);
	TestEqual(TEXT("Variable is moved to the front"), Fixture.Graph->GetVariables()[0], AddedVariable);
	{
		const FEvaluationResult Result(*this, Fixture.Graph, Fixture.MakeContext());
		Result.TestVariable(TEXT("After reorder"), TEXT("RenamedSampleCount"), 5);
		Result.TestVariable(TEXT("After reorder"), TEXT("AddedVariable"), 12);
		Result.TestVariable(TEXT("After reorder"), TEXT("RetypedVariable"), 13);
	}

	// Change type
	RetypedVariable->SetValueType(EMovieGraphValueType::Float);
	RetypedVariable->SetValueFloat(1.5f);
	{
		const FEvaluationResult Result(*this, Fixture.Graph, Fixture.MakeContext());
		Result.TestVariable(TEXT("After type change"), TEXT("RenamedSampleCount"), 5);
		Result.TestVariable(TEXT("After type change"), TEXT("AddedVariable"), 12);

		float RetypedValue = 0.f;
		const UMovieGraphValueContainer* RetypedValueContainer = Result.GetVariableValue(TEXT("RetypedVariable"));
		TestTrue(TEXT("After type change: the variable is evaluated as a float"),
			RetypedValueContainer && RetypedValueContainer->GetValueFloat(RetypedValue) && FMath::IsNearlyEqual(RetypedValue, 1.5f));
	}

	TestEqual(TEXT("After type change: the assignment has the new type"), JobAssignments->GetValueType(RetypedVariable), EMovieGraphValueType::Float);
	TestTrue(TEXT("After type change: the assignment can be overridden with the new type"),
		JobAssignments->SetValueFloat(RetypedVariable, 2.5f) && JobAssignments->SetVariableAssignmentEnableState(RetypedVariable, true));
	{
		float RetypedValue = 0.f;
		const FEvaluationResult Result(*this, Fixture.Graph, Fixture.MakeContext());
		const UMovieGraphValueContainer* RetypedValueContainer = Result.GetVariableValue(TEXT("RetypedVariable"));
		TestTrue(TEXT("After type change: the override applies"),
			RetypedValueContainer && RetypedValueContainer->GetValueFloat(RetypedValue) && FMath::IsNearlyEqual(RetypedValue, 2.5f));
	}

	// Delete
	TestTrue(TEXT("Variable is deleted"), Fixture.Graph->DeleteMember(AddedVariable));
	{
		const FEvaluationResult Result(*this, Fixture.Graph, Fixture.MakeContext());
		Result.TestVariable(TEXT("After delete"), TEXT("RenamedSampleCount"), 5);
		TestNull(TEXT("After delete: the deleted variable is gone"), Result.GetVariableValue(TEXT("AddedVariable")));
	}

	TestEqual(TEXT("After delete: the deleted variable's assignment is removed"), JobAssignments->GetNumAssignments(), 2u);
	TestEqual(TEXT("After all changes: the job still has a single set of assignments"), Fixture.Job->GetGraphVariableAssignments(false).Num(), 1);

	return true;
}

/**
* 1) Use a job and shot that have never had their variable assignments created
* 2) Verify FindJobVariableAssignmentsForGraph() returns nothing and creates nothing
* 3) Verify it returns the assignments that GetOrCreateJobVariableAssignmentsForGraph() created, from the right list on the shot
*/
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariableEvaluationFindAssignmentsTest, "VirtualProduction.MovieGraph.VariableEvaluation.FindAssignments", VariableEvaluationTestFlags);
bool FVariableEvaluationFindAssignmentsTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	UMovieGraphDeferredRenderPassNode* DeferredNode = nullptr;
	UMovieGraphConfig* Graph = CreateGraphWithDeferredNode("VariableEvaluationFindAssignmentsTest", DeferredNode);
	UMovieGraphConfig* OtherGraph = CreateNewMovieGraphConfig("VariableEvaluationFindAssignmentsTest_Other");
	if (!Graph || !OtherGraph)
	{
		AddError(TEXT("Unable to create the graphs."));
		return false;
	}

	UMoviePipelineExecutorJob* Job = nullptr;
	UMoviePipelineExecutorShot* Shot = nullptr;
	constexpr bool bAssignGraphToJob = false;
	CreateJobAndShot(Graph, bAssignGraphToJob, Job, Shot);

	constexpr bool bUpdateAssignments = false;
	constexpr bool bIsForPrimaryOverrides = true;

	TestNull(TEXT("Job: nothing to find yet"), Job->FindJobVariableAssignmentsForGraph(Graph));
	TestNull(TEXT("Shot: nothing to find yet"), Shot->FindJobVariableAssignmentsForGraph(Graph));
	TestNull(TEXT("Shot: no primary overrides to find yet"), Shot->FindJobVariableAssignmentsForGraph(Graph, bIsForPrimaryOverrides));
	TestNull(TEXT("Job: a null graph finds nothing"), Job->FindJobVariableAssignmentsForGraph(nullptr));
	TestNull(TEXT("Shot: a null graph finds nothing"), Shot->FindJobVariableAssignmentsForGraph(nullptr));
	TestEqual(TEXT("Job: finding creates nothing"), Job->GetGraphVariableAssignments(bUpdateAssignments).Num(), 0);
	TestEqual(TEXT("Shot: finding creates nothing"), Shot->GetGraphVariableAssignments(bUpdateAssignments).Num(), 0);
	TestEqual(TEXT("Shot: finding creates no primary overrides"), Shot->GetPrimaryGraphVariableAssignments(bUpdateAssignments).Num(), 0);

	const UMovieJobVariableAssignmentContainer* JobAssignments = Job->GetOrCreateJobVariableAssignmentsForGraph(Graph);
	TestNotNull(TEXT("Job: assignments are created"), JobAssignments);
	TestTrue(TEXT("Job: the created assignments are found"), Job->FindJobVariableAssignmentsForGraph(Graph) == JobAssignments);
	TestNull(TEXT("Job: assignments for another graph are not found"), Job->FindJobVariableAssignmentsForGraph(OtherGraph));

	const UMovieJobVariableAssignmentContainer* ShotPrimaryAssignments = Shot->GetOrCreateJobVariableAssignmentsForGraph(Graph, bIsForPrimaryOverrides);
	TestNotNull(TEXT("Shot: primary overrides are created"), ShotPrimaryAssignments);
	TestTrue(TEXT("Shot: the created primary overrides are found"), Shot->FindJobVariableAssignmentsForGraph(Graph, bIsForPrimaryOverrides) == ShotPrimaryAssignments);
	TestNull(TEXT("Shot: primary overrides are not found as the shot's own assignments"), Shot->FindJobVariableAssignmentsForGraph(Graph));

	const UMovieJobVariableAssignmentContainer* ShotOwnAssignments = Shot->GetOrCreateJobVariableAssignmentsForGraph(Graph);
	TestNotNull(TEXT("Shot: own assignments are created"), ShotOwnAssignments);
	TestTrue(TEXT("Shot: the created own assignments are found"), Shot->FindJobVariableAssignmentsForGraph(Graph) == ShotOwnAssignments);
	TestNotEqual(TEXT("Shot: own assignments and primary overrides are different objects"), ShotOwnAssignments, ShotPrimaryAssignments);

	return true;
}

/**
* 1) Use a job and shot that have never had their variable assignments created, and a graph with a wired variable
* 2) Verify evaluating without a job creates no assignments
* 3) Verify evaluating with the job and shot creates their assignments exactly once, populated from the graph's variables, and that
*    evaluating again reuses them and keeps the override that was set in between
*/
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariableEvaluationCreatesAssignmentsTest, "VirtualProduction.MovieGraph.VariableEvaluation.EvaluationCreatesAssignments", VariableEvaluationTestFlags);
bool FVariableEvaluationCreatesAssignmentsTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	FVariableEvaluationFixture Fixture;
	Fixture.Graph = CreateGraphWithDeferredNode("VariableEvaluationCreatesAssignmentsTest", Fixture.DeferredNode);
	UMovieGraphVariable* Variable = (Fixture.Graph && Fixture.DeferredNode) ? AddInt32Variable(Fixture.Graph, "SampleCount", 3) : nullptr;
	if (!Variable)
	{
		AddError(TEXT("Unable to create the graph or the variable."));
		return false;
	}

	AddInt32Variable(Fixture.Graph, "UnwiredVariable", 11);
	WireVariableToProperty(Fixture.Graph, Variable, Fixture.DeferredNode, GetWiredPropertyName());

	constexpr bool bAssignGraphToJob = false;
	CreateJobAndShot(Fixture.Graph, bAssignGraphToJob, Fixture.Job, Fixture.Shot);

	constexpr bool bUpdateAssignments = false;
	constexpr bool bIsForPrimaryOverrides = true;

	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext(false, false)).TestVariableAndWiredProperty(TEXT("No job"), TEXT("SampleCount"), 3);
	TestEqual(TEXT("Evaluating without a job creates no job assignments"), Fixture.Job->GetGraphVariableAssignments(bUpdateAssignments).Num(), 0);
	TestEqual(TEXT("Evaluating without a shot creates no shot assignments"), Fixture.Shot->GetPrimaryGraphVariableAssignments(bUpdateAssignments).Num(), 0);

	FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("First evaluation"), TEXT("SampleCount"), 3);

	UMovieJobVariableAssignmentContainer* JobAssignments = Fixture.Job->FindJobVariableAssignmentsForGraph(Fixture.Graph);
	const UMovieJobVariableAssignmentContainer* ShotAssignments = Fixture.Shot->FindJobVariableAssignmentsForGraph(Fixture.Graph, bIsForPrimaryOverrides);
	if (!TestNotNull(TEXT("Evaluating creates the job's assignments"), JobAssignments) || !TestNotNull(TEXT("Evaluating creates the shot's primary overrides"), ShotAssignments))
	{
		return false;
	}

	TestEqual(TEXT("The job's assignments cover every variable"), JobAssignments->GetNumAssignments(), 2u);
	TestEqual(TEXT("The shot's primary overrides cover every variable"), ShotAssignments->GetNumAssignments(), 2u);
	TestEqual(TEXT("The shot has no graph of its own, so it gets no assignments of its own"), Fixture.Shot->GetGraphVariableAssignments(bUpdateAssignments).Num(), 0);

	SetInt32Override(JobAssignments, Variable, 5, true);

	for (int32 EvaluationIndex = 0; EvaluationIndex < 3; ++EvaluationIndex)
	{
		FEvaluationResult(*this, Fixture.Graph, Fixture.MakeContext()).TestVariableAndWiredProperty(TEXT("Repeated evaluation"), TEXT("SampleCount"), 5);
	}

	TestEqual(TEXT("Repeated evaluation keeps a single set of job assignments"), Fixture.Job->GetGraphVariableAssignments(bUpdateAssignments).Num(), 1);
	TestEqual(TEXT("Repeated evaluation keeps a single set of shot primary overrides"), Fixture.Shot->GetPrimaryGraphVariableAssignments(bUpdateAssignments).Num(), 1);
	TestEqual(TEXT("Repeated evaluation keeps the same job assignments object"), Fixture.Job->FindJobVariableAssignmentsForGraph(Fixture.Graph), JobAssignments);
	TestTrue(TEXT("Repeated evaluation keeps the same shot primary overrides object"), Fixture.Shot->FindJobVariableAssignmentsForGraph(Fixture.Graph, bIsForPrimaryOverrides) == ShotAssignments);

	return true;
}
}

#endif // WITH_DEV_AUTOMATION_TESTS
