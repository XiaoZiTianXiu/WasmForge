// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "K2Node_ExecuteSubsonicEventCustomization.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "DragAndDrop/DecoratedDragDropOp.h"
#include "EdGraph/EdGraphSchema.h"
#include "Framework/Application/SlateApplication.h"
#include "GraphActionNode.h"
#include "IDetailDragDropHandler.h"
#include "IDetailPropertyRow.h"
#include "IPropertyUtilities.h"
#include "K2Node_ExecuteSubsonicEvent.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "SGraphActionMenu.h"
#include "Styling/AppStyle.h"
#include "SubsonicEventCollectionObjects.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "K2Node_ExecuteSubsonicEventCustomization"


namespace UE::Subsonic::Editor
{
	namespace ExecuteSubsonicEventCustomizationPrivate
	{
		// Schema action backing one row of the Add Parameter menu. Carries the
		// parameter's pin type so CreateAddParameterMenuRow can render the
		// matching colorized BP type-icon next to the row's text.
		// PerformAction is a no-op -- selection routes through
		// SGraphActionMenu::OnActionSelected to AddParameterPin on the K2 node.
		struct FAddSubsonicParameterPinAction : public FEdGraphSchemaAction
		{
			static FName StaticGetTypeId()
			{
				static const FName Type("FAddSubsonicParameterPinAction");
				return Type;
			}
			virtual FName GetTypeId() const override { return StaticGetTypeId(); }

			FName ParameterName;
			FName TypeId;
			FEdGraphPinType PinType;

			FAddSubsonicParameterPinAction() = default;

			FAddSubsonicParameterPinAction(FText InCategory, FText InMenuDesc, FText InToolTip, int32 InGrouping, FName InParameterName, FName InTypeId, FEdGraphPinType InPinType)
				: FEdGraphSchemaAction(MoveTemp(InCategory), MoveTemp(InMenuDesc), MoveTemp(InToolTip), InGrouping)
				, ParameterName(InParameterName)
				, TypeId(InTypeId)
				, PinType(MoveTemp(InPinType))
			{
			}

			virtual UEdGraphNode* PerformAction(UEdGraph* /*ParentGraph*/, UEdGraphPin* /*FromPin*/, const FVector2f& /*Location*/, bool /*bSelectNewNode*/) override
			{
				return nullptr;
			}

			virtual UEdGraphNode* PerformAction(UEdGraph* /*ParentGraph*/, TArray<UEdGraphPin*>& /*FromPins*/, const FVector2f& /*Location*/, bool /*bSelectNewNode*/) override
			{
				return nullptr;
			}
		};

		// Schema action backing one row of the Event picker menu. PerformAction
		// is a no-op -- selection routes through SGraphActionMenu::OnActionSelected
		// to a property-handle SetValueFromFormattedString on SelectedEvent.
		struct FSelectSubsonicEventAction : public FEdGraphSchemaAction
		{
			static FName StaticGetTypeId()
			{
				static const FName Type("FSelectSubsonicEventAction");
				return Type;
			}

			virtual FName GetTypeId() const override
			{
				return StaticGetTypeId();
			}

			FGameplayTag EventTag;

			FSelectSubsonicEventAction() = default;

			FSelectSubsonicEventAction(FText InCategory, FText InMenuDesc, FText InToolTip, int32 InGrouping, FGameplayTag InEventTag)
				: FEdGraphSchemaAction(MoveTemp(InCategory), MoveTemp(InMenuDesc), MoveTemp(InToolTip), InGrouping)
				, EventTag(MoveTemp(InEventTag))
			{
			}

			virtual UEdGraphNode* PerformAction(UEdGraph* /*ParentGraph*/, UEdGraphPin* /*FromPin*/, const FVector2f& /*Location*/, bool /*bSelectNewNode*/) override
			{
				return nullptr;
			}

			virtual UEdGraphNode* PerformAction(UEdGraph* /*ParentGraph*/, TArray<UEdGraphPin*>& /*FromPins*/, const FVector2f& /*Location*/, bool /*bSelectNewNode*/) override
			{
				return nullptr;
			}
		};

		// Drag-and-drop operation that carries the source parameter pin's
		// owning K2 node + the parameter name being reordered. Lives across a
		// drag session; the handler creates one in CreateDragDropOperation and
		// consumes it in AcceptDrop. Inherits FDecoratedDragDropOp so the cursor
		// shows the standard pin-name decorator while dragging.
		class FSubsonicParameterPinDragDropOp : public FDecoratedDragDropOp
		{
		public:
			DRAG_DROP_OPERATOR_TYPE(FSubsonicParameterPinDragDropOp, FDecoratedDragDropOp);

