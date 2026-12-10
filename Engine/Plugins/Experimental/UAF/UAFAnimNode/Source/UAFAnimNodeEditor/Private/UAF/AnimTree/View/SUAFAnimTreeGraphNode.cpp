// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimTree/View/SUAFAnimTreeGraphNode.h"

#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeGraphTypes.h"
#include "AnimNode/UAFAnimTreeGraphUtils.h"
#include "AssetDefinition.h"
#include "AssetDefinitionRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "DetailsViewArgs.h"
#include "EdGraph/EdGraph.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/PropertyBag.h"
#include "Styling/AppStyle.h"
#include "ThumbnailRendering/ThumbnailManager.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAssetParameterBindings.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimTree/UAFAnimTreeGraphEditorUtils.h"
#include "UObject/UnrealType.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "SUAFAnimTreeGraphNode"

namespace UE::UAF::AnimNodeEditor
{
	namespace Private
	{
		// Every node is at least this wide, so the tree keeps its shape as nodes gain and lose inline editors.
		static constexpr float NodeMinWidth = 300.0f;

		// Wide enough for a thumbnail plus a readable asset name, without stretching nodes that have long titles.
		static constexpr float AssetSelectorWidth = 190.0f;
		static constexpr int32 AssetSelectorThumbnailSize = 48;

		// Keeps value widgets usable on nodes whose title and pins would otherwise make for a very narrow node.
		static constexpr float PropertyRowsWidth = 190.0f;

		// Nodes that carry an asset take that asset type's content browser color instead, so a tree reads at a glance as
		// the assets it plays.
		static const FLinearColor BaseNodeTitleColor(0.16f, 0.26f, 0.42f);
		// Teal, kept clear of the hues the common asset types already own: chooser table olive, animation sequence green,
		// blend space peach and layer stack magenta.
		static const FLinearColor ModifierNodeTitleColor(0.07f, 0.32f, 0.32f);
		static const FLinearColor UnsetNodeTitleColor(0.24f, 0.24f, 0.24f);

		static FLinearColor GetTitleColorForNode(const UUAFAnimTreeEdGraphNode& Node)
		{
			const UScriptStruct* DescStruct = Node.NodeData.GetScriptStruct();
			if (DescStruct == nullptr)
			{
				return UnsetNodeTitleColor;
			}

			if (const UObject* Asset = Node.GetNodeAsset())
			{
				if (const UAssetDefinition* AssetDefinition = UAssetDefinitionRegistry::Get()->GetAssetDefinitionForClass(Asset->GetClass()))
				{
					return AssetDefinition->GetAssetColor();
				}
			}

			// A modifier's GetInterface forwards to its Input, which is always empty on a graph node, so an asset-backed
			// modifier reaches here rather than picking up the child's asset color. That is the intent: what matters about a
			// modifier is that it modifies.
			return DescStruct->IsChildOf(FUAFModifierAnimNodeDesc::StaticStruct())
				? ModifierNodeTitleColor
				: BaseNodeTitleColor;
		}

		/** Property meta tag that keeps a descriptor property on the node face even while the node is collapsed. */
		static const FName ShowOnNodeMetaName("ShowOnNode");

		/** Flags about what types of properties this node has */
		struct FInlinePropertyInfo
		{
			/** A property tagged to show on the node, so the node has rows even while collapsed. */
			bool bHasAlwaysShownProperty = false;

			/** A property only expanding reveals, so the node is worth giving an expansion toggle. */
			bool bHasExpandableProperty = false;
		};

		/** Whether a property is one of the node's inline rows, as opposed to a pin or the asset selector. */
		bool IsInlineProperty(const FProperty& Property, FName AssetPropertyName)
		{
			using namespace UncookedOnly::AnimTreeGraph;
			
			if (Property.GetClass()->GetCastFlags() & (CASTCLASS_FArrayProperty | CASTCLASS_FSetProperty | CASTCLASS_FMapProperty))
			{
				// todo: container properties don't work inline on nodes (hidden for now)
				return false;
			}

			// Child node entries are the input pins and the asset has the selector, so both are already on the node.
			return Property.HasAnyPropertyFlags(CPF_Edit)
				&& !IsChildNodeEntryProperty(&Property)
				&& Property.GetFName() != AssetPropertyName;
		}

