// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/Nodes/MovieGraphVariableNode.h"

#include "Graph/MovieGraphConfig.h"
#include "MoviePipelineQueue.h"
#include "Styling/AppStyle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphVariableNode)

#define LOCTEXT_NAMESPACE "MovieGraphNode"

void UMovieGraphVariableNode::PostEditImport()
{
	Super::PostEditImport();

	// Allow pasted/duplicated nodes to register delegates
	RegisterDelegates();
}

bool UMovieGraphVariableNode::CanBeCopiedToGraph(const UMovieGraphConfig* InSourceGraph, const UMovieGraphConfig* InTargetGraph, FText& OutReason) const
{
	// The variable belongs to the source graph, so a copy elsewhere would reference a variable the target graph does not own
	if (InSourceGraph != InTargetGraph)
	{
		OutReason = LOCTEXT("VariableNodeCannotBeCopiedBetweenGraphs", "Variable nodes cannot be copied between graphs.");
		return false;
	}

	return true;
}

TArray<FMovieGraphPinProperties> UMovieGraphVariableNode::GetOutputPinProperties() const
{
	TArray<FMovieGraphPinProperties> Properties;
	
	if (GraphVariable)
	{
		Properties.Add(FMovieGraphPinProperties(FName(GraphVariable->GetMemberName()), GraphVariable->GetValueType(), GraphVariable->GetValueTypeObject(), false));
	}
	else
	{
		Properties.Add(FMovieGraphPinProperties(TEXT("Unknown"), EMovieGraphValueType::None, nullptr, false));
	}
	
	return Properties;
}

FString UMovieGraphVariableNode::GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext) const
{
	if (GraphVariable && (GraphVariable->GetMemberName() == InPinName))
	{
		TObjectPtr<UMovieJobVariableAssignmentContainer> VariableAssignment;
		if (ContextHasEnabledAssignmentForVariable(GraphVariable, InContext, VariableAssignment))
		{
			return VariableAssignment->GetValueSerializedString(GraphVariable);
		}

		// No valid variable assignment: just get the value from the variable
		return GraphVariable->GetValueSerializedString();
	}
	
	return FString();
}

bool UMovieGraphVariableNode::GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext, TObjectPtr<UMovieGraphValueContainer>& OutValueContainer) const
{
	if (GraphVariable && (GraphVariable->GetMemberName() == InPinName))
	{
		TObjectPtr<UMovieJobVariableAssignmentContainer> VariableAssignment;
		if (ContextHasEnabledAssignmentForVariable(GraphVariable, InContext, VariableAssignment))
		{
			return VariableAssignment->GetValueContainer(GraphVariable, OutValueContainer);
		}

		// No valid variable assignment: just get the value from the variable
		OutValueContainer = GraphVariable;
		return true;
	}
	
	return false;
}

bool UMovieGraphVariableNode::ResolveValueForOutputPin(const FName& InPinName, const FMovieGraphEvaluationContext& InContext, FString& OutResolvedValue) const
{
	if (!GraphVariable || (GraphVariable->GetMemberName() != InPinName))
	{
		return false;
	}

	// Job assignments already provide serialized values; the container overload would allocate a temporary UObject.
	TObjectPtr<UMovieJobVariableAssignmentContainer> VariableAssignment;
	// An assignment saved before the variable's type changed holds a value of the old type. Like an assignment for a variable that's no
	// longer exposed, it's ignored in favor of the graph's value (assignments are only updated in the editor).
	if (ContextHasEnabledAssignmentForVariable(GraphVariable, &InContext.UserContext, VariableAssignment)
		&& (VariableAssignment->GetValueType(GraphVariable) == GraphVariable->GetValueType())
		&& (VariableAssignment->GetValueTypeObject(GraphVariable) == GraphVariable->GetValueTypeObject()))
	{
		OutResolvedValue = VariableAssignment->GetValueSerializedString(GraphVariable);
		return true;
	}

	OutResolvedValue = GraphVariable->GetValueSerializedString();
	return true;
}

UMovieGraphVariable* UMovieGraphVariableNode::GetVariable() const
{
	return GraphVariable;
}

void UMovieGraphVariableNode::SetVariable(UMovieGraphVariable* InVariable)
{
	if (InVariable)
	{
		GraphVariable = InVariable;

		// Update the output pin to reflect the new variable, and update the pin whenever the variable changes
		// (eg, when the variable is renamed)
		UpdateOutputPin(GraphVariable);

		RegisterDelegates();
	}
}