			FSubsonicParameterPinDragDropOp(UK2Node_ExecuteSubsonicEvent* InTargetNode, FName InParameterName)
				: TargetNode(InTargetNode)
				, ParameterName(InParameterName)
			{
				MouseCursor = EMouseCursor::GrabHandClosed;
			}

			void Init()
			{
				SetValidTarget(false);
				SetupDefaults();
				Construct();
			}

			void SetValidTarget(bool bIsValidTarget)
			{
				FFormatNamedArguments Args;
				Args.Add(TEXT("Name"), FText::FromName(ParameterName));
				if (bIsValidTarget)
				{
					CurrentHoverText = FText::Format(LOCTEXT("MoveParameterHere", "Move '{Name}' Here"), Args);
					CurrentIconBrush = FAppStyle::Get().GetBrush("Graph.ConnectorFeedback.OK");
				}
				else
				{
					CurrentHoverText = FText::Format(LOCTEXT("CannotMoveParameterHere", "Cannot Move '{Name}' Here"), Args);
					CurrentIconBrush = FAppStyle::Get().GetBrush("Graph.ConnectorFeedback.Error");
				}
			}

			UK2Node_ExecuteSubsonicEvent* GetTargetNode() const { return TargetNode; }
			FName GetParameterName() const { return ParameterName; }

		private:
			UK2Node_ExecuteSubsonicEvent* TargetNode = nullptr;
			FName ParameterName;
		};

		// Drag-and-drop handler for a single per-parameter pin row. Both source
		// (the user grabs the auto-rendered handle widget) and target (drop
		// above/below another active row to reorder). Mirrors the engine pattern
		// in FBlueprintGraphArgumentDragDropHandler -- same drop-zone math, same
		// "ComputeNewIndex" rule for shifting indices when moving down the list.
		class FSubsonicParameterPinDragDropHandler : public IDetailDragDropHandler
		{
		public:
			FSubsonicParameterPinDragDropHandler(TWeakObjectPtr<UK2Node_ExecuteSubsonicEvent> InNodeWeak, FName InParameterName, TWeakPtr<IPropertyUtilities> InPropertyUtilitiesWeak)
				: NodeWeak(InNodeWeak)
				, ParameterName(InParameterName)
				, PropertyUtilitiesWeak(InPropertyUtilitiesWeak)
			{
			}

			virtual TSharedPtr<FDragDropOperation> CreateDragDropOperation() const override
			{
				UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get();
				TSharedPtr<FSubsonicParameterPinDragDropOp> DragOp = MakeShared<FSubsonicParameterPinDragDropOp>(Node, ParameterName);
				DragOp->Init();
				return DragOp;
			}

			// Resolves the index a dropped row should land at given the row it was
			// dropped onto and the drop zone (Above / Below). The downshift on
			// move-down compensates for the source's own removal from the array.
			static int32 ComputeNewIndex(int32 OriginalIndex, int32 OntoIndex, EItemDropZone DropZone)
			{
				int32 NewIndex = OntoIndex;
				if (DropZone == EItemDropZone::BelowItem)
				{
					++NewIndex;
				}
				if (OriginalIndex < NewIndex)
				{
					--NewIndex;
				}
				return FMath::Max(0, NewIndex);
			}

			virtual bool AcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone) const override
			{
				const TSharedPtr<FSubsonicParameterPinDragDropOp> DragOp = DragDropEvent.GetOperationAs<FSubsonicParameterPinDragDropOp>();
				UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get();
				if (!DragOp.IsValid() || !Node || DragOp->GetTargetNode() != Node)
				{
					return false;
				}

				const FName SourceName = DragOp->GetParameterName();
				const int32 OriginalIndex = Node->ActiveParameterPinNames.IndexOfByKey(SourceName);
				const int32 OntoIndex = Node->ActiveParameterPinNames.IndexOfByKey(ParameterName);
				if (OriginalIndex == INDEX_NONE || OntoIndex == INDEX_NONE)
				{
					return false;
				}

				const int32 NewIndex = ComputeNewIndex(OriginalIndex, OntoIndex, DropZone);
				if (NewIndex == OriginalIndex || NewIndex < 0 || NewIndex >= Node->ActiveParameterPinNames.Num())
				{
					return false;
				}

				const FScopedTransaction Transaction(LOCTEXT("ReorderParameterPin", "Reorder Subsonic Parameter Pin"));
				Node->MoveParameterPin(SourceName, NewIndex - OriginalIndex);

				// Force-rebuild the layout so the per-parameter rows pick up the
				// new ActiveParameterPinNames order. Without this, the node's
				// pins reorder but the Details panel rows stay stale until the
				// node is reselected.
				if (TSharedPtr<IPropertyUtilities> Utils = PropertyUtilitiesWeak.Pin())
				{
					Utils->RequestForceRefresh();
				}
				return true;
			}

