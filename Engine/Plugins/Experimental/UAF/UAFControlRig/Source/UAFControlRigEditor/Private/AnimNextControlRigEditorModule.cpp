// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextControlRigEditorModule.h"
#include "Modules/ModuleManager.h"
#include "RigVMCore/RigVMRegistry.h"
#include "ControlRigDescCustomization.h"
#include "ControlRigTraitCustomization.h"
#include "ControlRigTrait.h"
#include "ControlRig.h"
#include "IAnimNextEditorModule.h"
#include "AnimGraphUncookedOnlyUtils.h"
#include "AnimNextEdGraphNode.h"
#include "ControlRigBlueprintLegacy.h"
#include "IWorkspaceEditorModule.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Class.h"
#include "Editor/EditorEngine.h"
#include "K2Node.h"
#include "UAFAnimNodeDescFactory.h"
#include "Animation/Skeleton.h"
#include "UAFControlRigKind.h"
#include "UAF/AnimNodes/UAFControlRigModifierNode.h"
#include "UAF/AnimNodes/UAFControlRigNode.h"
#include "EdGraph/RigVMEdGraphPanelPinFactory.h"
#include "EdGraph/RigVMEdGraphSchema.h"
#include "SGraphPin.h"
#include "SUAFLabelBindingGraphPin.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"

extern UNREALED_API UEditorEngine* GEditor;

#define LOCTEXT_NAMESPACE "AnimNextControlRigEditorModule"

namespace UE::UAF::ControlRig::Editor
{

struct FUAFLabelBindingPinType
{
	UScriptStruct* BindingStruct;
	const UScriptStruct* AttributeStruct;
};

namespace Private
{
	/**
	 * The descriptor that Reference belongs in, filled in from the rig, or an invalid struct when the rig does
	 * not suit the slot.
	 *
	 * The kind of the rig picks the descriptor type, so an author who drops a rig onto a node gets the
	 * node that can actually run it. When the kind is not enforced, a rig that replaces the rig of a Control
	 * Rig node keeps that node instead: the kind is a proxy, and the author chose the node.
	 *
	 * A rig that is not loaded yet reports Generator, and the descriptor's own deferred refresh corrects the
	 * settings once the load finishes. The kind cannot be revised the same way, because a descriptor cannot
	 * change its own type, so the compile-time check is what catches that case.
	 *
	 * The pickers filter on asset registry tags, which a rig writes only when it is saved. So the loaded rig
	 * decides here again, and a rig whose tags are out of date cannot put a modifier in a slot that allows none.
	 *
	 * A refusal shows nothing here, because a compile also runs this. The caller that acts for the author
	 * tells them.
	 */
	static TInstancedStruct<FUAFAnimNodeDesc> MakeControlRigDesc(const FControlRigAssetStrongReference& Reference, UObject* SourceSkeleton, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context)
	{
		USkeleton* Skeleton = Cast<USkeleton>(SourceSkeleton);

		// A rig module runs only inside a modular rig
		if (Reference.IsRigModule())
		{
			return TInstancedStruct<FUAFAnimNodeDesc>();
		}

		const UE::UAF::ControlRig::EUAFControlRigKind Kind = UE::UAF::ControlRig::GetControlRigKind(Reference);
		if (!UE::UAF::ControlRig::CanPlaceRig(Kind, Context.bAllowModifiers))
		{
			return TInstancedStruct<FUAFAnimNodeDesc>();
		}

		// A slot that allows no modifier refuses a modifier rig above, unless the kind is not enforced. Then the rig
		// runs in a Control Rig node there, over a null pose
		bool bMakeModifier = Kind == UE::UAF::ControlRig::EUAFControlRigKind::Modifier && Context.bAllowModifiers;
		if (!UE::UAF::ControlRig::IsRigKindEnforced())
		{
			if (Context.CurrentDescType == FUAFControlRigModifierDesc::StaticStruct())
			{
				bMakeModifier = Context.bAllowModifiers;
			}
			else if (Context.CurrentDescType == FUAFControlRigDesc::StaticStruct())
			{
				bMakeModifier = false;
			}
		}

		if (bMakeModifier)
		{
			FUAFControlRigModifierDesc Desc;
			Desc.SetControlRigReference(Reference);
			if (Skeleton != nullptr)
			{
				Desc.SetSkeleton(Skeleton);
			}
			return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFControlRigModifierDesc>(Desc);
		}

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(Reference);
		if (Skeleton != nullptr)
		{
			Desc.SetSkeleton(Skeleton);
		}
		return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFControlRigDesc>(Desc);
	}