bool UMovieGraphVariableNode::IsGlobalVariable() const
{
	return GraphVariable && GraphVariable->IsGlobal();
}

bool UMovieGraphVariableNode::GetResolvedVariableValue(const TObjectPtr<UMovieGraphVariable> InGraphVariable, const FMovieGraphTraversalContext* InContext, TObjectPtr<UMovieGraphValueContainer>& OutValueContainer)
{
	TObjectPtr<UMovieJobVariableAssignmentContainer> VariableAssignment;
	if (ContextHasEnabledAssignmentForVariable(InGraphVariable.Get(), InContext, VariableAssignment))
	{
		return VariableAssignment->GetValueContainer(InGraphVariable.Get(), OutValueContainer);
	}
	
	// No valid variable assignment: just get the value from the variable
	OutValueContainer = InGraphVariable;
	return true;
}

#if WITH_EDITOR
FText UMovieGraphVariableNode::GetNodeTitle(const bool bGetDescriptive) const
{
	return GraphVariable ? FText::FromString(GraphVariable->GetMemberName()) : FText();
}
	
FText UMovieGraphVariableNode::GetMenuCategory() const
{
	return LOCTEXT("VariableNode_Category", "Variables");
}

FLinearColor UMovieGraphVariableNode::GetNodeTitleColor() const
{
	static const FLinearColor VariableNodeColor = FLinearColor(0.188f, 0.309f, 0.286f);
	return VariableNodeColor;
}

FSlateIcon UMovieGraphVariableNode::GetIconAndTint(FLinearColor& OutColor) const
{
	static const FSlateIcon VariableIcon = FSlateIcon(FAppStyle::GetAppStyleSetName(), "Kismet.AllClasses.VariableIcon");

	OutColor = FLinearColor::White;
	return VariableIcon;
}
#endif // WITH_EDITOR

void UMovieGraphVariableNode::RegisterDelegates()
{
	Super::RegisterDelegates();

#if WITH_EDITOR
	if (GraphVariable)
	{
		GraphVariable->OnMovieGraphVariableChangedDelegate.RemoveAll(this);
		GraphVariable->OnMovieGraphVariableChangedDelegate.AddUObject(this, &UMovieGraphVariableNode::UpdateOutputPin);
	}
#endif
}

void UMovieGraphVariableNode::UpdateOutputPin(UMovieGraphMember* ChangedVariable) const
{
	if (!OutputPins.IsEmpty() && ChangedVariable)
	{
		// Update the output pin to reflect the variable data model
		OutputPins[0]->Properties.Label = FName(ChangedVariable->GetMemberName());
		OutputPins[0]->Properties.Type = ChangedVariable->GetValueType();
		OutputPins[0]->Properties.TypeObject = ChangedVariable->GetValueTypeObject();
	}

	OnNodeChangedDelegate.Broadcast(this);
}

void UMovieGraphVariableNode::UpdateVariableAssignmentsForContext(UMovieGraphConfig* InRootGraph, const FMovieGraphTraversalContext& InContext)
{
	const TObjectPtr<UMoviePipelineExecutorJob> PrimaryJob = InContext.Job;
	const TObjectPtr<UMoviePipelineExecutorShot> Shot = InContext.Shot;

	if (!InRootGraph || (!PrimaryJob && !Shot))
	{
		return;
	}

	TSet<UMovieGraphConfig*> GraphHierarchy = {InRootGraph};
	InRootGraph->GetAllContainedSubgraphs(GraphHierarchy);

	TSet<UMovieGraphConfig*> ShotGraphHierarchy;
	if (Shot)
	{
		if (UMovieGraphConfig* ShotGraph = Shot->GetGraphPreset())
		{
			ShotGraphHierarchy = {ShotGraph};
			ShotGraph->GetAllContainedSubgraphs(ShotGraphHierarchy);
		}
	}

	// These are the same containers that ContextHasEnabledAssignmentForVariable() looks in
	for (const UMovieGraphConfig* Graph : GraphHierarchy)
	{
		if (Shot)
		{
			if (ShotGraphHierarchy.Contains(Graph))
			{
				Shot->GetOrCreateJobVariableAssignmentsForGraph(Graph);
			}

			if (PrimaryJob)
			{
				constexpr bool bIsForPrimaryOverrides = true;
				Shot->GetOrCreateJobVariableAssignmentsForGraph(Graph, bIsForPrimaryOverrides);
			}
		}

		if (PrimaryJob)
		{
			PrimaryJob->GetOrCreateJobVariableAssignmentsForGraph(Graph);
		}
	}
}