			virtual TOptional<EItemDropZone> CanAcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone) const override
			{
				const TSharedPtr<FSubsonicParameterPinDragDropOp> DragOp = DragDropEvent.GetOperationAs<FSubsonicParameterPinDragDropOp>();
				UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get();
				if (!DragOp.IsValid() || !Node || DragOp->GetTargetNode() != Node)
				{
					return TOptional<EItemDropZone>();
				}

				// OntoItem isn't meaningful for a reorder -- collapse to AboveItem
				// so the indicator picks one of the two valid zones.
				const EItemDropZone Resolved = (DropZone == EItemDropZone::BelowItem) ? EItemDropZone::BelowItem : EItemDropZone::AboveItem;

				const int32 OriginalIndex = Node->ActiveParameterPinNames.IndexOfByKey(DragOp->GetParameterName());
				const int32 OntoIndex = Node->ActiveParameterPinNames.IndexOfByKey(ParameterName);
				if (OriginalIndex == INDEX_NONE || OntoIndex == INDEX_NONE)
				{
					return TOptional<EItemDropZone>();
				}

				const int32 NewIndex = ComputeNewIndex(OriginalIndex, OntoIndex, Resolved);
				if (NewIndex == OriginalIndex || NewIndex < 0 || NewIndex >= Node->ActiveParameterPinNames.Num())
				{
					return TOptional<EItemDropZone>();
				}

				DragOp->SetValidTarget(true);
				return Resolved;
			}

			// Auto-render the standard drag-handle grip widget on the row's left
			// edge -- same UX as TArray UPROPERTY rows.
			virtual bool UseHandleWidget() const override { return true; }

