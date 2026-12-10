// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#include <atomic>

namespace UE::Insights
{

class IAsyncOperationProgress
{
public:
	virtual void CancelCurrentAsyncOp() = 0;
	virtual void Reset() = 0;
	virtual bool ShouldCancelAsyncOp() const = 0;
};

class FAsyncOperationProgress : public IAsyncOperationProgress
{
public:
	virtual void CancelCurrentAsyncOp() override { bCancelCurrentAsyncOp.store(true); }
	virtual void Reset() override{ bCancelCurrentAsyncOp.store(false); }
	virtual bool ShouldCancelAsyncOp() const override { return bCancelCurrentAsyncOp.load(); }

private:
	std::atomic<bool> bCancelCurrentAsyncOp{ false };
};

} // namespace UE::Insights
