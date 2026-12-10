// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAttributesList.h"

#include "AttributeDragDrop.h"
#include "Commands.h"
#include "Animation/AnimData/AttributeIdentifier.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "PersonaModule.h"
#include "SPositiveActionButton.h"
#include "ScopedTransaction.h"
#include "UAF/AbstractSkeleton/SAttributeTypeComboBox.h"
#include "UAF/AbstractSkeleton/Sets/SetDragDrop.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "ToolMenus.h"
#include "Framework/Commands/GenericCommands.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::SSetsAttributesList"

namespace UE::UAF::Editor
{
	static const FName ColumnId_Set("Set");
	static const FName ColumnId_AttributeName("AttributeName");
	static const FName ColumnId_AttributeType("AttributeType");

	class SSetsAttributesListRow : public SMultiColumnTableRow<SSetsAttributesList::FListItemPtr>
	{
	public:
		using FOnAttributeTypeChanged = TDelegate<void(TNonNullPtr<const UScriptStruct>)>;
	
		SLATE_BEGIN_ARGS(SSetsAttributesListRow) {}
			SLATE_ARGUMENT(SSetsAttributesList::FListItemPtr, Item)
			SLATE_EVENT(FOnCanAcceptDrop, OnCanAcceptDrop)
			SLATE_EVENT(FOnAcceptDrop, OnAcceptDrop)
			SLATE_EVENT(FOnDragDetected, OnDragDetected)
			SLATE_EVENT(FOnAttributeTypeChanged, OnAttributeTypeChanged)
		SLATE_END_ARGS()
			
		void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTableView, TNonNullPtr<UAbstractSkeletonSetBinding> InSetBinding)
			{
				Item = InArgs._Item;
				OnAttributeTypeChanged = InArgs._OnAttributeTypeChanged;
				SetBinding = InSetBinding;

				const FSuperRowType::FArguments Args = FSuperRowType::FArguments()
					.OnDragDetected(InArgs._OnDragDetected)
					.OnCanAcceptDrop(InArgs._OnCanAcceptDrop)
					.OnAcceptDrop(InArgs._OnAcceptDrop)
					.Style(FAppStyle::Get(), "TableView.AlternatingRow");

				SMultiColumnTableRow<SSetsAttributesList::FListItemPtr>::Construct(Args, OwnerTableView);
			}

		void EnterRenamingMode()
		{
			if (EditableTextBlock)
			{
				EditableTextBlock->EnterEditingMode();
			}
		}
		
		virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
		{
			if (ColumnName == ColumnId_Set)
			{
				return SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(6, 0)
					[
						SNew(SBox)
							.WidthOverride(8.0f)
							.HeightOverride(8.0f)
							[
								SNew(SImage)
									.Image(FAppStyle::Get().GetBrush("Icons.FilledCircle"))
									.ColorAndOpacity(Item->Binding.SetGuid.IsValid() ? FLinearColor(FColor(31, 228, 75)) : FLinearColor(FColor(239, 53, 53)))
							]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(2, 2)
					[
						SNew(SImage)
							.Image(FAppStyle::Get().GetBrush("ClassIcon.GroupActor"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(2, 2)
					[
						SNew(STextBlock)
							.Text(FText::FromName(Item->SetName))
					];
			}
			else if (ColumnName == ColumnId_AttributeName)
			{
				return SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(2, 2)
					[
						SNew(SImage)
							.Image(FAppStyle::Get().GetBrush("AnimGraph.Attribute.Attributes.Icon"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(2, 2)
					[
						SAssignNew(EditableTextBlock, SInlineEditableTextBlock)
						.Text_Lambda([this]()
							{
								return FText::FromName(Item->Binding.AttributeName);
							})
						.OnVerifyTextChanged_Lambda([this](const FText& Label, FText& ErrorMessage)
							{
								FName NewAttributeName = FName(Label.ToString());

								if (NewAttributeName == Item->Binding.AttributeName)
								{
									return true; // Name unchanged
								}

								if (NewAttributeName.IsNone())
								{
									ErrorMessage = LOCTEXT("EmptyAttributeNameErrorMessage", "An attribute name must be non-empty");
									return false;
								}
							
								if (SetBinding->ContainsAttribute(NewAttributeName))
								{
									ErrorMessage = LOCTEXT("RenameClashErrorMessage", "An attribute with that name already exists");
									return false;
								}
							
								return true;
							})
						.OnTextCommitted_Lambda([this](const FText& InText, ETextCommit::Type CommitInfo)
							{
								const FScopedTransaction Transaction(LOCTEXT("RenameSelection", "Rename Selection"));

								SetBinding->RenameAttribute(Item->Binding.AttributeName, FName(InText.ToString()));
							})
					];
			}
			else if (ColumnName == ColumnId_AttributeType)
			{
				return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(2, 2)
				[
					SNew(SAttributeTypeComboBox)
					.IncludeFlags(EIncludeValueMapTypesFlag::Bound)
					.SelectedType_Lambda([this]()
					{
						return Item->Binding.GetAttributeType();
					})
					.OnTypeSelected_Lambda([this](const UScriptStruct* InNewAttributeType)
					{
						if (InNewAttributeType)
						{
							OnAttributeTypeChanged.ExecuteIfBound(InNewAttributeType);
						}
					})
				];
			}
			else 
			{
				return SNullWidget::NullWidget;
			}
		}

		virtual FReply OnMouseButtonDoubleClick(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent) override
		{
			EnterRenamingMode();
			return FReply::Handled();
		}
		
	private:
		SSetsAttributesList::FListItemPtr Item;
		UAbstractSkeletonSetBinding* SetBinding = nullptr;
		FOnAttributeTypeChanged OnAttributeTypeChanged;
		TSharedPtr<SInlineEditableTextBlock> EditableTextBlock;
	};

	
	void SSetsAttributesList::Construct(const FArguments& InArgs, TWeakObjectPtr<UAbstractSkeletonSetBinding> InSetBinding)
	{
		SetBinding = InSetBinding;

		if (SetBinding.IsValid())
		{
			OnBindingsChangedHandle = SetBinding->RegisterOnBindingsChanged(FSimpleMulticastDelegate::FDelegate::CreateSP(this, &SSetsAttributesList::HandleBindingsChanged));
		}

		ChildSlot
		[
			SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(1.0f, 1.0f))
				[
					SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(FMargin(1.0f, 1.0f))
						[
							SNew(SPositiveActionButton)
								.Icon(FAppStyle::Get().GetBrush("Icons.Plus"))
								.Text(LOCTEXT("AddAttributeButton_Label", "Add"))
								.OnGetMenuContent( this, &SSetsAttributesList::CreateAddAttributeWidget)
								.IsEnabled_Lambda([this]()
								{
									return SetBinding.IsValid() && SetBinding->GetSetCollection() && SetBinding->GetSkeleton();
								})
						]
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.Padding(FMargin(1.0f, 1.0f))
						[
							SNew(SSearchBox)
								.SelectAllTextWhenFocused(true)
								.OnTextChanged_Lambda([](const FText& InText) { /* TODO: Implement */ })
								.HintText(LOCTEXT("SearchBox_Hint", "Search Sets..."))
						]
				]
				+ SVerticalBox::Slot()
				[
					SAssignNew(ListView, SListView<FListItemPtr>)
						.ListItemsSource(&ListItems)
						.OnGenerateRow(this, &SSetsAttributesList::ListView_OnGenerateRow)
						.OnContextMenuOpening(this, &SSetsAttributesList::ListView_OnContextMenuOpening)
						.SelectionMode(ESelectionMode::Multi)
						.HeaderRow(
							SNew(SHeaderRow)
							+ SHeaderRow::Column(ColumnId_Set)
							.DefaultLabel(LOCTEXT("SetColumnLabel", "Set"))
							.FillWidth(0.3f)
							+ SHeaderRow::Column(ColumnId_AttributeName)
							.DefaultLabel(LOCTEXT("AttributeNameColumnLabel", "Attribute Name"))
							.FillWidth(0.35f)
							+ SHeaderRow::Column(ColumnId_AttributeType)
							.DefaultLabel(LOCTEXT("AttributeTypeColumnLabel", "Attribute Type"))
							.FillWidth(0.35f)
						)
				]
		];

		BindCommands();
		RepopulateListData();
	}

	FReply SSetsAttributesList::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
	{
		if (CommandList->ProcessCommandBindings(InKeyEvent))
		{
			return FReply::Handled();
		}

		return FReply::Unhandled();
	}

	void SSetsAttributesList::Tick(const FGeometry& AllocatedGeometry, const double InCurrentTime, const float InDeltaTime)
	{
		if (bListDirty)
		{
			RepopulateListData();
			bListDirty = false;
		}

		if (!AttributeNamePendingRenaming.IsNone())
		{
			if (FListItemPtr ItemToRename = FindTreeItem(AttributeNamePendingRenaming))
			{
				if (TSharedPtr<SSetsAttributesListRow> ItemWidget = StaticCastSharedPtr<SSetsAttributesListRow>(ListView->WidgetFromItem(ItemToRename)))
				{
					ItemWidget->EnterRenamingMode();
					AttributeNamePendingRenaming = NAME_None;
				}
			}
		}
	}

	void SSetsAttributesList::RepopulateListData()
	{
		ListItems.Empty();

		if (SetBinding.IsValid())
		{
			const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

			if (SetCollection)
			{
				for (const FAbstractSkeleton_AttributeBinding& Binding : SetBinding->GetAttributeBindings())
				{
					FName SetName = SetCollection->FindSetName(Binding.SetGuid);

					FListItemPtr BindingItem = MakeShared<FListItem>(SetName, Binding);
					ListItems.Add(BindingItem);
				}
			}
		}

		ListView->RebuildList();
	}

	void SSetsAttributesList::BindCommands()
	{
		CommandList = MakeShareable(new FUICommandList);

		const Editor::FSetBindingEditorCommands& Commands = Editor::FSetBindingEditorCommands::Get();

		CommandList->MapAction(Commands.UnbindSelection,
			FExecuteAction::CreateSP(this, &SSetsAttributesList::HandleUnbindSelection),
			FCanExecuteAction::CreateSP(this, &SSetsAttributesList::CanUnbindSelection));
	
		CommandList->MapAction(FGenericCommands::Get().Rename,
			FExecuteAction::CreateSP(this, &SSetsAttributesList::HandleRenameSelection),
			FCanExecuteAction::CreateSP(this, &SSetsAttributesList::IsSelectionSingle));

		CommandList->MapAction(FGenericCommands::Get().Delete,
			FExecuteAction::CreateSP(this, &SSetsAttributesList::HandleDeleteSelection),
			FCanExecuteAction::CreateSP(this, &SSetsAttributesList::IsSelectionNonEmpty));
	}

	SSetsAttributesList::FListItem::FListItem(const FName InSetName, const FAbstractSkeleton_AttributeBinding& InBinding)
		: Binding(InBinding)
		, SetName(InSetName)
	{
	}

	TSharedRef<ITableRow> SSetsAttributesList::ListView_OnGenerateRow(FListItemPtr Item, const TSharedRef<STableViewBase>& OwnerTable)
	{
		return SNew(SSetsAttributesListRow, OwnerTable, SetBinding.Get())
			.Item(Item)
			.OnCanAcceptDrop_Lambda([](const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, FListItemPtr TargetTreeItem) -> TOptional<EItemDropZone>
				{
					TOptional<EItemDropZone> ReturnedDropZone;

					const TSharedPtr<FSetDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FSetDragDropOp>();
					if (DragDropOp.IsValid())
					{
						ReturnedDropZone = EItemDropZone::OntoItem;
					}

					return ReturnedDropZone;
				})
			.OnAcceptDrop_Lambda([this](const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, FListItemPtr TargetTreeItem) -> FReply
				{
					const TSharedPtr<FSetDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FSetDragDropOp>();

					if (DragDropOp.IsValid())
					{
						const FScopedTransaction Transaction(LOCTEXT("AddAttributeToSet", "Add Attribute to Set"));

						SetBinding->SetAttributeSet(TargetTreeItem->Binding.AttributeName, DragDropOp->Sets[0].SetGuid);

						return FReply::Handled();
					}

					return FReply::Unhandled();
				})
			.OnDragDetected_Lambda([this](const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
				{
					if (MouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
					{
						TArray<FName> SelectedAttributes;
						SelectedAttributes.Reserve(ListView->GetNumItemsSelected());

						for (const FListItemPtr& Selected : ListView->GetSelectedItems())
						{
							SelectedAttributes.Add(Selected->Binding.AttributeName);
						}

						const TSharedRef<FSetBindingEditor_AttributesDragDropOp> DragDropOp = FSetBindingEditor_AttributesDragDropOp::New(MoveTemp(SelectedAttributes));
						return FReply::Handled().BeginDragDrop(DragDropOp);
					}

					return FReply::Unhandled();
				})
			.OnAttributeTypeChanged_Lambda([this, Item](TNonNullPtr<const UScriptStruct> InNewAttributeType)
				{
					const FScopedTransaction Transaction(LOCTEXT("UpdateAttributeName", "Update Attribute Type"));

					SetBinding->SetAttributeType(Item->Binding.AttributeName, InNewAttributeType);
				});
	}

	TSharedPtr<SWidget> SSetsAttributesList::ListView_OnContextMenuOpening()
	{
		const Editor::FSetBindingEditorCommands& Commands = Editor::FSetBindingEditorCommands::Get();

		FMenuBuilder MenuBuilder(true, CommandList.ToSharedRef());

		MenuBuilder.AddMenuEntry(Commands.UnbindSelection);
		MenuBuilder.AddMenuSeparator();
		MenuBuilder.AddMenuEntry(FGenericCommands::Get().Rename);
		MenuBuilder.AddMenuEntry(FGenericCommands::Get().Delete);

		return MenuBuilder.MakeWidget();
	}

	void SSetsAttributesList::HandleAddNewAttribute()
	{
		const FScopedTransaction Transaction(LOCTEXT("AddNewAttribute", "Add New Attribute"));

		int32_t Suffix = 0;
		FName NewAttributeName = "NewAttribute0";
		while (SetBinding->ContainsAttribute(NewAttributeName))
		{
			++Suffix;
			NewAttributeName = FName(FString::Format(TEXT("NewAttribute{0}"), { Suffix }));
		}
	
		SetBinding->AddAttributeToSet(NewAttributeName, FFloatAnimationAttribute::StaticStruct(), FUAFSetGuid());

		AttributeNamePendingRenaming = NewAttributeName;
		
		FSlateApplication::Get().DismissAllMenus();
	}

	void SSetsAttributesList::HandleBindingsChanged()
	{
		bListDirty = true;
	}

	bool SSetsAttributesList::CanUnbindSelection() const
	{
		bool bIsAnySelectedAttributesBound = false;

		for (const FListItemPtr& Item : ListView->GetSelectedItems())
		{
			bIsAnySelectedAttributesBound |= !Item->SetName.IsNone();
		}
		
		return bIsAnySelectedAttributesBound;
	}

	bool SSetsAttributesList::IsSelectionNonEmpty() const
	{
		return ListView->GetNumItemsSelected() > 0;
	}

	bool SSetsAttributesList::IsSelectionSingle() const
	{
		return ListView->GetNumItemsSelected() == 1;
	}

	void SSetsAttributesList::HandleUnbindSelection()
	{
		const FScopedTransaction Transaction(LOCTEXT("UnbindSelection", "Unbind Selection"));

		for (const FListItemPtr& Selected : ListView->GetSelectedItems())
		{
			if (!Selected->SetName.IsNone())
			{
				SetBinding->RemoveAttributeFromSet(Selected->Binding.AttributeName);
			}
		}
	}

	void SSetsAttributesList::HandleRenameSelection()
	{
		check(IsSelectionSingle());

		FListItemPtr Selected = ListView->GetSelectedItems()[0];
		check(Selected);

		if (TSharedPtr<SSetsAttributesListRow> ItemWidget = StaticCastSharedPtr<SSetsAttributesListRow>(ListView->WidgetFromItem(Selected)))
		{
			ItemWidget->EnterRenamingMode();
		}
	}

	void SSetsAttributesList::HandleDeleteSelection()
	{
		const FScopedTransaction Transaction(LOCTEXT("DeleteSelection", "Delete Selection"));
						
		for (FListItemPtr& Item : ListView->GetSelectedItems())
		{
			if (!Item->SetName.IsNone())
			{
				// First the attribute is removed from the set it is bound to and placed in the 'None' set.
				// Attributes in the 'None' set are all the unbound attributes that the user has added to the list of attributes.
				ensure(SetBinding->RemoveAttributeFromSet(Item->Binding.AttributeName));
			}

			// Then removing attributes from the 'None' set actually removes them.
			ensure(SetBinding->RemoveAttributeFromSet(Item->Binding.AttributeName));
		}
	}

	TSharedRef<SWidget> SSetsAttributesList::CreateAddAttributeWidget()
	{
		FMenuBuilder MenuBuilder(true, nullptr);
		
		MenuBuilder.AddMenuEntry(
			LOCTEXT("CreateNewAttribute_Label", "Create New Attribute"),
			LOCTEXT("CreateNewAttribute_Tooltip", "Creates a new unbound attribute"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Plus"),
			FUIAction(FExecuteAction::CreateSP(this, &SSetsAttributesList::HandleAddNewAttribute)));

		FNewMenuDelegate ImportExistingAttributeDelegate = FNewMenuDelegate::CreateLambda([this](FMenuBuilder& MenuBuilder)
		{
			FNewMenuDelegate CurvePickerDelegate = FNewMenuDelegate::CreateLambda([this](FMenuBuilder& MenuBuilder)
			{
				FPersonaModule& PersonaModule = FModuleManager::LoadModuleChecked<FPersonaModule>("Persona");

				TSharedRef<SWidget> Widget = PersonaModule.CreateCurvePicker(
					SetBinding->GetSkeleton(),
					FOnCurvePicked::CreateLambda([this](const FName& InCurve)
					{
						const FScopedTransaction Transaction(LOCTEXT("AddCurvesToSet", "Add Curve To Set"));

						SetBinding->AddAttributeToSet(InCurve, FFloatAnimationAttribute::StaticStruct(), FUAFSetGuid());

						FSlateApplication::Get().DismissAllMenus();
					}));
					
				MenuBuilder.AddWidget(Widget, FText::GetEmpty(), true, false);
			});
			
			MenuBuilder.AddSubMenu(
				LOCTEXT("Curve_Label", "Curve"),
				FText::GetEmpty(),
				CurvePickerDelegate,
				false,
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "AnimGraph.Attribute.Curves.Icon"));

				FNewMenuDelegate AttributePickerDelegate = FNewMenuDelegate::CreateLambda([this](FMenuBuilder& MenuBuilder)
				{
					FPersonaModule& PersonaModule = FModuleManager::LoadModuleChecked<FPersonaModule>("Persona");

					TSharedRef<SWidget> Widget = PersonaModule.CreateAttributePicker(
						SetBinding->GetSkeleton(),
						FOnAttributesPicked::CreateLambda([this](const TConstArrayView<FAnimationAttributeIdentifier> InSelectedAttributes)
						{
							const FScopedTransaction Transaction(LOCTEXT("AddAttributeToSet", "Add Attribute to Set"));

							for (const FAnimationAttributeIdentifier& Attribute : InSelectedAttributes)
							{
								if (const UScriptStruct* const AttributeType = Attribute.GetType())
								{
									SetBinding->AddAttributeToSet(Attribute.GetName(), AttributeType, FUAFSetGuid());
								}
							}

							FSlateApplication::Get().DismissAllMenus();
						}),
						true,
						false);
								
					MenuBuilder.AddWidget(Widget, FText::GetEmpty(), true, false);
				});
			
			MenuBuilder.AddSubMenu(
				LOCTEXT("Attribute_Label", "Attribute"),
				FText::GetEmpty(),
				AttributePickerDelegate,
				false,
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "AnimGraph.Attribute.Attributes.Icon"));
		});
		
		MenuBuilder.AddSubMenu(
			LOCTEXT("ImportExistingAttribute_Label", "Import Existing Attribute"),
			LOCTEXT("ImportExistingAttribute_Tooltip", "Imports an existing unbound attribute"),
			ImportExistingAttributeDelegate,
			false,
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Import"));

		return MenuBuilder.MakeWidget();
	}

	SSetsAttributesList::FListItemPtr SSetsAttributesList::FindTreeItem(FName AttributeName) const
	{
		for (const FListItemPtr& Item : ListView->GetItems())
		{
			if (Item->Binding.AttributeName == AttributeName)
			{
				return Item;
			}
		}

		return nullptr;
	}
}

#undef LOCTEXT_NAMESPACE