		private:
			TWeakObjectPtr<UK2Node_ExecuteSubsonicEvent> NodeWeak;
			FName ParameterName;
			TWeakPtr<IPropertyUtilities> PropertyUtilitiesWeak;
		};
	} // namespace ExecuteSubsonicEventCustomizationPrivate

	TSharedRef<IDetailCustomization> FK2Node_ExecuteSubsonicEventCustomization::MakeInstance()
	{
		return MakeShared<FK2Node_ExecuteSubsonicEventCustomization>();
	}

	void FK2Node_ExecuteSubsonicEventCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
	{
#if WITH_EDITORONLY_DATA
		TArray<TWeakObjectPtr<UObject>> SelectedObjects;
		DetailBuilder.GetObjectsBeingCustomized(SelectedObjects);
		if (SelectedObjects.Num() == 1)
		{
			NodeWeak = Cast<UK2Node_ExecuteSubsonicEvent>(SelectedObjects[0].Get());
		}

		// Multi-select would mean the reset-to-default re-run wouldn't know
		// which node to source from. Fall back to the default behavior in
		// that case by not installing the override.
		if (!NodeWeak.IsValid())
		{
			return;
		}

		PropertyUtilitiesWeak = DetailBuilder.GetPropertyUtilities();

		const TSharedRef<IPropertyHandle> InterfaceCollectionHandle = DetailBuilder.GetProperty(
			GET_MEMBER_NAME_CHECKED(UK2Node_ExecuteSubsonicEvent, InterfaceCollection));
		SelectedEventPropertyHandle = DetailBuilder.GetProperty(
			GET_MEMBER_NAME_CHECKED(UK2Node_ExecuteSubsonicEvent, SelectedEvent));

		IDetailCategoryBuilder& Category = DetailBuilder.EditCategory(TEXT("Subsonic"));
		Category.AddProperty(InterfaceCollectionHandle)
			.OverrideResetToDefault(FResetToDefaultOverride::Create(
				FIsResetToDefaultVisible::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::IsResetToDefaultVisible),
				FResetToDefaultHandler::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::OnResetToDefault)));

		// Event property -- only meaningful in variadic mode. The default
		// FGameplayTag picker would show the entire tag tree; swap in an
		// SComboButton-driven picker filtered to events defined on the
		// bound Interface Collection.
		Category.AddProperty(SelectedEventPropertyHandle.ToSharedRef())
			.Visibility(TAttribute<EVisibility>::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::GetVariadicRowVisibility))
			.CustomWidget()
			.NameContent()
			[
				SelectedEventPropertyHandle->CreatePropertyNameWidget()
			]
			.ValueContent()
			.MinDesiredWidth(220.f)
			[
				SNew(SComboButton)
				.ToolTipText(LOCTEXT("EventPickerTooltip", "Pick an event defined on the bound Interface Collection."))
				.OnGetMenuContent(this, &FK2Node_ExecuteSubsonicEventCustomization::BuildEventSelectorMenu)
				.ButtonContent()
				[
					SNew(STextBlock)
					.Text_Lambda([this]() { return GetSelectedEventText(); })
					.Font(IDetailLayoutBuilder::GetDetailFont())
				]
			];

		// Add / Add All row -- always above the active-pin rows. Hidden when
		// no candidate parameters remain (everything's already a pin) or when
		// the node is in the unresolved layout.
		Category.AddCustomRow(LOCTEXT("AddParameterRowFilter", "Add Parameter Pin"))
			.Visibility(TAttribute<EVisibility>::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::GetAddRowVisibility))
			.NameContent()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("AddParameterRowName", "Add Parameter Pin"))
				.Font(IDetailLayoutBuilder::GetDetailFont())
			]
			.ValueContent()
			.MinDesiredWidth(220.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(0, 0, 4, 0)
				[
					SNew(SComboButton)
					.ToolTipText(LOCTEXT("AddParameterComboTooltip", "Pick a parameter from the selected event to expose as a pin on this node."))
					.OnGetMenuContent(this, &FK2Node_ExecuteSubsonicEventCustomization::BuildAddParameterMenu)
					.ButtonContent()
					[
						SNew(STextBlock)
						.Text(LOCTEXT("AddParameterComboLabel", "Add..."))
						.Font(IDetailLayoutBuilder::GetDetailFont())
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.ToolTipText(LOCTEXT("AddAllTooltip", "Add a pin for every parameter on the selected event."))
					.OnClicked(FOnClicked::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::OnAddAllParametersClicked))
					[
						SNew(STextBlock)
						.Text(LOCTEXT("AddAllLabel", "Add All"))
						.Font(IDetailLayoutBuilder::GetDetailFont())
					]
				]
			];

		// One row per currently-active parameter pin. Each row is both a drag
		// source and drop target (DragDropHandler below). UseHandleWidget()
		// auto-renders the standard grip widget on the row's left edge --
		// same UX as TArray UPROPERTY rows. The trash button stays on the
		// right for removal.
		if (const UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get())
		{
			using namespace ExecuteSubsonicEventCustomizationPrivate;

			const int32 NumActive = Node->ActiveParameterPinNames.Num();
			for (int32 Index = 0; Index < NumActive; ++Index)
			{
				const FName ParamName = Node->ActiveParameterPinNames[Index];

				Category.AddCustomRow(FText::FromName(ParamName))
					.Visibility(TAttribute<EVisibility>::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::GetVariadicRowVisibility))
					.DragDropHandler(MakeShared<FSubsonicParameterPinDragDropHandler>(NodeWeak, ParamName, PropertyUtilitiesWeak))
					.NameContent()
					[
						SNew(STextBlock)
						.Text(FText::FromName(ParamName))
						.Font(IDetailLayoutBuilder::GetDetailFont())
					]
					.ValueContent()
					.HAlign(HAlign_Left)
					[
						SNew(SBox)
						[
							SNew(SButton)
							.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
							.HAlign(HAlign_Left)
							.VAlign(VAlign_Center)
							.ToolTipText(FText::Format(LOCTEXT("RemoveParameterPinTooltipFmt", "Remove the '{0}' parameter pin from this node."), FText::FromName(ParamName)))
							.OnClicked(FOnClicked::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::OnRemoveParameterClicked, ParamName))
							[
								SNew(SImage)
								.Image(FAppStyle::GetBrush(TEXT("Icons.Delete")))
								.ColorAndOpacity(FSlateColor::UseForeground())
							]
						]
					];
			}
		}

		// Rebuild Node row -- visibility is gated on DiagnosePinSignature so
		// the row only appears when the per-parameter pins no longer match
		// the selected event (event removed from the Collection, parameter
		// added/removed/renamed, or parameter type changed).
		Category.AddCustomRow(LOCTEXT("RebuildRowFilter", "Rebuild Node"))
			.Visibility(TAttribute<EVisibility>::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::GetRebuildRowVisibility))
			.NameContent()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0, 0, 4, 0)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.Warning"))
				]
				+ SHorizontalBox::Slot()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text_Lambda([this]() { return GetRebuildRowMessage(); })
					.ToolTipText_Lambda([this]() { return GetRebuildRowMessage(); })
					.Font(IDetailLayoutBuilder::GetDetailFont())
					.AutoWrapText(true)
				]
			]
			.ValueContent()
			[
				SNew(SButton)
				.ToolTipText_Lambda([this]() { return GetRebuildButtonTooltip(); })
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.OnClicked(FOnClicked::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::OnRebuildClicked))
				[
					SNew(STextBlock)
					.Text(LOCTEXT("RebuildButtonLabel", "Rebuild Node"))
					.Font(IDetailLayoutBuilder::GetDetailFont())
				]
			];
