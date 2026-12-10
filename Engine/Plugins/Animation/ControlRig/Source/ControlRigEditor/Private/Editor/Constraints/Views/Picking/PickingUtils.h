// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Editor/Constraints/Views/Picking/PickConstraintTargetWorkflow.h"

class AActor;
class USceneComponent;

namespace UE::ControlRigEditor::PickingUtils
{
/**
 * Opens a socket-chooser popup for InComponentsWithSockets (choosing the component first when there is more than one).
 * When the user picks a socket, the refined target is reported through InOnConstrainableChanged.
 */
void OpenSocketChooser(const TArray<USceneComponent*>& InComponentsWithSockets, FOnConstrainableChanged InOnConstrainableChanged);

/**
 * Opens a socket-chooser popup for InActor when it exposes any sockets (choosing the component first when there is more
 * than one). When the user picks a socket, the refined target (the owning actor, the chosen component and the socket) is
 * reported through InOnConstrainableChanged.
 *
 * @return Whether the chooser was opened, i.e. whether InActor had any sockets to choose from.
 */
bool OpenSocketChooserIfActorHasSockets(AActor* InActor, FOnConstrainableChanged InOnConstrainableChanged);

}
