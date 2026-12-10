// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"

namespace UE::Kimodo
{
	// Loads the request manifest text into OutManifest. Returns false while the file cannot be read yet.
	using FCorrectionManifestReader = TFunctionRef<bool(FString& OutManifest, const FString& ManifestPath)>;

	// Composes the request file paths inside an exchange directory. A ticking caller keeps the result
	// alongside the directory, which is fixed for the worker's lifetime.
	void MakeCorrectionRequestPaths(const FString& ExchangeDir, FString& OutRequestManifestPath, FString& OutRequestBlobPath);

	// Services a pending motion-correction request the out-of-process inference worker wrote into
	// its exchange directory (see FAnimGenOfflineModule::GetWorkerExchangeDir). The worker cannot
	// reach the native correction directly, so it writes a manifest plus a float blob and blocks
	// until the editor writes the corrected arrays back. Called from
	// UKimodoPoseGeneratorEditor::TickInference on the game thread. Returns true when a request was serviced.
	bool ServiceWorkerCorrectionRequests(const FString& ExchangeDir, const FString& RequestManifestPath,
	                                     const FString& RequestBlobPath);

	// Reads the manifest through ManifestReader instead of from disk, so a caller can make that read fail
	// and reach the retry budget on platforms where a file cannot be locked against readers.
	bool ServiceWorkerCorrectionRequests(const FString& ExchangeDir, const FString& RequestManifestPath,
	                                     const FString& RequestBlobPath, FCorrectionManifestReader ManifestReader);

	// Composes the request paths on every call, for callers that do not run per tick.
	bool ServiceWorkerCorrectionRequests(const FString& ExchangeDir);
}
