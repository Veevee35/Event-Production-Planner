// Copyright TSAV. All Rights Reserved.
#include "TSAVSeatingSurface.h"

#include "Imports/TSAVModel.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "ProceduralMeshComponent.h"
#include "StaticMeshResources.h"
#include "Algo/BinarySearch.h"

namespace TSAVSeatingGeometry
{
    static bool IsRoom(const ATSAVModel& Actor)
    {
        return !Actor.IsActorBeingDestroyed() && !Actor.IsHidden() &&
            !Actor.GetSpec().bStage && !Actor.GetSpec().Empty();
    }

    // Read the actual rendered vertices instead of ticking a second, transformed
    // copy of the imported room. Section indices and transforms reflect the user's
    // current asset scale, axis correction, room pivot and upstage bearing.
    template<typename FVisitor>
    static bool Visit(ATSAVModel& Room,FVisitor&& Visitor)
    {
        if (Room.GetSpec().CookedPath.IsEmpty())
        {
            auto* Mesh=Room.FindComponentByClass<UProceduralMeshComponent>();
            if (!Mesh || !Mesh->IsVisible()) return false;
            bool bFound=false;
            for (int32 S=0; S<Mesh->GetNumSections(); ++S)
            {
                const auto* Section=Mesh->GetProcMeshSection(S);
                if (!Section || !Section->bSectionVisible) continue;
                const auto& Points=Section->ProcVertexBuffer;
                const auto& Indices=Section->ProcIndexBuffer;
                Visitor(Mesh->GetComponentTransform(),Indices.Num(),
                    [&](int32 I) { return Points[Indices[I]].Position; });
                bFound|=Indices.Num()>=3;
            }
            return bFound;
        }
        const auto* Asset=Room.FindComponentByClass<UStaticMeshComponent>();
        UStaticMesh* Static=Asset && Asset->IsVisible()?Asset->GetStaticMesh().Get():nullptr;
        const auto* Data=Static?Static->GetRenderData():nullptr;
        const auto* LOD=Data?Data->GetCurrentFirstLOD(0):nullptr;
        if (!LOD || !LOD->IndexBuffer.GetAllowCPUAccess() || !LOD->IndexBuffer.GetIndexDataSize()) return false;
        const auto& Positions=LOD->VertexBuffers.PositionVertexBuffer;
        if (!Positions.GetAllowCPUAccess() || !Positions.GetVertexData()) return false;
        const auto Indices=LOD->IndexBuffer.GetArrayView();
        if (!Indices.Num() || Indices.Num()>1500000) return false;
        Visitor(Asset->GetComponentTransform(),Indices.Num(),
            [&](int32 I) { return FVector(Positions.VertexPosition(Indices[I])); });
        return true;
    }

    // Two-sided ray test. Exporters disagree about face winding and many rooms
    // include mirrored scales, so determine the upward side in world space.
    static bool Ray(const FVector& Origin,const FVector& Direction,const FVector& A,
                    const FVector& B,const FVector& C,double& Distance)
    {
        const FVector U=B-A, V=C-A, H=Direction^V;
        const double Det=U|H;
        if (FMath::Abs(Det)<1.e-15) return false;
        const FVector Offset=Origin-A;
        const double S=(Offset|H)/Det;
        if (S<-1.e-8 || S>1.+1.e-8) return false;
        const FVector Cross=Offset^U;
        const double T=(Direction|Cross)/Det;
        if (T<-1.e-8 || S+T>1.+1.e-8) return false;
        Distance=(V|Cross)/Det;
        return Distance>0.;
    }

    struct FHit
    {
        double Distance=TNumericLimits<double>::Max();
        FVector Points[3];
        FVector Normal=FVector::UpVector;
        ATSAVModel* Model=nullptr;

        void Test(const FTransform& Transform,const FVector& Origin,const FVector& Direction,
                  const FVector& WorldDirection,ATSAVModel* Room,const FVector& A,const FVector& B,const FVector& C)
        {
            double D;
            if (!Ray(Origin,Direction,A,B,C,D) || D>=Distance) return;
            const FVector P=Transform.TransformPosition(A);
            const FVector Q=Transform.TransformPosition(B);
            const FVector R=Transform.TransformPosition(C);
            FVector N=((Q-P)^(R-P)).GetSafeNormal();
            if (N.Z<0.) N=-N;
            if (N.Z<.70710678 || (N|WorldDirection)>=0.) return;
            Distance=D;
            Points[0]=P; Points[1]=Q; Points[2]=R;
            Normal=N;
            Model=Room;
        }
    };

