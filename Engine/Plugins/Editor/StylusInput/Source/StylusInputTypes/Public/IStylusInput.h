// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Header-only module: no STYLUSINPUTTYPES_API, no out-of-line definitions, no dependency other than Core.
// Consumers may reference this module through an include path alone (Public/PrivateIncludePathModuleNames, no link);
// see StylusInput/README.md, "Dependencies".

#pragma once

#include <StylusInputInstance.h>
#include <Features/IModularFeature.h>
#include <Features/IModularFeatures.h>
#include <UObject/NameTypes.h>

class SWindow;

namespace UE::StylusInput
{
	/**
	 * Modular feature through which stylus input is obtained without depending on the StylusInput module.
	 *
	 * Registered by the StylusInput module in its StartupModule (Default loading phase), before any backend registers in
	 * PostDefault, so availability does not imply that a backend exists: CreateInstance may still return nullptr.
	 * Absent when the StylusInput plugin is disabled or its module is not loaded (Program targets, uncooked game targets, `-game`).
	 *
	 * Instances are owned by the backend modules and are destroyed when those shut down, which happens before this feature
	 * is unregistered. Release instances before that (Slate widgets are torn down before modules unload) and never use an
	 * instance after the feature has gone; IModularFeatures::OnModularFeatureUnregistered is a late signal, not a guard.
	 *
	 * How to consume it with or without a dependency on the plugin: StylusInput/README.md, "Dependencies".
	 */
	class IStylusInput : public IModularFeature
	{
	public:
		static FName GetModularFeatureName()
		{
			static FName FeatureName = "StylusInput";
			return FeatureName;
		}

		virtual ~IStylusInput() = default;

		/**
		 * Provides the registered implementation, or nullptr while the StylusInput plugin is disabled or its module is not loaded.
		 * Safe to call from any thread; do not cache the result across module shutdown.
		 *
		 * @returns The implementation, or nullptr if none is registered.
		 */
		static IStylusInput* GetPtr()
		{
			IModularFeatures::FScopedLockModularFeatureList Lock;
			return static_cast<IStylusInput*>(IModularFeatures::Get().GetModularFeatureImplementation(GetModularFeatureName(), 0));
		}

		/**
		 * @returns True if an implementation is registered, i.e. the StylusInput plugin is enabled and its module is loaded.
		 */
		static bool IsAvailable()
		{
			return GetPtr() != nullptr;
		}

		/**
		 * Creates a stylus input instance for a given window. Call on the game thread.
		 * Any call to this function that returns a valid instance pointer should have a corresponding call to @see #ReleaseInstance.
		 *
		 * @param Window The window the stylus input is mapped to.
		 * @returns The stylus input instance for the given window or a nullptr if no valid interface is available or the instance could not be initialized.
		 */
		virtual IStylusInputInstance* CreateInstance(SWindow& Window) = 0;

		/**
		 * Releases any resources held for the given stylus input instance. Call on the game thread.
		 * This function should be called for any corresponding successful call to @see #CreateInstance, e.g. when stylus input is no longer needed or the window
		 * related to the instance is destroyed.
		 *
		 * @param Instance The stylus input instance to be released.
		 * @returns True if the given instance is not a nullptr and was successfully released.
		 */
		virtual bool ReleaseInstance(IStylusInputInstance* Instance) const = 0;
	};
}
