// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <carbon/Common.h>
#include <nls/geometry/Camera.h>
#include <nls/geometry/RigidSolve.h>
#include <nls/math/Math.h>

#include <vector>

CARBON_NAMESPACE_BEGIN(TITAN_NAMESPACE)

QRigidMotion<float> RigidICP(const Eigen::Matrix<float, 3, -1>& srcPts,
                             const Eigen::Matrix<float, 3, -1>& srcNormals,
                             const std::vector<int>& srcIndices,
                             const Camera<float>& targetCamera,
                             const Eigen::Matrix<float, 4, -1>& targetDepthAndNormals,
                             const QRigidMotion<float>& inputRigidMotion,
                             const int numIterations);

QRigidMotion<float> RigidICPFast(const Eigen::Matrix<float, 3, -1>& srcPts,
                                 const Eigen::Matrix<float, 3, -1>& srcNormals,
                                 const std::vector<int>& srcIndices,
                                 const Camera<float>& targetCamera,
                                 const Eigen::Matrix<float, 4, -1>& targetDepthAndNormals,
                                 const QRigidMotion<float>& inputRigidMotion,
                                 const int numIterations);

CARBON_NAMESPACE_END(TITAN_NAMESPACE)