		FInlinePropertyInfo GetInlinePropertyInfo(const UUAFAnimTreeEdGraphNode& Node)
		{
			FInlinePropertyInfo NodePropertyInfo;

			const UScriptStruct* DescStruct = Node.NodeData.GetScriptStruct();
			if (DescStruct == nullptr)
			{
				return NodePropertyInfo;
			}

			const FName AssetPropertyName = Node.GetAssetPropertyName();
			for (TFieldIterator<FProperty> PropertyIt(DescStruct); PropertyIt; ++PropertyIt)
			{
				if (!IsInlineProperty(**PropertyIt, AssetPropertyName))
				{
					continue;
				}

				if (PropertyIt->HasMetaData(ShowOnNodeMetaName))
				{
					NodePropertyInfo.bHasAlwaysShownProperty = true;
				}
				else
				{
					NodePropertyInfo.bHasExpandableProperty = true;
				}
			}

			return NodePropertyInfo;
		}

		bool IsDescriptorProperty(const FProperty* Property)
		{
			const UStruct* OwnerStruct = Property != nullptr ? Property->GetOwnerStruct() : nullptr;
			return OwnerStruct != nullptr && OwnerStruct->IsChildOf(FUAFAnimNodeDesc::StaticStruct());
		}

		// Indent per level of nesting for the rows inside a struct or property bag.
		static constexpr float RowIndentPerDepth = 10.0f;

		// Width reserved for the expander, so rows with and without one line up.
		static constexpr float RowExpanderWidth = 12.0f;

		/** Collects the rows for the descriptor's own properties out of the tree the generator built for the node. */
		void GatherDescriptorRows(TConstArrayView<TSharedRef<IDetailTreeNode>> InNodes, TArray<TSharedRef<IDetailTreeNode>>& OutRows)
		{
			for (const TSharedRef<IDetailTreeNode>& Node : InNodes)
			{
				const TSharedPtr<IPropertyHandle> Handle = Node->CreatePropertyHandle();
				const FProperty* Property = Handle.IsValid() ? Handle->GetProperty() : nullptr;

				if (Node->GetNodeType() == EDetailNodeType::Item && IsDescriptorProperty(Property))
				{
					// Only add members of the actual Descriptor struct
					OutRows.Add(Node);
					continue;
				}

				TArray<TSharedRef<IDetailTreeNode>> Children;
				Node->GetChildren(Children);
				GatherDescriptorRows(Children, OutRows);
			}
		}

		// A row that shows a property bag, such as a node's parameters or input bindings.
		bool IsPropertyBagRow(const TSharedRef<IDetailTreeNode>& InRow)
		{
			const TSharedPtr<IPropertyHandle> Handle = InRow->CreatePropertyHandle();
			const FStructProperty* StructProperty = Handle.IsValid() ? CastField<FStructProperty>(Handle->GetProperty()) : nullptr;
			return StructProperty != nullptr
				&& (StructProperty->Struct == FInstancedPropertyBag::StaticStruct() || StructProperty->Struct == FUAFAssetParameterBindings::StaticStruct());
		}

		// A property bag row with nothing in it, e.g. the parameters of an asset that declares none.
		bool IsEmptyPropertyBagRow(const TSharedRef<IDetailTreeNode>& InRow, bool bInHasChildren)
		{
			return !bInHasChildren && IsPropertyBagRow(InRow);
		}
	}

	void SUAFAnimTreeGraphNode::Construct(const FArguments& InArgs, UUAFAnimTreeEdGraphNode* InNode)
	{
		GraphNode = InNode;

		// The same filter dropping and pasting an asset onto the graph go through, so the selector offers exactly what
		// those accept.
		AssetReferenceFilter = UncookedOnly::AnimTreeGraph::MakeGraphReferenceFilter(InNode != nullptr ? InNode->GetGraph() : nullptr);

		SetCursor(EMouseCursor::CardinalCross);

		UpdateGraphNode();
	}

