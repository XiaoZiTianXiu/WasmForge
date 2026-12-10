// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "IDetailCustomization.h"
#include "Templates/SharedPointerFwd.h"
#include "UObject/WeakObjectPtr.h"

class FReply;
class IPropertyHandle;
class IPropertyUtilities;
class UFunction;
class UObject;

namespace UE::Text3DEditor::Customization
{
	/** Used to customize Text3D component properties in details panel */
	class FText3DEditorTextComponentDetailCustomization : public IDetailCustomization
	{
	public:
		static TSharedRef<IDetailCustomization> MakeInstance()
		{
			return MakeShared<FText3DEditorTextComponentDetailCustomization>();
		}

		//~ Begin IDetailCustomization
		virtual void CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder) override;
		//~ End IDetailCustomization

	protected:
		struct FObjectFunction
		{
			TWeakObjectPtr<UObject> Owner;
			TWeakObjectPtr<UFunction> Function;
		};

		/** Execute ufunction with that name on selected objects */
		FReply OnFunctionButtonClicked(FName InFunctionName);

		/** Function name to object ufunction mapping */
		TMap<FName, TArray<FObjectFunction>> NamedObjectFunctions;
	};
}