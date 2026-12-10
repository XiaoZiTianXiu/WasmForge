// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "GenericPlatform/GenericPlatform.h"
#include "Templates/SharedPointer.h"
#include "UObject/ScriptInterface.h"

class IControlRigBaseEditor;
class IRigVMEditorAssetInterface;
class UModularRig;
class URigHierarchy;
struct FRigConnectorElement;
struct FRigElementKey;
struct FRigModuleInstance;
struct FSlateBrush;

namespace UE::ControlRigEditor
{
	class FModularRigHierarchyViewModel;

	/** Flags for different warnings */
	enum class EModularRigHierarchyElementWarningFlags : uint16
	{
		/** There is no warning for this element */
		NoWarning = 0x00,

		/**
		 * The module exists in the model but is not instantiated.
		 * This can occur when the Rig Module Asset can no longer be found.
		 */
		NoModuleInstance = 0x01 << 0,

		/** The module cannot be found in the modular rig model */
		NotInModularRigModel = 0x01 << 1,

		/** The module is flagged as invalid in asset variant tags */
		MarkedAsInvalid = 0x01 << 2,

		/** The module is not connected */
		NotConnected = 0x01 << 3,

		/** Not enough connections given the array size rule */
		ExceedsMinArraySizeRule = 0x01 << 4,

		/** Too many connections given the array size rule */
		ExceedsMaxArraySizeRule = 0x01 << 5,

		/** Ambiguous array size rules */
		MultipleArraySizeRules = 0x01 << 6
	};
	ENUM_CLASS_FLAGS(EModularRigHierarchyElementWarningFlags);

	/** Component to create consistent warnings for a Modular Rig Hierarchy Tree Element */
	class FModularRigHierarchyElementWarning
		: FNoncopyable
	{	
		/** Prevents from public construction, use TryCreate instead */
		struct FPrivateToken { explicit FPrivateToken() = default; };

	public:
		/** Tries to create a warning, returns nullptr if there is no warning for this data */
		static TSharedPtr<FModularRigHierarchyElementWarning> TryCreate(
			const TSharedRef<IControlRigBaseEditor> InControlRigEditor,
			const FName& InModuleName,
			const FRigElementKey& InConnectorKey);

		const FText& GetTooltip() const { return Tooltip; }

		const FSlateBrush* GetBrush() const { return Brush; }

		FModularRigHierarchyElementWarning(	
			FModularRigHierarchyElementWarning::FPrivateToken,
			const UModularRig& ModularRig,
			const URigHierarchy& Hierarchy, 
			const FName& ModuleName,
			const FRigElementKey& ConnectorKey);

	private:
		/** Initializes all members */
		void Initialize(
			const UModularRig& ModularRig,
			const FRigModuleInstance* Module,
			const FRigConnectorElement* Connector);

		/** Adds flags resulting from the array size rule if any is present */
		void AddFlagsFromArraySizeRule(const FRigConnectorElement& Connector);

		/** Updates the tooltip text member */
		void UpdateTooltipText(
			const UModularRig& ModularRig,
			const FName& ModuleName,
			const FRigModuleInstance* Module);

		/** Inits the brush member */
		void UpdateBrush();

		/** Returns the Rig VM Asset of the Module the warning relates to */
		const TScriptInterface<const IRigVMEditorAssetInterface> GetModuleRigVMAsset(const FRigModuleInstance* Module);

		/** Warnings flags */
		EModularRigHierarchyElementWarningFlags Flags = EModularRigHierarchyElementWarningFlags::NoWarning;

		/** If set, the min allowed array size */
		TOptional<int32> MinArraySize;

		/** If set, the max allowed array size */
		TOptional<int32> MaxArraySize;

		/** The tooltip text for this warning */
		FText Tooltip;

		/** The actual icon brush, can be the CustomIconBrush or a common slate brush */
		const FSlateBrush* Brush = nullptr;		

		/** The current targets of the connector of this element */
		TArray<FRigElementKey> CurrentTargets;
	};
}
