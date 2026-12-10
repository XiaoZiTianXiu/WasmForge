// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FindInMaterial.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Layout/WidgetPath.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Styling/AppStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "IMaterialEditor.h"
#include "MaterialEditorModule.h"
#include "MaterialGraph/MaterialGraphNode.h"
#include "MaterialGraph/MaterialGraphNode_Comment.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialFunctionInterface.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceConstant.h"

#define LOCTEXT_NAMESPACE "FindInMaterial"

const FName FindInAllMaterialsTabId = TEXT("FindInAllMaterials");

//////////////////////////////////////////////////////////////////////////

namespace MaterialFind
{
	static bool StringMatchesTokens(const TArray<FString>& Tokens, const FString& ComparisonString)
	{
		for (const FString& Token : Tokens)
		{
			if (!ComparisonString.Contains(Token))
			{
				return false;
			}
		}
		return true;
	}

	static bool ExpressionMatchesTokens(UMaterialExpression* Expression, const TArray<FString>& Tokens)
	{
		if (!Expression)
		{
			return false;
		}

		TArray<FString> Captions;
		Expression->GetCaption(Captions);

		FString SearchString = Expression->GetName();
		for (const FString& Caption : Captions)
		{
			SearchString += Caption;
		}

		const FName ParamName = Expression->GetParameterName();
		if (!ParamName.IsNone())
		{
			SearchString += ParamName.ToString();
		}
		SearchString += Expression->Desc;
		SearchString = SearchString.Replace(TEXT(" "), TEXT(""));

		return StringMatchesTokens(Tokens, SearchString);
	}

	static void MatchFunctionExpressions(UMaterialFunctionInterface* Function, const TArray<FString>& Tokens, TSharedPtr<FFindInMaterialResult> ParentResult, TSet<UMaterialFunctionInterface*>& Visited, const FSoftObjectPath& FunctionAssetPath)
	{
		if (!Function || Visited.Contains(Function))
		{
			return;
		}
		Visited.Add(Function);

		for (UMaterialExpression* Expression : Function->GetExpressions())
		{
			if (!Expression)
			{
				continue;
			}

			if (ExpressionMatchesTokens(Expression, Tokens))
			{
				TArray<FString> Captions;
				Expression->GetCaption(Captions);
				FString Caption = Captions.Num() > 0 ? Captions[0] : Expression->GetName();

				const FName ParamName = Expression->GetParameterName();
				FString ResultLabel = ParamName.IsNone() ? Caption : FString::Printf(TEXT("%s: %s"), *Caption, *ParamName.ToString());

				TSharedPtr<FFindInMaterialResult> ExprResult = MakeShareable(new FFindInMaterialResult(ResultLabel, ParentResult, Expression, Function, FunctionAssetPath));
				ParentResult->Children.Add(ExprResult);
			}

			// Recurse into nested function calls
			if (UMaterialExpressionMaterialFunctionCall* NestedCall = Cast<UMaterialExpressionMaterialFunctionCall>(Expression))
			{
				UMaterialFunctionInterface* NestedFunction = NestedCall->MaterialFunction;
				if (NestedFunction && !Visited.Contains(NestedFunction))
				{
					FString NestedLabel = FString::Printf(TEXT("Function: %s"), *NestedFunction->GetName());
					TSharedPtr<FFindInMaterialResult> NestedGroup = MakeShareable(new FFindInMaterialResult(NestedLabel));
					FSoftObjectPath NestedPath(NestedFunction);
					NestedGroup->OwnerAsset = NestedPath;

					MatchFunctionExpressions(NestedFunction, Tokens, NestedGroup, Visited, NestedPath);

					if (NestedGroup->Children.Num() > 0)
					{
						ParentResult->Children.Add(NestedGroup);
					}
				}
			}
		}
	}

	static TArray<FString> ParseSearchTokens(const FString& SearchValue)
	{
		TArray<FString> Tokens;
		if (SearchValue.Contains("\"") && SearchValue.ParseIntoArray(Tokens, TEXT("\""), true) > 0)
		{
			for (FString& Token : Tokens)
				Token = Token.TrimQuotes().Replace(TEXT(" "), TEXT(""));
			Tokens.RemoveAll([](const FString& S) { return S.IsEmpty(); });
		}
		else
		{
			SearchValue.ParseIntoArray(Tokens, TEXT(" "), true);
		}
		return Tokens;
	}