	TSharedRef<SWidget> SUAFAnimTreeGraphNode::CreateNodeContentArea()
	{
		// MinWidth decreases the difference in width between collapsed and expanded nodes
		return SNew(SBox)
			.MinDesiredWidth(Private::NodeMinWidth)
			[
				CreatePinRow()
			];
	}

	TSharedRef<SWidget> SUAFAnimTreeGraphNode::CreatePinRow()
	{
		const UUAFAnimTreeEdGraphNode* Node = GetAnimTreeNode();
		if (Node == nullptr || !Node->IsAssetBacked())
		{
			return SGraphNode::CreateNodeContentArea();
		}

		// Same content area the base class builds, with the selector wedged into the gap the pins leave between them.
		return SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("NoBorder"))
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Fill)
			.Padding(FMargin(0.0f, 3.0f))
			[
				SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.HAlign(HAlign_Left)
					.AutoWidth()
					[
						SAssignNew(LeftNodeBox, SVerticalBox)
					]
					+ SHorizontalBox::Slot()
					.HAlign(HAlign_Fill)
					.VAlign(VAlign_Center)
					.FillWidth(1.0f)
					.Padding(4.0f, 0.0f)
					[
						CreateAssetSelector()
					]
					+ SHorizontalBox::Slot()
					.HAlign(HAlign_Right)
					.AutoWidth()
					[
						SAssignNew(RightNodeBox, SVerticalBox)
					]
			];
	}

	void SUAFAnimTreeGraphNode::CreateBelowPinControls(TSharedPtr<SVerticalBox> MainBox)
	{
		const UUAFAnimTreeEdGraphNode* Node = GetAnimTreeNode();
		if (Node == nullptr || !MainBox.IsValid())
		{
			return;
		}

		const Private::FInlinePropertyInfo PropertyInfo = Private::GetInlinePropertyInfo(*Node);
		bHasExpandableProperties = PropertyInfo.bHasExpandableProperty;

		if (!PropertyInfo.bHasAlwaysShownProperty && !PropertyInfo.bHasExpandableProperty)
		{
			return;
		}

		MainBox->AddSlot()
			.AutoHeight()
			.HAlign(HAlign_Fill)
			.Padding(6.0f, 0.0f, 6.0f, 0.0f)
			[
				SAssignNew(PropertyRowContainer, SBox)
					.IsEnabled(this, &SUAFAnimTreeGraphNode::IsNodeEditable)
			];

		MainBox->AddSlot()
			.AutoHeight()
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Top)
			.Padding(3.0f, 0.0f, 3.0f, 3.0f)
			[
				CreateExpansionToggle()
			];

		if (PropertyInfo.bHasAlwaysShownProperty || Node->bPropertiesExpanded)
		{
			EnsurePropertyRowGenerator();
			RefreshInlineProperties();
		}
	}

	FSlateColor SUAFAnimTreeGraphNode::GetNodeTitleColor() const
	{
		FLinearColor TitleColor = Private::UnsetNodeTitleColor;
		if (const UUAFAnimTreeEdGraphNode* Node = GetAnimTreeNode())
		{
			TitleColor = Private::GetTitleColorForNode(*Node);

			// The same dimming and spawn fade the base widget applies around the node's own color.
			if (!Node->IsNodeEnabled() || Node->IsDisplayAsDisabledForced() || Node->IsNodeUnrelated())
			{
				TitleColor *= FLinearColor(0.5f, 0.5f, 0.5f, 0.4f);
			}
			else
			{
				TitleColor.A = FadeCurve.GetLerp();
			}
		}

		return TitleColor;
	}

	void SUAFAnimTreeGraphNode::EnsurePropertyRowGenerator()
	{
		UUAFAnimTreeEdGraphNode* Node = GetAnimTreeNode();
		if (PropertyRowGenerator.IsValid() || Node == nullptr)
		{
			return;
		}

		FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

		FPropertyRowGeneratorArgs GeneratorArgs;
		GeneratorArgs.DefaultsOnlyVisibility = EEditDefaultsOnlyNodeVisibility::Hide;

		// Generating from the node rather than from the descriptor struct on its own is what gets edits transacted and
		// routed through PostEditChangeProperty, the same as an edit made in the details panel.
		PropertyRowGenerator = PropertyEditorModule.CreatePropertyRowGenerator(GeneratorArgs);
		PropertyRowGenerator->SetObjects({ Node });
		PropertyRowGenerator->OnRowsRefreshed().AddSP(this, &SUAFAnimTreeGraphNode::RefreshInlineProperties);
	}

	TSharedRef<SWidget> SUAFAnimTreeGraphNode::CreateAssetSelector()
	{
		// Custom Asset selector for Anim Nodes with anim asset quick filtering etc.
		// The outer box always stays visible: a collapsed widget drops its fill slot out of the pin row, which would pull
		// the output pins over to the left
		return SNew(SBox)
			[
				SNew(SBox)
					.MinDesiredWidth(Private::AssetSelectorWidth)
					.IsEnabled(this, &SUAFAnimTreeGraphNode::IsNodeEditable)
					// Polled rather than built in, since binding the asset input doesn't rebuild the node's widgets
					.Visibility(this, &SUAFAnimTreeGraphNode::GetAssetSelectorVisibility)
					[
						SNew(SUAFAnimNodeDescSelector)
							.OnGetSelection(this, &SUAFAnimTreeGraphNode::GetSelectorSelection)
							.OnSetAsset(this, &SUAFAnimTreeGraphNode::OnAssetSelected)
							.OnGetNodeTypes_Static(&UncookedOnly::AnimTreeGraph::GetInstantiableDescStructs)
							.AssetReferenceFilter(AssetReferenceFilter)
							.ThumbnailPool(UThumbnailManager::Get().GetSharedThumbnailPool())
							.ThumbnailSize(Private::AssetSelectorThumbnailSize)
							.AllowAssetContextMenu(false)
							.ShowOtherNodesMenu(false)
					]
			];
	}

	EVisibility SUAFAnimTreeGraphNode::GetAssetSelectorVisibility() const
	{
		const UUAFAnimTreeEdGraphNode* Node = GetAnimTreeNode();
		return (Node != nullptr && Node->ShowAssetWidget()) ? EVisibility::Visible : EVisibility::Collapsed;
	}

	TSharedRef<SWidget> SUAFAnimTreeGraphNode::CreateExpansionToggle()
	{
		// Styled as the advanced view arrow the base node uses, since it sits in the same place and does the same job.
		return SNew(SCheckBox)
			.Visibility(this, &SUAFAnimTreeGraphNode::GetExpansionToggleVisibility)
			.OnCheckStateChanged(this, &SUAFAnimTreeGraphNode::OnExpandedChanged)
			.IsChecked(this, &SUAFAnimTreeGraphNode::IsExpandedChecked)
			.Cursor(EMouseCursor::Default)
			.Style(FAppStyle::Get(), "Graph.Node.AdvancedView")
			.ToolTipText(LOCTEXT("ToggleNodePropertiesTooltip", "Show or hide the rest of this node's properties."))
			[
				SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.VAlign(VAlign_Center)
					.HAlign(HAlign_Center)
					[
						SNew(SImage)
							.Image(this, &SUAFAnimTreeGraphNode::GetExpansionToggleImage)
					]
			];
	}

	UUAFAnimTreeEdGraphNode* SUAFAnimTreeGraphNode::GetAnimTreeNode() const
	{
		return Cast<UUAFAnimTreeEdGraphNode>(GraphNode);
	}

	FUAFAnimNodeDescSelection SUAFAnimTreeGraphNode::GetSelectorSelection() const
	{
		// A graph node holds one descriptor, so there is never anything for the selector to call a mixed selection.
		FUAFAnimNodeDescSelection Selection;

		if (const UUAFAnimTreeEdGraphNode* Node = GetAnimTreeNode())
		{
			Selection.Struct = Node->NodeData.GetScriptStruct();

			if (const UObject* Asset = Node->GetNodeAsset())
			{
				Selection.Asset = FAssetData(Asset);
			}
		}

		return Selection;
	}

	void SUAFAnimTreeGraphNode::OnAssetSelected(UObject* Asset)
	{
		if (UUAFAnimTreeEdGraphNode* Node = GetAnimTreeNode())
		{
			// Changing asset type rebuilds the graph's widgets, this one included, so nothing may touch members after.
			AnimTreeGraph::SetNodeAsset(*Node, Asset);
		}
	}

	void SUAFAnimTreeGraphNode::RefreshInlineProperties()
	{
		if (!PropertyRowContainer.IsValid())
		{
			return;
		}

		const UUAFAnimTreeEdGraphNode* Node = GetAnimTreeNode();
		if (Node == nullptr || !PropertyRowGenerator.IsValid())
		{
			PropertyRowContainer->SetContent(SNullWidget::NullWidget);
			return;
		}

		TArray<TSharedRef<IDetailTreeNode>> Rows;
		Private::GatherDescriptorRows(PropertyRowGenerator->GetRootTreeNodes(), Rows);

		const FName AssetPropertyName = Node->GetAssetPropertyName();

		TSharedRef<SGridPanel> Grid = SNew(SGridPanel)
			.FillColumn(1, 1.0f);

		int32 GridRow = 0;
		for (const TSharedRef<IDetailTreeNode>& Row : Rows)
		{
			const TSharedPtr<IPropertyHandle> Handle = Row->CreatePropertyHandle();
			const FProperty* Property = Handle.IsValid() ? Handle->GetProperty() : nullptr;
			if (Property == nullptr || !Private::IsInlineProperty(*Property, AssetPropertyName))
			{
				continue;
			}

			if (!Node->bPropertiesExpanded && !Property->HasMetaData(Private::ShowOnNodeMetaName))
			{
				continue;
			}

			AddPropertyRow(Row, FString(), 0, *Grid, GridRow);
		}

		if (GridRow == 0)
		{
			PropertyRowContainer->SetContent(SNullWidget::NullWidget);
			return;
		}

		PropertyRowContainer->SetContent(
			SNew(SBox)
				.MinDesiredWidth(Private::PropertyRowsWidth)
				[
					Grid
				]);
	}

	void SUAFAnimTreeGraphNode::AddPropertyRow(const TSharedRef<IDetailTreeNode>& InRow, const FString& InParentKey, int32 InDepth, SGridPanel& InGrid, int32& InOutGridRow)
	{
		TArray<TSharedRef<IDetailTreeNode>> ChildRows;
		InRow->GetChildren(ChildRows);
		const bool bHasChildren = !ChildRows.IsEmpty();

		if (Private::IsEmptyPropertyBagRow(InRow, bHasChildren))
		{
			return;
		}

		const FString RowKey = InParentKey / InRow->GetNodeName().ToString();
		const FNodeWidgets RowWidgets = InRow->CreateNodeWidgets();
		const bool bHasOwnRow = RowWidgets.WholeRowWidget.IsValid() || (RowWidgets.NameWidget.IsValid() && RowWidgets.ValueWidget.IsValid());

		if (!bHasOwnRow)
		{
			// The row has nothing to draw itself (e.g. a custom builder that only adds children), so its children stand in for it.
			for (const TSharedRef<IDetailTreeNode>& Child : ChildRows)
			{
				AddPropertyRow(Child, RowKey, InDepth, InGrid, InOutGridRow);
			}
			return;
		}

		// A node is placed to edit its top-level property bags, such as its parameters, so those start expanded.
		const bool bExpandedByDefault = InDepth == 0 && Private::IsPropertyBagRow(InRow);
		const bool bExpanded = bHasChildren && IsRowExpanded(RowKey, bExpandedByDefault);

		TSharedRef<SWidget> Expander = SNullWidget::NullWidget;
		if (bHasChildren)
		{
			Expander = SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "NoBorder")
				.ContentPadding(0.0f)
				.VAlign(VAlign_Center)
				.HAlign(HAlign_Center)
				.ClickMethod(EButtonClickMethod::MouseDown)
				.OnClicked_Lambda([WeakThis = TWeakPtr<SUAFAnimTreeGraphNode>(SharedThis(this)), RowKey, bExpandedByDefault]()
					{
						// The click rebuilds the rows, this button included, so nothing may touch the button after it.
						if (TSharedPtr<SUAFAnimTreeGraphNode> This = WeakThis.Pin())
						{
							This->ToggleRowExpanded(RowKey, bExpandedByDefault);
						}
						return FReply::Handled();
					})
				[
					SNew(SImage)
						.Image(FAppStyle::GetBrush(bExpanded ? "TreeArrow_Expanded" : "TreeArrow_Collapsed"))
						.ColorAndOpacity(FSlateColor::UseForeground())
				];
		}

		const TSharedRef<SHorizontalBox> RowLead = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(InDepth * Private::RowIndentPerDepth, 0.0f, 0.0f, 0.0f)
			[
				SNew(SBox)
					.WidthOverride(Private::RowExpanderWidth)
					[
						Expander
					]
			];

		if (RowWidgets.WholeRowWidget.IsValid())
		{
			RowLead->AddSlot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					RowWidgets.WholeRowWidget.ToSharedRef()
				];

			InGrid.AddSlot(0, InOutGridRow)
				.ColumnSpan(2)
				.VAlign(VAlign_Center)
				.Padding(0.0f, 1.0f)
				[
					RowLead
				];
		}
		else
		{
			RowLead->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					RowWidgets.NameWidget.ToSharedRef()
				];

			InGrid.AddSlot(0, InOutGridRow)
				.VAlign(VAlign_Center)
				.Padding(0.0f, 1.0f, 8.0f, 1.0f)
				[
					RowLead
				];

			InGrid.AddSlot(1, InOutGridRow)
				.VAlign(VAlign_Center)
				.Padding(0.0f, 1.0f)
				[
					RowWidgets.ValueWidget.ToSharedRef()
				];
		}

		++InOutGridRow;

		if (bExpanded)
		{
			for (const TSharedRef<IDetailTreeNode>& Child : ChildRows)
			{
				AddPropertyRow(Child, RowKey, InDepth + 1, InGrid, InOutGridRow);
			}
		}
	}

	bool SUAFAnimTreeGraphNode::IsRowExpanded(const FString& InRowKey, bool bInExpandedByDefault) const
	{
		if (const bool* Override = RowExpansionOverrides.Find(InRowKey))
		{
			return *Override;
		}

		return bInExpandedByDefault;
	}

	void SUAFAnimTreeGraphNode::ToggleRowExpanded(const FString& InRowKey, bool bInExpandedByDefault)
	{
		RowExpansionOverrides.Add(InRowKey, !IsRowExpanded(InRowKey, bInExpandedByDefault));
		RefreshInlineProperties();
	}

	EVisibility SUAFAnimTreeGraphNode::GetExpansionToggleVisibility() const
	{
		return bHasExpandableProperties ? EVisibility::Visible : EVisibility::Collapsed;
	}

	ECheckBoxState SUAFAnimTreeGraphNode::IsExpandedChecked() const
	{
		const UUAFAnimTreeEdGraphNode* Node = GetAnimTreeNode();
		return (Node != nullptr && Node->bPropertiesExpanded) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
	}

	void SUAFAnimTreeGraphNode::OnExpandedChanged(ECheckBoxState NewState)
	{
		UUAFAnimTreeEdGraphNode* Node = GetAnimTreeNode();
		if (Node == nullptr)
		{
			return;
		}

		const FScopedTransaction Transaction(LOCTEXT("ToggleNodeProperties", "Toggle Node Properties"));
		Node->Modify();
		Node->bPropertiesExpanded = (NewState == ECheckBoxState::Checked);

		EnsurePropertyRowGenerator();
		RefreshInlineProperties();
	}

	const FSlateBrush* SUAFAnimTreeGraphNode::GetExpansionToggleImage() const
	{
		const UUAFAnimTreeEdGraphNode* Node = GetAnimTreeNode();
		const bool bExpanded = Node != nullptr && Node->bPropertiesExpanded;
		return FAppStyle::GetBrush(bExpanded ? "Icons.ChevronUp" : "Icons.ChevronDown");
	}
}

#undef LOCTEXT_NAMESPACE
