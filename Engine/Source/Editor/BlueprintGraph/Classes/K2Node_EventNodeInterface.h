// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "UObject/Class.h"
#include "K2Node_EventNodeInterface.generated.h"

struct FEdGraphSchemaAction;

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UK2Node_EventNodeInterface : public UInterface
{
	GENERATED_BODY()
};

class IK2Node_EventNodeInterface
{
	GENERATED_BODY()

public:
	virtual TSharedPtr<FEdGraphSchemaAction> GetEventNodeAction(const FText& ActionCategory) = 0;

	/**
	 * The family prefix this node kind's reference identity starts with, asked of the class default object. It is one word (no '|',
	 * '.', '/' or whitespace, and not a reference verb or owner word) followed by '|' and then a value ("Key|"), or the bare word for a
	 * node that has no value ("InputTouch"), and it is unique across node classes. Override it together with GetReferenceIdentity and
	 * InitializeFromReferenceIdentity and BlueprintEditorLibrary's node references name and create this node: GetNodeReference reads it
	 * back as "entry <identity>" and CreateEntryPoint creates it. The default leaves the node unnameable. A family with an invalid or
	 * clashing prefix is excluded with a warning, and an engine entry node with no identity fails the BlueprintEditorLibrary
	 * completeness spec.
	 */
	virtual FString GetReferenceFamily() const { return FString(); }

	/** This node's identity, starting with GetReferenceFamily() (for example "Key|Ctrl+F5"); empty when unconfigured. */
	virtual FString GetReferenceIdentity() const { return FString(); }

	/** Configures a newly spawned node from an identity GetReferenceIdentity would produce; false with OutError when it can't. */
	virtual bool InitializeFromReferenceIdentity(const FString& Identity, FString& OutError)
	{
		const UObject* Node = Cast<UObject>(this);
		OutError = FString::Printf(TEXT("%s has no reference identity."), Node ? *Node->GetClass()->GetName() : TEXT("This node"));
		return false;
	}

	/**
	 * The identity two spellings of the same node share (for example an asset's package and object paths); defaults to Identity.
	 * Returns an empty string with OutError set when Identity names nothing this node kind can hold.
	 */
	virtual FString CanonicalizeReferenceIdentity(const FString& Identity, FString& OutError) const { return Identity; }
};