	static TSharedRef<ITableRow> MakeRow(TSharedPtr<FFindInMaterialResult> InItem, const TSharedRef<STableViewBase>& OwnerTable, const FText& HighlightText)
	{
		FString CommentText = InItem->GetCommentText();

		return
			SNew(STableRow< TSharedPtr<FFindInMaterialResult> >, OwnerTable)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					InItem->CreateIcon()
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(2, 0)
				[
					SNew(STextBlock)
					.Text(InItem->bEmbeddedViaNode ? FText::Format(LOCTEXT("MaterialResultSearchValueEmbeddedFmt", "Is found inside of {0}"), FText::FromString(InItem->Value)) : FText::FromString(InItem->Value))
					.HighlightText(HighlightText)
					.ToolTipText(FText::Format(LOCTEXT("MaterialResultSearchToolTipFmt", "{0} : {1}"), InItem->GetCategory(), FText::FromString(InItem->Value)))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1)
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Center)
				.Padding(2, 0)
				[
					SNew(STextBlock)
					.Text(FText::FromString(InItem->GetValueText()))
					.HighlightText(HighlightText)
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1)
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Center)
				.Padding(2, 0)
				[
					SNew(STextBlock)
					.Text(CommentText.IsEmpty() ? FText::GetEmpty() : FText::Format(LOCTEXT("NodeCommentFmt", "Node Comment:[{0}]"), FText::FromString(CommentText)))
					.ColorAndOpacity(FLinearColor::Yellow)
					.HighlightText(HighlightText)
				]
			];
	}
} // namespace MaterialFind

//////////////////////////////////////////////////////////////////////////
// FFindInMaterialResult

FFindInMaterialResult::FFindInMaterialResult(const FString& InValue)
:Value(InValue), DuplicationIndex(0), Class(NULL), Pin(), GraphNode(NULL)
{
}

FFindInMaterialResult::FFindInMaterialResult(const FString& InValue, TSharedPtr<FFindInMaterialResult>& InParent, UClass* InClass, int InDuplicationIndex)
: Parent(InParent), Value(InValue), DuplicationIndex(InDuplicationIndex), Class(InClass), Pin(), GraphNode(NULL)
{
}

FFindInMaterialResult::FFindInMaterialResult(const FString& InValue, TSharedPtr<FFindInMaterialResult>& InParent, UEdGraphPin* InPin)
: Parent(InParent), Value(InValue), DuplicationIndex(0), Class(nullptr), Pin(InPin), GraphNode(NULL)
{
}

FFindInMaterialResult::FFindInMaterialResult(const FString& InValue, TSharedPtr<FFindInMaterialResult>& InParent, UEdGraphNode* InNode)
: Parent(InParent), Value(InValue), DuplicationIndex(0), Class(InNode->GetClass()), Pin(), GraphNode(InNode)
{
	if (GraphNode.IsValid())
	{
		CommentText = GraphNode->NodeComment;
	}
}

FFindInMaterialResult::FFindInMaterialResult(const FString& InValue, TSharedPtr<FFindInMaterialResult>& InParent, UMaterialExpression* InExpression, UMaterialFunctionInterface* InOwnerFunction, const FSoftObjectPath& InOwnerAsset)
	: Parent(InParent)
	, Value(InValue)
	, Class(InExpression ? InExpression->GetClass() : nullptr)
	, Pin()
	, OwnerAsset(InOwnerAsset)
	, MatchedExpression(InExpression)
	, OwnerFunction(InOwnerFunction)
{
	if (InExpression)
	{
		CommentText = InExpression->Desc;
	}
}

FReply FFindInMaterialResult::OnClick(TWeakPtr<class FMaterialEditor> MaterialEditor)
{
	// Cross-asset navigation (Functions and Global modes)
	if (!OwnerAsset.IsNull())
	{
		UObject* Asset = OwnerAsset.TryLoad();
		if (!Asset)
		{
			return FReply::Handled();
		}

		UAssetEditorSubsystem* AssetEditorSys = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		if (!AssetEditorSys)
		{
			return FReply::Handled();
		}

		// Find existing editor or open a new one
		static const FName MaterialEditorName = TEXT("MaterialEditor");
		IAssetEditorInstance* CurrentInstance = AssetEditorSys->FindEditorForAsset(Asset, /*bFocusIfOpen*/ true);

		if (!CurrentInstance || CurrentInstance->GetEditorName() != MaterialEditorName)
		{
			IMaterialEditorModule& MaterialEditorModule = FModuleManager::LoadModuleChecked<IMaterialEditorModule>("MaterialEditor");

			if (UMaterial* AsMaterial = Cast<UMaterial>(Asset))
			{
				TSharedPtr<IMaterialEditor> NewEditor = MaterialEditorModule.CreateMaterialEditor(EToolkitMode::Standalone, nullptr, AsMaterial);
				CurrentInstance = NewEditor.Get();
			}
			else if (UMaterialFunction* AsFunction = Cast<UMaterialFunction>(Asset))
			{
				TSharedPtr<IMaterialEditor> NewEditor = MaterialEditorModule.CreateMaterialEditor(EToolkitMode::Standalone, nullptr, AsFunction);
				CurrentInstance = NewEditor.Get();
			}
			else
			{
				// For material instances and other assets, open the default editor (no expression navigation)
				AssetEditorSys->OpenEditorForAsset(Asset);
				return FReply::Handled();
			}
		}

		// Navigate to the specific expression if we have one
		if (CurrentInstance && MatchedExpression.IsValid())
		{
			IMaterialEditor* MatEditor = static_cast<IMaterialEditor*>(CurrentInstance);
			MatEditor->JumpToExpression(MatchedExpression.Get());
			MatEditor->AddToSelection(MatchedExpression.Get());
		}

		return FReply::Handled();
	}

	// Local navigation — within the currently-open material
	if (GraphNode.IsValid())
	{
		MaterialEditor.Pin()->JumpToNode(GraphNode.Get());
	}
	else if (UEdGraphPin* ResolvedPin = Pin.Get())
	{
		MaterialEditor.Pin()->JumpToNode(ResolvedPin->GetOwningNode());
	}
	return FReply::Handled();
}

