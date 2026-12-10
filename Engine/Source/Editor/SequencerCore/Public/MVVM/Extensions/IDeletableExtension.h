// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "MVVM/ViewModelTypeID.h"

#define UE_API SEQUENCERCORE_API

namespace UE
{
namespace Sequencer
{

class IDeletableExtension
{
public:

	UE_SEQUENCER_DECLARE_VIEW_MODEL_TYPE_ID_API(UE_API, IDeletableExtension)

	virtual ~IDeletableExtension()= default;

	virtual bool CanDelete(FText* OutErrorMessage) const = 0;
	virtual void Delete() = 0;
};

} // namespace Sequencer
} // namespace UE

#undef UE_API
