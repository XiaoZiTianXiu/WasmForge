// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Templates/SharedPointer.h"

class IDetailLayoutBuilder;

namespace UE::ControlRigEditor
{
class FConstraintsDetailsViewModel;

/**
 * Flattens a constraint's details so that every editable property is displayed under a single
 * "Constraint Options" category, instead of the per-property categories (Offset, Axis Filter, ...)
 * declared on UTickableTransformConstraint and its subclasses.
 *
 * The category title reflects what the details view is doing: configuring creation defaults, editing
 * a single selected constraint, or editing several of the same type.
 *
 * This is registered as an instanced layout on a specific IDetailsView so it only affects that view,
 * leaving the engine class metadata - and any other panel that displays constraints - untouched.
 */
class FFlattenedConstraintDetailCustomization : public IDetailCustomization
{
public:

	explicit FFlattenedConstraintDetailCustomization(const TSharedRef<FConstraintsDetailsViewModel>& InDetailsViewModel);

	static TSharedRef<IDetailCustomization> MakeInstance(TSharedRef<FConstraintsDetailsViewModel> InDetailsViewModel);

	//~ Begin IDetailCustomization Interface
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	//~ End IDetailCustomization Interface

private:

	/** Knows whether the view is editing selected constraints or configuring creation defaults. */
	TSharedRef<FConstraintsDetailsViewModel> DetailsViewModel;
};
}