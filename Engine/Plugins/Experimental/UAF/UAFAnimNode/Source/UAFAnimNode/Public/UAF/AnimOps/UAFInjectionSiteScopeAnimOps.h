// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameplayTagContainer.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFInjectionSiteScopeAnimOps.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	class FUAFNotifyInjectionSiteAnimNode;

	/**
	 * FUAFPushInjectionSiteAnimOp
	 *
	 * Notify-only PreAnimOp of an injection site. It opens the site in the notify evaluator, so the notifies that the
	 * AnimOps of its sub-graph produce carry it. A FUAFPopInjectionSiteAnimOp closes it after them.
	 * Each push records the push that was open around it, so a site can find the sites around it.
	 */
	USTRUCT()
	struct FUAFPushInjectionSiteAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFPushInjectionSiteAnimOp)

		UE_API FUAFPushInjectionSiteAnimOp();

		// Sets the site that owns this AnimOp, its tag, and whether it takes a request that names no tag.
		void SetInjectionSite(const FUAFNotifyInjectionSiteAnimNode* InInjectionSite, const FGameplayTag& InSiteTag, bool bInAcceptsUntagged = false);

		// Returns the site that owns this AnimOp.
		const FUAFNotifyInjectionSiteAnimNode* GetInjectionSite() const;

		// Returns the tag of the site that owns this AnimOp.
		const FGameplayTag& GetSiteTag() const;

		// Returns the push that was open around this AnimOp at its last notify evaluation, or nullptr.
		// Only valid while the notifies of that evaluation are dispatched, when every open site is alive.
		const FUAFPushInjectionSiteAnimOp* GetEnclosingPushAnimOp() const;

		// Returns whether the site takes a request that names no tag. Only an implicit site does.
		bool AcceptsUntagged() const;

		// Whether a request for InSiteTag may land in the site.
		bool MatchesTag(const FGameplayTag& InSiteTag) const;

		// FUAFAnimOp impl
		UE_API virtual void EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator) override;

	private:
		// The site that owns this AnimOp.
		const FUAFNotifyInjectionSiteAnimNode* InjectionSite = nullptr;

		// The tag of the site that owns this AnimOp.
		FGameplayTag SiteTag;

		// The push that was open when this AnimOp last ran, which the matching pop restores.
		const FUAFPushInjectionSiteAnimOp* EnclosingPushAnimOp = nullptr;

		// Whether a request that names no tag may land in the site.
		bool bAcceptsUntagged = false;
	};

	/**
	 * FUAFPopInjectionSiteAnimOp
	 *
	 * Notify-only PostAnimOp of an injection site. It closes the site that the matching FUAFPushInjectionSiteAnimOp opened.
	 * It consumes and produces nothing, so the pose of the child passes through.
	 */
	USTRUCT()
	struct FUAFPopInjectionSiteAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFPopInjectionSiteAnimOp)

		UE_API FUAFPopInjectionSiteAnimOp();

		// Sets the push this AnimOp closes, which belongs to the same site.
		void SetPushAnimOp(const FUAFPushInjectionSiteAnimOp* InPushAnimOp);

		// FUAFAnimOp impl
		UE_API virtual void EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator) override;

	private:
		// The push of the same site.
		const FUAFPushInjectionSiteAnimOp* PushAnimOp = nullptr;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline void FUAFPushInjectionSiteAnimOp::SetInjectionSite(const FUAFNotifyInjectionSiteAnimNode* InInjectionSite, const FGameplayTag& InSiteTag, bool bInAcceptsUntagged)
	{
		InjectionSite = InInjectionSite;
		SiteTag = InSiteTag;
		bAcceptsUntagged = bInAcceptsUntagged;
	}

	inline const FUAFNotifyInjectionSiteAnimNode* FUAFPushInjectionSiteAnimOp::GetInjectionSite() const
	{
		return InjectionSite;
	}

	inline const FGameplayTag& FUAFPushInjectionSiteAnimOp::GetSiteTag() const
	{
		return SiteTag;
	}

	inline const FUAFPushInjectionSiteAnimOp* FUAFPushInjectionSiteAnimOp::GetEnclosingPushAnimOp() const
	{
		return EnclosingPushAnimOp;
	}

	inline bool FUAFPushInjectionSiteAnimOp::AcceptsUntagged() const
	{
		return bAcceptsUntagged;
	}

	inline bool FUAFPushInjectionSiteAnimOp::MatchesTag(const FGameplayTag& InSiteTag) const
	{
		return InSiteTag.IsValid() ? InSiteTag == SiteTag : bAcceptsUntagged;
	}

	inline void FUAFPopInjectionSiteAnimOp::SetPushAnimOp(const FUAFPushInjectionSiteAnimOp* InPushAnimOp)
	{
		PushAnimOp = InPushAnimOp;
	}
}

#undef UE_API
