// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "EdGraph/EdGraphNodeUtils.h"
#include "GameplayTagContainer.h"
#include "K2Node.h"
#include "StructUtils/PropertyBag.h"
#include "SubsonicEventCollectionObjects.h"
#include "UObject/WeakObjectPtr.h"

#include "K2Node_ExecuteSubsonicEvent.generated.h"

class FBlueprintActionDatabaseRegistrar;
class FCompilerResultsLog;
class FKismetCompilerContext;
class UEdGraph;
class UEdGraphPin;

namespace UE::Subsonic::Editor
{
	// Shape information for a single public parameter of a Subsonic event.
	// Returned by UK2Node_ExecuteSubsonicEvent::GetResolvedEvents so the node,
	// its pin factory, and its validation pass can all read the same data
	// without leaking property-bag / collection internals.
	struct FSubsonicParameterSignature
	{
		FName Name;
		// Human-readable type identifier (e.g. "float", "FVector") for UI and diagnostics.
		FName TypeId;
		FEdGraphPinType PinType;
		// Authored default value in pin-DefaultValue format. Empty when the event has
		// no authored default; the pin then takes the schema's type-default.
		FString DefaultValueString;
	};

	// Shape information for a single public event on a Subsonic event collection.
	struct FSubsonicEventSignature
	{
		FGameplayTag EventTag;
		// Leaf name of the tag for dropdown display (e.g. "Play" for "Subsonic.Event.Play").
		FName DisplayName;
		TArray<FSubsonicParameterSignature> Parameters;
	};

	// Result of UK2Node_ExecuteSubsonicEvent::DiagnosePinSignature. Reason text
	// is suitable for both the compiler log and the Rebuild button tooltip.
	struct FPinSignatureDiagnostic
	{
		bool bIsStale = false;
		FText Reason;
	};

	// Custom K2Node that replaces direct Blueprint calls to
	// USubsonicEventCollectionExecutor::ExecuteEvent with a UX that surfaces
	// the bound Collection's public events as a dropdown and reshapes into
	// strongly-typed per-parameter pins for the selected event.
	//
	// Two operational modes, driven by the InterfaceCollection property:
	// - InterfaceCollection set: the Event pin becomes a filtered Name dropdown
	//   and the node synthesizes one pin per public event-level parameter.
	// - InterfaceCollection null: the Event pin falls back to a plain
	//   FGameplayTag picker and a single FSubsonicParameterStore input pin is
	//   exposed for arbitrary runtime overrides.
	//
	// The property is seeded automatically when the node is first placed by
	// tracing back from the Target pin to find a Collection literal upstream
	// (see ResolveCollectionFromGraph). After placement the property is owned
	// by the user; clearing it forces the unresolved layout and picking any
	// asset forces the variadic layout from that Collection.
	UCLASS()
	class UK2Node_ExecuteSubsonicEvent : public UK2Node
	{
		GENERATED_BODY()

	public:
		UK2Node_ExecuteSubsonicEvent();

#if WITH_EDITORONLY_DATA
		// Collection that drives the variadic Event/parameter UI interface. When
		// null, node provides pin out for unresolved event name and parameter store.
		UPROPERTY(EditAnywhere, Category = "Subsonic", meta = (DisplayName = "Interface Collection"))
		TObjectPtr<USubsonicEventCollection> InterfaceCollection;

		// In variadic mode (InterfaceCollection set), the selected event tag.
		// Replaces the runtime Event pin used by the unresolved layout; cycles
		// through events on the bound Interface Collection. Display row in the
		// Details panel is gated on variadic mode by the customization.
		UPROPERTY(EditAnywhere, Category = "Subsonic", meta = (DisplayName = "Event"))
		FGameplayTag SelectedEvent;

		// Names of parameters the user has opted into as per-parameter pins.
		// Empty by default -- the Details panel exposes Add / Add All / Remove
		// affordances. Default-valued pins are NOT auto-emitted to avoid the
		// runtime cost of layering equal defaults over the executor's parameter
		// store on every call. Order is preserved, defining pin order on the
		// node.
		UPROPERTY()
		TArray<FName> ActiveParameterPinNames;
#endif // WITH_EDITORONLY_DATA

		//~ Begin UEdGraphNode Interface
		virtual void AllocateDefaultPins() override;
		virtual void AutowireNewNode(UEdGraphPin* FromPin) override;
		virtual void ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph) override;
		virtual FSlateIcon GetIconAndTint(FLinearColor& OutColor) const override;
		virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
		virtual FText GetTooltipText() const override;
		virtual void PostPlacedNewNode() override;
		//~ End UEdGraphNode Interface

		//~ Begin UObject Interface
		virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
		//~ End UObject Interface

		//~ Begin UK2Node Interface
		virtual void EarlyValidation(FCompilerResultsLog& MessageLog) const override;
		virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const override;
		virtual FText GetMenuCategory() const override;
		virtual bool IsNodeSafeToIgnore() const override { return true; }
		virtual void PreloadRequiredAssets() override;
		virtual void ReallocatePinsDuringReconstruction(TArray<UEdGraphPin*>& OldPins) override;
		virtual bool ShouldShowNodeProperties() const override { return true; }
		//~ End UK2Node Interface

		// Returns the public events + parameter signatures for the Collection
		// currently bound to the InterfaceCollection property. Returns an empty
		// array when the property is null.
		TArray<FSubsonicEventSignature> GetResolvedEvents() const;

