// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasServiceRegistry.h"

/**
 * The one service registry this process uses, plus the project setting that decides how it is read.
 *
 * Same shape and the same reasons as FUnrealCanvasManifestCache: everything that describes a generator node
 * -- the details panel, a model picker, a future run coordinator's pre-flight -- needs the registry,
 * and N copies fetched independently would mean N versions of "which models exist" in flight at once
 * with no single place to invalidate when the editor is pointed at a different server.
 *
 * `strictApproval` is fetched alongside rather than by each caller because it is not optional context:
 * FUnrealCanvasServiceRegistry::GetExecutability takes it as an argument, so a caller that has the registry
 * and not the flag cannot answer "may this run?" at all. It is fetched SECOND and its failure is not
 * a failure of the load -- a server that serves a registry and no project config is a normal dev-mode
 * server, and refusing to describe 82 models because of a missing boolean would be absurd.
 *
 * Not thread-safe by design -- game thread only, like the HTTP completion delegates it is built on.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasServiceRegistryCache
{
public:
	static FUnrealCanvasServiceRegistryCache& Get();

	/** True once a registry fetch has succeeded. A failed fetch leaves this false and the registry empty. */
	bool IsLoaded() const { return bLoaded; }

	/** Empty (and `IsValid()` false) until a fetch succeeds. */
	const FUnrealCanvasServiceRegistry& GetRegistry() const { return Registry; }

	/** This project's approval mode. False until known, which is also the answer when there is no
	 *  project -- see FUnrealCanvasServerClient::FetchStrictApproval. */
	bool IsStrictApproval() const { return bStrictApproval; }

	/**
	 * Fetch the registry if it is not already here, then run OnDone.
	 *
	 * OnDone runs immediately and synchronously when the registry is already loaded. Callers must be
	 * safe against that -- in particular, do not assume a widget's Construct has finished.
	 */
	void EnsureLoaded(TFunction<void(bool bSuccess, const FText& Error)> OnDone);

	/** Drop the registry so the next EnsureLoaded refetches. For "I pointed the editor at a different
	 *  server" and for tests. */
	void Invalidate();

private:
	void FinishLoad(bool bAccepted, const FText& Error);

	FUnrealCanvasServiceRegistry Registry;
	bool bLoaded = false;
	bool bStrictApproval = false;
	bool bFetchInFlight = false;

	/** Callers that arrived mid-fetch. Drained once, in arrival order, when the fetch settles. */
	TArray<TFunction<void(bool, const FText&)>> Waiters;

	/** Bumped by Invalidate(). A response from an older generation describes a server we are no longer
	 *  pointed at, so it is drained as a failure rather than installed. */
	uint32 Generation = 0;
};
