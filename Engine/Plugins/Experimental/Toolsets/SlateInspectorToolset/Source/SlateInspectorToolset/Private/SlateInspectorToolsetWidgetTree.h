// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FChildren;
class SWidget;

namespace UE::SlateInspectorToolset::Private
{
	/**
	 * The children to walk under Widget. A caching SInvalidationPanel or a retaining SRetainerWidget reports none,
	 * which would hide everything under it (eg: graph editor nodes), so those fall back to the reflector's list.
	 */
	FChildren* GetChildrenToWalk(SWidget& Widget);
} // namespace UE::SlateInspectorToolset::Private