FText FFindInMaterialResult::GetCategory() const
{
	if (Class == nullptr && Pin.Get())
	{
		return LOCTEXT("PinCategory", "Pin");
	}

	return LOCTEXT("NodeCategory", "Node");
}

TSharedRef<SWidget> FFindInMaterialResult::CreateIcon() const
{
	FSlateColor IconColor = FSlateColor::UseForeground();
	const FSlateBrush* Brush = NULL;
	if (UEdGraphPin* ResolvedPin = Pin.Get())
	{
		if (ResolvedPin->PinType.IsArray())
		{
			Brush = FAppStyle::GetBrush(TEXT("GraphEditor.ArrayPinIcon"));
		}
		else if (ResolvedPin->PinType.bIsReference)
		{
			Brush = FAppStyle::GetBrush(TEXT("GraphEditor.RefPinIcon"));
		}
		else
		{
			Brush = FAppStyle::GetBrush(TEXT("GraphEditor.PinIcon"));
		}
		const UEdGraphSchema* Schema = ResolvedPin->GetSchema();
			IconColor = Schema->GetPinTypeColor(ResolvedPin->PinType);
		}
	else if (GraphNode.IsValid())
	{
		Brush = FAppStyle::GetBrush(TEXT("GraphEditor.NodeGlyph"));
	}

	return 	SNew(SImage)
		.Image(Brush)
		.ColorAndOpacity(IconColor)
		.ToolTipText(GetCategory());
}

FString FFindInMaterialResult::GetCommentText() const
{
	return CommentText;
}

FString FFindInMaterialResult::GetValueText() const
{
	FString DisplayVal;

	if (UEdGraphPin* ResolvedPin = Pin.Get())
	{
		if ((!ResolvedPin->DefaultValue.IsEmpty() || !ResolvedPin->AutogeneratedDefaultValue.IsEmpty() || ResolvedPin->DefaultObject || !ResolvedPin->DefaultTextValue.IsEmpty())
			&& (ResolvedPin->Direction == EGPD_Input)
			&& (ResolvedPin->LinkedTo.Num() == 0))
		{
			if (ResolvedPin->DefaultObject)
			{
				const AActor* DefaultActor = Cast<AActor>(ResolvedPin->DefaultObject);
				DisplayVal = FString::Printf(TEXT("(%s)"), DefaultActor ? *DefaultActor->GetActorLabel() : *ResolvedPin->DefaultObject->GetName());
			}
			else if (!ResolvedPin->DefaultValue.IsEmpty())
			{
				DisplayVal = FString::Printf(TEXT("(%s)"), *ResolvedPin->DefaultValue);
			}
			else if (!ResolvedPin->AutogeneratedDefaultValue.IsEmpty())
			{
				DisplayVal = FString::Printf(TEXT("(%s)"), *ResolvedPin->AutogeneratedDefaultValue);
			}
			else if (!ResolvedPin->DefaultTextValue.IsEmpty())
			{
				DisplayVal = FString::Printf(TEXT("(%s)"), *ResolvedPin->DefaultTextValue.ToString());
			}
		}
	}
	else if (MatchedExpression.IsValid() && MatchedExpression->HasAParameterName())
	{
		// Show parameter name as the value for cross-asset expression results
		const FName ParamName = MatchedExpression->GetParameterName();
		if (!ParamName.IsNone())
		{
			DisplayVal = FString::Printf(TEXT("(param: %s)"), *ParamName.ToString());
		}
	}

	return DisplayVal;
}

//////////////////////////////////////////////////////////////////////////
// SFindInMaterial

