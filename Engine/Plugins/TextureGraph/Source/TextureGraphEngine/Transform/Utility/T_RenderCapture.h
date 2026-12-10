// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Transform/BlobTransform.h"
#include "Job/Job.h"
#include "Model/Mix/MixUpdateCycle.h"

#define UE_API TEXTUREGRAPHENGINE_API

class T_BeginRenderCapture : public BlobTransform
{
public:
	UE_API T_BeginRenderCapture();
	UE_API virtual							~T_BeginRenderCapture() override;

	UE_API virtual Device* TargetDevice(size_t index) const override;
	UE_API virtual AsyncTransformResultPtr	Exec(const TransformArgs& args) override;

	virtual bool					GeneratesData() const override { return false; }

	////////////////////////////////////////////////////////////////////////// 
	/// Static functions
	//////////////////////////////////////////////////////////////////////////
	static UE_API JobUPtr					CreateJob(MixUpdateCyclePtr cycle, int32 targetId);
};


class T_EndRenderCapture : public BlobTransform
{
public:
	UE_API T_EndRenderCapture();
	UE_API virtual							~T_EndRenderCapture() override;

	UE_API virtual Device* TargetDevice(size_t index) const override;
	UE_API virtual AsyncTransformResultPtr	Exec(const TransformArgs& args) override;

	virtual bool					GeneratesData() const override { return false; }

	////////////////////////////////////////////////////////////////////////// 
	/// Static functions
	//////////////////////////////////////////////////////////////////////////
	static UE_API JobUPtr					CreateJob(MixUpdateCyclePtr cycle, int32 targetId);
};

#undef UE_API