	// Leaves out rig modules, and keeps a modifier rig out of a slot that allows no modifier while the kind is
	// enforced. MakeControlRigDesc picks the node
	static bool IsRigAllowedInSlot(const FAssetData& AssetData, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context, FText* OutReason)
	{
		if (UE::UAF::ControlRig::IsRigModule(AssetData))
		{
			if (OutReason != nullptr)
			{
				*OutReason = LOCTEXT("RigModuleRefused", "This rig is a rig module, which runs only inside a modular rig.");
			}
			return false;
		}

		if (!UE::UAF::ControlRig::CanPlaceRig(UE::UAF::ControlRig::GetControlRigKind(AssetData), Context.bAllowModifiers))
		{
			if (OutReason != nullptr)
			{
				*OutReason = LOCTEXT("ModifierRigRefused", "This rig modifies an input pose, and this slot gives no input pose.");
			}
			return false;
		}

		return true;
	}
}

static TConstArrayView<FUAFLabelBindingPinType> GetUAFLabelBindingPinTypes()
{
	static const FUAFLabelBindingPinType PinTypes[] =
	{
		{ FUAFFloatLabelBinding::StaticStruct(),         FUAFFloatLabelBinding::FAttributeType::StaticStruct() },
		{ FUAFIntegerLabelBinding::StaticStruct(),       FUAFIntegerLabelBinding::FAttributeType::StaticStruct() },
		{ FUAFVectorLabelBinding::StaticStruct(),        FUAFVectorLabelBinding::FAttributeType::StaticStruct() },
		{ FUAFQuaternionLabelBinding::StaticStruct(),    FUAFQuaternionLabelBinding::FAttributeType::StaticStruct() },
		{ FUAFTransformLabelBinding::StaticStruct(),     FUAFTransformLabelBinding::FAttributeType::StaticStruct() },
		{ FUAFBoneTransformLabelBinding::StaticStruct(), FUAFBoneTransformLabelBinding::FAttributeType::StaticStruct() },
	};
	return PinTypes;
}

void FAnimNextControlRigEditorModule::StartupModule()
{
	static TPair<UClass*, FRigVMRegistry::ERegisterObjectOperation> const AllowedObjectTypes[] =
	{
		{ UControlRig::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::ClassAndChildren },
		{ UClass::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class },
		{ USkeleton::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class },
	};

	static UScriptStruct* const AllowedStructTypes[] =
	{
		FInputScaleBias::StaticStruct(),
		FInputAlphaBoolBlend::StaticStruct(),
	};

	FRigVMRegistry& RigVMRegistry = FRigVMRegistry::Get();
	RigVMRegistry.RegisterObjectTypes(AllowedObjectTypes);
	RigVMRegistry.RegisterStructTypes(AllowedStructTypes);

	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

	// This generates all the Details panel ControlRig specific data and enables programmatic pin generation
	PropertyModule.RegisterCustomPropertyTypeLayout(
		"ControlRigTraitSharedData",
		FOnGetPropertyTypeCustomizationInstance::CreateLambda([] { return MakeShared<UE::UAF::Editor::FControlRigTraitSharedDataCustomization>(); }));
	PropertyModule.RegisterCustomPropertyTypeLayout(
		"ControlRigTraitSharedData_v2",
		FOnGetPropertyTypeCustomizationInstance::CreateLambda([] { return MakeShared<UE::UAF::Editor::FControlRigTraitSharedDataCustomization>(); }));
	PropertyModule.RegisterCustomPropertyTypeLayout(
		"UAFControlRigDesc",
		FOnGetPropertyTypeCustomizationInstance::CreateLambda([] { return MakeShared<UE::UAF::Editor::FControlRigDescCustomization>(); }));
	PropertyModule.RegisterCustomPropertyTypeLayout(
		"UAFControlRigModifierDesc",
		FOnGetPropertyTypeCustomizationInstance::CreateLambda([] { return MakeShared<UE::UAF::Editor::FControlRigDescCustomization>(); }));

	UE::UAF::Editor::IAnimNextEditorModule& AnimNextEditorModule = FModuleManager::LoadModuleChecked<UE::UAF::Editor::IAnimNextEditorModule>("UAFEditor");

	OnNodeDblClickDelegateHandle = AnimNextEditorModule.RegisterNodeDblClickHandler(UE::UAF::Editor::IAnimNextEditorModule::FNodeDblClickNotificationDelegate::CreateLambda([](const Workspace::FWorkspaceEditorContext& InContext, const UEdGraphNode* InNode)
		{
			if (const UAnimNextEdGraphNode* RigVMEdGraphNode = Cast<UAnimNextEdGraphNode>(InNode))
			{
				const URigVMNode* ModelNode = RigVMEdGraphNode->GetModelNode();

				if (UncookedOnly::FAnimGraphUtils::IsTraitStackNode(ModelNode))
				{
					static const FString ControlRigTraitName = FString(TEXT("FControlRigTrait"));
					static const FString ControlRigClassPinName = FString(TEXT("ControlRigClass"));

					const TArray<URigVMPin*> TraitPins = ModelNode->GetTraitPins();
					for (const URigVMPin* TraitPin : TraitPins)
					{
						if (TraitPin->GetName() == ControlRigTraitName)
						{
							for (const URigVMPin* SubPin : TraitPin->GetSubPins())
							{
								if (SubPin->GetName() == ControlRigClassPinName)
								{
									if (UClass* ResultClass = UClass::TryFindTypeSlow<UClass>(SubPin->GetDefaultValue()))
									{
										if (TSharedPtr<Workspace::IWorkspaceEditor> WorkspaceEditor = InContext.WorkspaceEditor)
										{
											// Control Rig is not integrated in AnimNext, so we open the whole BlueprintEditor for the asset
											GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(ResultClass->ClassGeneratedBy);
											break;
										}
									}
								}
							}
						}
					}
				}
			}
		}));
	
	// A rig that modifies the pose reaching it belongs in the modifier node, and one that produces a full
	// pose belongs in the plain node. Both asset classes therefore pick the descriptor per asset, which is
	// why they declare FUAFAnimNodeDesc: it is the only base the two descriptors share
	ControlRigBPClassPath = FUAFAnimNodeDataFactory::RegisterAssetWithChosenDesc(
		FUAFAnimNodeDesc::StaticStruct(),
		UControlRigBlueprint::StaticClass(),
		[](UObject* Object, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context)
			{
				UControlRigBlueprint* ControlRig = CastChecked<UControlRigBlueprint>(Object);
				return Private::MakeControlRigDesc(ControlRig->GetControlRigAssetReference(), ControlRig->GetSourceHierarchyImport().Get(), Context);
			},
		&Private::IsRigAllowedInSlot);

	ControlRigAssetClassPath = FUAFAnimNodeDataFactory::RegisterAssetWithChosenDesc(
		FUAFAnimNodeDesc::StaticStruct(),
		UControlRigRuntimeAsset::StaticClass(),
		[](UObject* Object, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context)
			{
				UControlRigRuntimeAsset* ControlRig = CastChecked<UControlRigRuntimeAsset>(Object);
				return Private::MakeControlRigDesc(ControlRig->GetControlRigAssetReference(), ControlRig->GetSourceHierarchyImport().Get(), Context);
			},
		&Private::IsRigAllowedInSlot);

	for (const FUAFLabelBindingPinType& PinType : GetUAFLabelBindingPinTypes())
	{
		RigVMRegistry.RegisterStructTypes({ PinType.BindingStruct });

		FRigVMEdGraphPanelPinFactory::RegisterCustomStructPinWidgetProvider(
			PinType.BindingStruct,
			FRigVMOnCreateCustomStructPinWidget::CreateLambda([AttributeStruct = PinType.AttributeStruct](UEdGraphPin* InPin) -> TSharedPtr<SGraphPin>
			{
				return SNew(SUAFLabelBindingGraphPin, InPin)
					.LabelRequiredType(AttributeStruct);
			}));

		URigVMEdGraphSchema::RegisterEditableStruct(PinType.BindingStruct);
	}
}

void FAnimNextControlRigEditorModule::ShutdownModule()
{
	if (FModuleManager::Get().IsModuleLoaded("UAFEditor"))
	{
		UE::UAF::Editor::IAnimNextEditorModule& AnimNextEditorModule = FModuleManager::LoadModuleChecked<UE::UAF::Editor::IAnimNextEditorModule>("UAFEditor");

		AnimNextEditorModule.UnregisterNodeDblClickHandler(OnNodeDblClickDelegateHandle);
	}
	
	FUAFAnimNodeDataFactory::UnregisterAsset(ControlRigBPClassPath);
	FUAFAnimNodeDataFactory::UnregisterAsset(ControlRigAssetClassPath);

	for (const FUAFLabelBindingPinType& PinType : GetUAFLabelBindingPinTypes())
	{
		FRigVMEdGraphPanelPinFactory::UnregisterCustomStructPinWidgetProvider(PinType.BindingStruct);
		URigVMEdGraphSchema::UnregisterEditableStruct(PinType.BindingStruct);
	}
}

} // end namespace

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(UE::UAF::ControlRig::Editor::FAnimNextControlRigEditorModule, UAFControlRigEditor)