void SFindInMaterial::Construct(const FArguments& InArgs, TSharedPtr<FMaterialEditor> InMaterialEditor)
{
	MaterialEditorPtr = InMaterialEditor;

	this->ChildSlot
	[
		SNew(SVerticalBox)

		// Search box row with mode toggle and binoculars
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)

			// Search box
			+ SHorizontalBox::Slot()
			.FillWidth(1)
			[
				SAssignNew(SearchTextField, SSearchBox)
				.HintText(LOCTEXT("GraphSearchHint", "Search"))
				.OnTextChanged(this, &SFindInMaterial::OnSearchTextChanged)
				.OnTextCommitted(this, &SFindInMaterial::OnSearchTextCommitted)
			]

			// Local / +Functions toggle
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(2.f, 0.f, 0.f, 0.f)
			[
				SNew(SCheckBox)
				.Style(FAppStyle::Get(), "ToggleButtonCheckbox")
				.IsChecked_Lambda([this]()
				{
					return SearchMode == EFindInMaterialSearchMode::IncludeFunctions ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
				{
					SetSearchMode(NewState == ECheckBoxState::Checked ? EFindInMaterialSearchMode::IncludeFunctions : EFindInMaterialSearchMode::Local);
				})
				.ToolTipText_Lambda([this]() -> FText
				{
					return SearchMode == EFindInMaterialSearchMode::IncludeFunctions ? LOCTEXT("FunctionsModeActiveTooltip", "Searching material + referenced functions. Click to search local graph only.") : LOCTEXT("LocalModeActiveTooltip", "Searching local graph only. Click to also search referenced Material Functions.");
				})
				[
					SNew(STextBlock)
					.Text(LOCTEXT("FunctionsModeBtn", "Functions"))
				]
			]

			// Binoculars button — opens the standalone Find in Materials window
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(2.f, 0.f, 0.f, 0.f)
			[
				SNew(SButton)
				.OnClicked_Lambda([this]()
				{
					TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->TryInvokeTab(FindInAllMaterialsTabId);
					if (Tab.IsValid() && !SearchValue.IsEmpty())
					{
						StaticCastSharedRef<SFindInAllMaterials>(Tab->GetContent())->SetSearchText(SearchValue);
					}
					return FReply::Handled();
				})
				.ToolTipText(LOCTEXT("OpenFindInAllMaterials", "Search for nodes across all Materials and Material Functions in the project"))
				[
					SNew(STextBlock)
					.TextStyle(FAppStyle::Get(), "FindResults.FindInBlueprints")
					.Text(FText::FromString(FString(TEXT("\xf1e5")))) // fa-binoculars
				]
			]
		]

		// Results tree
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		.Padding(0.f, 4.f, 0.f, 0.f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Menu.Background"))
			[
				SAssignNew(TreeView, STreeViewType)
				.TreeItemsSource(&ItemsFound)
				.OnGenerateRow(this, &SFindInMaterial::OnGenerateRow)
				.OnGetChildren(this, &SFindInMaterial::OnGetChildren)
				.OnSelectionChanged(this, &SFindInMaterial::OnTreeSelectionChanged)
				.OnMouseButtonDoubleClick(this, &SFindInMaterial::OnTreeSelectionDoubleClick)
				.SelectionMode(ESelectionMode::Multi)
			]
		]
	];
}

void SFindInMaterial::FocusForUse()
{
	// NOTE: Careful, GeneratePathToWidget can be reentrant in that it can call visibility delegates and such
	FWidgetPath FilterTextBoxWidgetPath;
	FSlateApplication::Get().GeneratePathToWidgetUnchecked(SearchTextField.ToSharedRef(), FilterTextBoxWidgetPath);

	// Set keyboard focus directly
	FSlateApplication::Get().SetKeyboardFocus(FilterTextBoxWidgetPath, EFocusCause::SetDirectly);
}

void SFindInMaterial::PopulateSearchItems(const TArray<UEdGraphNode*>& Nodes)
{
	if (Nodes.Num() == 0)
	{
		return;
	}

	// Reset to default state.
	SearchTextField->SetText(FText::GetEmpty());
	RootSearchResult.Reset();
	RootSearchResult = FSearchResult(new FFindInMaterialResult(FString("MaterialTreeRoot")));
	ItemsFound.Empty();

	for (UEdGraphNode* Node : Nodes)
	{
		const FString NodeName = Node->GetNodeTitle(ENodeTitleType::FullTitle).ToString();
		const FString NodeType = Node->GetNodeTitle(ENodeTitleType::ListView).ToString();
		ItemsFound.Add(FSearchResult(new FFindInMaterialResult(NodeName == NodeType ? NodeName : NodeName + " - " + NodeType, RootSearchResult, Node)));
	}

	// Refresh the tree and expand items.
	TreeView->RequestTreeRefresh();

	for (auto It(ItemsFound.CreateIterator()); It; ++It)
	{
		TreeView->SetItemExpansion(*It, true);
	}
}

void SFindInMaterial::SetSearchMode(EFindInMaterialSearchMode InMode)
{
	SearchMode = InMode;
	if (!SearchValue.IsEmpty())
	{
		InitiateSearch();
	}
	else
	{
		ItemsFound.Empty();
		TreeView->RequestTreeRefresh();
	}
}

void SFindInMaterial::OnSearchTextChanged(const FText& Text)
{
	SearchValue = Text.ToString();
	if (SearchValue.IsEmpty())
	{
		ItemsFound.Empty();
		TreeView->RequestTreeRefresh();
	}
}

void SFindInMaterial::OnSearchTextCommitted(const FText& Text, ETextCommit::Type CommitType)
{
	if (CommitType == ETextCommit::OnEnter)
	{
		InitiateSearch();
	}
}

