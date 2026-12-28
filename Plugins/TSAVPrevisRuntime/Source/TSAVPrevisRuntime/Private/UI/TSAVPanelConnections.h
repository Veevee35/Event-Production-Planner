// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Scene/TSAVBackdrop.h"
#include "UI/TSAVPanelRouting68.h"

namespace TSAVPixelMap
{
	// The editor works entirely in absolute source pixels. Only the accepted draft
	// is translated back to a movable screen origin and relative cabinet offsets.
	struct FMap
	{
		FTSAVBackdropSpec Draft;
		FRouting Route;
		bool bPorts=false, bStretch=false;
		double Zoom=1.;
		FVector2D Pan=FVector2D::ZeroVector;
		int32 Hover=INDEX_NONE;
		FIntPoint Size, Pixels;
		TArray<FIntPoint> Points;
		TArray<bool> Selected;
		int32 Anchor=INDEX_NONE;
		bool bSnap=true;
		struct FSnapshot { FIntPoint Size; TArray<FIntPoint> Points, Links; bool Stretch; };
		TArray<FSnapshot> History;

		explicit FMap(const FTSAVBackdropSpec& Input) : Draft(Input), Route(Draft), bStretch(!Input.bUseCanvasMapping), Size(Input.CanvasResolution),
			Pixels(Input.PanelResolutionX,Input.PanelResolutionY)
		{
			if (!Input.bUseCanvasMapping && Input.CabinetPixelOffsets.IsEmpty() && Input.CanvasPosition==FIntPoint::ZeroValue)
				Size=FIntPoint(FMath::Max(Input.Resolution().X,1920),FMath::Max(Input.Resolution().Y,1080));
			Size.X=FMath::Max(1,Size.X);
			Size.Y=FMath::Max(1,Size.Y);
			const int32 N=Input.Columns*Input.Rows;
			Selected.Init(false,N);
			for (int32 I=0; I<N; ++I)
			{
				Points.Add(Input.CanvasPosition+(Input.CabinetPixelOffsets.Num()==N?Input.CabinetPixelOffsets[I]:Regular(I)));
			}
		}
		FMap(const FMap&)=delete;
		FMap& operator=(const FMap&)=delete;
		bool Manual(int32 I) const
		{
			return Draft.CabinetDataLinks.IsValidIndex(I) && Draft.CabinetDataLinks[I].X>0;
		}
		bool WiringValid() const
		{
			return Route.Error.IsEmpty() || !Draft.CabinetDataLinks.ContainsByPredicate([](FIntPoint V){return V.X!=0;});
		}
		bool CanApply() const {return (bStretch || !Invalid()) && WiringValid();}
		void FitView(){ Zoom=1.; Pan=FVector2D::ZeroVector; }
		bool Active(int32 I) const
		{
			return !Draft.PanelEdgeStyles.IsValidIndex(I) || Draft.PanelEdgeStyles[I]!=ETSAVLEDPanelEdgeStyle::Disabled;
		}
		FIntPoint Regular(int32 I) const
		{
			const int32 C=I%Draft.Columns;
			return {(Draft.bAudienceOrder?C:Draft.Columns-1-C)*Pixels.X,(I/Draft.Columns)*Pixels.Y};
		}
		bool Outside(int32 I) const
		{
			const auto P=Points[I];
			return P.X<0 || P.Y<0 || P.X>Size.X-Pixels.X || P.Y>Size.Y-Pixels.Y;
		}
		int32 Invalid() const
		{
			int32 Errors=0;
			for(int32 I=0; I<Points.Num(); ++I) if (Active(I) && Outside(I)) ++Errors;
			return Errors;
		}
		FSnapshot Snapshot() const { return {Size,Points,Draft.CabinetDataLinks,bStretch}; }
		void Record(FSnapshot Before)
		{
			if (History.Num()>=32) History.RemoveAt(0);
			History.Add(MoveTemp(Before));
		}
		void Save() {Record(Snapshot());}
		void Rewire(bool bClear,bool bColumn,bool bReverse)
		{
			auto Before=Snapshot();
			if (bClear) Route.Clear(bColumn);
			else Route.Snake(bColumn,bReverse);
			if (Before.Links!=Draft.CabinetDataLinks) Record(MoveTemp(Before));
		}
		void Undo()
		{
			if (History.IsEmpty()) return;
			Size=History.Last().Size;
			Points=MoveTemp(History.Last().Points);
			Draft.CabinetDataLinks=MoveTemp(History.Last().Links);
			bStretch=History.Last().Stretch;
			History.Pop();
			Route.Notice.Reset();
			Route.Update();
			FitView();
		}
		void Reset(bool bFit)
		{
			Save();
			FitView(); bStretch=false;
			if (bFit) Size=Draft.Resolution();
			for (int32 I=0; I<Points.Num(); ++I) Points[I]=Regular(I);
		}
		void All()
		{
			for (int32 I=0; I<Points.Num(); ++I) Selected[I]=Active(I);
			Anchor=Selected.IndexOfByKey(true);
		}
		void Select(int32 I,bool bControl,bool bShift)
		{
			const int32 W=Draft.Columns;
			if (bShift && Anchor!=INDEX_NONE)
			{
				for (int32 J=0; J<Points.Num(); ++J)
					Selected[J]=Active(J) && FMath::IsWithinInclusive(J%W,FMath::Min(I%W,Anchor%W),FMath::Max(I%W,Anchor%W))
						&& FMath::IsWithinInclusive(J/W,FMath::Min(I/W,Anchor/W),FMath::Max(I/W,Anchor/W));
				return;
			}
			if (!bControl) Selected.Init(false,Points.Num());
			Selected[I]=!Selected[I];
			Anchor=Selected[I]?I:Selected.IndexOfByKey(true);
		}
		FIntPoint Origin() const
		{
			FIntPoint P(MAX_int32,MAX_int32);
			for (int32 I=0; I<Points.Num(); ++I)
				if (Selected[I]) P=P.ComponentMin(Points[I]);
			return P.X==MAX_int32?FIntPoint::ZeroValue:P;
		}
		void MoveFrom(const TArray<FIntPoint>& Start,FIntPoint Delta)
		{
			bStretch=false;
			for (int32 I=0; I<Points.Num(); ++I)
				if (Selected[I]) Points[I]=Start[I]+Delta;
		}
		void Number(int32 Field,int32 Value)
		{
			if (Field<2)
			{
				if (Size[Field]!=Value) { Save(); Size[Field]=Value; bStretch=false; FitView(); }
			}
			else if (Anchor!=INDEX_NONE)
			{
				FIntPoint Delta=FIntPoint::ZeroValue;
				Delta[Field-2]=Value-Origin()[Field-2];
				if (Delta!=FIntPoint::ZeroValue) { Save(); MoveFrom(History.Last().Points,Delta); }
			}
		}
		void Commit(bool Stretch)
		{
			if (Stretch && bStretch && !Draft.bUseCanvasMapping) return;
			Draft.bUseCanvasMapping=!Stretch;
			Draft.CanvasResolution=Size;
			const auto Previous=Selected;
			const int32 OldAnchor=Anchor;
			All();
			Draft.CanvasPosition=Origin();
			Selected=Previous;
			Anchor=OldAnchor;
			bool bRegular=true;
			Draft.CabinetPixelOffsets=Points;
			for (int32 I=0; I<Points.Num(); ++I)
			{
				Draft.CabinetPixelOffsets[I]-=Draft.CanvasPosition;
				bRegular &= Draft.CabinetPixelOffsets[I]==Regular(I);
			}
			// Preserve explicit coordinates if only blank cabinets extend past
			// the input. The compact format checks the entire rectangular wall.
			if (bRegular && int64(Draft.CanvasPosition.X)+int64(Draft.Columns)*Pixels.X<=Size.X &&
				int64(Draft.CanvasPosition.Y)+int64(Draft.Rows)*Pixels.Y<=Size.Y)
				Draft.CabinetPixelOffsets.Reset();
		}
	};

	FLinearColor PortColor(int32 Port);
	TSharedRef<SWidget> LayoutView(TSharedPtr<FMap> Model,bool Physical=false,bool ReadOnly=false);
#if !UE_BUILD_SHIPPING
	bool ReviewGestures(FMap& Model);
#endif
}
