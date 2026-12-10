// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGToolset.h"

#include "PCGEditorSubsystem.h"
#include "PCGToolsetHelpers.h"
#include "Editor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "PCGToolsetSettings.h"

namespace UE::PCGToolset::Private
{
	UPCGEditorSubsystem* GetPCGEditorSubsystem()
	{
		UPCGEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UPCGEditorSubsystem>() : nullptr;
		if (!Subsystem)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("PCG editor subsystem is unavailable"));
		}

		return Subsystem;
	}
}

UPCGGraph* UPCGToolset::CreateGraph(const FString& Name, const FString& Path)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->CreateGraph(Name, Path);
	}

	return {};
}

FPCGGraphStructure UPCGToolset::GetGraphStructure(const UPCGGraph* Graph)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->GetGraphStructure(Graph);
	}

	return {};
}

bool UPCGToolset::SetGraphParams(UPCGGraph* Graph, const TArray<FPCGParamDefinition>& Params)
{
	UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem();
	if (!Subsystem)
	{
		return {};
	}

	FScopedScriptExceptionCapture Errors;
	FScopedScriptExceptionCapture::CallWithinScriptContext([Subsystem, &Graph, &Params]()
	{
		Subsystem->SetGraphParams(Graph, Params);
	});

	return Errors.GetCapturedMessage().IsEmpty();
}

bool UPCGToolset::RemoveGraphParams(UPCGGraph* Graph, const TArray<FName>& ParamNames)
{
	UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem();
	if (!Subsystem)
	{
		return {};
	}

	FScopedScriptExceptionCapture Errors;
	FScopedScriptExceptionCapture::CallWithinScriptContext([Subsystem, &Graph, &ParamNames]()
	{
		Subsystem->RemoveGraphParams(Graph, ParamNames);
	});

	return Errors.GetCapturedMessage().IsEmpty();
}

FPCGGraphSchema UPCGToolset::GetGraphSchema(const UPCGGraph* Graph)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->GetGraphSchema(Graph);
	}

	return {};
}

FString UPCGToolset::GetGraphDescription(const UPCGGraph* Graph)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->GetGraphDescription(Graph);
	}

	return {};
}

bool UPCGToolset::SetGraphDescription(UPCGGraph* Graph, const FString& Description)
{
	UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem();
	if (!Subsystem)
	{
		return {};
	}

	FScopedScriptExceptionCapture Errors;
	FScopedScriptExceptionCapture::CallWithinScriptContext([Subsystem, &Graph, &Description]()
	{
		Subsystem->SetGraphDescription(Graph, Description);
	});

	return Errors.GetCapturedMessage().IsEmpty();
}

TArray<FPCGGraphInstanceInfo> UPCGToolset::ListGraphInstances()
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->ListGraphInstances();
	}

	return {};
}

FPCGGraphInstanceInfo UPCGToolset::SpawnGraphInstance(UPCGGraph* Graph, const FString& Name, const FTransform& Transform, const FString& JsonParams)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->SpawnGraphInstance(Graph, Name, Transform, JsonParams);
	}

	return {};
}

FInstancedPropertyBag UPCGToolset::GetGraphInstanceParams(const APCGVolume* PCGVolume)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->GetGraphInstanceParams(PCGVolume);
	}

	return {};
}

bool UPCGToolset::SetGraphInstanceParams(const APCGVolume* PCGVolume, const FString& JsonParams)
{
	UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem();
	if (!Subsystem)
	{
		return {};
	}

	FScopedScriptExceptionCapture Errors;
	FScopedScriptExceptionCapture::CallWithinScriptContext([Subsystem, &PCGVolume, &JsonParams]()
	{
		Subsystem->SetGraphInstanceParams(PCGVolume, JsonParams);
	});

	return Errors.GetCapturedMessage().IsEmpty();
}

