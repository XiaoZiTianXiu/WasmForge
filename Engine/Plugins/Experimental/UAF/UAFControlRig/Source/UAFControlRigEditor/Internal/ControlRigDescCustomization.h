// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"
#include "UObject/StructOnScope.h"

class IDetailChildrenBuilder;
class SComboButton;
class SWidget;
struct FAssetData;
struct FControlRigAssetStrongReference;

namespace UE::UAF::Editor
{
	/**
	 * FControlRigDescCustomization
	 *
	 * Details customization shared by both Control Rig descriptors.
	 *
	 * FUAFControlRigDesc and FUAFControlRigModifierDesc declare the same members and derive from
	 * different anim node bases, so there is no common type to cast the struct memory to. The
	 * customization resolves the two calls it needs from the struct type instead, once per instance.
	 * Casting to either type outright would read a wrong offset for the other.
	 */
	class FControlRigDescCustomization : public IPropertyTypeCustomization
	{
	public:
		FControlRigDescCustomization() = default;
		virtual ~FControlRigDescCustomization();

	private:
		// Shows the author a notification that a rig does not suit the descriptor, or is a rig module. The rig picker already hides
		// such a rig, so this is for a rig whose asset registry tags are out of date, and for a pasted rig
		static void SpawnRigRefusedNotification(const FControlRigAssetStrongReference& Reference);

		// IPropertyTypeCustomization interface
		virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
		virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;

		static TSharedPtr<FStructOnScope> GetControlRigDesc(const TSharedPtr<IPropertyHandle>& StructPropertyHandle);

		void OnObjectsReinstanced(const TMap<UObject*, UObject*>& OldToNewInstanceMap);

		// Rebuilds the descriptor this customization is editing. A no-op before CustomizeHeader has
		// recognized the struct type, and for a selection of several objects
		void RefreshDesc();

		// Replaces the row of the ControlRigReference member with a picker that offers only rigs of the kind
		// that the descriptor runs. The default row comes from the Control Rig plugin and cannot filter by kind.
		// Every write from the row, including paste and reset, goes through ApplyReference
		void AddControlRigPickerRow(IDetailChildrenBuilder& ChildBuilder, const TSharedRef<IPropertyHandle>& ReferenceHandle);
		TSharedRef<SWidget> MakeControlRigPickerMenu(const TSharedRef<IPropertyHandle>& ReferenceHandle);
		void SetControlRigFromAsset(const TSharedRef<IPropertyHandle>& ReferenceHandle, const FAssetData& AssetData);
		void PasteControlRig(const TSharedRef<IPropertyHandle>& ReferenceHandle);

		// Writes Reference into every descriptor that the handle edits, and refreshes each one. Refuses a rig module,
		// and a rig whose loaded kind does not suit the descriptor, because the picker filters on asset registry tags
		// that can be out of date, and a paste is not filtered at all
		void ApplyReference(const TSharedRef<IPropertyHandle>& ReferenceHandle, const FControlRigAssetStrongReference& Reference, const FText& TransactionText);

		TSharedPtr<IPropertyHandle> StructPropertyHandle;
		TSharedPtr<FStructOnScope> ScopedControlRigDesc;

		// The Control Rig descriptor type being edited, resolved in CustomizeHeader. Null before then, and when the
		// selected objects hold different descriptor types, which keeps the default row for the rig
		const UScriptStruct* ControlRigDescStruct = nullptr;

		TSharedPtr<SComboButton> ControlRigComboButton;

		// The two calls the customization makes on whichever descriptor it holds, resolved from the
		// struct type in CustomizeHeader. Null when the struct is neither Control Rig descriptor, and for a
		// selection of several objects. ApplyReference resolves its own, so it reaches every selected descriptor
		void (*RefreshFn)(void* StructMemory) = nullptr;
		void (*ConditionalRefreshFn)(void* StructMemory) = nullptr;

		FDelegateHandle OnObjectsReinstancedHandle;
	};
}
