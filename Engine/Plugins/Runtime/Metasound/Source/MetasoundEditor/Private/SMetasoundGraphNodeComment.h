// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "SGraphNodeComment.h"

namespace Metasound
{
	namespace Editor
	{
		class SMetasoundGraphNodeComment : public SGraphNodeComment
		{
		public:
			// SNodePanel::SNode interface
			virtual void MoveTo(const FVector2f& NewPosition, FNodeSet& NodeFilter, bool bMarkDirty = true) override;
			// End of SNodePanel::SNode interface
		};
	} // namespace Editor
} // namespace Metasound
