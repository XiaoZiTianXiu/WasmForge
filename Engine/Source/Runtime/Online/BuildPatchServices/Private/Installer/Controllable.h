// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

namespace BuildPatchServices
{
	/**
	 * Defines the interface to be implemented by any controllable class.
	 */
	class IControllable
	{
	public:
		virtual ~IControllable() = default;

		/**
		 * Sets whether the class should pause current activities and wait.
		 * @param bIsPaused     True if the class should pause.
		 */
		virtual void SetPaused(bool bIsPaused) = 0;

		/**
		 * Called to instruct the class to cease all activity, and perform any shutdown.
		 */
		virtual void Abort() = 0;

		/**
		 * Return to default state without destructing the object.
		 */
		virtual void Reset() = 0;
	};
}
