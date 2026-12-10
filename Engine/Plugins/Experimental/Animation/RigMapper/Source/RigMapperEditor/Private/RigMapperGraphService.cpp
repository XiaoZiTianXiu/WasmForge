// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigMapperGraphService.h"

#include "Animation/AnimSequence.h"
#include "CrossRig/RigMapperGraphPatchService.h"
#include "CrossRig/RigMapperPreviewViewModel.h"
#include "EdGraphNode_Comment.h"
#include "Kismet/KismetSystemLibrary.h"
#include "RigMapperAssetAccess.h"
#include "RigMapperDefinitionEditorToolkit.h"
#include "RigMapperDefinitionService.h"
#include "RigMapperEditorGraphUtils.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "RigMapperGraph/RigMapperGraphEditService.h"


namespace UE::RigMapper::GraphService::Private
{
	static FRigMapperScriptGraphEditResult ToScript(URigMapperDefinition* InDefinition, const FRigMapperGraphEditService::FResult& InResult)
	{
		FRigMapperScriptGraphEditResult Out;
		Out.bSucceeded = InResult.bSucceeded;
		Out.Status = InResult.Error;
		Out.AffectedNodeName = InResult.NodeName;
		Out.AffectedNodeGuid = InResult.NodeGuid;
		// Not of a definition the user cannot see: the document is its content, and reading it brings its graph up to
		// date, neither of which a refused edit must do. A read-only definition can still be read.
		FString UnusedError;
		if (InDefinition && UE::RigMapper::AssetAccess::CanReadAsset(*InDefinition, UnusedError))
		{
			Out.Document = URigMapperDefinitionService::GetDocument(InDefinition);
		}
		if (!InResult.bSucceeded)
		{
			UKismetSystemLibrary::RaiseScriptError(InResult.Error);
		}
		return Out;
	}

	static FRigMapperDefinitionEditorToolkit* FindToolkit(URigMapperDefinition* InDefinition, FString& OutError)
	{
		if (!InDefinition)
		{
			OutError = TEXT("No RigMapper definition was given.");
			return nullptr;
		}
		FRigMapperDefinitionEditorToolkit* Toolkit = UE::RigMapper::EditorGraph::FindDefinitionToolkit(InDefinition);
		if (!Toolkit)
		{
			OutError = TEXT("No definition editor is open for this asset. Open this asset's definition editor first.");
		}
		return Toolkit;
	}

	static FRigMapperScriptPreviewInfo MakePreviewInfo(const FRigMapperPreviewViewModel& InPreview, const FString& InStatus)
	{
		FRigMapperScriptPreviewInfo Info;
		Info.bSucceeded = true;
		Info.Status = InStatus;
		Info.SourceMeshPath = InPreview.GetSourceMeshPath();
		Info.TargetMeshPath = InPreview.GetTargetMeshPath();
		if (const UAnimSequence* Animation = InPreview.GetSourceAnimation())
		{
			Info.AnimationPath = Animation->GetPathName();
		}
		Info.bPlaying = InPreview.IsPlaying();
		Info.Position = InPreview.GetPlaybackPosition();
		Info.Length = InPreview.GetPlaybackLength();
		Info.bIsolateEnabled = InPreview.IsInjectionEnabled();
		Info.IsolateValue = InPreview.GetInjectionValue();
		Info.IsolatedInputNames = InPreview.GetInjectedInputNames();
		Info.IsolateSummary = InPreview.GetInjectionSummary();
		Info.SetupWarning = InPreview.GetSetupWarning();
		// FRigMapperPreviewStats is not reflected, so it is mirrored field by field.
		const FRigMapperPreviewStats& Stats = InPreview.GetLastStats();
		Info.MatchedInputCount = Stats.MatchedInputCount;
		Info.DefinitionInputCount = Stats.DefinitionInputCount;
		Info.WrittenOutputCount = Stats.WrittenOutputCount;
		Info.bEvaluationFailed = Stats.bEvaluationFailed;
		Info.StatsSummary = Stats.ToString();
		return Info;
	}

