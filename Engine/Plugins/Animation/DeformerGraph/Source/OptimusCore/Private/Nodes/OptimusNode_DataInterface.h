// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IOptimusComponentBindingProvider.h"
#include "IOptimusDataInterfaceProvider.h"
#include "IOptimusPinMutabilityDefiner.h"
#include "IOptimusPropertyPinProvider.h"
#include "OptimusComputeDataInterface.h"
#include "OptimusComponentSource.h"

#include "OptimusNode.h"
#include "Templates/SubclassOf.h"

#include "OptimusNode_DataInterface.generated.h"

/**
 * 
 */
UCLASS(Hidden)
class UOptimusNode_DataInterface :
	public UOptimusNode,
	public IOptimusDataInterfaceProvider,
	public IOptimusComponentBindingProvider,
	public IOptimusPinMutabilityDefiner,
	public IOptimusPropertyPinProvider
{
	GENERATED_BODY()

public:
	UOptimusNode_DataInterface();

	virtual void SetDataInterfaceClass(TSubclassOf<UOptimusComputeDataInterface> InDataInterfaceClass);
	bool IsComponentSourceCompatible(const UOptimusComponentSource* InComponentSource) const;
	
	// -- UOptimusNode overrides
	FName GetNodeCategory() const override 
	{
		return CategoryName::DataInterfaces;
	}
	void InitializeTransientData() override;
	void RecreatePinsFromPinDefinitions() override;
	void RenamePinFromPinDefinition(FName InOld, FName InNew) override;
	void UpdateDisplayNameFromDataInterface() override;
	
	// -- UObject overrides
	void Serialize(FArchive& Ar) override;

	// -- IOptimusDataInterfaceProvider implementations
	UOptimusComputeDataInterface *GetDataInterface(UObject *InOuter) const override;
	int32 GetDataFunctionIndexFromPin(const UOptimusNodePin* InPin) const override;
	
	// -- IOptimusDataInterfaceProvider & IOptimusComponentBindingProvider
	UOptimusComponentSourceBinding* GetComponentBinding(const FOptimusPinTraversalContext& InContext) const override;

	// -- IOptimusPinMutabilityDefiner
	EOptimusPinMutability GetOutputPinMutability(const UOptimusNodePin* InPin) const override;

	// -- IOptimusPropertyPinProvider
	TArray<UOptimusNodePin*> GetPropertyPins() const override;
protected:
	// -- UOptimusNode overrides
	void ConstructNode() override;
	FText GetDisplayName() const override;
	bool ValidateConnection(const UOptimusNodePin& InThisNodesPin, const UOptimusNodePin& InOtherNodesPin, FString* OutReason) const override;
	TOptional<FText> ValidateForCompile(const FOptimusPinTraversalContext& InContext) const override;
	void PostLoadNodeSpecificData() override;
	void OnDataTypeChanged(FName InTypeName) override;
	FText GetTooltipText() const override;

	void ExportState(FArchive& Ar) const override;
	void ImportState(FArchive& Ar) override;

	// -- UObject overrides
	void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
	
private:
	/**
	 * Creates the pins of the data interface's shader functions: an output pin per read function, an input pin per write function.
	 * @param InDataInterface The data interface whose pin definitions give the pins.
	 * @param bSupportUndo Create the pins as an undoable edit, rather than directly (e.g. while loading).
	 * @param bOnlyMissing Only create the pins the node does not have (e.g. after loading a node saved before the data interface
	 *                     gained them), each where a new node has it.
	 */
	void CreateShaderPinsFromDataInterface(const UOptimusComputeDataInterface *InDataInterface, bool bSupportUndo, bool bOnlyMissing = false);

	/**
	 * Creates the pin a pin definition describes, typed from the shader function it reads or writes.
	 * @param InDefinition The pin definition, from the data interface.
	 * @param InReadFunctionMap The data interface's read functions by name: one makes an output pin.
	 * @param InWriteFunctionMap The data interface's write functions by name: one makes an input pin.
	 * @param bSupportUndo Create the pin as an undoable edit, rather than directly (e.g. while loading).
	 * @param InBeforePin The pin to create the new pin before, null to add it after the others.
	 */
	void CreatePinFromDefinition(
		const FOptimusCDIPinDefinition &InDefinition,
		const TMap<FString, const FShaderFunctionDefinition *>& InReadFunctionMap,
		const TMap<FString, const FShaderFunctionDefinition *>& InWriteFunctionMap,
		bool bSupportUndo,
		UOptimusNodePin* InBeforePin = nullptr
		);

	/**
	 * Creates an input pin per property the data interface exposes, before the shader pins.
	 * @param InDataInterface The data interface whose property pin definitions give the pins.
	 * @param bSupportUndo Create the pins as an undoable edit, rather than directly (e.g. while loading).
	 * @param bOnlyMissing Only create the pins the node does not have, after the property pins it has.
	 */
	void CreatePropertyPinsFromDataInterface(const UOptimusComputeDataInterface *InDataInterface, bool bSupportUndo, bool bOnlyMissing = false);
	void CreateComponentPin();

	/** Allows the node to initialize all the pins display names from the definitions */
	virtual void InitializePinsDisplayName() override;

protected:
	friend class UOptimusDeformer;
	friend class UOptimusNodeGraph;

	/** Accessor for the deformer object to connect this node automatically on backcomp and to unlink it as well
	 *  if a component binding changes the source type.
	 */
	UOptimusNodePin* GetComponentPin() const;
	
	// The class of the data interface that this node represents. We call the CDO
	// to interrogate display names and pin definitions. This may change in the future once
	// data interfaces get tied closer to the objects they proxy.
	UPROPERTY()
	TObjectPtr<UClass> DataInterfaceClass;

	// Editable copy of the DataInterface for storing properties that will customize behavior on on the data interface.
	UPROPERTY(VisibleAnywhere, Instanced, Category=DataInterface)
	TObjectPtr<UOptimusComputeDataInterface> DataInterfaceData;
};
