// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularRigHierarchyElementWarning.h"

#include "ControlRig.h"
#include "Editor/ControlRigEditor.h"
#include "Editor/Hierarchy/Models/ModularRigHierarchyTreeElement.h"
#include "Editor/Hierarchy/Models/ModularRigHierarchyViewModel.h"
#include "Editor/RigVMEditor.h"
#include "Rigs/RigConnectionRules.h"
#include "ModularRig.h"

#define LOCTEXT_NAMESPACE "ModularRigHierarchyElementWarning"

namespace UE::ControlRigEditor
{
	TSharedPtr<FModularRigHierarchyElementWarning> FModularRigHierarchyElementWarning::TryCreate(
		const TSharedRef<IControlRigBaseEditor> InControlRigEditor,
		const FName& InModuleName,
		const FRigElementKey& InConnectorKey)
	{
		const UModularRig* ModularRig = Cast<UModularRig>(InControlRigEditor->GetControlRig());
		const URigHierarchy* Hierarchy = InControlRigEditor->GetHierarchyBeingDebugged();
		if (ModularRig &&
			Hierarchy)
		{
			const TSharedRef<FModularRigHierarchyElementWarning> Instance =
				MakeShared<FModularRigHierarchyElementWarning>(
					FModularRigHierarchyElementWarning::FPrivateToken{},
					*ModularRig,
					*Hierarchy,
					InModuleName, 
					InConnectorKey);

			if (Instance->Flags != EModularRigHierarchyElementWarningFlags::NoWarning)
			{
				return Instance;
			}
		}

		return nullptr;
	}

	FModularRigHierarchyElementWarning::FModularRigHierarchyElementWarning(
		FModularRigHierarchyElementWarning::FPrivateToken,
		const UModularRig& ModularRig,
		const URigHierarchy& Hierarchy, 
		const FName& ModuleName,
		const FRigElementKey& ConnectorKey)
	{
		const FRigModuleInstance* Module = ModularRig.FindModule(ModuleName);
		const FRigConnectorElement* Connector = Cast<FRigConnectorElement>(Hierarchy.Find(ConnectorKey));

		Initialize(ModularRig, Module, Connector);

		UpdateTooltipText(ModularRig, ModuleName, Module);
		UpdateBrush();
	}

	void FModularRigHierarchyElementWarning::Initialize(
		const UModularRig& ModularRig,
		const FRigModuleInstance* Module,
		const FRigConnectorElement* Connector)
	{
		if (!Module)
		{
			// If the module cannot be found but shows here it means it is not added to the hierarchy.
			// This can occur when the Rig Module asset can no longer be found.
			Flags |= EModularRigHierarchyElementWarningFlags::NoModuleInstance;

			return;
		}

		if (!Connector)
		{
			// Ignore disconnected Modules
			return;
		}

		CurrentTargets = ModularRig.GetModularRigModel().Connections.FindTargetsFromConnector(Connector->GetKey());

		CurrentTargets.RemoveAll([](const FRigElementKey& Target)
			{
				return !Target.IsValid();
			});

		if (Connector->IsPrimary())
		{			
			// Following warnings should only show for the primary connector
			if (!ModularRig.GetModularRigModel().FindModule(Module->Name))
			{
				Flags |= EModularRigHierarchyElementWarningFlags::NotInModularRigModel;
			}

			if (const TScriptInterface<const IRigVMEditorAssetInterface> ModuleAsset = GetModuleRigVMAsset(Module))
			{
				const bool bMarkSubjectAsInvalid = ModuleAsset->GetAssetVariant().Tags.ContainsByPredicate(
					[](const FRigVMTag& AssetTag)
					{
						return AssetTag.bMarksSubjectAsInvalid;
					});

				if (bMarkSubjectAsInvalid)
				{
					Flags |= EModularRigHierarchyElementWarningFlags::MarkedAsInvalid;
				}
			}
		}

		const bool bConnected = ModularRig.GetModularRigModel().Connections.HasConnection(Connector->GetKey());
		if (!Connector->IsOptional() &&
			!bConnected)
		{
			Flags |= EModularRigHierarchyElementWarningFlags::NotConnected;
		}

		AddFlagsFromArraySizeRule(*Connector);
	}