	static FRigMapperScriptPreviewInfo FailPreview(const FRigMapperPreviewViewModel& InPreview, const FString& InError)
	{
		FRigMapperScriptPreviewInfo Info = MakePreviewInfo(InPreview, InError);
		Info.bSucceeded = false;
		UKismetSystemLibrary::RaiseScriptError(InError);
		return Info;
	}

	/** The open definition editor's preview model. On failure raises the script error and fills OutFailure. */
	static TSharedPtr<FRigMapperPreviewViewModel> FindPreview(URigMapperDefinition* InDefinition, FRigMapperScriptPreviewInfo& OutFailure)
	{
		FString Error;
		const FRigMapperDefinitionEditorToolkit* Toolkit = FindToolkit(InDefinition, Error);
		TSharedPtr<FRigMapperPreviewViewModel> Preview = Toolkit ? Toolkit->GetPreviewViewModel() : nullptr;
		if (Toolkit && !Preview)
		{
			Error = TEXT("The definition editor has no live preview.");
		}
		if (!Preview)
		{
			OutFailure = FRigMapperScriptPreviewInfo();
			OutFailure.Status = Error;
			UKismetSystemLibrary::RaiseScriptError(Error);
		}
		return Preview;
	}
}

FRigMapperScriptGraphEditResult URigMapperGraphService::AddNode(URigMapperDefinition* Definition, const FRigMapperScriptNodeSpec& Spec)
{
	return UE::RigMapper::GraphService::Private::ToScript(Definition, FRigMapperGraphEditService::AddNode(Definition, Spec));
}

FRigMapperScriptGraphEditResult URigMapperGraphService::RemoveNode(URigMapperDefinition* Definition, const FString& Name)
{
	return UE::RigMapper::GraphService::Private::ToScript(Definition, FRigMapperGraphEditService::RemoveNode(Definition, Name));
}

FRigMapperScriptGraphEditResult URigMapperGraphService::RenameNode(URigMapperDefinition* Definition, const FString& OldName, const FString& NewName)
{
	return UE::RigMapper::GraphService::Private::ToScript(Definition, FRigMapperGraphEditService::RenameNode(Definition, OldName, NewName));
}

FRigMapperScriptGraphEditResult URigMapperGraphService::Connect(URigMapperDefinition* Definition, const FRigMapperScriptLinkSpec& Link)
{
	return UE::RigMapper::GraphService::Private::ToScript(Definition, FRigMapperGraphEditService::Connect(Definition, Link));
}

FRigMapperScriptGraphEditResult URigMapperGraphService::Disconnect(URigMapperDefinition* Definition, const FString& Name, int32 InputIndex)
{
	return UE::RigMapper::GraphService::Private::ToScript(Definition, FRigMapperGraphEditService::Disconnect(Definition, Name, InputIndex));
}

FRigMapperScriptGraphEditResult URigMapperGraphService::SetNodePosition(URigMapperDefinition* Definition, const FString& Name, double X, double Y)
{
	return UE::RigMapper::GraphService::Private::ToScript(Definition, FRigMapperGraphEditService::SetNodePosition(Definition, Name, X, Y));
}

FRigMapperScriptGraphEditResult URigMapperGraphService::SetWeightedSum(URigMapperDefinition* Definition, const FString& Name,
	const TArray<FRigMapperScriptWeightedInput>& Inputs, bool bSetRange, const FRigMapperFeatureRange& Range)
{
	return UE::RigMapper::GraphService::Private::ToScript(Definition,
		FRigMapperGraphEditService::SetWeightedSum(Definition, Name, Inputs, bSetRange, Range));
}

FRigMapperScriptGraphEditResult URigMapperGraphService::SetSdkKeys(URigMapperDefinition* Definition, const FString& Name,
	const TArray<FRigMapperSdkKey>& Keys)
{
	return UE::RigMapper::GraphService::Private::ToScript(Definition, FRigMapperGraphEditService::SetSdkKeys(Definition, Name, Keys));
}

