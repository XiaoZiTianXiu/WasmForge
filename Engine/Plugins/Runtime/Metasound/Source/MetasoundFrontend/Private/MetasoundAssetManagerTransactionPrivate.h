// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "MetasoundAssetKey.h"
#include "MetasoundAssetManagerTransaction.h"
#include "MetasoundFrontendRegistryTransaction.h"


namespace Metasound::Frontend
{
	using FAssetManagerTransactionBuffer = TTransactionBuffer<FAssetManagerTransaction>;
	using FAssetManagerTransactionStream = TTransactionStream<FAssetManagerTransaction>;

	class FAssetManagerTransactor : public IMetaSoundAssetTransactor
	{
	public:
		FAssetManagerTransactor();

		TUniquePtr<FAssetManagerTransactionStream> CreateTransactionStream();
		virtual void RegisterAsset(FMetaSoundAssetKey Key) override;
		virtual void UnregisterAsset(FMetaSoundAssetKey Key) override;

	private:
		TSharedRef<FAssetManagerTransactionBuffer> TransactionBuffer;
	};
} // namespace Metasound::Frontend