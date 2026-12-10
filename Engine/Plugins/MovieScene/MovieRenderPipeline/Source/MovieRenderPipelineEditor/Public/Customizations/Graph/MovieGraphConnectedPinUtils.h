// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Layout/Visibility.h"
#include "Misc/Attribute.h"

class IDetailLayoutBuilder;
class IPropertyHandle;

namespace UE::MovieRenderPipelineEditor
{
	/**
	 * Disables the property rows of the single UMovieGraphNode being customized whose corresponding input pin is
	 * connected, so it is clear the value comes from the connection rather than the details panel. The whole row is
	 * disabled together (name, value, and inline edit-condition toggle), and a connection icon is shown to the left of
	 * the name for properties that can be driven by a pin. The state is evaluated live, so connecting or disconnecting a
	 * pin updates the panel without reselecting the node.
	 *
	 * No-op unless exactly one UMovieGraphNode is selected. Call this at the end of a node's
	 * IDetailCustomization::CustomizeDetails so that any widgets the customization set up are reused (and wrapped with the
	 * icon) rather than discarded.
	 */
	MOVIERENDERPIPELINEEDITOR_API void ApplyConnectedPinLockToNodeProperties(IDetailLayoutBuilder& InDetailBuilder);

	/**
	 * Builds an attribute that is false (disabled) while the input pin corresponding to the given property is connected on
	 * the owning UMovieGraphNode. Use this from an IPropertyTypeCustomization (whose bespoke header/child widgets are not
	 * reached by ApplyConnectedPinLockToNodeProperties) to disable those widgets while the pin is connected. Stays enabled
	 * when the owning node or pin cannot be resolved, so it is safe to apply to properties that can never be pins.
	 */
	MOVIERENDERPIPELINEEDITOR_API TAttribute<bool> MakeConnectedPinEnabledAttribute(const TSharedRef<IPropertyHandle>& InPropertyHandle);

	/**
	 * Builds an attribute that is Collapsed while the input pin corresponding to the given property is connected on the
	 * owning UMovieGraphNode (the value then comes from the connection). Use this from an IPropertyTypeCustomization to hide
	 * bespoke header/child widgets that ApplyConnectedPinLockToNodeProperties cannot reach. Stays Visible when the owning
	 * node or pin cannot be resolved, so it is safe to apply to properties that can never be pins.
	 */
	MOVIERENDERPIPELINEEDITOR_API TAttribute<EVisibility> MakeConnectedPinVisibilityAttribute(const TSharedRef<IPropertyHandle>& InPropertyHandle);
}
