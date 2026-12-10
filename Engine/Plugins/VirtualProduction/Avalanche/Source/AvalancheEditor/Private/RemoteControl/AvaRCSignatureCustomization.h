// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UI/Signature/IRCSignatureCustomization.h"

class FAvaRCSignatureCustomization : public IRCSignatureCustomization
{
	//~ Begin IRCSignatureCustomization
	virtual bool CanAcceptDrop(const FDragDropEvent& InDragDropEvent, IRCSignatureItem* InSignatureItem) const override;
	virtual FReply AcceptDrop(const FDragDropEvent& InDragDropEvent, IRCSignatureItem* InSignatureItem) const override;
	//~ End IRCSignatureCustomization
};
