// Copyright TSAV. All Rights Reserved.
#include "Lighting/TSAVLightAim.h"

namespace TSAVLightAim
{
	static bool Before(const FVector& A, const FVector& B)
	{
		// The room faces +X, so stage right is -Y.
		if (A.Y != B.Y) return A.Y < B.Y;
		if (A.X != B.X) return A.X < B.X;
		return A.Z < B.Z;
	}

	TArray<int32> StageOrder(TConstArrayView<FVector> Positions)
	{
		TArray<int32> Order;
		Order.Reserve(Positions.Num());
		for (int32 I=0; I<Positions.Num(); ++I)
		{
			if (Positions[I].ContainsNaN()) return {};
			Order.Add(I);
		}
		Order.StableSort([Positions](int32 A, int32 B) { return Before(Positions[A], Positions[B]); });
		return Order;
	}

	TArray<FVector> LineTargets(TConstArrayView<FVector> Positions, const FVector& Start, const FVector& End,
		bool bCrossShoot)
	{
		if (Start.ContainsNaN() || End.ContainsNaN()) return {};
		TArray<int32> Order=StageOrder(Positions);
		const int32 Count=Order.Num();
		if (Count==0) return {};
		if (Count==1) return { (Start+End)*0.5 };

		// Use the same endpoint first for either drag direction, including when projections tie.
		const bool bReverse=Before(End, Start);
		const FVector& First=bReverse ? End : Start;
		const FVector& Last=bReverse ? Start : End;
		const FVector Axis=Last-First;
		// Matching projected positions in order minimizes the sum of squared beam lengths.
		// A perpendicular row retains stage order, even on a vertical wall.
		Order.StableSort([Positions, Axis](int32 A, int32 B)
		{
			return FVector::DotProduct(Positions[A], Axis) < FVector::DotProduct(Positions[B], Axis);
		});

		TArray<FVector> Targets;
		Targets.SetNumUninitialized(Count);
		for (int32 I=0; I<Count; ++I)
		{
			const int32 Slot=bCrossShoot ? Count-1-I : I;
			Targets[Order[I]]=FMath::Lerp(First, Last, double(Slot)/(Count-1));
		}
		return Targets;
	}

#if !UE_BUILD_SHIPPING
	bool CheckGeometry()
	{
		const TArray<FVector> Row={{0,200,400}, {0,-200,400}, {0,0,400}};
		const TArray<FVector> Ties={{100,0,100}, {0,0,200}, {0,0,100}, {0,0,100}, {0,-200,0}};
		if (StageOrder(Ties)!=TArray<int32>{4,2,3,1,0}) return false;
		const FVector SR(50,-150,0), SL(50,150,0), Middle(50,0,0);
		const TArray<FVector> Even={SL,SR,Middle}, Crossed={SR,SL,Middle};
		if (LineTargets(Row,SR,SL,false)!=Even || LineTargets(Row,SL,SR,false)!=Even ||
			LineTargets(Row,SR,SL,true)!=Crossed || LineTargets(Row,SL,SR,true)!=Crossed) return false;

		const FVector Floor(40,0,0), High(40,0,300);
		if (LineTargets(Row,High,Floor,false)!=TArray<FVector>{High,Floor,FVector(40,0,150)}) return false;
		const TArray<FVector> Diagonal={{30,-1,400}, {-30,1,400}, {10,0,400}, {-10,0,400}};
		const FVector A(-30,-30,0), B(30,30,60);
		const TArray<FVector> Spread=LineTargets(Diagonal,A,B,false);
		if (Spread.Num()!=4 || !Spread[0].Equals(B) || !Spread[1].Equals(A) ||
			!Spread[2].Equals(FVector(10,10,40)) || !Spread[3].Equals(FVector(-10,-10,20))) return false;

		const TArray<FVector> Single={Row[0]};
		return LineTargets(Single,SR,SL,true)==TArray<FVector>{Middle} &&
			LineTargets(Row,SR,SR,false)==TArray<FVector>{SR,SR,SR} &&
			LineTargets({},SR,SL,false).IsEmpty();
	}
#endif
}
