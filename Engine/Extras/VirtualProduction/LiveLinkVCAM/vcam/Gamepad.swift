//
//  Gamepad.swift
//  vcam
//
//  Created by William Belcher on 16/3/2023.
//  Copyright Epic Games, Inc. All Rights Reserved.
//  Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//

import Foundation
import GameController


class Gamepad : GCController {
    var controller : GCController? = nil
    var id: UInt8? = nil
}
