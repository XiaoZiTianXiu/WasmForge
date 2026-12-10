// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFControlRigKind.h"

#include "AssetRegistry/AssetData.h"
#include "ControlRigAssetReference.h"
#include "ControlRigRuntimeAsset.h"
#include "HAL/IConsoleManager.h"
#include "ModularRig.h"
#include "Rigs/FKControlRig.h"
#include "Rigs/RigModuleDefines.h"
#include "Units/Execution/RigUnit_InverseExecution.h"

#if WITH_EDITOR
#include "UAF/AnimNodes/UAFControlRigModifierNode.h"
#include "UAF/AnimNodes/UAFControlRigNode.h"
#endif

namespace UE::UAF::ControlRig
{
	namespace Private
	{
		// The rig's event list, refreshed from the compiled rig on every save and declared AssetRegistrySearchable. The
		// record that decides
		static const TCHAR* SupportedEventNamesTag = TEXT("SupportedEventNames");

		// Computed from the event list on save, but only since recently. A rig saved before then holds the default
		// false, and the registry still tags that false, so this is read only when the event list is missing
		static const TCHAR* SupportsInversionTag = TEXT("bSupportsInversion");

		// The EControlRigType of the rig, exported by name and AssetRegistrySearchable on every Control Rig asset class
		static const TCHAR* ControlRigTypeTag = TEXT("ControlRigType");

		// Off by default: the kind is a proxy, and many rigs modify the incoming pose without a Backwards Solve event
		static bool bEnforceRigKind = false;

		// Set by FScopedRigKindEnforcement, and read before the console variable
		static TOptional<bool> EnforceRigKindOverride;
		static FAutoConsoleVariableRef CVar_EnforceRigKind(TEXT("UAF.ControlRig.EnforceRigKind"), bEnforceRigKind,
			TEXT("Whether the kind of a Control Rig (whether it has a Backwards Solve event) limits the anim nodes and slots that it may go in, picks the node when a rig replaces the rig of a Control Rig node, and is checked when a graph compiles. Off by default"));

		// A rig saved before the event was renamed carries this in place of
		// FRigUnit_InverseExecution::EventName. A loaded rig never does, because the remap runs on load
		static const TCHAR* LegacyBackwardsSolveEventName = TEXT("Inverse");

		// Whether EventNames holds a Backwards Solve entry, under either the current or the legacy name.
		// The tag exports one comma separated string, and an entry can carry decoration around the name,
		// so each entry is tested as a substring. This mirrors the Sequencer bake filter
		static bool HasBackwardsSolveEvent(const FString& EventNames)
		{
			const FString CurrentName = FRigUnit_InverseExecution::EventName.ToString();

			TArray<FString> Names;
			EventNames.ParseIntoArray(Names, TEXT(","), true);

			for (const FString& Name : Names)
			{
				if (Name.Contains(CurrentName) || Name.Contains(LegacyBackwardsSolveEventName))
				{
					return true;
				}
			}

			return false;
		}

		static EUAFControlRigKind ToKind(bool bSupportsBackwardsSolve)
		{
			return bSupportsBackwardsSolve ? EUAFControlRigKind::Modifier : EUAFControlRigKind::Generator;
		}

		// Whether a modular rig has a module with a Backwards Solve event. A loaded modular rig can hold an empty event
		// list: it rebuilds the list from its modules when it compiles, and a compile during its load can run before the
		// modules report any event. The modules themselves stay correct. They load with the rig, so this resolves them
		static bool ModulesHaveBackwardsSolveEvent(const FControlRigAssetStrongReference& Reference)
		{
			const FModularRigModel* Model = nullptr;
			if (const UClass* RigClass = Reference.GetBlueprintClass())
			{
				if (const UModularRig* ClassDefaultObject = Cast<UModularRig>(RigClass->GetDefaultObject()))
				{
					Model = &ClassDefaultObject->GetModularRigModel();
				}
			}
			else if (UControlRigRuntimeAsset* Asset = Reference.GetControlRigAsset())
			{
				Model = &Asset->GetModularRigModel();
			}

			return Model != nullptr && Model->GetSupportedEvents().Contains(FRigUnit_InverseExecution::EventName);
		}
	}