		// Pin accessors.
		UEdGraphPin* GetTargetPin() const;
		UEdGraphPin* GetEventPin() const;
		UEdGraphPin* GetParametersOverridePin() const;
		UEdGraphPin* GetSucceededPin() const;
		UEdGraphPin* GetFailedPin() const;

		// Adds a per-parameter pin for ParameterName if it is a valid parameter
		// on the currently selected event of the bound Interface Collection
		// and not already active. Reconstructs the node so the pin is
		// materialized immediately. No-op outside variadic mode.
		void AddParameterPin(FName ParameterName);

		// Adds per-parameter pins for every parameter on the currently selected
		// event that is not already active. Reconstructs the node. No-op when
		// no Interface Collection is bound or no event is selected.
		void AddAllParameterPins();

		// Removes the per-parameter pin matching ParameterName from
		// ActiveParameterPinNames and reconstructs the node. No-op if the
		// parameter is not currently active.
		void RemoveParameterPin(FName ParameterName);

		// Shifts the active parameter pin matching ParameterName by Delta
		// positions in ActiveParameterPinNames (negative -> up the list,
		// positive -> down). Clamps to array bounds; no-op if the parameter
		// isn't active or the move wouldn't change order. Reconstructs the
		// node so the pin order on the graph node mirrors the list.
		void MoveParameterPin(FName ParameterName, int32 Delta);

		// Drops entries from ActiveParameterPinNames that are no longer valid
		// parameters on the currently selected event. Public so the Details
		// customization's Rebuild Node action can prune stale entries before
		// reconstructing -- ReconstructNode alone leaves the list intact and
		// the customization keeps rendering ghost rows for removed params.
		void PruneInvalidActiveParameters();

		// Single entry point for the Details-panel "Rebuild Node" action.
		// Runs the full refresh sequence -- Modify (undo capture) ->
		// PruneInvalidActiveParameters (drop stale opt-ins) -> title cache
		// invalidation -> ReconstructNode -> MarkBlueprintAsModified -- so
		// the graph node visualization, pin shape, and Details rows all
		// converge on the current Interface Collection / SelectedEvent.
		void RebuildNode();

		// Compares the node's per-parameter pin shape against the parameter
		// signature of the currently selected event on the bound Interface
		// Collection. Returns bIsStale=true (and a Reason) for divergences the
		// user can fix by clicking Rebuild Node: selected event missing, an
		// active parameter no longer on the event, or a pin type that differs
		// from the parameter's. Missing pins for opted-in-but-not-yet-realised
		// parameters also count as stale (typically a transient reconstruct
		// state). Returns bIsStale=false in the unresolved layout or when no
		// event is selected.
		FPinSignatureDiagnostic DiagnosePinSignature() const;

		// Returns the parameter signatures on the currently selected event
		// that the user has not yet added as per-parameter pins. Used to
		// populate the Add Pin selector in the Details panel customization.
		TArray<FSubsonicParameterSignature> GetSelectableParameterSignatures() const;

		// Traces back from the Target pin through reroute / variable-get/set /
		// CreateExecutorBP nodes to find the upstream Collection literal.
		// Returns nullptr when nothing can be resolved. Used to seed the
		// InterfaceCollection property at placement and by the details-panel
		// Reset-to-Default override.
		const USubsonicEventCollection* ResolveCollectionFromGraph() const;

	private:
		// Pin-array-parameterized resolution used both for live Pins and for
		// the OldPins snapshot taken during reconstruction. The live Pins
		// array is empty at the start of ReallocatePinsDuringReconstruction,
		// which is when AllocateDefaultPins needs to know the Collection in
		// order to synthesize per-parameter pins.
		const USubsonicEventCollection* ResolveCollectionFromPins(const TArray<UEdGraphPin*>& SearchPins) const;

		// Recursive resolvers for the Collection-side trace (the `Collection`
		// input pin of a CreateExecutorBP call). Follow through reroute nodes,
		// variable getters (read BP-class default), and variable setter
		// passthroughs. `Depth` guards against pathological cycles.
		const USubsonicEventCollection* ResolveCollectionFromInputPin(const UEdGraphPin* InputPin, int32 Depth) const;
		const USubsonicEventCollection* ResolveCollectionFromOutputPin(const UEdGraphPin* OutputPin, int32 Depth) const;

		// Recursive resolvers for the Target-side trace (the Executor pin on
		// this node). Symmetric to the Collection-side: follow through reroute
		// nodes, variable setter passthroughs, and variable getters (locating
		// the matching Set node(s) in the same graph and recursing on the
		// assigned value). Terminates when a CreateExecutorBP CallFunction is
		// reached, at which point the resolution hands off to
		// ResolveCollectionFromInputPin via the `Collection` input pin.
		const USubsonicEventCollection* ResolveCollectionFromExecutorInputPin(const UEdGraphPin* InputPin, int32 Depth) const;
		const USubsonicEventCollection* ResolveCollectionFromExecutorOutputPin(const UEdGraphPin* OutputPin, int32 Depth) const;

		// Returns true when InterfaceCollection is set.
		bool IsCollectionResolved() const;

		// Synthesizes one typed pin per parameter in ActiveParameterPinNames
		// that is still a valid parameter on the selected event of the bound
		// Interface Collection. Skips entries that no longer map to a valid
		// parameter (those surface via DiagnosePinSignature so the user can
		// rebuild). Called from AllocateDefaultPins.
		void CreateParameterPins();

		FNodeTextCache CachedNodeTitle;
	};
} // namespace UE::Subsonic::Editor