	void FModularRigHierarchyElementWarning::AddFlagsFromArraySizeRule(const FRigConnectorElement& Connector)
	{
		if (!Connector.Settings.bIsArray)
		{
			return;
		}

		for (const FRigConnectionRuleStash& Stash : Connector.Settings.Rules)
		{
			if (!Stash.IsValid())
			{
				continue;
			}
			TSharedPtr<FStructOnScope> Storage;

			const FRigConnectionRule* Rule = Stash.Get(Storage);
			if (Rule &&
				Rule->GetScriptStruct() == FRigArraySizeConnectionRule::StaticStruct())
			{
				const FRigArraySizeConnectionRule* ArraySizeRule = static_cast<const FRigArraySizeConnectionRule*>(Rule);
				if (const TOptional<int32> OtherMinArraySize = ArraySizeRule->GetMinNumConnections())
				{
					if (MinArraySize.IsSet())
					{
						MinArraySize = FMath::Min(MinArraySize.GetValue(), OtherMinArraySize.GetValue());
						Flags |= EModularRigHierarchyElementWarningFlags::MultipleArraySizeRules;
					}
					else if (OtherMinArraySize.IsSet())
					{
						MinArraySize = OtherMinArraySize;
					}
				}

				if (const TOptional<int32> OtherMaxArraySize = ArraySizeRule->GetMaxNumConnections())
				{
					if (MaxArraySize.IsSet())
					{
						MaxArraySize = FMath::Max(MaxArraySize.GetValue(), OtherMaxArraySize.GetValue());
						Flags |= EModularRigHierarchyElementWarningFlags::MultipleArraySizeRules;
					}
					else if (OtherMaxArraySize.IsSet())
					{
						MaxArraySize = OtherMaxArraySize;
					}
				}
			}
		}

		if (MinArraySize.IsSet() &&
			CurrentTargets.Num() < MinArraySize.GetValue())
		{
			Flags |= EModularRigHierarchyElementWarningFlags::ExceedsMinArraySizeRule;
		}

		if (MaxArraySize.IsSet() &&
			CurrentTargets.Num() > MaxArraySize.GetValue())
		{
			Flags |= EModularRigHierarchyElementWarningFlags::ExceedsMaxArraySizeRule;
		}
	}