bool UPCGToolset::ResetGraphInstanceParams(const APCGVolume* PCGVolume, const TArray<FName>& ParamNames)
{
	UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem();
	if (!Subsystem)
	{
		return {};
	}

	FScopedScriptExceptionCapture Errors;
	FScopedScriptExceptionCapture::CallWithinScriptContext([Subsystem, &PCGVolume, &ParamNames]()
	{
		Subsystem->ResetGraphInstanceParams(PCGVolume, ParamNames);
	});

	return Errors.GetCapturedMessage().IsEmpty();
}

TArray<FString> UPCGToolset::ListNativeNodes()
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->ListNativeNodes();
	}

	return {};
}

TArray<FString> UPCGToolset::ListAvailableSubgraphs()
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->ListAvailableSubgraphs(GetDefault<UPCGToolsetSettings>()->GetSubgraphDirectories().Array());
	}

	return {};
}

FPCGNativeNodeSchema UPCGToolset::GetNativeNodeSchema(const FString& NodeName)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->GetNativeNodeSchema(NodeName);
	}

	return {};
}

UPCGNode* UPCGToolset::AddNode(
	UPCGGraph* Graph,
	const FString& NativeNodeType,
	const FString& NodeName,
	const FString& JsonParams,
	const FString& NodeTitle,
	const FString& NodeComment,
	const int32 XPositionIdx,
	const int32 YPositionIdx)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->AddNode(Graph, NativeNodeType, NodeName, JsonParams, NodeTitle, NodeComment, XPositionIdx, YPositionIdx);
	}

	return {};
}

UPCGNode* UPCGToolset::AddSubgraphNode(
	UPCGGraph* Graph,
	UPCGGraph* SubGraphForNode,
	const FString& NodeName,
	const FString& JsonParams,
	const FString& NodeTitle,
	const FString& NodeComment,
	const int32 XPositionIdx,
	const int32 YPositionIdx)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->AddSubgraphNode(Graph, SubGraphForNode, NodeName, JsonParams, NodeTitle, NodeComment, XPositionIdx, YPositionIdx);
	}

	return {};
}

bool UPCGToolset::UpdateNode(UPCGNode* Node, const FString& JsonParams, const FString& NodeTitle)
{
	UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem();
	if (!Subsystem)
	{
		return {};
	}

	FScopedScriptExceptionCapture Errors;
	FScopedScriptExceptionCapture::CallWithinScriptContext([Subsystem, &Node, &JsonParams, &NodeTitle]()
	{
		Subsystem->UpdateNode(Node, JsonParams, NodeTitle);
	});

	return Errors.GetCapturedMessage().IsEmpty();
}

bool UPCGToolset::SetNodeComment(UPCGNode* Node, const FString& NodeComment)
{
	UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem();
	if (!Subsystem)
	{
		return {};
	}

	FScopedScriptExceptionCapture Errors;
	FScopedScriptExceptionCapture::CallWithinScriptContext([Subsystem, &Node, &NodeComment]()
	{
		Subsystem->SetNodeComment(Node, NodeComment);
	});

	return Errors.GetCapturedMessage().IsEmpty();
}

FPCGNodeInfo UPCGToolset::GetNodeInfo(const UPCGNode* Node)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->GetNodeInfo(Node);
	}

	return {};
}

bool UPCGToolset::RepositionNode(UPCGNode* Node, const int32 XPositionIdx, const int32 YPositionIdx)
{
	UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem();
	if (!Subsystem)
	{
		return {};
	}

	FScopedScriptExceptionCapture Errors;
	FScopedScriptExceptionCapture::CallWithinScriptContext([Subsystem, &Node, &XPositionIdx, &YPositionIdx]()
	{
		Subsystem->RepositionNode(Node, XPositionIdx, YPositionIdx);
	});

	return Errors.GetCapturedMessage().IsEmpty();
}

