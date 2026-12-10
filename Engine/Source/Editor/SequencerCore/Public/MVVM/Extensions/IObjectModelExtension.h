// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "MVVM/ViewModelTypeID.h"
#include "UObject/WeakObjectPtrFwd.h"

#define UE_API SEQUENCERCORE_API

namespace UE::Sequencer
{

/**
 * An extension that is used for view models that represent UObject data
 */
class IObjectModelExtension
{
public:

	UE_SEQUENCER_DECLARE_VIEW_MODEL_TYPE_ID_API(UE_API, IObjectModelExtension)

	virtual ~IObjectModelExtension()= default;

	virtual void InitializeObject(TWeakObjectPtr<> InWeakObject) = 0;
	virtual UObject* GetObject() const = 0;
};

} // namespace UE::Sequencer

#undef UE_API
