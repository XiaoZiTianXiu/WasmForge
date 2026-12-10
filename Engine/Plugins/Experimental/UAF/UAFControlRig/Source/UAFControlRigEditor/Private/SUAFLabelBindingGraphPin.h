// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SGraphPin.h"
#include "UAF/AbstractSkeleton/LabelReference.h"

class UEdGraphPin;
class URigVMPin;

class SUAFLabelBindingGraphPin : public SGraphPin
{
public:
	SLATE_BEGIN_ARGS(SUAFLabelBindingGraphPin)
		: _LabelRequiredType(nullptr)
	{}
		// The attribute type this binding's labels must resolve to. Nullptr means the picker applies no type filter.
		SLATE_ARGUMENT(const UScriptStruct*, LabelRequiredType)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj);

protected:
	//~ Begin SGraphPin Interface
	virtual TSharedRef<SWidget> GetDefaultValueWidget() override;
	//~ End SGraphPin Interface

private:
	// The concrete FUAFLabelBinding struct backing this pin, or nullptr.
	const UScriptStruct* GetBindingStruct() const;

	// Imports the pin's stored binding value over InBindingMemory, which must be an instance of GetBindingStruct().
	void ImportStoredBinding(uint8* InBindingMemory) const;

	// The label reference currently stored in the pin's binding value. Cached against the value it was parsed from.
	FUAFLabelReference GetLabelReference() const;

	// Writes the picked label into the binding's LabelReference through the RigVM controller (transacted).
	void OnLabelSelectionChanged(const FUAFLabelReference& InLabelReference);

	URigVMPin* ModelPin = nullptr;

	const UScriptStruct* LabelRequiredType = nullptr;

	mutable const UScriptStruct* CachedBindingStruct = nullptr;
	mutable FString CachedDefaultValue;
	mutable FUAFLabelReference CachedLabelReference;
};
