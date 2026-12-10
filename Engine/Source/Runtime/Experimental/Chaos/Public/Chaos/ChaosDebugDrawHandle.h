// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Misc/CoreMiscDefines.h"

namespace Chaos
{
	class IDebugDrawInterface;

	/** Const handle: only const IDebugDrawInterface methods are callable through this view. */
	class FConstDebugDrawHandle
	{
	public:
		FConstDebugDrawHandle() = delete;
		UE_INTERNAL explicit FConstDebugDrawHandle(const IDebugDrawInterface& InImpl) : Impl(InImpl) {}

		UE_INTERNAL const IDebugDrawInterface& GetInterface() const { return Impl; }

	private:
		const IDebugDrawInterface& Impl;
	};

	/** Mutable handle: callers may invoke any IDebugDrawInterface method (including mutators like SetColor). */
	class FDebugDrawHandle
	{
	public:
		FDebugDrawHandle() = delete;
		UE_INTERNAL explicit FDebugDrawHandle(IDebugDrawInterface& InImpl) : Impl(InImpl) {}

		UE_INTERNAL IDebugDrawInterface& GetInterface() const { return Impl; }

		/** Implicit demotion to a const view. Used when passing to helpers that only need const access. */
		operator FConstDebugDrawHandle() const { return FConstDebugDrawHandle(Impl); }

	private:
		IDebugDrawInterface& Impl;
	};
}