	EUAFControlRigKind GetControlRigKind(const FControlRigAssetStrongReference& Reference)
	{
		if (!Reference.IsValid())
		{
			return EUAFControlRigKind::Generator;
		}

		// A FK rig drives its controls from the incoming pose without declaring a Backwards Solve event,
		// so the event test alone would report it as a Generator. Sequencer special cases it the same way
		if (Reference.GetRigClass() == UFKControlRig::StaticClass())
		{
			return EUAFControlRigKind::Modifier;
		}

		// A loaded rig reports the events of the compiled rig, so only the current name can appear
		if (Reference.GetSupportedEvents().Contains(FRigUnit_InverseExecution::EventName))
		{
			return EUAFControlRigKind::Modifier;
		}

		return Private::ToKind(Reference.IsModularRig() && Private::ModulesHaveBackwardsSolveEvent(Reference));
	}

	TOptional<EUAFControlRigKind> GetControlRigKind(const FAssetData& AssetData)
	{
		const FAssetDataTagMapSharedView::FFindTagResult EventNames = AssetData.TagsAndValues.FindTag(Private::SupportedEventNamesTag);
		if (EventNames.IsSet())
		{
			return Private::ToKind(Private::HasBackwardsSolveEvent(EventNames.GetValue()));
		}

		const FAssetDataTagMapSharedView::FFindTagResult SupportsInversion = AssetData.TagsAndValues.FindTag(Private::SupportsInversionTag);
		if (SupportsInversion.IsSet())
		{
			return Private::ToKind(SupportsInversion.GetValue().ToBool());
		}

		return TOptional<EUAFControlRigKind>();
	}

	bool IsRigModule(const FAssetData& AssetData)
	{
		const FAssetDataTagMapSharedView::FFindTagResult ControlRigType = AssetData.TagsAndValues.FindTag(Private::ControlRigTypeTag);
		if (!ControlRigType.IsSet())
		{
			return false;
		}

		return StaticEnum<EControlRigType>()->GetValueByNameString(ControlRigType.GetValue()) == static_cast<int64>(EControlRigType::RigModule);
	}

	bool IsRigKindEnforced()
	{
		return Private::EnforceRigKindOverride.Get(Private::bEnforceRigKind);
	}

	FScopedRigKindEnforcement::FScopedRigKindEnforcement(bool bEnforce)
		: PreviousOverride(Private::EnforceRigKindOverride)
	{
		Private::EnforceRigKindOverride = bEnforce;
	}

	FScopedRigKindEnforcement::~FScopedRigKindEnforcement()
	{
		Private::EnforceRigKindOverride = PreviousOverride;
	}

#if WITH_EDITOR
	bool CanPlaceRig(TOptional<EUAFControlRigKind> Kind, bool bAllowModifiers)
	{
		return bAllowModifiers || !IsRigKindEnforced() || Kind.Get(EUAFControlRigKind::Generator) == EUAFControlRigKind::Generator;
	}

	bool DoesRigSuitDesc(TOptional<EUAFControlRigKind> Kind, const UScriptStruct* DescStruct)
	{
		if (!IsRigKindEnforced())
		{
			return true;
		}

		const EUAFControlRigKind ResolvedKind = Kind.Get(EUAFControlRigKind::Generator);

		if (DescStruct == FUAFControlRigDesc::StaticStruct())
		{
			return ResolvedKind == EUAFControlRigKind::Generator;
		}

		if (DescStruct == FUAFControlRigModifierDesc::StaticStruct())
		{
			return ResolvedKind == EUAFControlRigKind::Modifier;
		}

		return true;
	}
#endif
}
