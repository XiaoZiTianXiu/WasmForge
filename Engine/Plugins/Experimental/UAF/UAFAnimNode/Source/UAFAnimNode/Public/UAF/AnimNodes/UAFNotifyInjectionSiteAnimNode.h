// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/IUAFNodeComponentCache.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimOps/UAFInjectionSiteScopeAnimOps.h"

#include "UAFNotifyInjectionSiteAnimNode.generated.h"

struct FUAFNotifyDispatcherComponent;
struct FUAFNotifyModifierSpawnRequest;

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	class FUAFNotifyInjectionSiteAnimNode;

	USTRUCT(DisplayName = "Notify Injection Site")
	struct FUAFNotifyInjectionSiteAnimNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

	public:

		// ~Begin FUAFAnimNodeDesc API
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
#if WITH_EDITORONLY_DATA
		UE_API virtual void Validate(IUAFAnimNodeDescValidationSink& Sink) const override;
#endif
		// ~End FUAFAnimNodeDesc API

	public:

		// Tag identifying the injection site.
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		FGameplayTag SiteTag;

		// Source pose the site passes through and injects notify-spawned modifiers on top of.
		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFAnimNodeDescEx Base;
	};

	/** 
	 * Injection point for modifier nodes spawned by immediate notifies. Passthrough by default.
	 * Not a general injection system - scoped to modifiers that a notify spawns and that opt in with a FUAFNotifyInjectedModifierDesc.
	 * @TODO: If we ever get a general injection system. Consider consolidation.
	 * 
	 * Injected modifiers exist on this injection node which is a parent to the base node.
	 * This ensures that modifiers update appropriately w.r.t. the base node.
	 *
	 * An authored site comes from a desc and takes the requests that name its tag.
	 * An implicit site is made around a player by MakeAnimNode and takes the requests of that player that name no tag.
	 */
	class FUAFNotifyInjectionSiteAnimNode : public FUAFAnimNode, public IUAFNodeComponentCaches<FUAFNotifyDispatcherComponent>
	{
	public:
		// Lets Cast find a site among anim nodes: Cast<FUAFNotifyInjectionSiteAnimNode>(Node).
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("FUAFNotifyInjectionSiteAnimNode"));

		UE_API FUAFNotifyInjectionSiteAnimNode(FUAFAnimGraphUpdateContext& Context, const FUAFNotifyInjectionSiteAnimNodeDesc& InDesc);

		// Makes an implicit site over Base.
		UE_API FUAFNotifyInjectionSiteAnimNode(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Base);

		// Removes the queued despawns of its live slots, and leaves the spawns aimed at it and its unfinished spans for the span End to cancel.
		UE_API virtual ~FUAFNotifyInjectionSiteAnimNode() override;

		// Returns this site, or the nearest site around it, that takes a request for InSiteTag, or nullptr when there is none.
		// It follows the sites that the last notify evaluation recorded, so call it only while those notifies are dispatched inline, before the next update.
		UE_API const FUAFNotifyInjectionSiteAnimNode* FindSiteWithTag(const FGameplayTag& InSiteTag) const;

		// Whether this is an implicit site.
		bool IsImplicit() const
		{
			return PushInjectionSiteAnimOp.AcceptsUntagged();
		}

		// Moves Modifier, which has no parent and has this site below it, to directly below this site.
		UE_API void MoveModifierInside(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Modifier);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		//~ Begin FUAFAnimNode API
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;
		UE_API virtual void BeginDestroy(FUAFAnimGraphUpdateContext& Context) override;
		//~ End FUAFAnimNode API

	private:
		// Slot to hold node management info.
		struct FInjectedSlot
		{
			// NotifyInstanceID of the span this modifier serves; ConsumeModifierDespawn keys prune on it.
			int32 NotifySpanId = INDEX_NONE;

			// The container that keeps the desc of the injected modifier alive.
			// Its child is the modifier, which the site removes from the chain when its span ends.
			FUAFAnimNodePtr Container;
		};

		// Called during update for node spans that have ended, removes associated modifier node & does any parent-child swapping needed.
		void HandleModifierDespawns(FUAFAnimGraphUpdateContext& Context);

		// Called during update create modifier nodes injected into this point.
		void HandleModifierSpawns(FUAFAnimGraphUpdateContext& Context);

		// Opens this site for the notify evaluation of its sub-graph. Called by the constructor.
		void InitInjectionSiteScopeAnimOps();

		// Whether this site may claim the request.
		bool CanClaimSpawnRequest(const FUAFNotifyModifierSpawnRequest& Request) const;

		// Returns the site tag from the desc, which the push holds. Empty for the implicit site.
		const FGameplayTag& GetSiteTag() const
		{
			return PushInjectionSiteAnimOp.GetSiteTag();
		}

		// Names the site in messages: its tag, or "implicit".
		FString GetSiteLabel() const;

	private:

		// List modifiers injected along with node management info.
		TArray<FInjectedSlot> InjectedSlots;

		// PreAnimOp and PostAnimOp that open and close this site around the notify evaluation of its sub-graph.
		FUAFPushInjectionSiteAnimOp PushInjectionSiteAnimOp;
		FUAFPopInjectionSiteAnimOp PopInjectionSiteAnimOp;
	};
}

#undef UE_API
