// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Layers/UAFExternalPoseProvider.h"

#include "Layers/UAFLayer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescUpgrade.h"
#include "UAF/AnimNodes/UAFUseExternalPoseNode.h"
#include "Widgets/SLayerMemberView.h"

#define LOCTEXT_NAMESPACE "UAFExternalPoseProvider"

URigVMPin* FUAFExternalPoseProvider::CreateLayerContentTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext)
{
	LayerCreationContext.CompileSettings.ReportError(
		TEXT("External Pose content providers are not supported in a trait based context. Consider changing the generation mode on the layer stack to AnimNodeOnly."));
	return nullptr;
}

bool FUAFExternalPoseProvider::CreateLayerContentAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData)
{
	// An unset reference still compiles, the node falls back to the reference pose at runtime
	if (ExternalPose.IsNone())
	{
		LayerCreationContext.CompileSettings.ReportWarningf(
			TEXT("Layer [%s] has no external pose variable configured and will output the reference pose."),
			LayerCreationContext.Layer != nullptr ? *LayerCreationContext.Layer->GetLayerName().ToString() : TEXT("[INVALID]"));
	}

	TInstancedStruct<UE::UAF::FUAFUseExternalPoseNodeDesc> ExternalPoseAnimNodeDesc = TInstancedStruct<UE::UAF::FUAFUseExternalPoseNodeDesc>::Make();
	ExternalPoseAnimNodeDesc->InputPose = ExternalPose;
	ExternalPoseAnimNodeDesc->RetargetMethod = RetargetMethod;

	OutAnimNodeData = UE::UAF::FUAFAnimNodeDescEx::Make(ExternalPoseAnimNodeDesc, ModifierNodes);
	return true;
}

TSharedRef<SWidget> FUAFExternalPoseProvider::CreateLayerContentWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator)
{
	return SNew(UE::UAF::Layering::SLayerMemberView)
		.RowGenerator(LayerRowGenerator)
		.Member(GET_MEMBER_NAME_CHECKED(FUAFExternalPoseProvider, ExternalPose))
		.ToolTip(LOCTEXT("ExternalPoseTooltip", "The variable this layer reads its pose from"));
}

#if WITH_EDITORONLY_DATA
void FUAFExternalPoseProvider::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading())
	{
		UE::UAF::UpgradeModifierList(ModifierNodes);
	}
}

bool FUAFExternalPoseProvider::ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText)
{
	// The default import with native overrides off, since this function is the native override
	const TCHAR* Result = StaticStruct()->ImportText(Buffer, this, Parent, PortFlags, ErrorText, StaticStruct()->GetName(), /*bAllowNativeOverride*/ false);
	if (Result == nullptr)
	{
		return false;
	}

	Buffer = Result;
	UE::UAF::UpgradeModifierList(ModifierNodes);
	return true;
}
#endif

#undef LOCTEXT_NAMESPACE //UAFExternalPoseProvider