FRigMapperScriptGraphEditResult URigMapperGraphService::SetMathOp(URigMapperDefinition* Definition, const FString& Name,
	ERigMapperMathOperation Operation, const TArray<FRigMapperScriptMathOperand>& Operands)
{
	return UE::RigMapper::GraphService::Private::ToScript(Definition,
		FRigMapperGraphEditService::SetMathOp(Definition, Name, Operation, Operands));
}

FRigMapperScriptSelectionResult URigMapperGraphService::SelectNodes(URigMapperDefinition* Definition, const TArray<FString>& Names)
{
	FRigMapperScriptSelectionResult Result;
	FString Error;
	FRigMapperDefinitionEditorToolkit* Toolkit = UE::RigMapper::GraphService::Private::FindToolkit(Definition, Error);
	if (!Toolkit)
	{
		Result.Status = Error;
		UKismetSystemLibrary::RaiseScriptError(Error);
		return Result;
	}

	if (!Toolkit->SelectNodesByName(Names, Error))
	{
		Result.Status = Error;
		UKismetSystemLibrary::RaiseScriptError(Error);
		return Result;
	}

	Result.bSucceeded = true;
	Result.SelectedNames = Toolkit->GetSelectedNodeNames();
	Result.Status = TEXT("Selected the requested nodes.");
	Result.Document = URigMapperDefinitionService::GetDocument(Definition);
	return Result;
}

FRigMapperScriptSelectionResult URigMapperGraphService::FocusNode(URigMapperDefinition* Definition, const FString& Name)
{
	FRigMapperScriptSelectionResult Result;
	FString Error;
	FRigMapperDefinitionEditorToolkit* Toolkit = UE::RigMapper::GraphService::Private::FindToolkit(Definition, Error);
	if (!Toolkit)
	{
		Result.Status = Error;
		UKismetSystemLibrary::RaiseScriptError(Error);
		return Result;
	}

	if (!Toolkit->FocusNodeByName(Name, Error))
	{
		Result.Status = Error;
		UKismetSystemLibrary::RaiseScriptError(Error);
		return Result;
	}

	Result.bSucceeded = true;
	Result.SelectedNames = Toolkit->GetSelectedNodeNames();
	Result.Status = TEXT("Focused the node and its connected chain.");
	Result.Document = URigMapperDefinitionService::GetDocument(Definition);
	return Result;
}

FRigMapperScriptSelectionResult URigMapperGraphService::GetSelectedNodes(URigMapperDefinition* Definition)
{
	using namespace UE::RigMapper::GraphService::Private;
	FRigMapperScriptSelectionResult Result;
	FString Error;
	FRigMapperDefinitionEditorToolkit* Toolkit = FindToolkit(Definition, Error);
	if (!Toolkit)
	{
		Result.Status = Error;
		UKismetSystemLibrary::RaiseScriptError(Error);
		return Result;
	}
	Result.bSucceeded = true;
	Result.SelectedNames = Toolkit->GetSelectedNodeNames();
	Result.Status = Result.SelectedNames.IsEmpty() ? TEXT("No RigMapper nodes are selected.")
		: FString::Printf(TEXT("%d RigMapper node(s) selected."), Result.SelectedNames.Num());
	Result.Document = URigMapperDefinitionService::GetDocument(Definition);
	return Result;
}

FRigMapperScriptGraphEditResult URigMapperGraphService::LayoutNodes(URigMapperDefinition* Definition)
{
	return UE::RigMapper::GraphService::Private::ToScript(Definition, FRigMapperGraphEditService::LayoutNodes(Definition));
}

FRigMapperScriptGraphEditResult URigMapperGraphService::AddComment(URigMapperDefinition* Definition, const FString& Text,
	const TArray<FString>& EncloseNames, double X, double Y)
{
	return UE::RigMapper::GraphService::Private::ToScript(Definition,
		FRigMapperGraphEditService::AddComment(Definition, Text, EncloseNames, X, Y));
}

