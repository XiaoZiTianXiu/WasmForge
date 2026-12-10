// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor/RigVMCommentNodeDetailCustomization.h"
#include "DetailWidgetRow.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "EdGraphNode_Comment.h"
#include "EdGraph/RigVMEdGraph.h"
#include "HAL/PlatformApplicationMisc.h"
#include "RigVMEditorAsset.h"
#include "RigVMModel/RigVMController.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "CommentNodeDetails"

void FRigVMCommentNodeDetailCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	ObjectsBeingCustomized.Reset();

	TArray<TWeakObjectPtr<UObject>> DetailObjects;
	DetailBuilder.GetObjectsBeingCustomized(DetailObjects);
	for(TWeakObjectPtr<UObject> DetailObject : DetailObjects)
	{
		if(UEdGraphNode_Comment* Node = Cast<UEdGraphNode_Comment>(DetailObject.Get()))
		{
			ObjectsBeingCustomized.Add(Node);
		}
	}

	if(ObjectsBeingCustomized.IsEmpty())
	{
		return;
	}

	IDetailCategoryBuilder& Category = DetailBuilder.EditCategory(
		TEXT("GraphNodeDetail"), LOCTEXT("GraphNodeDetailsCategory", "Graph Node"), ECategoryPriority::Important);

	Category.AddCustomRow( LOCTEXT("CommentNodeText", "Comment Text") )
	.NameContent()
	[
		SNew(STextBlock)
		.Text(LOCTEXT("CommentNodeText", "Comment Text"))
		.Font(IDetailLayoutBuilder::GetDetailFont())
	]
	.ValueContent()
	.MaxDesiredWidth(250.0f)
	[
		SNew(SEditableTextBox)
		.Font(IDetailLayoutBuilder::GetDetailFont())
		.Text(this, &FRigVMCommentNodeDetailCustomization::GetText)
		.OnTextCommitted(this, &FRigVMCommentNodeDetailCustomization::SetText)
	]
	// a custom row has no property handle to drive the row's context menu, so
	// the copy / paste actions have to be provided here to not show up disabled.
	.CopyAction(FUIAction(
		FExecuteAction::CreateSP(this, &FRigVMCommentNodeDetailCustomization::OnCopyText),
		FCanExecuteAction::CreateSP(this, &FRigVMCommentNodeDetailCustomization::CanCopyText)))
	.PasteAction(FUIAction(
		FExecuteAction::CreateSP(this, &FRigVMCommentNodeDetailCustomization::OnPasteText),
		FCanExecuteAction::CreateSP(this, &FRigVMCommentNodeDetailCustomization::CanPasteText)));
}

void FRigVMCommentNodeDetailCustomization::CleanupInvalidObjects() const
{
	ObjectsBeingCustomized = ObjectsBeingCustomized.FilterByPredicate([](const TWeakObjectPtr<UEdGraphNode_Comment>& InNode)
		{
			return InNode.IsValid();
		});
}

bool FRigVMCommentNodeDetailCustomization::GetSharedText(FString& OutText) const
{
	CleanupInvalidObjects();
	if (ObjectsBeingCustomized.IsEmpty())
	{
		return false;
	}

	OutText = ObjectsBeingCustomized[0]->NodeComment;
	for (int32 i=1; i<ObjectsBeingCustomized.Num(); ++i)
	{
		if (!OutText.Equals(ObjectsBeingCustomized[i]->NodeComment))
		{
			OutText.Reset();
			return false;
		}
	}
	return true;
}

FText FRigVMCommentNodeDetailCustomization::GetText() const
{
	FString Value;
	if (GetSharedText(Value))
	{
		return FText::FromString(Value);
	}

	// GetSharedText also fails on an empty selection - only differing texts get the placeholder.
	if (ObjectsBeingCustomized.IsEmpty())
	{
		return FText::GetEmpty();
	}
	return LOCTEXT("MultipleValues", "Multiple Values");
}

void FRigVMCommentNodeDetailCustomization::SetText(const FText& InNewText, ETextCommit::Type InCommitType)
{
	CleanupInvalidObjects();
	for (TWeakObjectPtr<UEdGraphNode_Comment> WeakNode : ObjectsBeingCustomized)
	{
		if (TStrongObjectPtr<UEdGraphNode_Comment> Node = WeakNode.Pin())
		{
			if (URigVMEdGraph* Graph = Cast<URigVMEdGraph>(Node->GetOuter()))
			{
				if (FRigVMEditorAssetInterfacePtr Blueprint = Graph->GetOuter())
				{
					if (URigVMController* Controller = Blueprint->GetController(Graph))
					{
						// the model is the source of truth for the comment text - the ed graph
						// node is updated from the resulting notification.
						Controller->SetCommentTextByName(Node->GetFName(), InNewText.ToString(), Node->FontSize,
							Node->bCommentBubbleVisible, Node->bColorCommentBubble, true, true);
					}
				}
			}
		}
	}
}

void FRigVMCommentNodeDetailCustomization::OnCopyText() const
{
	FString Value;
	if (GetSharedText(Value))
	{
		FPlatformApplicationMisc::ClipboardCopy(*Value);
	}
}

bool FRigVMCommentNodeDetailCustomization::CanCopyText() const
{
	// the row displays a placeholder rather than a comment when the selected nodes
	// differ - copying that placeholder would put it onto the clipboard as real text.
	FString Value;
	return GetSharedText(Value);
}

void FRigVMCommentNodeDetailCustomization::OnPasteText()
{
	FString ClipboardContent;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardContent);
	if (!ClipboardContent.IsEmpty())
	{
		SetText(FText::FromString(ClipboardContent), ETextCommit::OnEnter);
	}
}

bool FRigVMCommentNodeDetailCustomization::CanPasteText() const
{
	CleanupInvalidObjects();
	if (ObjectsBeingCustomized.IsEmpty())
	{
		return false;
	}

	FString ClipboardContent;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardContent);
	return !ClipboardContent.IsEmpty();
}

#undef LOCTEXT_NAMESPACE