bool UPCGToolset::RemoveNode(UPCGGraph* Graph, UPCGNode* Node)
{
	UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem();
	if (!Subsystem)
	{
		return {};
	}

	FScopedScriptExceptionCapture Errors;
	FScopedScriptExceptionCapture::CallWithinScriptContext([Subsystem, &Graph, &Node]()
	{
		Subsystem->RemoveNode(Graph, Node);
	});

	return Errors.GetCapturedMessage().IsEmpty();
}

TArray<UPCGNode*> UPCGToolset::ConnectNodePins(UPCGNode* FromNode, const FString& FromPinLabel, UPCGNode* ToNode, const FString& ToPinLabel)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->ConnectNodePins(FromNode, FromPinLabel, ToNode, ToPinLabel);
	}

	return {};
}

bool UPCGToolset::DisconnectNodePins(UPCGNode* FromNode, const FString& FromPinLabel, UPCGNode* ToNode, const FString& ToPinLabel)
{
	UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem();
	if (!Subsystem)
	{
		return {};
	}

	FScopedScriptExceptionCapture Errors;
	FScopedScriptExceptionCapture::CallWithinScriptContext([Subsystem, &FromNode, &FromPinLabel, &ToNode, &ToPinLabel]()
	{
		Subsystem->DisconnectNodePins(FromNode, FromPinLabel, ToNode, ToPinLabel);
	});

	return Errors.GetCapturedMessage().IsEmpty();
}

FString UPCGToolset::GetExecutionSources(UObject* ExecutionSource)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->GetExecutionSources(ExecutionSource);
	}

	return {};
}

FString UPCGToolset::GetNodeDataView(
	UObject* ExecutionSource,
	const UPCGNode* Node,
	const FString& PinLabel,
	const FString& AttributeName,
	const int32 StartIndex,
	const int32 EndIndex,
	const FString& ExecutionStack)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->GetNodeDataView(ExecutionSource, Node, PinLabel, AttributeName, StartIndex, EndIndex, ExecutionStack);
	}

	return {};
}

FString UPCGToolset::AddCommentBox(UPCGGraph* Graph, const TArray<UPCGNode*>& Nodes, const FString& Comment, FLinearColor Color)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->AddCommentBox(Graph, Nodes, Comment, Color);
	}

	return {};
}

bool UPCGToolset::UpdateCommentBox(UPCGGraph* Graph, const FString& CommentId, const TArray<UPCGNode*>& Nodes, const FString& Comment,
                                        FLinearColor Color)
{
	UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem();
	if (!Subsystem)
	{
		return {};
	}

	FScopedScriptExceptionCapture Errors;
	FScopedScriptExceptionCapture::CallWithinScriptContext([Subsystem, &Graph, &CommentId, &Nodes, &Comment, &Color]()
	{
		Subsystem->UpdateCommentBox(Graph, CommentId, Nodes, Comment, Color);
	});

	return Errors.GetCapturedMessage().IsEmpty();
}

bool UPCGToolset::RemoveCommentBox(UPCGGraph* Graph, const FString& CommentId)
{
	UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem();
	if (!Subsystem)
	{
		return {};
	}

	FScopedScriptExceptionCapture Errors;
	FScopedScriptExceptionCapture::CallWithinScriptContext([Subsystem, &Graph, &CommentId]()
	{
		Subsystem->RemoveCommentBox(Graph, CommentId);
	});

	return Errors.GetCapturedMessage().IsEmpty();
}

UPCGExecuteGraphInstanceAsyncResult* UPCGToolset::ExecuteGraphInstance(UObject* ExecutionSource)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->ExecuteGraphInstance(ExecutionSource);
	}

	return {};
}

UPCGExecuteGraphInstanceAsyncResult* UPCGToolset::WaitForGraphInstance(UObject* ExecutionSource)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->WaitForGraphInstance(ExecutionSource);
	}

	return {};
}

UAsyncFunctionResultVoid* UPCGToolset::DrawSpline(const FString& ActorLabel, const FString& ActorTag, bool bRedraw, bool bClosedSpline)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->DrawSpline(ActorLabel, ActorTag, bRedraw, bClosedSpline);
	}

	return {};
}
