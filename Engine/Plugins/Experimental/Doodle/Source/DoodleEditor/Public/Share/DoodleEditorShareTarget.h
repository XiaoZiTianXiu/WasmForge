// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"
#include "Misc/Optional.h"
#include "Textures/SlateIcon.h"
#include "UObject/NameTypes.h"

#define UE_API DOODLEEDITOR_API

class FUICommandInfo;

namespace UE::Doodle
{

struct FShareRequest;

enum class EShareTargetCategory : uint8
{
	/** For generic targets like Copy, Save to PNG, etc. */
	General,

	/** For a specific system (e.g. Save with World Bookmark) */
	Apps,

	Default = Apps,
};

/** Metadata of the share target */
struct FShareTargetMetadata
{
	UE_API static FShareTargetMetadata Create(TSharedPtr<FUICommandInfo> InCommandInfo, EShareTargetCategory InCategory);

	FName Name;
	TOptional<FText> DisplayName;
	TOptional<FText> ToolTip;
	TOptional<FSlateIcon> Icon;
	TSharedPtr<FUICommandInfo> CommandInfo;
	EShareTargetCategory Category = EShareTargetCategory::Default;
};

/**
 * A target a doodle drawing can be shared to.
 * Implementations need to be registered with the Share Target Registry.
 * @see UE::Doodle::FShareTargetRegistry
 */
class IShareTarget
{
public:
	virtual ~IShareTarget() = default;

	/** Returns the metadata used to present this share target in the share menu. Queried each time the menu is built. */
	virtual FShareTargetMetadata GetMetadata() const = 0;

	/** Returns true if this share target can accept the given request, false to leave it out of the menu */
	virtual bool IsCompatible(const FShareRequest& InRequest) const = 0;

	/** Accepts the share request. Returns true if the drawing was shared successfully */
	virtual bool Share(const FShareRequest& InRequest) = 0;
};

} // UE::Doodle

#undef UE_API
