// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"

namespace UE::GraphDsl
{
	// Last canonical baseline for one asset, domain and scope, used for revision and staleness checks.
	struct FGraphDslSession
	{
		// Session identity.
		FString AssetPath;
		FString Scope;

		// The domain that read the baseline.
		// Two domains can read one asset and scope, and each keeps its own baseline.
		FName DomainName;

		// Canonical text used as the next Edit baseline.
		FString BaselineText;

		// Parsed BaselineText with node IDs and exact positions retained for diffing.
		TArray<FDslForm> AnnotatedForms;

		// True when BaselineText included positions.
		bool bPositionsInText = false;

		// Token the caller must supply to edit this baseline.
		FString RevisionToken;

		// Domain change counter at record time; zero when unavailable.
		uint64 DomainChangeCounter = 0;
	};

	// Per-(asset, domain, scope) sessions. Any asset write invalidates every domain and scope.
	class FGraphDslSessionManager
	{
	public:
		// Replaces the session for the same asset, domain and scope.
		GRAPHDSL_API void Record(FGraphDslSession Session);

		// Returns the matching session, or null when none has been recorded.
		// FGraphDslService records every session under its domain's name, so a lookup with NAME_None finds only a session recorded without a domain.
		GRAPHDSL_API const FGraphDslSession* Find(const FString& AssetPath, const FString& Scope, FName DomainName = NAME_None) const;

		// Removes the session for one asset, scope and domain, if any.
		// Removes nothing when DomainName differs from the one the session was recorded under.
		// InvalidateAsset drops every domain.
		GRAPHDSL_API void Remove(const FString& AssetPath, const FString& Scope, FName DomainName = NAME_None);

		// Invalidates every domain and scope of the asset.
		GRAPHDSL_API void InvalidateAsset(const FString& AssetPath);

		// Removes all recorded sessions.
		GRAPHDSL_API void Reset();

		// Short SHA1 prefix of Text's UTF-8 bytes.
		GRAPHDSL_API static FString ComputeRevisionToken(const FString& Text);

	private:
		static FString MakeKey(const FString& AssetPath, const FString& Scope, FName DomainName);

		TMap<FString, FGraphDslSession> Sessions;
	};
}