void SFindInMaterial::InitiateSearch()
{
	TArray<FString> Tokens = MaterialFind::ParseSearchTokens(SearchValue);

	for (auto It(ItemsFound.CreateIterator()); It; ++It)
	{
		TreeView->SetItemExpansion(*It, false);
	}
	ItemsFound.Empty();
	if (Tokens.Num() > 0)
	{
		HighlightText = FText::FromString(SearchValue);

		switch (SearchMode)
		{
		case EFindInMaterialSearchMode::Local:
			MatchTokens(Tokens);
			break;
		case EFindInMaterialSearchMode::IncludeFunctions:
			MatchTokensWithFunctions(Tokens);
			break;
		}
	}

	// Insert a fake result to inform user if none found
	if (ItemsFound.Num() == 0)
	{
		ItemsFound.Add(FSearchResult(new FFindInMaterialResult(LOCTEXT("MaterialSearchNoResults", "No Results found").ToString())));
	}

	TreeView->RequestTreeRefresh();

	for (auto It(ItemsFound.CreateIterator()); It; ++It)
	{
		TreeView->SetItemExpansion(*It, true);
	}
}

void SFindInMaterial::MatchTokens(const TArray<FString> &Tokens)
{
	RootSearchResult.Reset();

	UEdGraph* Graph = MaterialEditorPtr.Pin()->Material->MaterialGraph;
	MatchTokensInGraph(Graph, Tokens);
}

void SFindInMaterial::MatchTokensInGraph(const UEdGraph* Graph, const TArray<FString>& Tokens)
{
	if (Graph == NULL)
	{
		return;
	}

	RootSearchResult = FSearchResult(new FFindInMaterialResult(FString("MaterialTreeRoot")));

	for (auto It(Graph->Nodes.CreateConstIterator()); It; ++It)
	{
		UEdGraphNode* Node = *It;

		const FString NodeName = Node->GetNodeTitle(ENodeTitleType::FullTitle).ToString();
		const FString NodeType = Node->GetNodeTitle(ENodeTitleType::ListView).ToString();
		FSearchResult NodeResult(new FFindInMaterialResult(NodeName == NodeType ? NodeName : NodeName + " - " + NodeType, RootSearchResult, Node));

		FString NodeSearchString = NodeName + NodeType + Node->NodeComment;
		NodeSearchString = NodeSearchString.Replace(TEXT(" "), TEXT(""));

		bool bNodeMatchesSearch = MaterialFind::StringMatchesTokens(Tokens, NodeSearchString);

		// Use old Material Expression search functions too
		if (!bNodeMatchesSearch)
		{
			bool bMatchesAllTokens = true;
			if (UMaterialGraphNode* MatNode = Cast<UMaterialGraphNode>(Node))
			{
				for (int32 Index = 0; Index < Tokens.Num(); ++Index)
				{
					if (!MatNode->MaterialExpression->DeepSearchQuery(*Tokens[Index], NodeResult))
					{
						bMatchesAllTokens = false;
						break;
					}
				}
			}
			else if (UMaterialGraphNode_Comment* MatComment = Cast<UMaterialGraphNode_Comment>(Node))
			{
				for (int32 Index = 0; Index < Tokens.Num(); ++Index)
				{
					if (!MatComment->MaterialExpressionComment->MatchesSearchQuery(*Tokens[Index]))
					{
						bMatchesAllTokens = false;
						break;
					}
				}
			}
			else
			{
				bMatchesAllTokens = false;
			}
			if (bMatchesAllTokens)
			{
				bNodeMatchesSearch = true;
			}
		}

		for (TArray<UEdGraphPin*>::TIterator PinIt(Node->Pins); PinIt; ++PinIt)
		{
			UEdGraphPin* Pin = *PinIt;
			if (Pin && Pin->PinFriendlyName.CompareTo(FText::FromString(TEXT(" "))) != 0)
			{
				FText PinName = Pin->GetSchema()->GetPinDisplayName(Pin);
				FString PinSearchString = Pin->PinName.ToString() + Pin->PinFriendlyName.ToString() + Pin->DefaultValue + Pin->PinType.PinCategory.ToString() + Pin->PinType.PinSubCategory.ToString() + (Pin->PinType.PinSubCategoryObject.IsValid() ? Pin->PinType.PinSubCategoryObject.Get()->GetFullName() : TEXT(""));
				PinSearchString = PinSearchString.Replace(TEXT(" "), TEXT(""));
				if (MaterialFind::StringMatchesTokens(Tokens, PinSearchString))
				{
					FSearchResult PinResult(new FFindInMaterialResult(PinName.ToString(), NodeResult, Pin));
					NodeResult->Children.Add(PinResult);
				}
			}
		}

		if ((NodeResult->Children.Num() > 0) || bNodeMatchesSearch)
		{
			ItemsFound.Add(NodeResult);
		}
	}

	for (const UEdGraph* Subgraph : Graph->SubGraphs)
	{
		MatchTokensInGraph(Subgraph, Tokens);
	}
}

