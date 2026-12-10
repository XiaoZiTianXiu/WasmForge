// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Constraint.h"
#include "IDetailCustomNodeBuilder.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class FDetailWidgetRow;
class IPropertyHandle;
class SWidget;

namespace UE::ControlRigEditor
{
/**
 * Replaces the default enum drop-down for an ETransformConstraintType property with a single row of icon
 * buttons (one per constraint type), behaving like radio buttons. The icons are the same brushes used to
 * represent each constraint type elsewhere in the constraints UI (see FConstraintInfo::GetBrush).
 *
 * This is a node builder so it can be added to a category by an IDetailCustomization, while still driving
 * the underlying property handle (so edits go through the normal change-notification path).
 */
class FConstraintTypeNodeBuilder : public IDetailCustomNodeBuilder, public TSharedFromThis<FConstraintTypeNodeBuilder>
{
public:

	/** InResetColumnWidget, when set, is placed in the row's reset-to-default (right-most) column, replacing the default reset affordance. */
	explicit FConstraintTypeNodeBuilder(TSharedPtr<IPropertyHandle> InTypeHandle);

	//~ Begin IDetailCustomNodeBuilder Interface
	virtual void GenerateHeaderRowContent(FDetailWidgetRow& WidgetRow) override;
	virtual FName GetName() const override;
	virtual TSharedPtr<IPropertyHandle> GetPropertyHandle() const override { return TypeHandle; }
	//~ End IDetailCustomNodeBuilder Interface

private:

	/** Reads the constraint type currently stored in the property. */
	ETransformConstraintType GetActiveType() const;

	/** Writes the picked constraint type back into the property (with proper change notification). */
	void OnTypeChanged(ETransformConstraintType InType);

	/** Handle to the ETransformConstraintType property being customized. */
	TSharedPtr<IPropertyHandle> TypeHandle;
};
}