    static bool Closest(FTSAVSeatingSurface& Out,FHit& Best,UWorld* World,const FVector& Origin,
                        const FVector& Direction,FString& Error)
    {
        Error.Reset();
        const FVector Dir=Direction.GetSafeNormal();
        if (!World || Origin.ContainsNaN() || Direction.ContainsNaN() || Dir.IsNearlyZero())
        {
            Error=TEXT("Click a surface in the 3D view.");
            return false;
        }
        bool bRoom=false, bReadable=false;
        for (TActorIterator<ATSAVModel> It(World); It; ++It)
        {
            if (!IsRoom(**It)) continue;
            bRoom=true;
            bReadable|=Visit(**It,[&](const FTransform& Transform,int32 Count,const auto& Vertex)
            {
                const FVector O=Transform.InverseTransformPosition(Origin);
                // Preserve the world-space ray parameter under nonuniform scale.
                const FVector V=Transform.InverseTransformVector(Dir);
                for (int32 I=0; I+2<Count; I+=3)
                    Best.Test(Transform,O,V,Dir,*It,Vertex(I),Vertex(I+1),Vertex(I+2));
            });
        }
        if (!Best.Model)
        {
            Error=!bRoom?TEXT("Import a room model to select a surface."):
                !bReadable?TEXT("The mesh has no readable faces. Import a room from OBJ, SKP or STL."):
                TEXT("Click the top of a floor, landing or ramp up to 45 degrees.");
            return false;
        }
        Out.Hit=Origin+Best.Distance*Dir;
        Out.Normal=Best.Normal;
        Out.Model=Best.Model;
        return true;
    }

    // A room may contain multiple separate balconies on one plane. Group edges
    // by their supporting line, then join faces only for positive-length overlap.
    // This welds exporter splits, even when one long edge meets many short ones,
    // without crossing a gap or a single shared corner.
    struct FEdge
    {
        int32 Slope;
        int64 Offset;
        double Start, End;
        int32 Face;

        bool operator<(const FEdge& Other) const
        {
            if (Slope!=Other.Slope) return Slope<Other.Slope;
            if (Offset!=Other.Offset) return Offset<Other.Offset;
            return Start<Other.Start;
        }
    };

    static void Connected(TArray<FVector>& Faces)
    {
        // Some room exporters emit the back of each polygon as a separate
        // reversed triangle. Count its area just once, even across materials,
        // so duplicate faces cannot bridge a missing piece of floor.
        if (Faces.Num()>3)
        {
            TSet<TTuple<FVector,FVector,FVector>> Seen;
            const auto Less=[](const FVector& A,const FVector& B)
            {
                if (A.X!=B.X) return A.X<B.X;
                if (A.Y!=B.Y) return A.Y<B.Y;
                return A.Z<B.Z;
            };
            int32 Write=0;
            for (int32 I=0; I<Faces.Num(); I+=3)
            {
                FVector A=Faces[I],B=Faces[I+1],C=Faces[I+2];
                if (Less(B,A)) Swap(B,A);
                if (Less(C,B)) Swap(C,B);
                if (Less(B,A)) Swap(B,A);
                bool bDuplicate=false;
                Seen.Add(MakeTuple(A,B,C),&bDuplicate);
                if (!bDuplicate)
                    for (int32 V=0; V<3; ++V) Faces[Write++]=Faces[I+V];
            }
            Faces.SetNum(Write,EAllowShrinking::No);
        }
        const int32 Count=Faces.Num()/3;
        if (Count<2) return;
        TArray<FEdge> Edges;
        Edges.Reserve(Faces.Num());
        const FVector Origin=Faces[0];
        for (int32 I=0; I<Faces.Num(); ++I)
        {
            const FVector P=Faces[I]-Origin,Q=Faces[I%3==2?I-2:I+1]-Origin;
            const bool bX=FMath::Abs(P.X-Q.X)>=FMath::Abs(P.Y-Q.Y);
            const double A=bX?P.X:P.Y, B=bX?Q.X:Q.Y;
            if (FMath::Abs(B-A)<.001) continue;
            const double Slope=(bX?Q.Y-P.Y:Q.X-P.X)/(B-A);
            const double Intercept=(bX?P.Y:P.X)-Slope*A;
            Edges.Add(FEdge{FMath::RoundToInt32(Slope*100000.)+(bX?0:300000),
                FMath::RoundToInt64(Intercept*100.),FMath::Min(A,B),FMath::Max(A,B),I/3});
        }
        Edges.Sort();
        TArray<int32> Parent;
        Parent.Reserve(Count);
        for (int32 I=0; I<Count; ++I) Parent.Add(I);
        auto Root=[&](int32 Index)
        {
            while (Index!=Parent[Index])
            {
                Parent[Index]=Parent[Parent[Index]];
                Index=Parent[Index];
            }
            return Index;
        };
        const FEdge* Active=nullptr;
        for (const FEdge& Edge:Edges)
        {
            if (!Active || Edge.Slope!=Active->Slope || Edge.Offset!=Active->Offset ||
                Edge.Start>=Active->End-.001)
            {
                Active=&Edge;
                continue;
            }
            Parent[Root(Edge.Face)]=Root(Active->Face);
            if (Edge.End>Active->End) Active=&Edge;
        }
        const int32 Source=Root(0);
        int32 Kept=3;
        for (int32 I=1; I<Count; ++I)
            if (Root(I)==Source)
                for (int32 V=0; V<3; ++V) Faces[Kept++]=Faces[I*3+V];
        Faces.SetNum(Kept);
    }

