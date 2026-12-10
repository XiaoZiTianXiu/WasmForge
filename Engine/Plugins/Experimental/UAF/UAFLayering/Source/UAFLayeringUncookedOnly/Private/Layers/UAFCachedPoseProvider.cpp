// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Layers/UAFCachedPoseProvider.h"

#include "UAF/AnimNodeCore/UAFAnimNodeDescUpgrade.h"
#include "UAF/AnimNodes/UAFReadPoseFromCacheNode.h"
#include "AnimNodes/UAFLayerAnimNode.h"
#include "Widgets/SLayerMemberView.h"

URigVMPin* FUAFCachedPoseProvider::CreateLayerContentTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext)
{
	LayerCreationContext.CompileSettings.ReportError(
		"Cache Pose content providers are not supported in a trait based context. Consider changing the generation mode on the layer stack to AnimNodeOnly.");
	return nullptr;
}

bool FUAFCachedPoseProvider::CreateLayerContentAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData)
{
	TInstancedStruct<UE::UAF::FUAFReadPoseFromCacheNodeDesc> CachedPoseAnimNodeDesc = TInstancedStruct<UE::UAF::FUAFReadPoseFromCacheNodeDesc>::Make();
	CachedPoseAnimNodeDesc->CachedPoseName = CachedPoseName;
	
	OutAnimNodeData = UE::UAF::FUAFAnimNodeDescEx::Make(CachedPoseAnimNodeDesc, ModifierNodes);
	return true;
}

TSharedRef<SWidget> FUAFCachedPoseProvider::CreateLayerContentWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator)
{
	return SNew(UE::UAF::Layering::SLayerMemberView)
		.RowGenerator(LayerRowGenerator)
		.Member(GET_MEMBER_NAME_CHECKED(FUAFCachedPoseProvider, CachedPoseName));
}

#if WITH_EDITORONLY_DATA
void FUAFCachedPoseProvider::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading())
	{
		UE::UAF::UpgradeModifierList(ModifierNodes);
	}
}

bool FUAFCachedPoseProvider::ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText)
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
