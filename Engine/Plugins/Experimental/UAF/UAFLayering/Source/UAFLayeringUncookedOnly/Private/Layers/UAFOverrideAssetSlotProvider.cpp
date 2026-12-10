// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Layers/UAFOverrideAssetSlotProvider.h"

#include "Layers/UAFBaseLayer.h"
#include "Layers/UAFLayer.h"
#include "UAF/AnimNodes/UAFOverrideAssetSlotNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLayerMemberView.h"

#define LOCTEXT_NAMESPACE "UAFOverrideAssetSlotProvider"

URigVMPin* FUAFOverrideAssetSlotProvider::CreateLayerContentTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext)
{
	LayerCreationContext.CompileSettings.ReportError(
		TEXT("Override Asset Slot content providers are not supported in a trait based context. Consider changing the generation mode on the layer stack to AnimNodeOnly."));
	return nullptr;
}

bool FUAFOverrideAssetSlotProvider::CreateContentAnimNodeDescWithInput(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, const UE::UAF::FUAFAnimNodeDescEx& InputPoseNodeDesc, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData)
{
	using namespace UE::UAF;

	const FString LayerName = LayerCreationContext.Layer != nullptr ? LayerCreationContext.Layer->GetLayerName().ToString() : TEXT("[INVALID]");

	// If the request is not a binding and the constant value is not set, this layer would never play anything.
	if (!Request.HasBinding())
	{
		const FUAFOverrideAssetRequest* ConstantRequest = Request.GetConstantValue().GetPtr<FUAFOverrideAssetRequest>();
		if (ConstantRequest == nullptr || ConstantRequest->Asset == nullptr)
		{
			LayerCreationContext.CompileSettings.ReportErrorf(
				TEXT("Layer [%s] has neither a request binding nor a constant request with an asset set."),
				*LayerName);
			return false;
		}
	}

	TInstancedStruct<FUAFOverrideAssetSlotNodeDesc> SlotNodeDesc = TInstancedStruct<FUAFOverrideAssetSlotNodeDesc>::Make();
	SlotNodeDesc->Request = Request;

	switch (OverrideSlotBehavior)
	{
	case Layering::EUAFOverrideSlotBehavior::LayerDriven:
		// The base layer has no layer blend to fade the slot in and out
		if (LayerCreationContext.Layer != nullptr && LayerCreationContext.Layer->IsA<UUAFBaseLayer>())
		{
			LayerCreationContext.CompileSettings.ReportErrorf(
				TEXT("Layer [%s] is the base layer, which does not support the Layer Driven override slot behavior. Use Slot Driven instead."),
				*LayerName);
			return false;
		}
		// A cache only layer applies no layer weight to hide the empty slot, so its cache would get the reference pose while idle
		if (LayerCreationContext.Layer != nullptr && LayerCreationContext.Layer->IsCacheOnly())
		{
			LayerCreationContext.CompileSettings.ReportErrorf(
				TEXT("Layer [%s] is cache only, which does not support the Layer Driven override slot behavior. Use Slot Driven instead."),
				*LayerName);
			return false;
		}
		SlotNodeDesc->DefaultBlendIn = DefaultBlendBetweenRequests;
		SlotNodeDesc->bParentControlsFade = true;
		break;
	case Layering::EUAFOverrideSlotBehavior::SlotDriven:
		SlotNodeDesc->DefaultBlendIn = DefaultBlendIn;
		SlotNodeDesc->DefaultBlendOut = DefaultBlendOut;
		SlotNodeDesc->bParentControlsFade = false;
		SlotNodeDesc->Fallback = InputPoseNodeDesc;
		break;
	default:
		LayerCreationContext.CompileSettings.ReportErrorf(
			TEXT("Layer [%s] has an unknown override slot behavior (%d)."),
			*LayerName, static_cast<int32>(OverrideSlotBehavior));
		return false;
	}

	OutAnimNodeData = FUAFAnimNodeDescEx::Make(SlotNodeDesc, {});
	return true;
}

TSharedRef<SWidget> FUAFOverrideAssetSlotProvider::CreateContentBodyWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator)
{
	return SNew(SVerticalBox)
		+SVerticalBox::Slot()
		.Padding(0.0f, 5.0f)
		[
			SNew(UE::UAF::Layering::SLayerMemberView)
			.RowGenerator(LayerRowGenerator)
			.Member(GET_MEMBER_NAME_CHECKED(FUAFOverrideAssetSlotProvider, OverrideSlotBehavior))
		]
		+SVerticalBox::Slot()
		.Padding(0.0f, 5.0f)
		[
			SNew(UE::UAF::Layering::SLayerMemberView)
			.RowGenerator(LayerRowGenerator)
			.Member(GET_MEMBER_NAME_CHECKED(FUAFOverrideAssetSlotProvider, Request))
			.ToolTip(LOCTEXT("OverrideRequestTooltip", "The override requests this layer plays. Bind this to a FUAFOverrideAssetRequest variable that gameplay writes."))
		];
}

bool FUAFOverrideAssetSlotProvider::UsesInputPose() const
{
	return OverrideSlotBehavior == UE::UAF::Layering::EUAFOverrideSlotBehavior::SlotDriven;
}

#if WITH_EDITOR
void FUAFOverrideAssetSlotProvider::GetObjectReferences(TArray<const UObject*>& OutReferencedObjects) const
{
	if (const UE::UAF::FUAFOverrideAssetRequest* ConstantRequest = Request.GetConstantValue().GetPtr<UE::UAF::FUAFOverrideAssetRequest>())
	{
		if (ConstantRequest->Asset != nullptr)
		{
			OutReferencedObjects.Add(ConstantRequest->Asset);
		}
	}
}
#endif

#undef LOCTEXT_NAMESPACE //UAFOverrideAssetSlotProvider
