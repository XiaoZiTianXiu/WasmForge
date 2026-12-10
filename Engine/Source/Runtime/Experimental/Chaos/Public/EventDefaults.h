// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EventManager.h"

namespace Chaos
{
	class FEventDefaults
	{
	public:

		/**
		 * Register default event types
		 */
		static CHAOS_API void RegisterSystemEvents(FEventManager& EventManager);

	private:

		/**
		 * Register collision event gathering function & data type
		 */
		static void RegisterCollisionEvent(FEventManager& EventManager);

		/**
		 * Register breaking event gathering function & data type
		 */
		static void RegisterBreakingEvent(FEventManager& EventManager);

		/**
		 * Register trailing event gathering function & data type
		 */
		static void RegisterTrailingEvent(FEventManager& EventManager);

		/**
		 * Register sleeping event gathering function & data type
		 */
		static void RegisterSleepingEvent(FEventManager& EventManager);

		/**
		 * Register removal event gathering function & data type
		 */
		static void RegisterRemovalEvent(FEventManager& EventManager);

		/**
		* Register crumbling event gathering function & data type
		*/
		static void RegisterCrumblingEvent(FEventManager& EventManager);

	};
}