#endif // WITH_EDITORONLY_DATA
	}

	TSharedRef<SWidget> FK2Node_ExecuteSubsonicEventCustomization::BuildEventSelectorMenu()
	{
		// Filters the gameplay tag picker down to public events defined on the
		// bound Interface Collection -- no other tags appear.
		return SNew(SBox)
			.WidthOverride(280.f)
			.HeightOverride(360.f)
			[
				SNew(SGraphActionMenu)
				.AutoExpandActionMenu(true)
				.OnActionSelected(SGraphActionMenu::FOnActionSelected::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::OnEventActionSelected))
				.OnCollectAllActions(SGraphActionMenu::FOnCollectAllActions::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::CollectEventActions))
				.OnCreateWidgetForAction(SGraphActionMenu::FOnCreateWidgetForAction::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::CreateEventMenuRow))
			];
	}

	void FK2Node_ExecuteSubsonicEventCustomization::CollectEventActions(FGraphActionListBuilderBase& OutBuilder)
	{
#if WITH_EDITORONLY_DATA
		using namespace ExecuteSubsonicEventCustomizationPrivate;

		const UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get();
		if (!Node)
		{
			return;
		}

		const TArray<FSubsonicEventSignature> Events = Node->GetResolvedEvents();
		for (const FSubsonicEventSignature& EventSig : Events)
		{
			const FText MenuDesc = FText::FromName(EventSig.DisplayName);
			const FText ToolTip = FText::Format(
				LOCTEXT("EventActionTooltipFmt", "Select event '{0}'."),
				FText::FromName(EventSig.EventTag.GetTagName()));

			TSharedPtr<FSelectSubsonicEventAction> Action = MakeShared<FSelectSubsonicEventAction>(
				/*Category*/ FText::GetEmpty(),
				/*MenuDesc*/ MenuDesc,
				/*ToolTip*/  ToolTip,
				/*Grouping*/ 0,
				EventSig.EventTag);

			OutBuilder.AddAction(StaticCastSharedPtr<FEdGraphSchemaAction>(Action));
		}
#endif // WITH_EDITORONLY_DATA
	}

	TSharedRef<SWidget> FK2Node_ExecuteSubsonicEventCustomization::CreateEventMenuRow(FCreateWidgetForActionData* const InActionData)
	{
		check(InActionData);
		const TSharedPtr<FEdGraphSchemaAction>& Action = InActionData->Action;

		return SNew(SHorizontalBox)
			.ToolTipText(Action.IsValid() ? Action->GetTooltipDescription() : FText::GetEmpty())
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(Action.IsValid() ? Action->GetMenuDescription() : FText::GetEmpty())
				.HighlightText(InActionData->HighlightText)
			];
	}

	TSharedRef<SWidget> FK2Node_ExecuteSubsonicEventCustomization::BuildAddParameterMenu()
	{
		// Build a SGraphActionMenu seeded with one FAddSubsonicParameterPinAction
		// per parameter on the selected event that the user has not already
		// added. Selection routes through OnAddParameterActionSelected.
		return SNew(SBox)
			.WidthOverride(280.f)
			.HeightOverride(360.f)
			[
				SNew(SGraphActionMenu)
				.AutoExpandActionMenu(true)
				.OnActionSelected(SGraphActionMenu::FOnActionSelected::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::OnAddParameterActionSelected))
				.OnCollectAllActions(SGraphActionMenu::FOnCollectAllActions::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::CollectAddParameterActions))
				.OnCreateWidgetForAction(SGraphActionMenu::FOnCreateWidgetForAction::CreateSP(this, &FK2Node_ExecuteSubsonicEventCustomization::CreateAddParameterMenuRow))
			];
	}

	void FK2Node_ExecuteSubsonicEventCustomization::CollectAddParameterActions(FGraphActionListBuilderBase& OutBuilder)
	{
#if WITH_EDITORONLY_DATA
		using namespace ExecuteSubsonicEventCustomizationPrivate;

		const UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get();
		if (!Node)
		{
			return;
		}

		const TArray<FSubsonicParameterSignature> Candidates = Node->GetSelectableParameterSignatures();
		for (const FSubsonicParameterSignature& Sig : Candidates)
		{
			const FText MenuDesc = FText::FromName(Sig.Name);
			const FText TypeText = Sig.TypeId.IsNone() ? FText::GetEmpty() : FText::FromName(Sig.TypeId);
			const FText ToolTip = TypeText.IsEmpty()
				? FText::Format(LOCTEXT("AddParameterActionTooltipFmt", "Expose parameter '{0}' as a pin on this node."), MenuDesc)
				: FText::Format(LOCTEXT("AddParameterActionTooltipTypedFmt", "Expose parameter '{0}' ({1}) as a pin on this node."), MenuDesc, TypeText);

			TSharedPtr<FAddSubsonicParameterPinAction> Action = MakeShared<FAddSubsonicParameterPinAction>(
				/*Category*/ FText::GetEmpty(),
				/*MenuDesc*/ MenuDesc,
				/*ToolTip*/  ToolTip,
				/*Grouping*/ 0,
				Sig.Name,
				Sig.TypeId,
				Sig.PinType);

			OutBuilder.AddAction(StaticCastSharedPtr<FEdGraphSchemaAction>(Action));
		}
#endif // WITH_EDITORONLY_DATA
	}

	TSharedRef<SWidget> FK2Node_ExecuteSubsonicEventCustomization::CreateAddParameterMenuRow(FCreateWidgetForActionData* const InActionData)
	{
		using namespace ExecuteSubsonicEventCustomizationPrivate;

		check(InActionData);
		const TSharedPtr<FEdGraphSchemaAction>& Action = InActionData->Action;

		// Render the colorized BP type icon for parameter rows. The same brush
		// + color pair that FBlueprintEditor uses for variable rows so the
		// dropdown matches the look of standard Blueprint type chips.
		const FSlateBrush* TypeIconBrush = nullptr;
		FSlateColor TypeIconColor = FSlateColor::UseForeground();
		if (Action.IsValid() && Action->GetTypeId() == FAddSubsonicParameterPinAction::StaticGetTypeId())
		{
			const FAddSubsonicParameterPinAction& Add = *static_cast<FAddSubsonicParameterPinAction*>(Action.Get());
			const UEdGraphSchema_K2* K2Schema = GetDefault<UEdGraphSchema_K2>();
			TypeIconBrush = FBlueprintEditorUtils::GetIconFromPin(Add.PinType);
			TypeIconColor = FSlateColor(K2Schema->GetPinTypeColor(Add.PinType));
		}

		return SNew(SHorizontalBox)
			.ToolTipText(Action.IsValid() ? Action->GetTooltipDescription() : FText::GetEmpty())
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0, 0, 6, 0)
			[
				SNew(SImage)
				.Visibility(TypeIconBrush ? EVisibility::Visible : EVisibility::Hidden)
				.Image(TypeIconBrush)
				.ColorAndOpacity(TypeIconColor)
				.DesiredSizeOverride(FVector2D(16.0f, 16.0f))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(Action.IsValid() ? Action->GetMenuDescription() : FText::GetEmpty())
				.HighlightText(InActionData->HighlightText)
			];
	}

	FText FK2Node_ExecuteSubsonicEventCustomization::GetRebuildButtonTooltip() const
	{
#if WITH_EDITORONLY_DATA
		if (const UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get())
		{
			const FPinSignatureDiagnostic Diagnosis = Node->DiagnosePinSignature();
			if (Diagnosis.bIsStale)
			{
				return FText::Format(
					LOCTEXT("RebuildButtonTooltipFmt",
						"{0}\n\nClick to reconstruct the node and regenerate its pins from the current Interface Collection."),
					Diagnosis.Reason);
			}
		}
#endif // WITH_EDITORONLY_DATA
		return LOCTEXT("RebuildButtonTooltipDefault",
			"Reconstruct the node and regenerate its pins from the current Interface Collection.");
	}

	FText FK2Node_ExecuteSubsonicEventCustomization::GetRebuildRowMessage() const
	{
#if WITH_EDITORONLY_DATA
		if (const UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get())
		{
			const FPinSignatureDiagnostic Diagnosis = Node->DiagnosePinSignature();
			if (Diagnosis.bIsStale)
			{
				return Diagnosis.Reason;
			}
		}
#endif // WITH_EDITORONLY_DATA

		return FText::GetEmpty();
	}

	EVisibility FK2Node_ExecuteSubsonicEventCustomization::GetAddRowVisibility() const
	{
#if WITH_EDITORONLY_DATA
		if (const UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get())
		{
			if (Node->InterfaceCollection == nullptr || !Node->SelectedEvent.IsValid())
			{
				return EVisibility::Collapsed;
			}
			// Hide once every available parameter has been opted in -- nothing
			// left for the user to add.
			if (Node->GetSelectableParameterSignatures().IsEmpty())
			{
				return EVisibility::Collapsed;
			}
			return EVisibility::Visible;
		}
#endif // WITH_EDITORONLY_DATA

		return EVisibility::Collapsed;
	}

	EVisibility FK2Node_ExecuteSubsonicEventCustomization::GetRebuildRowVisibility() const
	{
#if WITH_EDITORONLY_DATA
		if (const UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get())
		{
			return Node->DiagnosePinSignature().bIsStale ? EVisibility::Visible : EVisibility::Collapsed;
		}
#endif // WITH_EDITORONLY_DATA
		return EVisibility::Collapsed;
	}

	FText FK2Node_ExecuteSubsonicEventCustomization::GetSelectedEventText() const
	{
#if WITH_EDITORONLY_DATA
		if (const UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get())
		{
			if (Node->SelectedEvent.IsValid())
			{
				// Show the tag's leaf segment ("Play" for "Subsonic.Event.Play")
				// to match GetNodeTitle and the dropdown's row text.
				const FString FullPath = Node->SelectedEvent.GetTagName().ToString();
				int32 LastDot = INDEX_NONE;
				FullPath.FindLastChar(TEXT('.'), LastDot);
				const FString Leaf = (LastDot != INDEX_NONE) ? FullPath.Mid(LastDot + 1) : FullPath;
				return FText::FromString(Leaf);
			}
		}
#endif // WITH_EDITORONLY_DATA

		return LOCTEXT("EventPickerEmpty", "Select Event...");
	}

	EVisibility FK2Node_ExecuteSubsonicEventCustomization::GetVariadicRowVisibility() const
	{
#if WITH_EDITORONLY_DATA
		if (const UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get())
		{
			return Node->InterfaceCollection != nullptr ? EVisibility::Visible : EVisibility::Collapsed;
		}
#endif // WITH_EDITORONLY_DATA

		return EVisibility::Collapsed;
	}

	bool FK2Node_ExecuteSubsonicEventCustomization::IsResetToDefaultVisible(TSharedPtr<IPropertyHandle> /*PropertyHandle*/) const
	{
#if WITH_EDITORONLY_DATA
		if (const UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get())
		{
			// Show the reset arrow whenever the graph-derived candidate differs
			// from the current property value -- including the case where the
			// graph yields nullptr but the user has manually set a value (the
			// arrow then re-derives back to nullptr).
			const USubsonicEventCollection* Traced = Node->ResolveCollectionFromGraph();
			return Traced != Node->InterfaceCollection;
		}
#endif // WITH_EDITORONLY_DATA

		return false;
	}

	FReply FK2Node_ExecuteSubsonicEventCustomization::OnAddAllParametersClicked()
	{
#if WITH_EDITORONLY_DATA
		if (UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get())
		{
			Node->AddAllParameterPins();
			RequestForceRefresh();
		}
#endif // WITH_EDITORONLY_DATA

		return FReply::Handled();
	}

	void FK2Node_ExecuteSubsonicEventCustomization::OnEventActionSelected(const TArray<TSharedPtr<FEdGraphSchemaAction>>& SelectedActions, ESelectInfo::Type SelectionType)
	{
#if WITH_EDITORONLY_DATA
		using namespace ExecuteSubsonicEventCustomizationPrivate;

		if (SelectionType != ESelectInfo::OnMouseClick && SelectionType != ESelectInfo::OnKeyPress)
		{
			return;
		}

		for (const TSharedPtr<FEdGraphSchemaAction>& Action : SelectedActions)
		{
			if (!Action.IsValid() || Action->GetTypeId() != FSelectSubsonicEventAction::StaticGetTypeId())
			{
				continue;
			}
			const FSelectSubsonicEventAction& SelectAction = *static_cast<FSelectSubsonicEventAction*>(Action.Get());

			if (SelectedEventPropertyHandle.IsValid())
			{
				// Route the new tag through the property handle so undo/redo
				// records the change and PostEditChangeProperty fires
				// (PruneInvalidActiveParameters + ReconstructNode).
				const FString Formatted = FString::Printf(TEXT("(TagName=\"%s\")"), *SelectAction.EventTag.GetTagName().ToString());
				SelectedEventPropertyHandle->SetValueFromFormattedString(Formatted);
			}
			break;
		}

		FSlateApplication::Get().DismissAllMenus();
		RequestForceRefresh();
#endif // WITH_EDITORONLY_DATA
	}

	void FK2Node_ExecuteSubsonicEventCustomization::OnAddParameterActionSelected(const TArray<TSharedPtr<FEdGraphSchemaAction>>& SelectedActions, ESelectInfo::Type SelectionType)
	{
#if WITH_EDITORONLY_DATA
		using namespace ExecuteSubsonicEventCustomizationPrivate;

		if (SelectionType != ESelectInfo::OnMouseClick && SelectionType != ESelectInfo::OnKeyPress)
		{
			return;
		}

		UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get();
		if (!Node)
		{
			return;
		}

		for (const TSharedPtr<FEdGraphSchemaAction>& Action : SelectedActions)
		{
			if (!Action.IsValid() || Action->GetTypeId() != FAddSubsonicParameterPinAction::StaticGetTypeId())
			{
				continue;
			}
			const FAddSubsonicParameterPinAction& AddAction = *static_cast<FAddSubsonicParameterPinAction*>(Action.Get());
			Node->AddParameterPin(AddAction.ParameterName);
		}

		FSlateApplication::Get().DismissAllMenus();
		RequestForceRefresh();
#endif // WITH_EDITORONLY_DATA
	}

	FReply FK2Node_ExecuteSubsonicEventCustomization::OnRebuildClicked()
	{
#if WITH_EDITORONLY_DATA
		if (UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get())
		{
			if (const UEdGraphSchema* Schema = Node->GetSchema())
			{
				const FScopedTransaction Transaction(LOCTEXT("RebuildExecuteSubsonicEventNode", "Rebuild Subsonic Event Node"));
				Node->RebuildNode();
				RequestForceRefresh();
			}
		}
#endif // WITH_EDITORONLY_DATA

		return FReply::Handled();
	}

	FReply FK2Node_ExecuteSubsonicEventCustomization::OnRemoveParameterClicked(FName ParameterName)
	{
#if WITH_EDITORONLY_DATA
		if (UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get())
		{
			FText EventName;
			if (SelectedEventPropertyHandle.IsValid())
			{
				SelectedEventPropertyHandle->GetValueAsDisplayText(EventName);
			}

			const FScopedTransaction Transaction(FText::Format(LOCTEXT("RemoveExecuteSubsonicEventParameter_Format",
				"Remove Event '{0}' Parameter '{1}'"),
				EventName,
				FText::FromName(ParameterName)
			));
			Node->RemoveParameterPin(ParameterName);
			RequestForceRefresh();
		}
#endif // WITH_EDITORONLY_DATA

		return FReply::Handled();
	}

	void FK2Node_ExecuteSubsonicEventCustomization::OnResetToDefault(TSharedPtr<IPropertyHandle> PropertyHandle)
	{
#if WITH_EDITORONLY_DATA
		const UK2Node_ExecuteSubsonicEvent* Node = NodeWeak.Get();
		if (!Node || !PropertyHandle.IsValid())
		{
			return;
		}

		const USubsonicEventCollection* Traced = Node->ResolveCollectionFromGraph();

		// Route through the property handle so undo/redo records the change
		// and PostEditChangeProperty fires, which in turn calls ReconstructNode.
		PropertyHandle->SetValue(const_cast<USubsonicEventCollection*>(Traced));
#endif // WITH_EDITORONLY_DATA
	}

	void FK2Node_ExecuteSubsonicEventCustomization::RequestForceRefresh()
	{
		if (TSharedPtr<IPropertyUtilities> Utils = PropertyUtilitiesWeak.Pin())
		{
			Utils->RequestForceRefresh();
		}
	}
} // namespace UE::Subsonic::Editor

#undef LOCTEXT_NAMESPACE