    static void AddCoplanar(FTSAVSeatingSurface& Surface,const FVector& A,const FVector& B,const FVector& C)
    {
        const auto OnPlane=[&](const FVector& P){return FMath::Abs((P-Surface.Hit)|Surface.Normal)<=.1;};
        if (!OnPlane(A) || !OnPlane(B) || !OnPlane(C)) return;
        const FVector N=((B-A)^(C-A)).GetSafeNormal();
        if (FMath::Abs(N|Surface.Normal)<.99995) return;
        Surface.Triangles.Add(A);
        Surface.Triangles.Add(B);
        Surface.Triangles.Add(C);
    }
}

bool FTSAVSeatingSurface::HasRoom(UWorld* World)
{
    if (World)
        for (TActorIterator<ATSAVModel> It(World); It; ++It)
            if (TSAVSeatingGeometry::IsRoom(**It)) return true;
    return false;
}

bool FTSAVSeatingSurface::Trace(UWorld* World,const FVector& Origin,const FVector& Direction,FString& Error)
{
    TSAVSeatingGeometry::FHit Best;
    return TSAVSeatingGeometry::Closest(*this,Best,World,Origin,Direction,Error);
}

bool FTSAVSeatingSurface::Pick(UWorld* World,const FVector& Origin,const FVector& Direction,
                              bool bSingleTriangle,FString& Error)
{
    using namespace TSAVSeatingGeometry;
    FHit Best;
    if (!Closest(*this,Best,World,Origin,Direction,Error)) return false;
    Triangles.Reset();
    Triangles.Append(Best.Points,3);
    if (bSingleTriangle) return true;
    Visit(*Best.Model,[this](const FTransform& Transform,int32 Count,const auto& Vertex)
    {
        for (int32 I=0; I+2<Count; I+=3)
        {
            const FVector A=Transform.TransformPosition(Vertex(I));
            if (FMath::Abs((A-Hit)|Normal)>.1) continue;
            const FVector B=Transform.TransformPosition(Vertex(I+1));
            const FVector C=Transform.TransformPosition(Vertex(I+2));
            AddCoplanar(*this,A,B,C);
        }
    });
    Connected(Triangles);
    return true;
}

namespace TSAVSeatingGeometry
{
    // Convex half-plane clipper. A triangle clipped to a world rectangle,
    // row strip and seat rectangle needs at most eleven vertices.
    struct FPolygon
    {
        FVector2D P[12];
        int32 Num=0;