void SFindInMaterial::MatchTokensWithFunctions(const TArray<FString>& Tokens)
{
	// First run the local graph search (populates ItemsFound and RootSearchResult)
	MatchTokens(Tokens);

	// Remove any "Is found inside of X" results produced by DeepSearchQuery — those are redundant
	// in Functions mode because the explicit function traversal below lists the same matches directly.
	ItemsFound.RemoveAll([](const FSearchResult& R) { return R->bEmbeddedViaNode; });

	// Then traverse all Material Function calls in the current material's expressions
	TSharedPtr<FMaterialEditor> PinnedEditor = MaterialEditorPtr.Pin();
	if (!PinnedEditor.IsValid() || !PinnedEditor->Material)
	{
		return;
	}

	TSet<UMaterialFunctionInterface*> Visited;

	for (UMaterialExpression* Expression : PinnedEditor->Material->GetExpressions())
	{
		if (UMaterialExpressionMaterialFunctionCall* FunctionCall = Cast<UMaterialExpressionMaterialFunctionCall>(Expression))
		{
			UMaterialFunctionInterface* Function = FunctionCall->MaterialFunction;
			if (!Function || Visited.Contains(Function))
			{
				continue;
			}

			FString FunctionLabel = FString::Printf(TEXT("Function: %s"), *Function->GetName());
			FSearchResult FunctionGroup = MakeShareable(new FFindInMaterialResult(FunctionLabel));
			FSoftObjectPath FunctionPath(Function);

			MaterialFind::MatchFunctionExpressions(Function, Tokens, FunctionGroup, Visited, FunctionPath);

			if (FunctionGroup->Children.Num() > 0)
			{
				ItemsFound.Add(FunctionGroup);
			}
		}
	}
}

TSharedRef<ITableRow> SFindInMaterial::OnGenerateRow(FSearchResult InItem, const TSharedRef<STableViewBase>& OwnerTable)
{
	return MaterialFind::MakeRow(InItem, OwnerTable, HighlightText);
}

void SFindInMaterial::OnGetChildren(FSearchResult InItem, TArray< FSearchResult >& OutChildren)
{
	OutChildren += InItem->Children;
}

void SFindInMaterial::OnTreeSelectionChanged(FSearchResult Item, ESelectInfo::Type)
{
	if (Item.IsValid())
	{
		Item->OnClick(MaterialEditorPtr);
	}
}

void SFindInMaterial::OnTreeSelectionDoubleClick(FSearchResult Item)
{
	if (Item.IsValid())
	{
		Item->OnClick(MaterialEditorPtr);
	}
}

//////////////////////////////////////////////////////////////////////////
// SFindInAllMaterials

void SFindInAllMaterials::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		SNew(SVerticalBox)

		// Filter options row: asset type checkboxes + wildcard name filter
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 0.f, 0.f, 4.f)
		[
			SNew(SHorizontalBox)

			// Materials checkbox
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 8.f, 0.f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]()
				{
					return bIncludeMaterials ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
				{
					bIncludeMaterials = (NewState == ECheckBoxState::Checked);
				})
				[
					SNew(STextBlock)
					.Text(LOCTEXT("IncludeMaterials", "Materials"))
				]
			]

			// Functions checkbox
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 12.f, 0.f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]()
				{
					return bIncludeFunctions ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
				{
					bIncludeFunctions = (NewState == ECheckBoxState::Checked);
				})
				[
					SNew(STextBlock)
					.Text(LOCTEXT("IncludeFunctions", "Functions"))
				]
			]

			// Spacer pushes wildcard filter to the right
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)

			// Name filter label
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NameFilterLabel", "Name filter:"))
			]

			// Name wildcard input
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.MinDesiredWidth(150.f)
				[
					SNew(SEditableTextBox)
					.HintText(LOCTEXT("NameFilterHint", "M_Rock*"))
					.OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type CommitType)
					{
						NameWildcard = Text.ToString();
						if (CommitType == ETextCommit::OnEnter && !SearchValue.IsEmpty())
						{
							InitiateSearch();
						}
					})
				]
			]
		]

		// Search box
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(SearchTextField, SSearchBox)
			.HintText(LOCTEXT("GlobalSearchHint", "Search all materials..."))
			.OnTextChanged(this, &SFindInAllMaterials::OnSearchTextChanged)
			.OnTextCommitted(this, &SFindInAllMaterials::OnSearchTextCommitted)
		]

		// Progress indicator — visible only while loading
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 2.f, 0.f, 2.f)
		[
			SNew(SHorizontalBox)
			.Visibility_Lambda([this]() { return bIsSearchPending ? EVisibility::Visible : EVisibility::Collapsed; })
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SThrobber)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(6.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]()
				{
					return FText::Format(LOCTEXT("SearchProgress", "Searching... ({0} / {1})"), FText::AsNumber(NumAssetsProcessed), FText::AsNumber(TotalAssetsToSearch));
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.f, 0.f, 0.f, 0.f)
			[
				SNew(SButton)
				.Text(LOCTEXT("CancelSearch", "Cancel"))
				.OnClicked_Lambda([this]()
				{
					CancelPendingSearch();
					if (ItemsFound.Num() == 0)
					{
						ItemsFound.Add(MakeShareable(new FFindInMaterialResult(LOCTEXT("MaterialSearchNoResults", "No Results found").ToString())));
					}
					TreeView->RequestTreeRefresh();
					return FReply::Handled();
				})
			]
		]

		// Results tree
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		.Padding(0.f, 4.f, 0.f, 0.f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Menu.Background"))
			[
				SAssignNew(TreeView, STreeViewType)
				.TreeItemsSource(&ItemsFound)
				.OnGenerateRow(this, &SFindInAllMaterials::OnGenerateRow)
				.OnGetChildren(this, &SFindInAllMaterials::OnGetChildren)
				.OnSelectionChanged(this, &SFindInAllMaterials::OnTreeSelectionChanged)
				.OnMouseButtonDoubleClick(this, &SFindInAllMaterials::OnTreeSelectionDoubleClick)
				.SelectionMode(ESelectionMode::Multi)
			]
		]
	];
}

