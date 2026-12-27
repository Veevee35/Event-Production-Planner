// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class ATSAVModel;
class UWorld;

/** Centimetres. The seat looks along local +X. Pitches are centre to centre. */
struct FTSAVSeatingGrid
{
    double Width=50., Depth=55., ColumnPitch=55., RowPitch=95., Yaw=0., Aisle=120., Margin=0.;
    int32 ColumnsPerBlock=0, RowsPerBlock=0, Limit=20000;
    /** Optional crop in world XY. Invalid means the complete picked surface. */
    FBox2D Bounds{ForceInit};
};

struct FTSAVSeatingSurface
{
    /** Consecutive triples in world space. The normal always points up. */
    TArray<FVector> Triangles;
    FVector Hit=FVector::ZeroVector, Normal=FVector::UpVector;
    TWeakObjectPtr<ATSAVModel> Model;

    static bool HasRoom(UWorld* World);
    /** Lightweight placement query. Leaves the existing triangle selection alone. */
    bool Trace(UWorld* World,const FVector& Origin,const FVector& Direction,FString& Error);
    /** Single triangle, or a continuous surface including material seams and T junctions. */
    bool Pick(UWorld* World,const FVector& Origin,const FVector& Direction,bool bSingleTriangle,FString& Error);
    bool Layout(const FTSAVSeatingGrid& Grid,TArray<FVector>& Centers,FString& Error,bool bAtHit=false) const;
#if !UE_BUILD_SHIPPING
    static bool Review();
#endif
};