        void Clip(int32 Axis,double Cut,bool bGreater)
        {
            if (!Num) return;
            FVector2D Result[12];
            int32 Count=0;
            FVector2D A=P[Num-1];
            bool bInside=bGreater?A[Axis]>=Cut:A[Axis]<=Cut;
            for (int32 I=0; I<Num; ++I)
            {
                const FVector2D B=P[I];
                const bool bNext=bGreater?B[Axis]>=Cut:B[Axis]<=Cut;
                if (bNext!=bInside)
                    Result[Count++]=A+(B-A)*((Cut-A[Axis])/(B[Axis]-A[Axis]));
                if (bNext) Result[Count++]=B;
                A=B;
                bInside=bNext;
            }
            Num=Count;
            for (int32 I=0; I<Count; ++I) P[I]=Result[I];
        }

        void Strip(int32 Axis,double Lo,double Hi)
        {
            Clip(Axis,Lo,true);
            Clip(Axis,Hi,false);
        }

        FBox2D Box() const
        {
            FBox2D B(ForceInit);
            for (int32 I=0; I<Num; ++I) B+=P[I];
            return B;
        }

        double Area() const
        {
            double Sum=0.;
            for (int32 I=2; I<Num; ++I) Sum+=(P[I-1]-P[0])^(P[I]-P[0]);
            return FMath::Abs(Sum)*.5;
        }
    };

    static bool AxisPositions(double Low,double High,double Size,double Pitch,int32 Block,
                              double Aisle,TArray<double>& Out)
    {
        const double Extra=FMath::Max(0.,Size+Aisle-Pitch);
        const double Span=High-Low-Size;
        if (!FMath::IsFinite(Span) || Span>Pitch*500000.) return false;
        double D=0.;
        while (D<=Span+.00001)
        {
            Out.Add(D);
            D+=Pitch;
            if (Block>0 && Out.Num()%Block==0) D+=Extra;
        }
        if (!Out.IsEmpty())
        {
            const double Start=(Low+High-Out.Last())*.5;
            for (double& Center:Out) Center+=Start;
        }
        return true;
    }
}

