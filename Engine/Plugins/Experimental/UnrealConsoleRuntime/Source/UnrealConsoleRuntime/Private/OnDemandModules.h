// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringView.h"
#include "UObject/NameTypes.h"

/*
 * Starting modules when something first needs them, rather than at boot. A module counts as needed when a Python
 * script names one of its types, or when a package about to load imports one of its classes.
 */
namespace UE::UnrealConsole::OnDemandModules
{
	/**
	 * Starts Module, after the runtime modules of the plugins its own plugin depends on, together with its own plugin's
	 * runtime and uncooked-only modules in loading phase order. The OnPostEngineInit handlers the started modules add run
	 * once they are all up. Skips a module its plugin says this host shouldn't load (server- or program-only, other
	 * platforms) and doesn't retry one that failed. Reason says who needed it, for the log. Game thread only.
	 *
	 * @return Whether Module is started.
	 */
	bool StartModule(FName Module, FStringView Reason);

	/**
	 * From now on, before a package loads on the game thread, start the modules that own the classes it and its hard
	 * dependencies import. The imports come from the asset registry, which reads the header of any package it hasn't
	 * gathered yet. A package loaded some other way (queued off the game thread, or by a module's startup) starts the
	 * module when the loader resolves its import on the game thread. Undone at shutdown.
	 */
	void StartModulesForPackageLoads();

	/**
	 * Runs the OnPostEngineInit handlers that modules started after boot held back until the engine's object references
	 * (the asset manager) exist. Called by the rendering bring-up, which creates them.
	 */
	void BroadcastDeferredPostEngineInit();
}
