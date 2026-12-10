// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFControlRigModifierNode.h"

#include "UAFControlRigUtils.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFAssetTraceInfo.h"

#if WITH_EDITORONLY_DATA
#include "UAFControlRigDescRefresh.h"
#include "UAFControlRigKind.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescValidationSink.h"
#endif

#if WITH_EDITOR
#include "ControlRigBlueprintLegacy.h" // to get the preview skeleton
#endif

#define LOCTEXT_NAMESPACE "UAFControlRigModifierNode"

namespace UE::UAF
{
	FUAFControlRigModifierDesc::FUAFControlRigModifierDesc()
	{
		// A control rig commonly carries state between updates, in a simulation or a spring. Skipping it
		// at zero weight would let that state go stale and pop when the weight comes back, so the default
		// keeps the rig running and throws its pose away instead
		DisabledMode = EUAFOverlayDisabledMode::EvaluateAndDiscard;
	}

	FUAFControlRigModifier::FUAFControlRigModifier(FUAFAnimGraphUpdateContext& Context, const FUAFControlRigModifierDesc& InNodeDesc, const FUAFAnimNodePtr& Child)
		: FUAFOverlayModifierAnimNode(Context, InNodeDesc)
		, NodeDesc(InNodeDesc)
	{
		InitializeAs<FUAFControlRigModifier>(Context);
		InitializeModifier(Context, InNodeDesc, Child);

		if (FUAFAnimOp* AnimOp = Core.Create(Context, NodeDesc.GetDescView()))
		{
			// This calls FUAFOverlayModifierAnimNode::SetPostAnimOp, which hides the FUAFAnimNode one. The
			// overlay installs the AnimOp on its own, wrapped in a pose blend when the weight calls for one
			SetPostAnimOp(AnimOp);
		}
	}

	void FUAFControlRigModifier::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		// The overlay advances its weight here and reinstalls the AnimOp chain, so it has to run
		FUAFOverlayModifierAnimNode::PreUpdate(Context);

		// Trace the asset on the node so asset-based nodes consistently surface their "Asset" row in the
		// rewind debugger, and list it in the asset info track.
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Asset", FConstStructView::Make(FUAFAssetTraceInfo(NodeDesc.GetAsset())));
		UAF_TRACE_ASSETINFO(Context, GetDebugInstanceId(), NodeDesc.GetAsset(), Context.GetTotalWeight(), "Asset");

		Core.Update(Context, NodeDesc.GetDescView());
	}

	void FUAFControlRigModifier::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFControlRigModifier* That = static_cast<FUAFControlRigModifier*>(This);
		That->Core.AddReferencedObjects(Collector);
	}

#if UAF_TRACE_ENABLED
	FString FUAFControlRigModifier::GetDebugName() const
	{
		return "ControlRigModifier";
	}

	UStruct* FUAFControlRigModifier::GetDebugStruct() const
	{
		return FUAFControlRigModifierDesc::StaticStruct();
	}
#endif

	FUAFAnimNodePtr FUAFControlRigModifierDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFControlRigModifier>(Context, *this);
	}

	void* FUAFControlRigModifierDesc::GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack)
	{
		if (Id == IUAFAnimNodeDescHasAsset::InterfaceId)
		{
			return static_cast<IUAFAnimNodeDescHasAsset*>(this);
		}

		// The modifier base wraps Input, so a search continues there
		return FUAFOverlayModifierAnimNodeDesc::GetInterface(Id, VisitorStack);
	}

	UObject* FUAFControlRigModifierDesc::GetAsset() const
	{
		return ControlRigReference.GetBlueprintClass();
	}

	FName FUAFControlRigModifierDesc::GetAssetPropertyName() const
	{
		// The node's inline rows and a FUAFAnimNodeDescEx base hide this property, because their asset selector
		// edits the rig. The details panel shows it, through the kind filtered picker of FControlRigDescCustomization
		return GET_MEMBER_NAME_CHECKED(FUAFControlRigModifierDesc, ControlRigReference);
	}