void SFindInAllMaterials::FocusForUse()
{
	FWidgetPath FilterTextBoxWidgetPath;
	FSlateApplication::Get().GeneratePathToWidgetUnchecked(SearchTextField.ToSharedRef(), FilterTextBoxWidgetPath);
	FSlateApplication::Get().SetKeyboardFocus(FilterTextBoxWidgetPath, EFocusCause::SetDirectly);
}

void SFindInAllMaterials::SetSearchText(const FString& InText)
{
	SearchValue = InText;
	if (SearchTextField.IsValid())
	{
		SearchTextField->SetText(FText::FromString(InText));
	}
}

void SFindInAllMaterials::OnSearchTextChanged(const FText& Text)
{
	SearchValue = Text.ToString();
	if (SearchValue.IsEmpty())
	{
		ItemsFound.Empty();
		TreeView->RequestTreeRefresh();
	}
}

void SFindInAllMaterials::OnSearchTextCommitted(const FText& Text, ETextCommit::Type CommitType)
{
	if (CommitType == ETextCommit::OnEnter)
	{
		InitiateSearch();
	}
}

void SFindInAllMaterials::InitiateSearch()
{
	TArray<FString> Tokens = MaterialFind::ParseSearchTokens(SearchValue);

	CancelPendingSearch();

	for (FSearchResult& Item : ItemsFound)
	{
		TreeView->SetItemExpansion(Item, false);
	}
	ItemsFound.Empty();

	if (Tokens.Num() == 0)
	{
		TreeView->RequestTreeRefresh();
		return;
	}

	HighlightText = FText::FromString(SearchValue);
	PerformSearch(Tokens);
}

void SFindInAllMaterials::CancelPendingSearch()
{
	ActiveLoadHandle.Reset();
	bIsSearchPending = false;
	PendingSearchTokens.Empty();
	UnprocessedAssetPaths.Empty();
	NumAssetsProcessed = 0;
	TotalAssetsToSearch = 0;
	// Increment generation so any in-flight timer tick knows to stop
	++SearchGeneration;
}

void SFindInAllMaterials::PerformSearch(const TArray<FString>& Tokens)
{
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

	TArray<FAssetData> Assets;
	if (bIncludeMaterials)
	{
		AssetRegistry.GetAssetsByClass(UMaterial::StaticClass()->GetClassPathName(), Assets, /*bSearchSubClasses*/ true);
	}
	if (bIncludeFunctions)
	{
		AssetRegistry.GetAssetsByClass(UMaterialFunction::StaticClass()->GetClassPathName(), Assets, /*bSearchSubClasses*/ true);
	}

	if (!NameWildcard.IsEmpty())
	{
		Assets.RemoveAll([this](const FAssetData& AD)
		{
			return !AD.AssetName.ToString().MatchesWildcard(NameWildcard, ESearchCase::IgnoreCase);
		});
	}

	if (Assets.Num() == 0)
	{
		ItemsFound.Add(MakeShareable(new FFindInMaterialResult(LOCTEXT("MaterialSearchNoResults", "No Results found").ToString())));
		TreeView->RequestTreeRefresh();
		return;
	}

	PendingSearchTokens = Tokens;
	TotalAssetsToSearch = Assets.Num();
	NumAssetsProcessed = 0;

	TArray<FSoftObjectPath> AllPaths;
	AllPaths.Reserve(Assets.Num());
	UnprocessedAssetPaths.Reserve(Assets.Num());
	for (const FAssetData& AD : Assets)
	{
		FSoftObjectPath Path = AD.GetSoftObjectPath();
		AllPaths.Add(Path);
		UnprocessedAssetPaths.Add(Path);
	}

	bIsSearchPending = true;
	TreeView->RequestTreeRefresh();

	// Kick off async load — no completion callback; TickSearch polls ResolveObject each frame
	ActiveLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(AllPaths, FStreamableDelegate());

	const int32 Generation = SearchGeneration;
	RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SFindInAllMaterials::TickSearch, Generation));
}

