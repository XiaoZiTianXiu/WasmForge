// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Input/Reply.h"
#include "IPropertyTypeCustomization.h"
#include "Templates/SharedPointer.h"

class IPropertyUtilities;
class SWidget;

namespace UE::Subsonic::Editor
{
	class FGeneratorSourceContextCustomization : public IPropertyTypeCustomization
	{
	public:
		static TSharedRef<IPropertyTypeCustomization> MakeInstance();

		// IPropertyTypeCustomization
		virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& Utils) override;

		virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& Utils) override;

		// Reset-to-default callbacks exposed so the node builder can wire them onto each row.
		// SanitizedBagName is the bag's property identifier (FPropertyBagPropertyDesc::Name)
		// and matches the key in FGeneratorSourceParameterStore::GetParameterInfo().
		bool IsResetToDefaultVisible(TSharedPtr<IPropertyHandle> PropertyHandle, FName SanitizedBagName);
		void OnResetToDefault(TSharedPtr<IPropertyHandle> PropertyHandle, FName SanitizedBagName);

		// Trash-icon callback exposed so the node builder can wire it onto each row.
		FReply OnRemoveParameterClicked(FName SanitizedBagName);

	private:
		// Builds the "Set Parameter" drop-down menu, organised by group
		TSharedRef<SWidget> BuildSetParameterMenu();

		// Returns true when at least one candidate parameter is not yet added. The Default group
		// is always present, so this is false only when every available parameter has been added.
		bool CanSetParameter();

		// Invokes FGeneratorSourceContext::Rebuild on every struct instance the
		// customization is editing, refreshing the sibling SourceParameters store.
		void OnSoundChanged();

		// Opts into a new parameter, snapshotting its current default value.
		void OnSetParameter(FName ParamName);

		TSharedPtr<IPropertyHandle> StructPropertyHandle;
		TSharedPtr<IPropertyHandle> SoundHandle;
		TSharedPtr<IPropertyHandle> SourceParametersHandle;
		TWeakPtr<IPropertyUtilities> PropertyUtilitiesWeak;
	};
} // namespace UE::Subsonic::Editor