#if WITH_EDITORONLY_DATA
	USkeleton* FUAFControlRigModifierDesc::GetPreviewSkeleton() const
	{
		USkeleton* PreviewSkeleton = Skeleton;

#if WITH_EDITOR
		// The rig's editor asset lives in an editor module
		if (PreviewSkeleton == nullptr && ControlRigReference.IsValid())
		{
			// If the user has not provided an explicit skeleton to use,
			// as AnimNext does not have a preview skeleton, I get the one that was used to generate the rig
			// (note that this might to be valid for some constructions and the user might have to provide the skeleton)
			if (TScriptInterface<const IControlRigEditorAssetInterface> RigVMBlueprint = ControlRigReference.GetEditorAsset())
			{
				if (USkeletalMesh* SkeletalMesh = RigVMBlueprint->GetPreviewMesh())
				{
					PreviewSkeleton = SkeletalMesh->GetSkeleton();
				}
			}
		}
#endif

		return PreviewSkeleton;
	}
#endif

#if WITH_EDITORONLY_DATA
	void FUAFControlRigModifierDesc::Validate(IUAFAnimNodeDescValidationSink& Sink) const
	{
		if (!ControlRigReference.IsValid())
		{
			Sink.AddWarning(LOCTEXT("ControlRigMissing", "@@ has no Control Rig assigned, so it will pass its input pose through."));
			return;
		}

		if (!ControlRig::IsRigKindEnforced())
		{
			return;
		}

		// The kind is read from the compiled rig. A compile loads nothing, so a rig that is still loading
		// cannot be judged yet. Say so, because a compile that runs during a load clears the flag that would
		// compile the graph again, and the kind would then go unchecked until the next edit
		if (!ControlRig::Utils::IsControlRigLoaded(ControlRigReference))
		{
			Sink.AddWarning(FText::Format(
				LOCTEXT("ControlRigStillLoading", "@@ cannot check the kind of '{0}', because the rig is still loading. Compile again to check it."),
				FText::FromString(ControlRigReference.GetName())));
			return;
		}

		if (ControlRig::GetControlRigKind(ControlRigReference) == ControlRig::EUAFControlRigKind::Generator)
		{
			Sink.AddError(FText::Format(
				LOCTEXT("ControlRigIsAGenerator", "@@ runs '{0}', which has no Backwards Solve event and so produces a full pose. Use a Control Rig node."),
				FText::FromString(ControlRigReference.GetName())));
		}
	}

	void FUAFControlRigModifierDesc::PostAssetReplaced()
	{
		// The factory keeps the exposed names of the previous rig when a fresh refresh of the new rig exposes none
		Refresh();
	}

	void FUAFControlRigModifierDesc::Refresh()
	{
		// Request a deferred refresh if we are unable to do so now
		if (!TryRefreshNow())
		{
			DeferredRefresh.Request();
		}
	}

	bool FUAFControlRigModifierDesc::TryRefreshNow()
	{
		if (!ControlRig::Utils::CanRefresh(ControlRigReference))
		{
			return false;
		}

		DeferredRefresh.Cancel();

		const ControlRig::FDescRefreshTarget Target
		{
			ControlRigReference,
			GetPreviewSkeleton(),
			ExposedPropertyVariableNames,
			ExposedPropertyControlNames,
			ExposedPropertyControlTypes,
			InputBindings,
			InputDefaults,
		};
		ControlRig::RefreshDescBindings(Target);

		return true;
	}

	void FUAFControlRigModifierDesc::ConditionalRefresh()
	{
		check(IsInGameThread());

		if (DeferredRefresh.IsPending())
		{
			Refresh();
		}
	}

	void FUAFControlRigModifierDesc::PostSerialize(const FArchive& Ar)
	{
		if (Ar.IsLoading())
		{
			Refresh();
		}
	}

	bool FUAFControlRigModifierDesc::ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText)
	{
		// We provide a custom import text in order to be able to refresh our cached data.
		// We disable custom native overrides and call into the default impl.
		const bool bAllowNativeOverride = false;
		const TCHAR* Result = StaticStruct()->ImportText(Buffer, this, Parent, PortFlags, ErrorText, StaticStruct()->GetName(), bAllowNativeOverride);
		if (Result != nullptr)
		{
			// The caller continues to parse from Buffer, so it must point past the text that this struct used
			Buffer = Result;
		}

		Refresh();

		return Result != nullptr;
	}
#endif
}

#undef LOCTEXT_NAMESPACE
