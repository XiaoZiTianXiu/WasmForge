// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Tokens/IDisplayClusterMoviePipelineToken.h"

namespace UE::DisplayClusterMoviePipeline
{
	/**
	 * Registry of all nDisplay tokens.
	 * Created on first use and immutable afterwards.
	 *
	 * Usage:
	 *   for (const TSharedRef<const IToken>& Token : FTokenRegistry::Get().GetTokens())
	 */
	class FTokenRegistry
	{
	public:
		/** Returns the registry with all built-in tokens. */
		static const FTokenRegistry& Get();

		/** All tokens, in registration order. */
		TConstArrayView<TSharedRef<const IToken>> GetTokens() const
		{
			return Tokens;
		}

		/** The subset of tokens used to generate camera name for nDisplay viewports, in specific order. */
		TConstArrayView<TSharedRef<const IToken>> GetCameraNameTokens() const
		{
			return CameraNameTokens;
		}

		/**
		 * Finds a token by its name (see IToken::GetTokenName()), e.g. "ndisplay_node".
		 * Returns nullptr if the name is empty or no token has it.
		 *
		 * @param InTokenName  Token name, without braces.
		 */
		TSharedPtr<const IToken> FindToken(const FStringView InTokenName) const;

	private:
		/** Registers the built-in tokens. */
		FTokenRegistry();

	private:
		/** All tokens, in registration order. */
		TArray<TSharedRef<const IToken>> Tokens;

		/** The subset of tokens used to generate camera name for nDisplay viewports, in specific order. */
		TArray<TSharedRef<const IToken>> CameraNameTokens;
	};
} //~ namespace UE::DisplayClusterMoviePipeline
