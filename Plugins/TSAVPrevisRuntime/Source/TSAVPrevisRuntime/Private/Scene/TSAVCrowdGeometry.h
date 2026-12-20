// Copyright TSAV. All Rights Reserved.
#pragma once

class UStaticMesh;

namespace TSAVCrowd
{
    enum class EShape { Body, Face, Hair, Legs };
    UStaticMesh* Shape(EShape Kind);
}