FRigMapperScriptCommentList URigMapperGraphService::ListComments(URigMapperDefinition* Definition)
{
	FRigMapperScriptCommentList Result;
	if (!Definition)
	{
		Result.Status = TEXT("No RigMapper definition was given.");
		UKismetSystemLibrary::RaiseScriptError(Result.Status);
		return Result;
	}
	Result.bSucceeded = true;
	const URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	if (!Graph)
	{
		Result.Status = TEXT("The definition has no editor graph, so it has no comments.");
		return Result;
	}

	TMap<const UEdGraphNode_Comment*, TArray<FString>> EnclosedNames;
	for (const TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>& Contents : Graph->CollectCommentContents())
	{
		TArray<FString>& Names = EnclosedNames.Add(Contents.Key);
		for (const UEdGraphNode* Node : Contents.Value)
		{
			const URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(Node);
			// Case-sensitive, as EncloseNames matches: a feature and an output may differ only in case,
			// and AddUnique would keep one of them.
			const bool bListed = RigMapperNode && Names.ContainsByPredicate([RigMapperNode](const FString& Name)
			{
				return Name.Equals(RigMapperNode->NodeName, ESearchCase::CaseSensitive);
			});
			if (RigMapperNode && !bListed)
			{
				Names.Add(RigMapperNode->NodeName);
			}
		}
		Names.Sort([](const FString& InA, const FString& InB)
		{
			return InA.Compare(InB, ESearchCase::CaseSensitive) < 0;
		});
	}
	for (const UEdGraphNode* Node : Graph->Nodes)
	{
		const UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Node);
		if (!Comment)
		{
			continue;
		}
		FRigMapperScriptCommentInfo& Info = Result.Comments.AddDefaulted_GetRef();
		Info.Guid = Comment->NodeGuid;
		Info.Text = Comment->NodeComment;
		Info.X = Comment->NodePosX;
		Info.Y = Comment->NodePosY;
		Info.Width = Comment->NodeWidth;
		Info.Height = Comment->NodeHeight;
		if (const TArray<FString>* Names = EnclosedNames.Find(Comment))
		{
			Info.EnclosedNodeNames = *Names;
		}
	}
	Result.Status = FString::Printf(TEXT("Listed %d comments."), Result.Comments.Num());
	return Result;
}

FRigMapperScriptGraphEditResult URigMapperGraphService::UpdateComment(URigMapperDefinition* Definition, const FGuid& CommentGuid,
	const FRigMapperScriptCommentUpdate& Update)
{
	return UE::RigMapper::GraphService::Private::ToScript(Definition,
		FRigMapperGraphEditService::UpdateComment(Definition, CommentGuid, Update));
}

FRigMapperScriptGraphEditResult URigMapperGraphService::RemoveComment(URigMapperDefinition* Definition, const FGuid& CommentGuid)
{
	return UE::RigMapper::GraphService::Private::ToScript(Definition,
		FRigMapperGraphEditService::RemoveComment(Definition, CommentGuid));
}

FRigMapperScriptFocusState URigMapperGraphService::GetFocusState(URigMapperDefinition* Definition)
{
	FRigMapperScriptFocusState Result;
	FString Error;
	const FRigMapperDefinitionEditorToolkit* Toolkit = UE::RigMapper::GraphService::Private::FindToolkit(Definition, Error);
	if (!Toolkit || !Toolkit->GetFocusState(Result.bFocusMode, Result.FocusedNames, Error))
	{
		Result.Status = Error;
		UKismetSystemLibrary::RaiseScriptError(Error);
		return Result;
	}
	Result.bSucceeded = true;
	Result.Status = Result.bFocusMode ? FString::Printf(TEXT("Focus mode shows %d node(s)."), Result.FocusedNames.Num())
		: TEXT("Focus mode is off.");
	return Result;
}

