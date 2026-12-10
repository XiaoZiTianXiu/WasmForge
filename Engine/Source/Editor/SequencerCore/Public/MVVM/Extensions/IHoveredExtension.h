// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "MVVM/ViewModelTypeID.h"

#define UE_API SEQUENCERCORE_API

namespace UE
{
namespace Sequencer
{

class IHoveredExtension
{
public:

	UE_SEQUENCER_DECLARE_VIEW_MODEL_TYPE_ID_API(UE_API, IHoveredExtension)

	virtual ~IHoveredExtension() = default;

	virtual bool IsHovered() const = 0;

	virtual void OnHovered() = 0;
	virtual void OnUnhovered() = 0;
};

class FHoveredExtensionShim : public IHoveredExtension
{
public:

	virtual bool IsHovered() const { return bIsHovered; }

	virtual void OnHovered() { bIsHovered = true; }
	virtual void OnUnhovered() { bIsHovered = false; }

protected:

	bool bIsHovered = false;
};

} // namespace Sequencer
} // namespace UE

#undef UE_API
