// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customization/MarkingMenuSettingsEdit.h"

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CustomMenus/MarkingMenuCustomMenus.h"
#include "IMarkingMenusModule.h"
#include "MarkingMenuSettings.h"
#include "ScopedTransaction.h"
#include "Templates/Function.h"
#include "ToolMenuOwner.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectBaseUtility.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MarkingMenus::Private
{
	bool EditUserSettings(const FText& InTransactionName, TFunctionRef<void(UMarkingMenuUserSettings&)> InEdit)
	{
		UMarkingMenuUserSettings* Settings = GetMutableDefault<UMarkingMenuUserSettings>();
		if (Settings == nullptr)
		{
			return false;
		}

		TStrongObjectPtr<UMarkingMenuUserSettings> Scratch(NewObject<UMarkingMenuUserSettings>(GetTransientPackage()));
		UMarkingMenuUserSettings* ScratchSettings = Scratch.Get();
		if (ScratchSettings == nullptr)
		{
			return false;
		}

		TArray<const FProperty*> ConfigProperties;
		for (TFieldIterator<FProperty> It(UMarkingMenuUserSettings::StaticClass()); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Config))
			{
				ConfigProperties.Add(*It);
			}
		}

		for (const FProperty* Property : ConfigProperties)
		{
			Property->CopyCompleteValue_InContainer(ScratchSettings, Settings);
		}

		InEdit(*ScratchSettings);

		const bool bChanged = ConfigProperties.ContainsByPredicate([Settings, ScratchSettings](const FProperty* InProperty)
		{
			// Exported text rather than Identical_InContainer, whose string comparison ignores case.
			for (int32 ElementIndex = 0; ElementIndex < InProperty->ArrayDim; ++ElementIndex)
			{
				FString CurrentText;
				FString EditedText;
				InProperty->ExportText_InContainer(ElementIndex, CurrentText, Settings, nullptr, Settings, PPF_None);
				InProperty->ExportText_InContainer(ElementIndex, EditedText, ScratchSettings, nullptr, ScratchSettings, PPF_None);
				if (!CurrentText.Equals(EditedText, ESearchCase::CaseSensitive))
				{
					return true;
				}
			}
			return false;
		});
		if (!bChanged)
		{
			return false;
		}

		const FScopedTransaction Transaction(InTransactionName);

		// The CDO is not transactional by default, and Modify() records nothing without the flag.
		Settings->SetFlags(RF_Transactional);
		Settings->Modify();
		for (const FProperty* Property : ConfigProperties)
		{
			Property->CopyCompleteValue_InContainer(Settings, ScratchSettings);
		}
		SaveAndSyncUserSettings(*Settings);
		return true;
	}

	void SaveAndSyncUserSettings(UMarkingMenuUserSettings& InOutSettings)
	{
		InOutSettings.UpdateGlobalUserConfigFile();
		if (IMarkingMenusModule::IsAvailable())
		{
			CustomMenus::SyncCustomMenus(InOutSettings, IMarkingMenusModule::Get(), FToolMenuOwner(CustomMenus::OwnerName.Resolve()));
		}
	}

	FSimpleMulticastDelegate& OnUserSettingsChanged()
	{
		static FSimpleMulticastDelegate Delegate;
		return Delegate;
	}
}
