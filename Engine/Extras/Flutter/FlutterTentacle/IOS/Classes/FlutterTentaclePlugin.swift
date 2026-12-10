// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import Flutter
import UIKit

public class FlutterTentaclePlugin: NSObject, FlutterPlugin {
  static var tentacleApi: FlutterTentacleApi?
  
  public static func register(with registrar: FlutterPluginRegistrar) {
    tentacleApi = FlutterTentacleApi(binaryMessenger: registrar.messenger())
  }
}
