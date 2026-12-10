// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"

struct FNavLogWidgetRef;

namespace NavLogCompactPath
{
	// A node is "anonymous" when its debug label carries an inline-C++ source signature
	// ("... [<file>.cpp(<line>)]"), i.e. a Slate widget created inline rather than a named
	// UMG/Blueprint widget.
	bool IsAnonymousNode(const FNavLogWidgetRef& Node);

	// Project a full root->leaf path down to named/Blueprint nodes only. The leaf (last node)
	// is always kept so the target widget is never dropped.
	void BuildCompactPath(const TArray<FNavLogWidgetRef>& Full, TArray<FNavLogWidgetRef>& Out);
}
