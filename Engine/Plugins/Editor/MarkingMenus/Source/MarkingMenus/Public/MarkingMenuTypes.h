// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Framework/Commands/UICommandInfo.h"
#include "InputCoreTypes.h"
#include "Internationalization/Text.h"
#include "Layout/WidgetPath.h"
#include "Math/Vector2D.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "MarkingMenuTypes.generated.h"

class SWindow;

/** Direction sections of a marking menu. The names double as the section names used in ToolMenus. */
UENUM(BlueprintType)
enum class EMarkingMenuSlot : uint8
{
	N,
	NE,
	E,
	SE,
	S,
	SW,
	W,
	NW,
	Overflow
};

/** Number of radial slots (N..NW). The index of a radial slot equals static_cast<int32>(Slot). */
inline constexpr int32 MarkingMenuRadialSlotCount = 8;

/** What happens to the trigger key when it is released before the menu popped up. */
enum class EMarkingMenuTapBehavior : uint8
{
	PassThrough,
	Consume
};

/** Context captured when a trigger fires. */
struct FMarkingMenuInvocation
{
	/** Widget path under the cursor at trigger time. */
	FWidgetPath WidgetPath;

	FVector2f ScreenPosition = FVector2f::ZeroVector;

	/**
	 * The invocation window's paint scale (window DPI x application scale), falling back to the DPI at ScreenPosition
	 * when there is no window. Slate units = screen pixels / DPIScale.
	 */
	float DPIScale = 1.0f;

	TWeakPtr<SWindow> Window;
	FName TriggerName;
};

/** Binds a rebindable input chord to a marking menu. */
struct FMarkingMenuTrigger
{
	FName Name;
	FName ProviderName;
	FName MenuName;

	/** The chord source, so rebinding the command rebinds the trigger. May be any registered command. */
	TSharedPtr<const FUICommandInfo> Command;

	/** Invalid means key-only. Otherwise the key passes through, and this button, pressed while the key is held, opens the menu. */
	FKey MouseButton = EKeys::Invalid;

	/** Only key-only triggers withhold their key, so key+mouse triggers ignore this. */
	EMarkingMenuTapBehavior TapBehavior = EMarkingMenuTapBehavior::PassThrough;

	/** Shown by the customization panel. Keep it last so brace initializers of the members above stay valid. */
	FText DisplayName;
};

/** Returns the section name for a slot: "N".."NW" or "Overflow". */
MARKINGMENUS_API const TCHAR* LexToString(EMarkingMenuSlot InSlot);

/** Case-sensitive parse of a section name. Leaves OutSlot untouched and returns false on failure. */
MARKINGMENUS_API bool LexTryParseString(EMarkingMenuSlot& OutSlot, const TCHAR* InText);
