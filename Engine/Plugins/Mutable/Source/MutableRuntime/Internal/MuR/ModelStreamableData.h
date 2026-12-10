// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::Mutable::Private
{
	/** Opaque handle to the host-owned data backing a model's external (streamed) files.
	 *
	 * The runtime never interprets this data: it only keeps it alive for as long as the FModel it
	 * belongs to. The host's FModelReader implementation owns the concrete type and downcasts back
	 * to it when servicing read requests.
	 *
	 * Anchoring the data here means that anything holding the FModel alive - a live instance, an
	 * in-flight streaming operation - transitively keeps the data it needs alive, without every
	 * such holder having to carry an explicit reference to it.
	 */
	class FModelStreamableDataBase
	{
	public:
		virtual ~FModelStreamableDataBase() = default;

		virtual bool DoesBlockExist(uint32 BlockKey) = 0;
	};
}