FRigMapperScriptFocusState URigMapperGraphService::ClearFocus(URigMapperDefinition* Definition)
{
	FRigMapperScriptFocusState Result;
	FString Error;
	FRigMapperDefinitionEditorToolkit* Toolkit = UE::RigMapper::GraphService::Private::FindToolkit(Definition, Error);
	if (!Toolkit || !Toolkit->ClearFocus(Error) || !Toolkit->GetFocusState(Result.bFocusMode, Result.FocusedNames, Error))
	{
		Result.Status = Error;
		UKismetSystemLibrary::RaiseScriptError(Error);
		return Result;
	}
	Result.bSucceeded = true;
	Result.Status = TEXT("Focus mode is off.");
	return Result;
}

FRigMapperGraphPatchBatchResult URigMapperGraphService::ApplyPatchBatch(URigMapperDefinition* Definition,
	const FRigMapperGraphPatchBatch& Batch)
{
	FRigMapperGraphPatchBatchResult Refused;
	if (!Definition)
	{
		Refused.Validation.AddError(TEXT("No RigMapper definition was given."));
		return Refused;
	}
	// Checked here as well as by the patch service: finding the graph can initialize or sync it.
	if (!IsInGameThread())
	{
		Refused.Validation.AddError(TEXT("Graph patches must be applied on the game thread."));
		return Refused;
	}
	FString AccessError;
	if (!UE::RigMapper::AssetAccess::CanEditAsset(*Definition, AccessError))
	{
		Refused.Validation.AddError(AccessError);
		return Refused;
	}
	const URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	if (Graph && Graph->HasSyncConflictWithDefinition())
	{
		Refused.Validation.AddError(TEXT("The definition changed outside the graph while the graph has unapplied edits. "
			"Resolve that conflict with RigMapperAssetService.ResolveSyncConflict first."));
		return Refused;
	}
	return FRigMapperGraphPatchService::ApplyPatchBatch(Definition, Batch);
}

FRigMapperScriptPreviewInfo URigMapperGraphService::GetPreviewState(URigMapperDefinition* Definition)
{
	using namespace UE::RigMapper::GraphService::Private;
	FRigMapperScriptPreviewInfo Failure;
	const TSharedPtr<FRigMapperPreviewViewModel> Preview = FindPreview(Definition, Failure);
	return Preview ? MakePreviewInfo(*Preview, TEXT("Read the preview state.")) : Failure;
}

FRigMapperScriptPreviewInfo URigMapperGraphService::SetPreviewAnimation(URigMapperDefinition* Definition, const FSoftObjectPath& Animation)
{
	using namespace UE::RigMapper::GraphService::Private;
	FRigMapperScriptPreviewInfo Failure;
	const TSharedPtr<FRigMapperPreviewViewModel> Preview = FindPreview(Definition, Failure);
	if (!Preview)
	{
		return Failure;
	}
	UAnimSequence* Sequence = nullptr;
	if (!Animation.IsNull())
	{
		Sequence = UE::RigMapper::AssetAccess::LoadVisibleAsset<UAnimSequence>(Animation);
		if (!Sequence)
		{
			return FailPreview(*Preview, FString::Printf(TEXT("'%s' is not an Animation Sequence."), *Animation.ToString()));
		}
	}
	Preview->SetSourceAnimation(Sequence);
	return MakePreviewInfo(*Preview, Sequence ? TEXT("Set the preview animation.") : TEXT("Cleared the preview animation."));
}

FRigMapperScriptPreviewInfo URigMapperGraphService::SetPreviewPlaying(URigMapperDefinition* Definition, bool bPlaying)
{
	using namespace UE::RigMapper::GraphService::Private;
	FRigMapperScriptPreviewInfo Failure;
	const TSharedPtr<FRigMapperPreviewViewModel> Preview = FindPreview(Definition, Failure);
	if (!Preview)
	{
		return Failure;
	}
	if (bPlaying && Preview->GetPlaybackLength() <= 0.0f)
	{
		return FailPreview(*Preview, TEXT("The preview has no animation to play. Call SetPreviewAnimation first."));
	}
	Preview->SetPlaying(bPlaying);
	return MakePreviewInfo(*Preview, bPlaying ? TEXT("Preview playing.") : TEXT("Preview paused."));
}

