// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Constraint.h"
#include "Constrainable.h"
#include "ConstrainableArray.h"
#include "UObject/Object.h"
#include "Editor/Constraints/ConstraintCreationOptions.h"
#include "Editor/Constraints/Data/EConstraintSelectionAutoMode.h"
#include "ConstraintCreationMainOptionsObject.generated.h"

USTRUCT()
struct FControlRig_ConstraintCreationMainOptions
{
	GENERATED_BODY()
	
	/** The constraint's children (the constrained objects). */
	UPROPERTY(EditAnywhere, Category=Options)
	FControlRig_ConstrainableArray Child;

	/** The constraint's parent (the object the child is constrained to). */
	UPROPERTY(EditAnywhere, Category=Options)
	FControlRig_Constrainable Parent;

	/* Creation options related to sequencer. */
	UPROPERTY(EditAnywhere, Category=Options, meta=(ShowOnlyInnerProperties))
	FSequencerCreationOptions SequencerOptions;
	
	/** The type of constraint to create. Displayed as a row of icon buttons via FConstraintCreationOptionsCustomization. */
	UPROPERTY(EditAnywhere, Category=Options)
	ETransformConstraintType Type = ETransformConstraintType::Parent;
};

UCLASS()
class UControlRig_ConstraintCreationMainOptionsObject : public UObject
{
	GENERATED_BODY()
public:

	/** Property name of the Options member, for detail customizations (Options itself is private). */
	static FName GetOptionsPropertyName();

	/** Read-only access; mutate through the setters so the parent/child invariant and notifications stay centralized. */
	const FControlRig_ConstraintCreationMainOptions& GetOptions() const { return Options; }

	/** Sets the parent, removing it from the children so an object is never both parent and child. */
	void SetParent(FControlRig_Constrainable InParent);
	/** Sets the children; clears the parent if it now appears among them. */
	void SetChildren(TArray<FControlRig_Constrainable> InChildren);
	/** Sets both at once; clears the parent if it appears among the children. */
	void SetChildrenAndParent(TArray<FControlRig_Constrainable> InChildren, FControlRig_Constrainable InParent);

	FSimpleMulticastDelegate& OnConstraintTypeEdited() { return OnConstraintTypeEditedDelegate; }

	/** Broadcast when the constraint's children (Child) have been edited. */
	FSimpleMulticastDelegate& OnChildrenChanged() { return OnChildrenChangedDelegate; }
	/** Broadcast when the constraint's parent (Parent) has been edited. */
	FSimpleMulticastDelegate& OnParentChanged() { return OnParentChangedDelegate; }

	//~ Begin UObject Interface
	virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostEditChangeChainProperty(struct FPropertyChangedChainEvent& PropertyChangedEvent) override;
	//~ End UObject Interface

private:

	UPROPERTY(EditAnywhere, Category = "Create Constraint", meta=(ShowOnlyInnerProperties))
	FControlRig_ConstraintCreationMainOptions Options;

	FSimpleMulticastDelegate OnConstraintTypeEditedDelegate;

	FSimpleMulticastDelegate OnChildrenChangedDelegate;
	FSimpleMulticastDelegate OnParentChangedDelegate;
};