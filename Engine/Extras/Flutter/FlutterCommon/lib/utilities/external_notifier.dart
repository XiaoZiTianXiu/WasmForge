// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import 'package:flutter/material.dart';

/// An extension of ChangeNotifier that allows [notifyListeners] to be called externally.
class ExternalNotifier extends ChangeNotifier {
  void notifyListeners() {
    // This function is normally protected, but we want to make it public for this class.
    super.notifyListeners();
  }
}