bool FTSAVSeatingSurface::Layout(const FTSAVSeatingGrid& Grid,TArray<FVector>& Centers,FString& Error,bool bAtHit) const
{
    using namespace TSAVSeatingGeometry;
    Error.Reset();
    Centers.Reset();
    if (Triangles.IsEmpty() || Triangles.Num()%3 || Normal.ContainsNaN() || Normal.Z<.70710678)
    {
        Error=TEXT("Select a floor, landing or ramp first.");
        return false;
    }
    const FBox2D& Crop=Grid.Bounds;
    if (!FMath::IsFinite(Grid.Width+Grid.Depth+Grid.RowPitch+Grid.ColumnPitch+Grid.Yaw+Grid.Aisle+Grid.Margin) ||
        Grid.Width<1. || Grid.Depth<1. || Grid.Limit<=0 || Grid.Aisle<0. || Grid.Margin<0. ||
        (Crop.bIsValid && (Crop.Min.ContainsNaN() || Crop.Max.ContainsNaN())))
    {
        Error=TEXT("Check the size, spacing and limits for this layout.");
        return false;
    }
    if (Grid.RowPitch+.00001<Grid.Depth || Grid.ColumnPitch+.00001<Grid.Width)
    {
        Error=TEXT("Increase the row or seat spacing to fit the furniture.");
        return false;
    }

    const double Radians=FMath::DegreesToRadians(Grid.Yaw);
    const FVector2D Front(FMath::Cos(Radians),FMath::Sin(Radians));
    const FVector2D Right(-Front.Y,Front.X);
    const FVector Ref=Triangles[0];
    auto Project=[&](int32 Base)
    {
        FPolygon Shape;
        for (int32 I=0; I<3; ++I) Shape.P[Shape.Num++]=FVector2D(Triangles[Base+I]);
        if (Crop.bIsValid)
        {
            Shape.Strip(0,Crop.Min.X,Crop.Max.X);
            Shape.Strip(1,Crop.Min.Y,Crop.Max.Y);
        }
        for (int32 I=0; I<Shape.Num; ++I)
        {
            const FVector2D XY=Shape.P[I]-FVector2D(Ref);
            Shape.P[I]=FVector2D(XY|Front,XY|Right);
        }
        return Shape;
    };

    FBox2D Bounds(ForceInit);
    for (int32 I=0; I<Triangles.Num(); I+=3)
    {
        const FPolygon Shape=Project(I);
        for (int32 J=0; J<Shape.Num; ++J) Bounds+=Shape.P[J];
    }
    if (!Bounds.bIsValid)
    {
        Error=TEXT("The marked area misses the selected surface.");
        return false;
    }

    TArray<double> Rows,Columns;
    const double HalfX=Grid.Depth*.5+Grid.Margin, HalfY=Grid.Width*.5+Grid.Margin;
    // Aisles replace the regular gap. Margin reserves space at perimeter edges
    // and holes only, so the spacing between neighbouring seats stays constant.
    if (bAtHit)
    {
        // Manual placement checks the exact same footprint, including cutouts.
        const FVector2D Point=FVector2D(Hit)-FVector2D(Ref);
        Rows.Add(Point|Front);
        Columns.Add(Point|Right);
    }
    else if (!AxisPositions(Bounds.Min.X+Grid.Margin,Bounds.Max.X-Grid.Margin,Grid.Depth,
            Grid.RowPitch,Grid.RowsPerBlock,Grid.Aisle,Rows) ||
        !AxisPositions(Bounds.Min.Y+Grid.Margin,Bounds.Max.Y-Grid.Margin,Grid.Width,
            Grid.ColumnPitch,Grid.ColumnsPerBlock,Grid.Aisle,Columns) ||
        int64(Rows.Num())*Columns.Num()>2000000)
    {
        Error=TEXT("Select a smaller area or increase spacing to preview this layout.");
        return false;
    }

    // Rasterize each face only over the rows it spans, then just the columns
    // under that strip. Accumulate clipped footprint area, rather than testing
    // centres alone. This catches notches and holes wholly inside a footprint.
    struct FCoverage
    {
        double Area=0.;
        uint8 Corners=0;
    };
    TArray<FCoverage> Cells;
    Cells.SetNum(Rows.Num()*Columns.Num());
    for (int32 I=0; I<Triangles.Num() && !Cells.IsEmpty(); I+=3)
    {
        const FPolygon Shape=Project(I);
        if (Shape.Num<3) continue;
        const FBox2D Box=Shape.Box();
        for (int32 R=Algo::LowerBound(Rows,Box.Min.X-HalfX); R<Rows.Num() && Rows[R]<Box.Max.X+HalfX; ++R)
        {
            FPolygon Strip=Shape;
            Strip.Strip(0,Rows[R]-HalfX,Rows[R]+HalfX);
            if (Strip.Num<3) continue;
            const FBox2D Range=Strip.Box();
            for (int32 C=Algo::LowerBound(Columns,Range.Min.Y-HalfY); C<Columns.Num() && Columns[C]<Range.Max.Y+HalfY; ++C)
            {
                FPolygon Piece=Strip;
                Piece.Strip(1,Columns[C]-HalfY,Columns[C]+HalfY);
                if (Piece.Num<3) continue;
                FCoverage& Cell=Cells[R*Columns.Num()+C];
                Cell.Area+=Piece.Area();
                // A duplicate face should never compensate for a missing corner.
                for (int32 V=0; V<Piece.Num && Cell.Corners!=15; ++V)
                {
                    const FVector2D D=Piece.P[V]-FVector2D(Rows[R],Columns[C]);
                    if (FMath::Abs(D.X)>=HalfX-.00001 && FMath::Abs(D.Y)>=HalfY-.00001)
                        Cell.Corners|=uint8(1<<((D.X>0.?1:0)+(D.Y>0.?2:0)));
                }
            }
        }
    }

    const double Needed=4.*HalfX*HalfY;
    const int32 Limit=FMath::Min(Grid.Limit,20000);
    for (int32 R=Rows.Num()-1; R>=0; --R)
        for (int32 C=0; C<Columns.Num(); ++C)
        {
            const FCoverage& Cell=Cells[R*Columns.Num()+C];
            if (Cell.Corners!=15 || Cell.Area<Needed*(1.-1.e-8)) continue;
            const FVector2D XY=Front*Rows[R]+Right*Columns[C];
            const double Z=-(XY.X*Normal.X+XY.Y*Normal.Y)/Normal.Z;
            Centers.Add(Ref+FVector(XY.X,XY.Y,Z));
            if (Centers.Num()==Limit) return true;
        }
    if (!Centers.IsEmpty()) return true;
    Error=TEXT("No complete footprint fits. Reduce size or margin, rotate the rows or pick a larger surface.");
    return false;
}

