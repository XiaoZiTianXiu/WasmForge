// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigLevelEditorSpacePickerModel.h"

class FControlRigEditMode;
class ISequencer;
struct FRigControlElement;

namespace UE::ControlRigEditor
{
	/** Model for the floating space picker in the level editor. */
	class FRigLevelEditorFloatingSpacePickerModel
		: public FRigLevelEditorSpacePickerModel
	{
	protected:
		//~ Begin FRigSpacePickerModelBase interface
		virtual IRigSpacePickerAddSpacesInterface* GetAddSpacesInterface() override { return nullptr; }						// Disabled
		virtual IRigSpacePickerDeleteSpacesInterface* GetDeleteSpacesInterface() override { return nullptr; }				// Disabled
		virtual IRigSpacePickerMoveSpacesInterface* GetMoveSpacesInterface() override { return nullptr; }					// Disabled
		virtual IRigSpacePickerCompensateKeysInterface* GetCompensateKeysInterface() override { return nullptr; }			// Disabled
		virtual IRigSpacePickerSupportsBakeDialogInterface* GetSupportsBakeDialogInterface() override { return nullptr; }	// Disabled
		//~ End FRigSpacePickerModelBase interface
	};
}