bool UMovieGraphVariableNode::ContextHasEnabledAssignmentForVariable(const TObjectPtr<UMovieGraphVariable> InGraphVariable, const FMovieGraphTraversalContext* InContext, TObjectPtr<UMovieJobVariableAssignmentContainer>& OutVariableAssignment)
{
	if (!InContext)
	{
		return false;
	}

	TObjectPtr<UMovieJobVariableAssignmentContainer> ShotVariableAssignments = nullptr;
	TObjectPtr<UMovieJobVariableAssignmentContainer> ShotVariableAssignments_PrimaryOverrides = nullptr;
	TObjectPtr<UMovieJobVariableAssignmentContainer> JobVariableAssignments = nullptr;

	const TObjectPtr<UMoviePipelineExecutorJob> PrimaryJob = InContext->Job;
	const TObjectPtr<UMoviePipelineExecutorShot> Shot = InContext->Shot;

	// Variables restricted to the job level can only be set at the job level, so skip the shot's override of the
	// primary job's graph and fall through to the primary job's assignment below. This guarantees the value is
	// identical for every shot, even if a shot somehow has a stale override serialized for this variable. This does
	// NOT apply to the shot's own dedicated graph (fetched below when the variable belongs to it): a shot can have an
	// entirely separate graph preset of its own, which has no "job level" to defer to, so that container is the only
	// place such a variable can ever be set.
	const bool bAllowShotOverrides = !InGraphVariable->IsRestrictedToJob();

	if (Shot)
	{
		const UMovieGraphConfig* OwningGraph = InGraphVariable->GetOwningGraph();

		// Only consult the shot's own dedicated-graph container when the variable actually belongs to that graph's
		// hierarchy. A stale or externally-authored container for another graph (eg, the primary job's graph) must not
		// be matched here: it would take precedence over the job value and, for a job-restricted variable, defeat the
		// restriction. The shot's own graph has no job level above it, so restricted variables remain settable there.
		bool bOwningGraphInShotHierarchy = false;
		if (UMovieGraphConfig* ShotGraph = Shot->GetGraphPreset())
		{
			TSet<UMovieGraphConfig*> ShotGraphHierarchy = {ShotGraph};
			ShotGraph->GetAllContainedSubgraphs(ShotGraphHierarchy);
			bOwningGraphInShotHierarchy = ShotGraphHierarchy.Contains(OwningGraph);
		}

		if (bOwningGraphInShotHierarchy)
		{
			ShotVariableAssignments = Shot->FindJobVariableAssignmentsForGraph(OwningGraph);
		}

		// The shot can also override variables on the primary job's graph (in addition to the shot-level ones above)
		if (PrimaryJob && bAllowShotOverrides)
		{
			constexpr bool bIsForPrimaryOverrides = true;
			ShotVariableAssignments_PrimaryOverrides = Shot->FindJobVariableAssignmentsForGraph(OwningGraph, bIsForPrimaryOverrides);
		}
	}

	if (PrimaryJob)
	{
		JobVariableAssignments = PrimaryJob->FindJobVariableAssignmentsForGraph(InGraphVariable->GetOwningGraph());
	}
	
	// Check the shot job first for an enabled job variable assignment for this variable. Shot jobs take precedence over primary jobs.
	bool bIsEnabled = false;
	if (ShotVariableAssignments && ShotVariableAssignments->GetVariableAssignmentEnableState(InGraphVariable.Get(), bIsEnabled))
	{
		if (bIsEnabled)
		{
			OutVariableAssignment = ShotVariableAssignments;
			return true;
		}
	}

	// Next check for shot-level overrides to the primary graph variables.
	if (ShotVariableAssignments_PrimaryOverrides && ShotVariableAssignments_PrimaryOverrides->GetVariableAssignmentEnableState(InGraphVariable.Get(), bIsEnabled))
	{
		if (bIsEnabled)
		{
			OutVariableAssignment = ShotVariableAssignments_PrimaryOverrides;
			return true;
		}
	}

	// Check the primary job last.
	if (JobVariableAssignments && JobVariableAssignments->GetVariableAssignmentEnableState(InGraphVariable.Get(), bIsEnabled))
	{
		if (bIsEnabled)
		{
			OutVariableAssignment = JobVariableAssignments;
			return true;
		}
	}

	return false;
}

#undef LOCTEXT_NAMESPACE
