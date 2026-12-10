// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Input/Reply.h"
#include "Layout/Visibility.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"

class IDetailLayoutBuilder;
class IPropertyHandle;
class IPropertyUtilities;
class SWidget;
struct FCreateWidgetForActionData;
struct FEdGraphSchemaAction;
struct FGraphActionListBuilderBase;

namespace UE::Subsonic::Editor
{
	class UK2Node_ExecuteSubsonicEvent;

	// Details-panel customization for UK2Node_ExecuteSubsonicEvent.
	//
	// - Replaces the default reset-to-default behavior of the
	//   InterfaceCollection property: re-runs the graph-traversal seeder
	//   (ResolveCollectionFromGraph) instead of clearing back to nullptr.
	// - In variadic mode (Interface Collection bound), surfaces:
	//     * The SelectedEvent property as a row in the panel.
	//     * One row per active parameter pin with a remove (trash) icon.
	//     * An Add Parameter combo button that opens a graph action menu
	//       listing parameters available on the selected event.
	//     * An Add All button that opts the user into every parameter at once.
	// - Always surfaces the Rebuild Node row when DiagnosePinSignature reports
	//   the node is stale (event missing, type drift, extra/missing pin). 
	class FK2Node_ExecuteSubsonicEventCustomization : public IDetailCustomization
	{
	public:
		static TSharedRef<IDetailCustomization> MakeInstance();

		// IDetailCustomization
		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

	private:
		TSharedRef<SWidget> BuildAddParameterMenu();
		TSharedRef<SWidget> BuildEventSelectorMenu();
		void CollectAddParameterActions(FGraphActionListBuilderBase& OutBuilder);
		void CollectEventActions(FGraphActionListBuilderBase& OutBuilder);
		TSharedRef<SWidget> CreateAddParameterMenuRow(FCreateWidgetForActionData* const InActionData);
		TSharedRef<SWidget> CreateEventMenuRow(FCreateWidgetForActionData* const InActionData);
		EVisibility GetAddRowVisibility() const;
		FText GetRebuildButtonTooltip() const;
		FText GetRebuildRowMessage() const;
		EVisibility GetRebuildRowVisibility() const;
		FText GetSelectedEventText() const;
		EVisibility GetVariadicRowVisibility() const;
		bool IsResetToDefaultVisible(TSharedPtr<IPropertyHandle> PropertyHandle) const;
		FReply OnAddAllParametersClicked();
		void OnAddParameterActionSelected(const TArray<TSharedPtr<FEdGraphSchemaAction>>& SelectedActions, ESelectInfo::Type SelectionType);
		void OnEventActionSelected(const TArray<TSharedPtr<FEdGraphSchemaAction>>& SelectedActions, ESelectInfo::Type SelectionType);
		FReply OnRebuildClicked();
		FReply OnRemoveParameterClicked(FName ParameterName);
		void OnResetToDefault(TSharedPtr<IPropertyHandle> PropertyHandle);

		// RequestForceRefresh (rather than RequestRefresh) rebuilds the layout
		// on next tick, which is required to materialize / remove rows when
		// ActiveParameterPinNames changes. Plain RequestRefresh only refreshes
		// values on existing widgets and leaves the row set stale.
		void RequestForceRefresh();

		// The node currently being customized. All delegates resolve the
		// underlying node through this weak handle so a stale customization
		// instance doesn't reach into a destroyed K2Node.
		TWeakObjectPtr<UK2Node_ExecuteSubsonicEvent> NodeWeak;

		// Property handle for SelectedEvent. Cached during CustomizeDetails so
		// the event-picker menu can route writes through it (firing
		// PostEditChangeProperty -> PruneInvalidActiveParameters -> ReconstructNode).
		TSharedPtr<IPropertyHandle> SelectedEventPropertyHandle;

		// Used to force-refresh the details panel after an Add/Remove operation
		// changes the visible row set.
		TWeakPtr<IPropertyUtilities> PropertyUtilitiesWeak;
	};
} // namespace UE::Subsonic::Editor