#if !UE_BUILD_SHIPPING
bool FTSAVSeatingSurface::Review()
{
    using namespace TSAVSeatingGeometry;
    // Validate the same ray path used by the picker under mirroring, rotation
    // and nonuniform scaling. The top landing must win regardless of winding.
    const FTransform Frame(FRotator(0.,35.,0.),FVector(500.,100.,25.),FVector(-2.,3.,.5));
    const FVector Dir(0.,0.,-1.);
    const FVector Start=Frame.TransformPosition(FVector(20.,20.,0.))-Dir*250.;
    const FVector Local=Frame.InverseTransformPosition(Start);
    const FVector LocalDir=Frame.InverseTransformVector(Dir);
    FHit Best;
    for (double Height:{0.,100.,50.})
        Best.Test(Frame,Local,LocalDir,Dir,nullptr,FVector(0,0,Height),FVector(100,0,Height),FVector(0,100,Height));
    if (!FMath::IsNearlyEqual(Best.Distance,200.,.0001) || !Best.Normal.Equals(FVector::UpVector,.0001)) return false;

    FTSAVSeatingSurface Face;
    FTSAVSeatingGrid Grid;
    Grid.Width=Grid.Depth=80.;
    Grid.RowPitch=Grid.ColumnPitch=100.;
    auto Panel=[&](double X,double Y,double EndX,double EndY,double Z=0.,double Slope=0.)
    {
        const FVector A(X,Y,Z+X*Slope), B(EndX,Y,Z+EndX*Slope);
        const FVector C(EndX,EndY,Z+EndX*Slope), D(X,EndY,Z+X*Slope);
        AddCoplanar(Face,A,B,C);
        AddCoplanar(Face,A,D,C);
    };
    TArray<FVector> Centers;
    FString Error;
    // Two slabs share part of an edge. A third touches only at a corner and
    // the fourth is a separate tier directly over the selected surface.
    Panel(0,0,100,300);
    Panel(100,0,300,100);
    Panel(300,100,400,200);
    Panel(0,0,100,300,20.);
    Connected(Face.Triangles);
    if (Face.Triangles.Num()!=12 || !Face.Layout(Grid,Centers,Error) || Centers.Num()!=5) return false;
    Grid.Bounds=FBox2D(FVector2D(0.,0.),FVector2D(100.,200.));
    if (!Face.Layout(Grid,Centers,Error) || Centers.Num()!=2) return false;
    Grid.Bounds.Init();

    // All four corners and the centre of the middle footprint are supported.
    // A little off-centre void must still prevent that seat from being placed.
    Face.Triangles.Reset();
    Panel(0,0,160,300);
    Panel(180,0,300,300);
    Panel(160,0,180,160);
    Panel(160,180,180,300);
    AddCoplanar(Face,FVector(160,300,0),FVector(160,0,0),FVector(0,0,0));
    Connected(Face.Triangles);
    if (Face.Triangles.Num()!=24) return false;
    Grid.Yaw=90.;
    if (!Face.Layout(Grid,Centers,Error) || Centers.Num()!=8) return false;
    for (const auto& P:Centers) if (P.Equals(FVector(150,150,0),.001)) return false;

    Face.Triangles.Reset();
    Face.Normal=FVector(-.1,0.,1.).GetSafeNormal();
    Panel(0,0,200,500,0.,.1);
    Grid.Yaw=0.;
    Grid.ColumnsPerBlock=2;
    Grid.Aisle=120.;
    if (!Face.Layout(Grid,Centers,Error) || Centers.Num()!=8 ||
        !FMath::IsNearlyEqual(Centers[2].Y-Centers[1].Y,200.,.0001)) return false;
    for (const auto& P:Centers) if (!FMath::IsNearlyEqual(P.Z,P.X*.1,.0001)) return false;
    Grid.Limit=3;
    if (!Face.Layout(Grid,Centers,Error) || Centers.Num()!=3) return false;
    Grid.RowPitch=50.;
    return !Face.Layout(Grid,Centers,Error) && Centers.IsEmpty() && !Error.IsEmpty();
}
#endif