FRigMapperScriptPreviewInfo URigMapperGraphService::SetPreviewPosition(URigMapperDefinition* Definition, double TimeSeconds)
{
	using namespace UE::RigMapper::GraphService::Private;
	FRigMapperScriptPreviewInfo Failure;
	const TSharedPtr<FRigMapperPreviewViewModel> Preview = FindPreview(Definition, Failure);
	if (!Preview)
	{
		return Failure;
	}
	if (!FMath::IsFinite(TimeSeconds))
	{
		return FailPreview(*Preview, TEXT("TimeSeconds must be finite."));
	}
	const float Length = Preview->GetPlaybackLength();
	if (Length <= 0.0f)
	{
		return FailPreview(*Preview, TEXT("The preview has no animation to scrub. Call SetPreviewAnimation first."));
	}
	// Same as scrubbing in the Preview tab: a scrubbed pose is one the caller wants to inspect, not play past.
	Preview->SetPlaying(false);
	Preview->SetPlaybackPosition(FMath::Clamp(static_cast<float>(TimeSeconds), 0.0f, Length));
	return MakePreviewInfo(*Preview, TEXT("Scrubbed the preview."));
}

FRigMapperScriptPreviewInfo URigMapperGraphService::SetPreviewIsolate(URigMapperDefinition* Definition, bool bEnabled)
{
	using namespace UE::RigMapper::GraphService::Private;
	FRigMapperScriptPreviewInfo Failure;
	const TSharedPtr<FRigMapperPreviewViewModel> Preview = FindPreview(Definition, Failure);
	if (!Preview)
	{
		return Failure;
	}
	Preview->SetInjectionEnabled(bEnabled);
	if (bEnabled && Preview->GetInjectedInputNames().IsEmpty())
	{
		return MakePreviewInfo(*Preview, TEXT("Isolate is on, but the graph selection drives no inputs. Select nodes (SelectNodes) to isolate them."));
	}
	return MakePreviewInfo(*Preview, bEnabled ? TEXT("Isolate on.") : TEXT("Isolate off."));
}

FRigMapperScriptPreviewInfo URigMapperGraphService::SetPreviewIsolateValue(URigMapperDefinition* Definition, double Value)
{
	using namespace UE::RigMapper::GraphService::Private;
	FRigMapperScriptPreviewInfo Failure;
	const TSharedPtr<FRigMapperPreviewViewModel> Preview = FindPreview(Definition, Failure);
	if (!Preview)
	{
		return Failure;
	}
	// Rejected rather than clamped like the slider: a script asking for 2.0 has a bug it should hear about.
	if (!FMath::IsFinite(Value) || Value < 0.0 || Value > 1.0)
	{
		return FailPreview(*Preview, TEXT("Value must be in [0,1]."));
	}
	Preview->SetInjectionValue(static_cast<float>(Value));
	return MakePreviewInfo(*Preview, Preview->IsInjectionEnabled() ? TEXT("Set the isolate value.")
		: TEXT("Set the isolate value; it applies once isolate is on (SetPreviewIsolate)."));
}

FRigMapperScriptPreviewInfo URigMapperGraphService::RefreshPreview(URigMapperDefinition* Definition)
{
	using namespace UE::RigMapper::GraphService::Private;
	FRigMapperScriptPreviewInfo Failure;
	const TSharedPtr<FRigMapperPreviewViewModel> Preview = FindPreview(Definition, Failure);
	if (!Preview)
	{
		return Failure;
	}
	Preview->RefreshFromGraph();
	return MakePreviewInfo(*Preview, TEXT("Recompiled the preview from the graph."));
}
