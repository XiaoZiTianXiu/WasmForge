// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Render/Presentation/IDisplayClusterPresentation.h"
#include "RHI.h"
#include "RHIResources.h"

class FViewport;
class IDisplayClusterRenderSyncPolicy;


class FDisplayClusterPresentationBase
	: public FRHICustomPresent
	, public IDisplayClusterPresentation
{
public:
	FDisplayClusterPresentationBase(FViewport* const InViewport, TSharedPtr<IDisplayClusterRenderSyncPolicy>& InSyncPolicy);
	virtual ~FDisplayClusterPresentationBase();

public:
	// Returns internal swap interval
	uint32 GetSwapInt() const;

protected:
	//////////////////////////////////////////////////////////////////////////////////////////////
	// FRHICustomPresent
	//////////////////////////////////////////////////////////////////////////////////////////////
	virtual bool NeedsNativePresent() override
	{
		return true;
	}

	virtual bool NeedsAdvanceBackbuffer() override
	{
		return true;
	}

	virtual bool Present(FRHIViewport* RHIViewport, IRHICommandContext& RHICmdContext, int32& InOutSyncInterval) override;
	virtual bool PresentOnSubmissionThread(int32& InOutSyncInterval) override;
	virtual void PostPresent() override;
	virtual void OnBackBufferResize() override;

protected:
	FViewport* const GetViewport() const
	{
		return Viewport;
	}

	const TSharedPtr<IDisplayClusterRenderSyncPolicy>& GetSyncPolicyObject() const
	{
		return SyncPolicy;
	}

private:
	FViewport* const Viewport;
	TSharedPtr<IDisplayClusterRenderSyncPolicy> SyncPolicy;
};
