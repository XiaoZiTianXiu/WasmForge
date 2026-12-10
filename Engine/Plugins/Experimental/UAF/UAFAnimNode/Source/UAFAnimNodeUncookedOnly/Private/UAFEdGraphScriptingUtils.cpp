// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFEdGraphScriptingUtils.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphNode_Comment.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

namespace UE::UAF::UncookedOnly::EdGraphScripting
{
	UEdGraphNode* FindNodeByName(const UEdGraph& Graph, FName NodeName)
	{
		if (NodeName.IsNone())
		{
			return nullptr;
		}

		for (UEdGraphNode* Node : Graph.Nodes)
		{
			if (Node != nullptr && Node->GetFName() == NodeName)
			{
				return Node;
			}
		}

		return nullptr;
	}

	bool SplitNodePath(const FString& InPath, FString& OutNodeName, FString& OutRest)
	{
		return InPath.Split(TEXT("."), &OutNodeName, &OutRest, ESearchCase::CaseSensitive, ESearchDir::FromStart)
			&& !OutNodeName.IsEmpty()
			&& !OutRest.IsEmpty();
	}

	UEdGraphPin* ResolvePinPath(const UEdGraph& Graph, const FString& InPinPath, FString& OutError)
	{
		FString NodeName, PinName;
		if (!SplitNodePath(InPinPath, NodeName, PinName))
		{
			OutError = FString::Printf(TEXT("'%s' is not a pin path. Pin paths take the form 'Node.Pin'."), *InPinPath);
			return nullptr;
		}

		const UEdGraphNode* Node = FindNodeByName(Graph, FName(*NodeName));
		if (Node == nullptr)
		{
			OutError = FString::Printf(TEXT("Cannot find node '%s'."), *NodeName);
			return nullptr;
		}

		UEdGraphPin* Pin = Node->FindPin(FName(*PinName));
		if (Pin == nullptr)
		{
			TArray<FString> PinNames;
			for (const UEdGraphPin* NodePin : Node->Pins)
			{
				if (NodePin != nullptr && !NodePin->bHidden)
				{
					PinNames.Add(NodePin->PinName.ToString());
				}
			}

			OutError = FString::Printf(TEXT("Node '%s' has no pin '%s'. Its pins are: %s."), *NodeName, *PinName, *FString::Join(PinNames, TEXT(", ")));
			return nullptr;
		}

		return Pin;
	}

	FString MakePinPath(const UEdGraphPin& Pin)
	{
		const UEdGraphNode* Node = Pin.GetOwningNodeUnchecked();
		return FString::Printf(TEXT("%s.%s"), Node != nullptr ? *Node->GetName() : TEXT(""), *Pin.PinName.ToString());
	}

	bool IsValidNodeName(const FString& InName, FString& OutReason)
	{
		if (InName.IsEmpty())
		{
			OutReason = TEXT("A node name cannot be empty.");
			return false;
		}

		FText Reason;
		if (!FName::IsValidXName(InName, INVALID_OBJECTNAME_CHARACTERS, &Reason))
		{
			OutReason = FString::Printf(TEXT("'%s' cannot name a node: %s"), *InName, *Reason.ToString());
			return false;
		}

		// "None" in any case becomes NAME_None, which callers read as a failure.
		if (FName(*InName).IsNone())
		{
			OutReason = FString::Printf(TEXT("'%s' cannot name a node, since it reads as no name."), *InName);
			return false;
		}

		return true;
	}

	FName MakeUniqueNodeName(const UEdGraph& Graph, const FString& InBaseName)
	{
		UObject* Outer = const_cast<UEdGraph*>(&Graph);

		FName Candidate(*InBaseName);
		for (int32 Suffix = 1; StaticFindObjectFast(UObject::StaticClass(), Outer, Candidate) != nullptr; ++Suffix)
		{
			Candidate = FName(*FString::Printf(TEXT("%s_%d"), *InBaseName, Suffix));
		}

		return Candidate;
	}

	bool CanLink(const UEdGraphPin& A, const UEdGraphPin& B, FString& OutReason)
	{
		const UEdGraphSchema* Schema = A.GetSchema();
		if (Schema == nullptr)
		{
			OutReason = TEXT("The pin's graph has no schema.");
			return false;
		}

		const FPinConnectionResponse Response = Schema->CanCreateConnection(&A, &B);
		if (Response.Response == CONNECT_RESPONSE_DISALLOW)
		{
			OutReason = Response.Message.ToString();
			return false;
		}

		return true;
	}

	bool TryLink(UEdGraphPin& A, UEdGraphPin& B, FString& OutError)
	{
		if (!CanLink(A, B, OutError))
		{
			OutError = FString::Printf(TEXT("Cannot link '%s' to '%s': %s"), *MakePinPath(A), *MakePinPath(B), *OutError);
			return false;
		}

		if (!A.GetSchema()->TryCreateConnection(&A, &B))
		{
			OutError = FString::Printf(TEXT("Cannot link '%s' to '%s'."), *MakePinPath(A), *MakePinPath(B));
			return false;
		}

		return true;
	}

	UEdGraphNode_Comment* CreateCommentNode(UEdGraph& Graph, const FString& InText, const FVector2f& InPosition, const FVector2f& InSize, const FLinearColor& InColor, FName InNodeName)
	{
		Graph.Modify();

		UEdGraphNode_Comment* Comment = NewObject<UEdGraphNode_Comment>(&Graph, InNodeName, RF_Transactional);
		Comment->CreateNewGuid();
		Comment->PostPlacedNewNode();
		Comment->AllocateDefaultPins();

		// After PostPlacedNewNode, which resets the comment text to its default
		Comment->NodeComment = InText;
		Comment->CommentColor = InColor;
		Comment->NodePosX = FMath::RoundToInt(InPosition.X);
		Comment->NodePosY = FMath::RoundToInt(InPosition.Y);
		Comment->NodeWidth = FMath::RoundToInt(InSize.X);
		Comment->NodeHeight = FMath::RoundToInt(InSize.Y);

		Graph.AddNode(Comment, /*bFromUI*/ false, /*bSelectNewNode*/ false);

		return Comment;
	}

	FString ExportStructValue(const UScriptStruct& Struct, const void* Memory, const void* Defaults)
	{
		FString Text;
		Struct.ExportText(Text, Memory, Defaults, /*OwnerObject*/ nullptr, PPF_None, /*ExportRootScope*/ nullptr);
		return Text;
	}

	FString ToPythonString(const FString& InValue)
	{
		FString Escaped = InValue.Replace(TEXT("\\"), TEXT("\\\\"));
		Escaped.ReplaceInline(TEXT("'"), TEXT("\\'"));
		Escaped.ReplaceInline(TEXT("\r"), TEXT("\\r"));
		Escaped.ReplaceInline(TEXT("\n"), TEXT("\\n"));
		return FString::Printf(TEXT("'%s'"), *Escaped);
	}

	FString ToPythonList(TConstArrayView<FName> InNames)
	{
		TArray<FString> Items;
		for (const FName& Name : InNames)
		{
			Items.Add(ToPythonString(Name.ToString()));
		}
		return FString::Printf(TEXT("[%s]"), *FString::Join(Items, TEXT(", ")));
	}
}
