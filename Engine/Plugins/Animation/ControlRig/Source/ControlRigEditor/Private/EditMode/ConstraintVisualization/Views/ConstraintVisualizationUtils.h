// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FPrimitiveDrawInterface;

namespace UE::ControlRigEditor
{
class FConstraintVisualizationModel;
}

namespace UE::ControlRigEditor::ConstraintVisualizationUtils
{
/** Draws each visualized constraint held by InModel: a dot on the parent and child, joined by a line. */
void DrawConstraints(FPrimitiveDrawInterface* PDI, const FConstraintVisualizationModel& InModel);
}
