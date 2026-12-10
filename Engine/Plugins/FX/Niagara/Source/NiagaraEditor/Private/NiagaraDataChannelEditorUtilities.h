// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FAssetData;
class UNiagaraDataChannel;

namespace UE::Niagara::DataChannelEditorUtilities
{
	void AsyncLoadAllDataChannels();

	/**
	Iterate all the available data channels
	Note: Waits on all async data channel loads to complete.
	*/
	void ForEachDataChannel(TFunctionRef<void(UNiagaraDataChannel*)> Func);

	/**
	Iterate all the data channel assets
	Note: Does not flush the async loading queue
	*/
	void ForEachDataChannelAsset(TFunctionRef<void(const FAssetData&)> Func);
}
