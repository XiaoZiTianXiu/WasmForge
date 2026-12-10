// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Context/TedsPickerContextUtil.h"

#include "DataStorage/Features.h"
#include "DataStorage/Handles.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"

#include "Elements/Columns/TypedElementLabelColumns.h"
#include "Elements/Columns/TypedElementTypeInfoColumns.h"
#include "Elements/Columns/TedsTypeInfoColumns.h"
#include "Elements/Framework/TypedElementQueryContext.h"

#include "Widgets/STedsHierarchyViewer.h"
#include "Widgets/STedsTableViewer.h"

#include "Widgets/SEverythingPicker.h"
#include "Widgets/STedsSearchBox.h"

#include "TedsHierarchyNode.h"
#include "TedsRowArrayNode.h"
#include "TedsQueryNode.h"
#include "TedsRowQueryResultsNode.h"
#include "TedsRowMergeNode.h"

#define LOCTEXT_NAMESPACE "TedsPickerContextUtil"

namespace UE::Editor::DataStorage::Picker
{
	void SObjectReferenceContextView::Construct(const FArguments& InArgs)
	{
		using namespace UE::Editor::DataStorage::Queries;

		ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(UE::Editor::DataStorage::StorageFeatureName);

		if (!ensureMsgf(Storage, TEXT("Cannot create a TEDS ObjectReferenceContext widget before TEDS is initialized")))
		{
			ChildSlot
				[
					SNew(STextBlock)
						.Text(LOCTEXT("ObjectReferenceErrorCheck", "No valid editor data storage available."))
				];
			return;
		}

		TSharedPtr<QueryStack::IRowNode> FinalNode = nullptr;
		if (!InArgs._QueryStack.IsValid())
		{
			TSharedRef<QueryStack::FQueryNode> ReferenceQueryNode =
				MakeShared<QueryStack::FQueryNode>(*Storage, InArgs._Query);

			if (ReferenceQueryNode->GetQuery() != InvalidQueryHandle)
			{
				FinalNode =
					MakeShared<QueryStack::FRowQueryResultsNode>(*Storage,
						ReferenceQueryNode, QueryStack::FRowQueryResultsNode::ESyncActions::ForceRefreshOnUpdate);
			}
			else
			{
				FinalNode = MakeShared<QueryStack::FRowArrayNode>(FRowHandleArray());
			}
		}
		else
		{
			FinalNode = InArgs._QueryStack;
		}

		// Append a search node on the end
		TSharedPtr<QueryStack::IRowNode> SearchNode;
		TSharedPtr<SBox> SearchBoxContainer = SNew(SBox);
		if(InArgs._SearchingEnabled)
		{
			SearchBoxContainer->SetContent(SNew(STedsSearchBox)
				.InSearchableRowNode(FinalNode)
				.OutSearchNode(&SearchNode));
		}

		if(SearchNode)
		{
			FinalNode = SearchNode;
		}
		
		// Using the Teds Outliner Purpose for matching customization for now
		IUiProvider::FPurposeID PurposeId = IUiProvider::FPurposeInfo("SceneOutliner", "RowLabel", NAME_None).GeneratePurposeID();

		TSharedPtr<FHierarchyViewerData> HierarchyData = MakeShared<FHierarchyViewerData>(*Storage, InArgs._HierarchyHandle);
		
		TSharedPtr<SHierarchyViewer> ReferenceView = SNew(SHierarchyViewer, HierarchyData)
			.AllNodeProvider(FinalNode)
			.Columns(InArgs._Columns)
			.CellWidgetPurpose(PurposeId)
			.OnSelectionChanged(InArgs._OnSelectionChanged)
			.GenerateRowToolTip(InArgs._GenerateRowToolTips);

		ReferenceView->ExpandAll();
		
		ChildSlot
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(4.0f, 4.0f)
				[
					SearchBoxContainer.ToSharedRef()
				]
				+ SVerticalBox::Slot()
				[
					ReferenceView.ToSharedRef()
				]
			];
	}

	void STypeListContextView::Construct(const FArguments& InArgs)
	{
		using namespace UE::Editor::DataStorage::Queries;

		ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(UE::Editor::DataStorage::StorageFeatureName);

		if (!ensureMsgf(Storage, TEXT("Cannot create a TEDS TypeListContext widget before TEDS is initialized")))
		{
			ChildSlot
				[
					SNew(STextBlock)
						.Text(LOCTEXT("TypeListErrorText", "No valid editor data storage available."))
				];
			return;
		}

		// The node to hold the query (or query node) the user provided
        TSharedPtr<QueryStack::IRowNode> QueryNode = nullptr;
        
        // The node to hold the hierarchical type view of the base class
        TSharedPtr<QueryStack::IRowNode> HierarchyNode = nullptr;
        
        // The final node will be the intersection of the two nodes
        TSharedPtr<QueryStack::IRowNode> FinalNode = nullptr;

		if (!InArgs._QueryStack.IsValid())
		{
			TSharedRef<QueryStack::FQueryNode> TypeQueryNode =
				MakeShared<QueryStack::FQueryNode>(*Storage, InArgs._Query);
			
			if (TypeQueryNode->GetQuery() != InvalidQueryHandle)
			{
				QueryNode =
					MakeShared<QueryStack::FRowQueryResultsNode>(*Storage,
						TypeQueryNode, QueryStack::FRowQueryResultsNode::ESyncActions::ForceRefreshOnUpdate);
			}
			else
			{
				QueryNode = MakeShared<QueryStack::FRowArrayNode>(FRowHandleArray());
			}
		}
		else
		{
			QueryNode = InArgs._QueryStack;
		}

		if (InArgs._BaseType)
		{
			RowHandle BaseClassRowHandle = Storage->LookupMappedRow(TypeInfo::TypeMappingDomain, FMapKey(InArgs._BaseType));

			if (Storage->IsRowAvailable(BaseClassRowHandle))
			{
				FRowHandleArray BaseClassHandleArray;
				BaseClassHandleArray.Add(BaseClassRowHandle);

				TSharedPtr<QueryStack::IRowNode> BaseClassRowNode =
					MakeShared<QueryStack::FRowArrayNode>(BaseClassHandleArray);
				
				QueryStack::FHierarchyRowNode::EFilterFlags FilterFlags = InArgs._ShowBaseType 
					? QueryStack::FHierarchyRowNode::EFilterFlags::None
					: QueryStack::FHierarchyRowNode::EFilterFlags::OnlyIncludeChildRows;

				// Acquire the row list of BaseClass + SubClasses
				FHierarchyHandle ClassHierarchyHandle = Storage->FindHierarchyByName(TEXT("ClassHierarchy"));
				HierarchyNode = MakeShared<QueryStack::FHierarchyRowNode>(*Storage, ClassHierarchyHandle, BaseClassRowNode, 
					QueryStack::FHierarchyRowNode::ESyncFlags::IncrementWhenDifferent, FilterFlags);

				// Do an initial update to populate the node
				QueryStack::FExplicitUpdateExecutor("STypeListContextView Query Stack one-shot", HierarchyNode).Update();
			}
		}
		
		if (HierarchyNode)
		{
			// If we had a valid query and a valid base class we will take the intersection of the two lists as our final
			if (QueryNode)
			{
				TSharedPtr<QueryStack::IRowNode> MergeNodes[] = { QueryNode, HierarchyNode };
				
				FinalNode =	MakeShared<QueryStack::FRowMergeNode>(MergeNodes, QueryStack::FRowMergeNode::EMergeApproach::Repeating);
			}
			// If we only have a valid base class we will use it as the final node
			else
			{
				FinalNode = HierarchyNode;
			}
		}
		// If there is no valid base class, intentionally leave FinalNode as empty to display an empty list
		else
		{
			FinalNode = MakeShared<QueryStack::FRowArrayNode>(FRowHandleArray());
		}

		TSharedPtr<QueryStack::IRowNode> SearchNode;
		TSharedPtr<SBox> SearchBoxContainer = SNew(SBox);
		if (InArgs._SearchingEnabled)
		{
			SearchBoxContainer->SetContent(SNew(STedsSearchBox)
				.InSearchableRowNode(FinalNode)
				.OutSearchNode(&SearchNode));
		}

		if (SearchNode)
		{
			FinalNode = SearchNode;
		}

		TSharedPtr<STedsTableViewer> TypeListView = SNew(STedsTableViewer)
			.QueryStack(FinalNode)
			.Columns(InArgs._Columns)
			.CellWidgetPurpose(InArgs._CellWidgetPurpose)
			.OnSelectionChanged(InArgs._OnSelectionChanged)
			.GenerateRowToolTip(InArgs._GenerateRowToolTips);

		ChildSlot
			[
				SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(4.0f, 4.0f)
					[
						SearchBoxContainer.ToSharedRef()
					]
					+ SVerticalBox::Slot()
					[
						TypeListView.ToSharedRef()
					]
			];
	}
}
#undef LOCTEXT_NAMESPACE // TedsPickerContextUtil