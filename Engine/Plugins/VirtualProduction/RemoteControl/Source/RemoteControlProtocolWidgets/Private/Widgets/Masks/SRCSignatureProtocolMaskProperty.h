// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/Masks/SRCProtocolMaskTriplet.h"

class IPropertyHandle;
struct FRCSignatureProtocolAction;

class SRCSignatureProtocolMaskProperty : public SRCProtocolMaskTriplet
{
public:
	SLATE_BEGIN_ARGS(SRCSignatureProtocolMaskProperty) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs
		, const TSharedRef<IPropertyHandle>& InMaskPropertyHandle
		, TConstArrayView<const FRCSignatureProtocolAction*> InProtocolActions);

private:
	//~ Begin SRCProtocolMaskTriplet
	virtual ECheckBoxState IsMaskEnabled(ERCMask InMaskBit) const override;
	virtual void SetMaskEnabled(ECheckBoxState InNewState, ERCMask InNewMaskBit) override;
	//~ End SRCProtocolMaskTriplet

	TSharedPtr<IPropertyHandle> MaskPropertyHandle;
};
