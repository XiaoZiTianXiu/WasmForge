// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFControlRigNode.h"

#include "UAFControlRigUtils.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFAssetTraceInfo.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"

#if WITH_EDITORONLY_DATA
#include "UAFControlRigDescRefresh.h"
#include "UAFControlRigKind.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescValidationSink.h"
#include "UAF/AnimNodes/UAFControlRigModifierNode.h"
#endif

#if WITH_EDITOR
#include "ControlRigBlueprintLegacy.h" // to get the preview skeleton
#endif

#define LOCTEXT_NAMESPACE "UAFControlRigNode"

namespace UE::UAF
{
	FUAFControlRig::FUAFControlRig(FUAFAnimGraphUpdateContext& Context, const FUAFControlRigDesc& InNodeDesc)
		: FUAFAnimNode(Context)
		, NodeDesc(InNodeDesc)
	{
		InitializeAs<FUAFControlRig>(Context);

		// The rig writes its pose into a bundle it pops off the evaluation stack, so its AnimOp consumes
		// one input even though the rig ignores whatever that pose holds. This node has no input pin, so
		// the null pose node is what puts a bundle there
		AddChild(MakeAnimNode<FUAFNullPoseNode>(Context));

		if (FUAFAnimOp* AnimOp = Core.Create(Context, NodeDesc.GetDescView()))
		{
			SetPostAnimOp(AnimOp);
		}
	}

	void FUAFControlRig::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		// Trace the asset on the node so asset-based nodes consistently surface their "Asset" row in the
		// rewind debugger, and list it in the asset info track.
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Asset", FConstStructView::Make(FUAFAssetTraceInfo(NodeDesc.GetAsset())));
		UAF_TRACE_ASSETINFO(Context, GetDebugInstanceId(), NodeDesc.GetAsset(), Context.GetTotalWeight(), "Asset");

		Core.Update(Context, NodeDesc.GetDescView());
	}

	void FUAFControlRig::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFControlRig* That = static_cast<FUAFControlRig*>(This);
		That->Core.AddReferencedObjects(Collector);
	}

#if UAF_TRACE_ENABLED
	FString FUAFControlRig::GetDebugName() const
	{
		return "ControlRig";
	}

	UStruct* FUAFControlRig::GetDebugStruct() const
	{
		return FUAFControlRigDesc::StaticStruct();
	}
#endif

	FUAFAnimNodePtr FUAFControlRigDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFControlRig>(Context, *this);
	}

	void* FUAFControlRigDesc::GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack)
	{
		if (Id == IUAFAnimNodeDescHasAsset::InterfaceId)
		{
			return static_cast<IUAFAnimNodeDescHasAsset*>(this);
		}

		return nullptr;
	}

	UObject* FUAFControlRigDesc::GetAsset() const
	{
		return ControlRigReference.GetBlueprintClass();
	}

	FName FUAFControlRigDesc::GetAssetPropertyName() const
	{
		// The node's inline rows and a FUAFAnimNodeDescEx base hide this property, because their asset selector
		// edits the rig. The details panel shows it, through the kind filtered picker of FControlRigDescCustomization
		return GET_MEMBER_NAME_CHECKED(FUAFControlRigDesc, ControlRigReference);
	}

#if WITH_EDITORONLY_DATA
	USkeleton* FUAFControlRigDesc::GetPreviewSkeleton() const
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
	const FName FUAFControlRigDesc::OldInputPinName(TEXT("Input"));

	TInstancedStruct<FUAFAnimNodeDesc> FUAFControlRigDesc::Upgrade(TConstArrayView<FName> ConnectedInputNames) const
	{
		// A stored tree keeps its children on the descriptor, so the old subtree is here. An authored graph
		// node keeps them as pin links, so there it reports the pin instead and this member stays empty
		const bool bHadInput = Input_DEPRECATED.IsValid() || ConnectedInputNames.Contains(OldInputPinName);
		if (!bHadInput)
		{
			// A rig with nothing connected was already handed a null pose, which is what this node does
			// now. Nothing to convert, and converting anyway would flag every correct asset
			return TInstancedStruct<FUAFAnimNodeDesc>();
		}

		TInstancedStruct<FUAFAnimNodeDesc> Result = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFControlRigModifierDesc>();
		FUAFControlRigModifierDesc& Upgraded = Result.GetMutable<FUAFControlRigModifierDesc>();

		// Copy the members directly rather than call SetControlRigReference: that refreshes from the rig, and
		// Upgrade must not read a referenced asset. The cached bindings came from the same rig, so they stay
		// correct.
		// The copy goes by name, so a member added to both descriptors needs no change here. A test checks that
		// both declare the same members. A mismatch is skipped in silence, because Upgrade must not ensure
		const UScriptStruct* UpgradedStruct = FUAFControlRigModifierDesc::StaticStruct();
		for (TFieldIterator<FProperty> PropertyIt(StaticStruct(), EFieldIterationFlags::None); PropertyIt; ++PropertyIt)
		{
			const FProperty* Property = *PropertyIt;
			if (Property->HasAnyPropertyFlags(CPF_Deprecated))
			{
				continue;
			}

			const FProperty* UpgradedProperty = UpgradedStruct->FindPropertyByName(Property->GetFName());
			if (UpgradedProperty != nullptr && UpgradedProperty->SameType(Property))
			{
				Property->CopyCompleteValue(UpgradedProperty->ContainerPtrToValuePtr<void>(&Upgraded), Property->ContainerPtrToValuePtr<void>(this));
			}
		}

		// A refresh that this descriptor still waits on carries over to the replacement. That registers a ticker,
		// which is the one side effect here, and PostSerialize already does the same from the same thread. The
		// ticker refreshes on the game thread, and the replacement cancels it when it is destroyed
		if (DeferredRefresh.IsPending())
		{
			Upgraded.DeferredRefresh.Request();
		}

		// The baked node, because the base alone would drop the modifiers stored with it
		Upgraded.Input = Input_DEPRECATED.Get();

		return Result;
	}

	void FUAFControlRigDesc::Validate(IUAFAnimNodeDescValidationSink& Sink) const
	{
		if (!ControlRigReference.IsValid())
		{
			Sink.AddWarning(LOCTEXT("ControlRigMissing", "@@ has no Control Rig assigned, so it will produce a null pose."));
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

		if (ControlRig::GetControlRigKind(ControlRigReference) == ControlRig::EUAFControlRigKind::Modifier)
		{
			Sink.AddError(FText::Format(
				LOCTEXT("ControlRigIsAModifier", "@@ runs '{0}', which modifies the pose reaching it (for example, it has a Backwards Solve event). Use a Control Rig Modifier node."),
				FText::FromString(ControlRigReference.GetName())));
		}
	}

	void FUAFControlRigDesc::PostAssetReplaced()
	{
		// The factory keeps the exposed names of the previous rig when a fresh refresh of the new rig exposes none
		Refresh();
	}

	void FUAFControlRigDesc::Refresh()
	{
		// Request a deferred refresh if we are unable to do so now
		if (!TryRefreshNow())
		{
			DeferredRefresh.Request();
		}
	}

	bool FUAFControlRigDesc::TryRefreshNow()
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

	void FUAFControlRigDesc::ConditionalRefresh()
	{
		check(IsInGameThread());

		if (DeferredRefresh.IsPending())
		{
			Refresh();
		}
	}

	void FUAFControlRigDesc::PostSerialize(const FArchive& Ar)
	{
		if (Ar.IsLoading())
		{
			Refresh();
		}
	}

	bool FUAFControlRigDesc::ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText)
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
