// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TTMLSubtitleHandler.h"
#include "Templates/SharedPointer.h"

namespace Electra { class FParamDict; }
namespace Electra { class FTimeValue; }

namespace ElectraTTMLParser
{
class ITTMLXMLElement;

class ITTMLSubtitleList : public ITTMLSubtitleHandler
{
public:
	static TSharedPtr<ITTMLSubtitleList, ESPMode::ThreadSafe> Create();
	
	virtual ~ITTMLSubtitleList() = default;
	virtual const FString& GetLastErrorMessage() const = 0;

	virtual bool CreateFrom(TSharedPtr<ITTMLXMLElement, ESPMode::ThreadSafe> InTTMLTT, const Electra::FTimeValue& InDocumentStartTime, const Electra::FTimeValue& InDocumentDuration, const Electra::FParamDict& InOptions) = 0;
};

}