	void FModularRigHierarchyElementWarning::UpdateTooltipText(
		const UModularRig& ModularRig,
		const FName& ModuleName,
		const FRigModuleInstance* Module)
	{
		TArray<FString> ToolTipArray;

		// No module instance
		if (EnumHasAnyFlags(Flags, EModularRigHierarchyElementWarningFlags::NoModuleInstance))
		{
			// Identify the broken module by its class when the model still references it, otherwise by name
			const FRigModuleReference* Reference = ModularRig.GetModularRigModel().FindModule(ModuleName);
			const FString ModuleIdentifier = Reference ? Reference->GetModuleAssetPath().ToString() : ModuleName.ToString();

			const FText FormatText = LOCTEXT("NoModuleInstanceTooltip", "{0} cannot be found.\nThis module won't be functional in the rig. Right click on the module to replace it with a valid Control Rig Module.");
			ToolTipArray.Add(FText::Format(FormatText, FText::FromString(ModuleIdentifier)).ToString());
		}

		// Not in the rig model
		if (EnumHasAnyFlags(Flags, EModularRigHierarchyElementWarningFlags::NotInModularRigModel))
		{
			ToolTipArray.Add(LOCTEXT("NotInModularRigModelTooltip", "Module is not present in the rig model.").ToString());
		}

		// Marked as invalid
		const TScriptInterface<const IRigVMEditorAssetInterface> ModuleAsset = GetModuleRigVMAsset(Module);
		if (ModuleAsset &&
			EnumHasAnyFlags(Flags, EModularRigHierarchyElementWarningFlags::MarkedAsInvalid))
		{
			for (const FRigVMTag& AssetTag : ModuleAsset->GetAssetVariant().Tags)
			{
				if (AssetTag.bMarksSubjectAsInvalid)
				{
					ToolTipArray.Add(FString::Printf(TEXT("%s: %s"), *AssetTag.Label, *AssetTag.ToolTip.ToString()));
					ToolTipArray.Add(LOCTEXT("MarkedAsInvalidTooltip", "Right click on the module to swap it to a newer variant.").ToString());
				}
			}
		}

		// Not connected
		if (EnumHasAnyFlags(Flags, EModularRigHierarchyElementWarningFlags::NotConnected))
		{
			const FText TooltipText = LOCTEXT("NotConnectedTooltip", "Missing Connector");

			ToolTipArray.Add(TooltipText.ToString());
		}

		// Ambigous Array Size Rules
		if (EnumHasAnyFlags(Flags, EModularRigHierarchyElementWarningFlags::MultipleArraySizeRules))
		{
			const FText TooltipText = LOCTEXT("MultipleArraySizeRulesTooltip", "Found more than one Array Size Rule, using the largest extents.");

			ToolTipArray.Add(TooltipText.ToString());
		}

		// Array Size Rule
		if (EnumHasAnyFlags(Flags, EModularRigHierarchyElementWarningFlags::ExceedsMinArraySizeRule) &&
			MinArraySize.IsSet())
		{
			const FText TooltipText = FText::Format(
				LOCTEXT("ExceedsArrayMinTooltip", "Expects min {0} {1}|plural(one=Connection,other=Connections) but got {2}"),
				MinArraySize.GetValue(), 
				MinArraySize.GetValue(),
				CurrentTargets.Num());

			ToolTipArray.Add(TooltipText.ToString());
		}
		else if (EnumHasAnyFlags(Flags, EModularRigHierarchyElementWarningFlags::ExceedsMaxArraySizeRule) &&
			MaxArraySize.IsSet())
		{
			const FText TooltipText = FText::Format(
				LOCTEXT("ExceedsArrayMaxTooltip", "Expects max {0} {1}|plural(one=Connection,other=Connections) but got {2}"), 
				MaxArraySize.GetValue(),
				MaxArraySize.GetValue(),
				CurrentTargets.Num());

			ToolTipArray.Add(TooltipText.ToString());
		}

		Tooltip = FText::FromString(FString::Join(ToolTipArray, TEXT("\n")));
	}

	void FModularRigHierarchyElementWarning::UpdateBrush()
	{
		const bool bShowError = EnumHasAnyFlags(Flags,
			EModularRigHierarchyElementWarningFlags::NoModuleInstance |
			EModularRigHierarchyElementWarningFlags::MarkedAsInvalid |
			EModularRigHierarchyElementWarningFlags::NotInModularRigModel);

		const bool bShowWarning = EnumHasAnyFlags(Flags,
			EModularRigHierarchyElementWarningFlags::NotConnected |
			EModularRigHierarchyElementWarningFlags::ExceedsMinArraySizeRule |
			EModularRigHierarchyElementWarningFlags::ExceedsMaxArraySizeRule |
			EModularRigHierarchyElementWarningFlags::MultipleArraySizeRules);

		if (bShowError)
		{
			Brush = FAppStyle::Get().GetBrush("Icons.ErrorWithColor");
		}
		else if (bShowWarning)
		{
			Brush = FAppStyle::Get().GetBrush("Icons.WarningWithColor");
		}
	}

	const TScriptInterface<const IRigVMEditorAssetInterface> FModularRigHierarchyElementWarning::GetModuleRigVMAsset(const FRigModuleInstance* Module)
	{
		const UControlRig* ModuleRig = Module ? Module->GetRig() : nullptr;
		if (ModuleRig &&
			ModuleRig->GetClass()->ClassGeneratedBy &&
			ModuleRig->GetClass()->ClassGeneratedBy->Implements<URigVMEditorAssetInterface>())
		{
			return TScriptInterface<const IRigVMEditorAssetInterface>(ModuleRig->GetClass()->ClassGeneratedBy);
		}

		if (ModuleRig)
		{
			if (TScriptInterface<IRigVMRuntimeAssetInterface> GeneratedByAsset = ModuleRig->GetGeneratedByAsset())
			{
				return TScriptInterface<const IRigVMEditorAssetInterface>(GeneratedByAsset->GetEditorOnlyData());
			}
		}

		return nullptr;
	}
}

#undef LOCTEXT_NAMESPACE