EActiveTimerReturnType SFindInAllMaterials::TickSearch(double, float, int32 Generation)
{
	// Stop if this timer belongs to a cancelled search
	if (!bIsSearchPending || Generation != SearchGeneration)
	{
		return EActiveTimerReturnType::Stop;
	}

	const TArray<FString>& Tokens = PendingSearchTokens;
	bool bFoundNew = false;

	for (int32 i = UnprocessedAssetPaths.Num() - 1; i >= 0; --i)
	{
		UObject* LoadedAsset = UnprocessedAssetPaths[i].ResolveObject();
		if (!LoadedAsset)
		{
			continue;
		}

		const FSoftObjectPath AssetPath = UnprocessedAssetPaths[i];
		UnprocessedAssetPaths.RemoveAt(i, 1, EAllowShrinking::No);
		++NumAssetsProcessed;

		FString AssetLabel = FString::Printf(TEXT("[%s] %s"), *LoadedAsset->GetClass()->GetName(), *LoadedAsset->GetName());
		TSharedPtr<FFindInMaterialResult> AssetGroup = MakeShareable(new FFindInMaterialResult(AssetLabel));
		AssetGroup->OwnerAsset = AssetPath;

		if (UMaterial* Material = Cast<UMaterial>(LoadedAsset))
		{
			for (UMaterialExpression* Expression : Material->GetExpressions())
			{
				if (!Expression || !MaterialFind::ExpressionMatchesTokens(Expression, Tokens))
				{
					continue;
				}

				TArray<FString> Captions;
				Expression->GetCaption(Captions);
				FString Caption = Captions.Num() > 0 ? Captions[0] : Expression->GetName();
				const FName ParamName = Expression->GetParameterName();
				FString ResultLabel = ParamName.IsNone() ? Caption : FString::Printf(TEXT("%s: %s"), *Caption, *ParamName.ToString());

				TSharedPtr<FFindInMaterialResult> ExprResult = MakeShareable(new FFindInMaterialResult(ResultLabel, AssetGroup, Expression, nullptr, AssetPath));
				AssetGroup->Children.Add(ExprResult);
			}
		}
		else if (UMaterialFunctionInterface* Function = Cast<UMaterialFunctionInterface>(LoadedAsset))
		{
			TSet<UMaterialFunctionInterface*> Visited;
			MaterialFind::MatchFunctionExpressions(Function, Tokens, AssetGroup, Visited, AssetPath);
		}

		if (AssetGroup->Children.Num() > 0)
		{
			ItemsFound.Add(AssetGroup);
			TreeView->SetItemExpansion(AssetGroup, true);
			bFoundNew = true;
		}
	}

	if (bFoundNew)
	{
		TreeView->RequestTreeRefresh();
	}

	// Clean up any unresolved objects
	if (ActiveLoadHandle.IsValid() && ActiveLoadHandle->HasLoadCompleted())
	{
		for (int32 i = UnprocessedAssetPaths.Num() - 1; i >= 0; --i)
		{
			if (!UnprocessedAssetPaths[i].ResolveObject())
			{
				UnprocessedAssetPaths.RemoveAt(i, 1, EAllowShrinking::No);
				++NumAssetsProcessed;
			}
		}
	}

	if (UnprocessedAssetPaths.IsEmpty())
	{
		bIsSearchPending = false;
		ActiveLoadHandle.Reset();
		PendingSearchTokens.Empty();

		if (ItemsFound.Num() == 0)
		{
			ItemsFound.Add(MakeShareable(new FFindInMaterialResult(LOCTEXT("MaterialSearchNoResults", "No Results found").ToString())));
			TreeView->RequestTreeRefresh();
		}

		return EActiveTimerReturnType::Stop;
	}

	return EActiveTimerReturnType::Continue;
}

TSharedRef<ITableRow> SFindInAllMaterials::OnGenerateRow(FSearchResult InItem, const TSharedRef<STableViewBase>& OwnerTable)
{
	return MaterialFind::MakeRow(InItem, OwnerTable, HighlightText);
}

void SFindInAllMaterials::OnGetChildren(FSearchResult InItem, TArray<FSearchResult>& OutChildren)
{
	OutChildren += InItem->Children;
}

void SFindInAllMaterials::OnTreeSelectionChanged(FSearchResult Item, ESelectInfo::Type)
{
	if (Item.IsValid())
	{
		Item->OnClick(TWeakPtr<FMaterialEditor>());
	}
}

void SFindInAllMaterials::OnTreeSelectionDoubleClick(FSearchResult Item)
{
	if (Item.IsValid())
	{
		Item->OnClick(TWeakPtr<FMaterialEditor>());
	}
}

/////////////////////////////////////////////////////

#undef LOCTEXT_NAMESPACE
