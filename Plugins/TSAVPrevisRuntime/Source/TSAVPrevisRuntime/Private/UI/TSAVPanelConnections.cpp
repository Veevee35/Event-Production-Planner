// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVPanelConnections.h"
#include "UI/TSAVDialogStyle.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"

namespace TSAVPixelMap
{
	using namespace TSAVDialog;
	FLinearColor PortColor(int32 Port)
	{
		static const FLinearColor Palette[]={{.01f,.225f,.47f},{.01f,.29f,.222f},{.34f,.124f,.55f},{.60f,.195f,.041f},
			{.51f,.061f,.19f},{.038f,.245f,.37f},{.22f,.30f,.04f},{.163f,.126f,.54f},{.49f,.095f,.36f},{.02f,.34f,.36f}};
		return Port>0?Palette[(Port-1)%UE_ARRAY_COUNT(Palette)]:Surface;
	}

	// Both views use the same cabinet indices. Positions are source pixels in
	// the canvas and immutable grid coordinates in the audience view.
	struct FGesture
	{
		enum class ETool {Idle, Box, Move, Wire, Pan};
		ETool Tool=ETool::Idle;
		FVector2D First=FVector2D::ZeroVector, Last=FVector2D::ZeroVector;
		FVector2D InitialPan=FVector2D::ZeroVector;
		TArray<bool> Previous;
		int32 OldAnchor=INDEX_NONE;
		bool Physical=false, Add=false, Dragged=false;
		FMap::FSnapshot Start;
		FIntPoint At(const FMap& M,int32 I) const {return Physical?M.Regular(I):M.Points[I];}
		int32 Hit(const FMap& M,FVector2D P) const
		{
			int32 Found=INDEX_NONE;
			for (int32 I=M.Points.Num()-1;I>=0;--I)
			{
				if (!M.Active(I)) continue;
				const auto Delta=P-FVector2D(At(M,I));
				if (Delta.X<0 || Delta.Y<0 || Delta.X>=M.Pixels.X || Delta.Y>=M.Pixels.Y) continue;
				if (!M.bPorts && M.Selected[I]) return I;
				if (Found==INDEX_NONE) Found=I;
			}
			return Found;
		}

		// Intersect the actual segment with each tile. Sparse mouse events,
		// diagonal strokes and displaced panels must use travel order, never
		// array order. Half-open bounds keep shared edges on a single row.
		void Trace(FMap& M,FVector2D End)
		{
			const FVector2D D=End-Last;
			struct FCrossing {int32 Index; double T;};
			TArray<FCrossing,TInlineAllocator<64>> Hits;
			auto Span=[](double O,double V,double Lower,double Upper,double& NearT,double& FarT){
				if (FMath::Abs(V)<1.e-8) return O>=Lower && O<Upper;
				const double A=(Lower-O)/V,B=(Upper-O)/V;
				NearT=FMath::Max(NearT,FMath::Min(A,B));
				FarT=FMath::Min(FarT,FMath::Max(A,B));
				return NearT+1.e-8<FarT;
			};
			for (int32 I:M.Route.Active)
			{
				const auto P=At(M,I);
				double NearT=0.,FarT=1.;
				if (Span(Last.X,D.X,P.X,double(P.X)+M.Pixels.X,NearT,FarT) &&
					Span(Last.Y,D.Y,P.Y,double(P.Y)+M.Pixels.Y,NearT,FarT))
					Hits.Add({I,NearT});
			}
			Hits.Sort([](const FCrossing& A,const FCrossing& B){return A.T==B.T?A.Index>B.Index:A.T<B.T;});
			for (const auto& H:Hits) M.Route.Touch(H.Index);
			const int32 EndIndex=Hit(M,End);
			if (EndIndex!=INDEX_NONE) M.Route.Touch(EndIndex);
			if (!Hits.IsEmpty() || EndIndex!=INDEX_NONE) M.Route.Update();
		}
		void Begin(FMap& M,FVector2D P,bool Ctrl,bool Shift,bool Erase)
		{
			First=Last=P;
			M.Route.Notice.Reset();
			const int32 I=Hit(M,P);
			Start=M.Snapshot();
			Previous=M.Selected;
			OldAnchor=M.Anchor;
			Dragged=false;
			if (M.bPorts)
			{
				Tool=ETool::Wire;
				M.Route.BeginStroke(Erase);
				if (I!=INDEX_NONE) {M.Route.Touch(I); M.Route.Update();}
				return;
			}
			if (!Physical && !Ctrl && !Shift && I!=INDEX_NONE && M.Selected[I])
			{
				Tool=ETool::Move;
				return;
			}
			Tool=ETool::Box;
			Add=Ctrl;
			if (I!=INDEX_NONE) M.Select(I,Ctrl,Shift);
			else if (!Ctrl) {M.Selected.Init(false,M.Points.Num()); M.Anchor=INDEX_NONE;}
		}
		void Drag(FMap& M,FVector2D P,double Scale)
		{
			if (Tool==ETool::Idle || P==Last) return;
			const FVector2D D=P-First;
			if (Tool==ETool::Wire) Trace(M,P);
			else if (Tool==ETool::Pan) M.Pan=InitialPan+D;
			else if (Dragged || D.Size()*Scale>=3.)
			{
				Dragged=true;
				if (Tool==ETool::Box)
				{
					const FVector2D A=First.ComponentMin(P),B=First.ComponentMax(P);
					for (int32 I=0;I<M.Points.Num();++I)
					{
						const FIntPoint Top=At(M,I);
						const bool Inside=Top.X<=B.X && Top.Y<=B.Y && Top.X+M.Pixels.X>A.X && Top.Y+M.Pixels.Y>A.Y;
						M.Selected[I]=M.Active(I) && (Add?Previous[I]!=Inside:Inside);
					}
					M.Anchor=M.Selected.IndexOfByKey(true);
				}
				else if (Tool==ETool::Move)
				{
					const auto Grid=M.bSnap?M.Pixels:FIntPoint(1,1);
					auto Step=[](double V,int32 Pitch){
						return FMath::RoundToInt(FMath::Clamp(V,-2097152.,2097152.)/Pitch)*Pitch;
					};
					M.MoveFrom(Start.Points,FIntPoint(Step(D.X,Grid.X),Step(D.Y,Grid.Y)));
					if (M.Points==Start.Points) M.bStretch=Start.Stretch;
				}
			}
			Last=P;
		}
		void Finish(FMap& M,bool Cancel)
		{
			if (Tool==ETool::Idle) return;
			if (Tool==ETool::Wire)
			{
				if (Cancel) M.Route.CancelStroke();
				else M.Route.EndStroke();
				M.Route.Update();
			}
			if (Cancel)
			{
				if (Tool==ETool::Pan) M.Pan=InitialPan;
				else
				{
					M.Selected=Previous; M.Anchor=OldAnchor;
					M.Points=Start.Points; M.bStretch=Start.Stretch;
				}
			}
			else if ((Tool==ETool::Move && Start.Points!=M.Points) ||
				(Tool==ETool::Wire && Start.Links!=M.Draft.CabinetDataLinks))
				M.Record(MoveTemp(Start));
			Tool=ETool::Idle;
		}
	};

	class SLayout final : public SLeafWidget
	{
		TSharedPtr<FMap> Model;
		FGesture Gesture;
		bool ReadOnly=false;
		FKey Captured;
		double Scale(const FGeometry& G,FVector2D& Base) const
		{
			const FVector2D Bounds(G.GetLocalSize());
			const FVector2D Raster(Gesture.Physical?Model->Draft.Resolution():Model->Size);
			const double Fit=FMath::Max(.000001,FMath::Min((Bounds.X-12.)/Raster.X,(Bounds.Y-12.)/Raster.Y));
			const double Value=Fit*(Gesture.Physical?1.:Model->Zoom);
			Base=(Bounds-Raster*Value)*.5+(Gesture.Physical?FVector2D::ZeroVector:Model->Pan);
			return Value;
		}
		FVector2D Point(const FGeometry& G,const FPointerEvent& Event,double& S) const
		{
			const FVector2D XY=G.AbsoluteToLocal(Event.GetScreenSpacePosition());
			FVector2D Base;
			S=Scale(G,Base);
			return Gesture.Tool==FGesture::ETool::Pan?XY:(XY-Base)/S;
		}
	public:
		SLATE_BEGIN_ARGS(SLayout) {} SLATE_END_ARGS()
		void Construct(const FArguments&,TSharedPtr<FMap> In,bool Physical,bool Preview)
		{
			Model=MoveTemp(In); Gesture.Physical=Physical; ReadOnly=Preview;
			SetClipping(EWidgetClipping::ClipToBounds);
			if (ReadOnly) SetVisibility(EVisibility::HitTestInvisible);
			else ForceVolatile(true);
		}
		virtual FVector2D ComputeDesiredSize(float) const override {return FVector2D(140,90);}
		virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& List,
			int32 Z,const FWidgetStyle&,bool) const override
		{
			const auto& M=*Model;
			FVector2D Base;
			const double S=Scale(G,Base);
			auto Box=[&](int32 L,FVector2D P,FVector2D Ext,FLinearColor Color){
				FSlateDrawElement::MakeBox(List,Z+L,G.ToPaintGeometry(FVector2f(Ext),FSlateLayoutTransform(FVector2f(P))),
					FCoreStyle::Get().GetBrush("WhiteBrush"),ESlateDrawEffect::None,Color);
			};
			const FVector2D Size=FVector2D(Gesture.Physical?M.Draft.Resolution():M.Size)*S;
			const FVector2D Unit(1.,1.);
			Box(0,Base-Unit,Size+Unit*2.,EdgeColor);
			Box(1,Base,Size,Chrome);
			if (!Gesture.Physical && !ReadOnly)
			{
				// Scale the input grid independently of the cabinet count.
				for (int32 X=1;X<16;++X) Box(2,Base+FVector2D(Size.X*X/16,0),{1.,Size.Y},RowFill);
				for (int32 Y=1;Y<9;++Y) Box(2,Base+FVector2D(0,Size.Y*Y/9),{Size.X,1.},RowFill);
			}
			const FVector2D Cell=FVector2D(M.Pixels)*S;
			const double Pad=FMath::Min(.95,Cell.GetMin()*.065);
			const bool Wiring=M.bPorts && !ReadOnly;
			TArray<FVector2f> Path;
			if (Wiring && M.Route.Error.IsEmpty()) Path.SetNumZeroed(M.Route.Count.FindRef(M.Route.Port));
			for (int32 I=0;I<M.Points.Num();++I)
			{
				if (!M.Active(I)) continue;
				const auto P=Base+FVector2D(Gesture.At(M,I))*S;
				const FIntPoint Link=M.Route.Display[I];
				const bool Focus=Wiring && Link.X==M.Route.Port;
				if (Focus && Path.IsValidIndex(Link.Y-1))
					Path[Link.Y-1]=FVector2f(P+Cell*FVector2D(.5,.72));
				if (P.X+Cell.X<0 || P.X>G.GetLocalSize().X || P.Y+Cell.Y<0 || P.Y>G.GetLocalSize().Y) continue;
				const bool Picked=!ReadOnly && !Wiring && M.Selected[I];
				const bool Hover=!ReadOnly && I==M.Hover;
				const bool Bad=(!M.bStretch && M.Outside(I)) || (!M.Route.Error.IsEmpty() && M.Manual(I));
				const int32 L=Picked?7:3;
				const FLinearColor Color=Bad?Danger:Picked?Action:M.Manual(I)?PortColor(Link.X):Surface;
				const bool Border=Picked||Hover||Focus||Bad;
				const double Inset=Pad+(Border?FMath::Min(2.25,Cell.GetMin()*.08):0.);
				if (Border) Box(L,P+Unit*Pad,Cell-Unit*(2.*Pad),Bad?WarmAccent:Hover?Label:Picked?Accent:FLinearColor(.12f,.95f,.83f));
				Box(L+1,P+Unit*Inset,Cell-Unit*(2.*Inset),Color);
				if (Cell.X<22 || Cell.Y<14) continue;
				const bool Detail=Cell.X>=60 && Cell.Y>=47 && !Gesture.Physical;
				const int32 Row=I/M.Draft.Columns+1;
				const int32 Col=(M.Draft.bAudienceOrder?I%M.Draft.Columns:M.Draft.Columns-1-I%M.Draft.Columns)+1;
				auto Caption=[&](const FString& Value,double CenterY,int32 MaxPt,FLinearColor Tint)
				{
					const int32 Pt=FMath::Min(MaxPt,int32(FMath::Min((Cell.X-5.)/(.85*Value.Len()),Cell.Y*.45)));
					if (Pt<6) return;
					const auto XY=P+FVector2D((Cell.X-Value.Len()*.76*Pt)*.5,Cell.Y*CenterY-Pt*.79);
					FSlateDrawElement::MakeText(List,Z+L+2,G.ToPaintGeometry(FVector2f(Cell),FSlateLayoutTransform(FVector2f(XY))),
						Value,FCoreStyle::GetDefaultFontStyle(TEXT("Bold"),Pt),ESlateDrawEffect::None,Tint);
				};
				const auto ID=FString::Printf(TEXT("R%d C%d"),Row,Col);
				const auto Pin=Link.X>0?FString::Printf(TEXT("%d.%d"),Link.X,Link.Y):FString(TEXT("--"));
				if (Wiring)
					Caption(Pin,Focus?.32:.5,Detail?14:10,Label);
				else
				{
					Caption(Cell.X>=57?ID:FString::FromInt(I+1),Detail?.36:.5,Detail?12:9,Label);
					if (Detail) Caption((M.Manual(I)?TEXT("P"):TEXT("A"))+Pin,.67,10,Muted);
				}
			}
			if (!Path.IsEmpty())
			{
				const auto Ink=FLinearColor(.72f,1.f,.91f,.95f);
				const float Radius=FMath::Clamp(float(Cell.GetMin()*.09),1.5f,5.f);
				if (Path.Num()>1)
				{
					FSlateDrawElement::MakeLines(List,Z+11,G.ToPaintGeometry(),Path,ESlateDrawEffect::None,Ink,true,2.f);
					for (int32 K=1;K<Path.Num();++K)
					{
						const auto A=Path[K-1], B=Path[K], D=(B-A).GetSafeNormal();
						if ((B-A).Size()<18.f) continue;
						const FVector2f Mid=(A+B)*.5f, Side(-D.Y,D.X);
						TArray<FVector2f> V={Mid-D*Radius+Side*Radius,Mid+D*Radius,Mid-D*Radius-Side*Radius};
						FSlateDrawElement::MakeLines(List,Z+12,G.ToPaintGeometry(),V,ESlateDrawEffect::None,Ink,true,2.f);
					}
				}
				Box(13,FVector2D(Path[0])-Unit*Radius,Unit*(2.*Radius),WarmAccent);
			}
			if (Gesture.Tool==FGesture::ETool::Box && Gesture.Dragged)
			{
				const FVector2D A=Base+Gesture.First.ComponentMin(Gesture.Last)*S;
				const FVector2D B=Base+Gesture.First.ComponentMax(Gesture.Last)*S;
				Box(14,A,B-A,FLinearColor(.045f,.47f,.95f,.21f));
				TArray<FVector2f> Edges={FVector2f(A),FVector2f(B.X,A.Y),FVector2f(B),FVector2f(A.X,B.Y),FVector2f(A)};
				FSlateDrawElement::MakeLines(List,Z+15,G.ToPaintGeometry(),Edges,ESlateDrawEffect::None,Accent,true,1.5f);
			}
			return Z+16;
		}
		virtual FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E) override
		{
			if (ReadOnly || Gesture.Tool!=FGesture::ETool::Idle) return FReply::Unhandled();
			const FKey Key=E.GetEffectingButton();
			if (Key==EKeys::MiddleMouseButton && !Gesture.Physical)
			{
				Gesture.First=Gesture.Last=G.AbsoluteToLocal(E.GetScreenSpacePosition());
				Gesture.InitialPan=Model->Pan; Gesture.Tool=FGesture::ETool::Pan;
			}
			else
			{
				const bool Erase=Key==EKeys::RightMouseButton;
				if (Key!=EKeys::LeftMouseButton && !(Erase && Model->bPorts)) return FReply::Handled();
				double S;
				Gesture.Begin(*Model,Point(G,E,S),E.IsControlDown(),E.IsShiftDown(),Erase);
			}
			Captured=Key;
			return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this),EFocusCause::Mouse);
		}
		virtual bool SupportsKeyboardFocus() const override {return !ReadOnly;}
		virtual FReply OnMouseMove(const FGeometry& G,const FPointerEvent& E) override
		{
			if (ReadOnly) return FReply::Unhandled();
			double S;
			const auto P=Point(G,E,S);
			if (HasMouseCapture()) Gesture.Drag(*Model,P,S);
			Model->Hover=Gesture.Hit(*Model,P);
			return FReply::Handled();
		}
		virtual void OnMouseLeave(const FPointerEvent& E) override
		{
			Model->Hover=INDEX_NONE;
			SLeafWidget::OnMouseLeave(E);
		}
		virtual FReply OnMouseButtonUp(const FGeometry& G,const FPointerEvent& E) override
		{
			if (Captured!=E.GetEffectingButton() || !HasMouseCapture()) return FReply::Unhandled();
			double S;
			const auto End=Point(G,E,S);
			Gesture.Drag(*Model,End,S);
			Gesture.Finish(*Model,false);
			return FReply::Handled().ReleaseMouseCapture();
		}
		virtual void OnMouseCaptureLost(const FCaptureLostEvent& E) override
		{
			Gesture.Finish(*Model,true);
			SLeafWidget::OnMouseCaptureLost(E);
		}
		virtual FReply OnKeyDown(const FGeometry&,const FKeyEvent& E) override
		{
			if (!HasMouseCapture()) return FReply::Unhandled();
			if (E.GetKey()==EKeys::Escape || (E.GetKey()==EKeys::Z && E.IsControlDown()))
			{
				Gesture.Finish(*Model,true);
				return FReply::Handled().ReleaseMouseCapture();
			}
			return FReply::Handled();
		}
		virtual FReply OnMouseWheel(const FGeometry& G,const FPointerEvent& E) override
		{
			if (ReadOnly || Gesture.Physical || HasMouseCapture()) return FReply::Unhandled();
			const double Old=Model->Zoom;
			const auto Local=G.AbsoluteToLocal(E.GetScreenSpacePosition())-FVector2D(G.GetLocalSize())*.5;
			Model->Zoom=FMath::Clamp(Old*FMath::Pow(1.25,double(E.GetWheelDelta())),1.,48.);
			Model->Pan=Local-(Local-Model->Pan)*(Model->Zoom/Old);
			if (Model->Zoom==1.) Model->FitView();
			return FReply::Handled();
		}
	};
	TSharedRef<SWidget> LayoutView(TSharedPtr<FMap> M,bool Physical,bool ReadOnly)
	{
		return SNew(SLayout,MoveTemp(M),Physical,ReadOnly);
	}

#if !UE_BUILD_SHIPPING
	bool ReviewGestures(FMap& M)
	{
		if (!FRouting::Review() || M.Points.Num()!=40 || M.Invalid()) return false;
		const auto Original=M.Snapshot();
		FGesture Gesture;
		auto Id=[&](int X,int Y){return M.Route.Cell(X,Y);};
		auto At=[&](int X,int Y){return FVector2D(Gesture.At(M,Id(X,Y)))+FVector2D(M.Pixels)*.5;};
		auto Stroke=[&](FVector2D A,FVector2D B,bool Erase=false,bool Cancel=false){
			Gesture.Begin(M,A,false,false,Erase);
			Gesture.Drag(M,B,.5);
			Gesture.Finish(M,Cancel);
		};
		Stroke(At(4,3),At(2,2));
		for (int Y=0;Y<5;++Y) for (int X=0;X<8;++X)
			if (M.Selected[Id(X,Y)]!=(X>=2 && X<=4 && Y>=2 && Y<=3)) return false;
		const FVector2D Start=At(2,2);
		Stroke(Start,Start+FVector2D(190,-195));
		for (int I=0;I<40;++I)
			if (M.Points[I]!=Original.Points[I]+(M.Selected[I]?FIntPoint(192,-192):FIntPoint::ZeroValue)) return false;
		if (M.Draft.CabinetDataLinks!=Original.Links) return false;
		Gesture.Physical=true;
		M.Route.Port=3; M.bPorts=true;
		Gesture.Begin(M,At(7,4),false,false,false);
		Gesture.Drag(M,At(0,4),.5); // Eight cells in one mouse event.
		Gesture.Drag(M,At(0,3),.5);
		Gesture.Drag(M,At(0,4),.5);
		Gesture.Finish(M,false);
		if (M.Route.Count.FindRef(3)!=9 || M.Route.Display[Id(0,3)]!=FIntPoint(3,9)) return false;
		for (int X=0;X<8;++X)
			if (M.Route.Display[Id(X,4)]!=FIntPoint(3,8-X)) return false;
		Stroke(At(2,4),At(5,4),true,true);
		if (M.Route.Count.FindRef(3)!=9) return false;
		Stroke(At(2,4),At(5,4),true);
		if (M.Route.Count.FindRef(3)!=5) return false;
		M.Undo(); M.Undo();
		if (M.Draft.CabinetDataLinks!=Original.Links || M.Points==Original.Points) return false;
		M.Undo();
		if (M.Points!=Original.Points || !M.History.IsEmpty()) return false;
		Gesture.Physical=false;
		Stroke(At(0,2),At(7,2));
		if (M.Route.Count.FindRef(3)!=8 || !M.CanApply()) return false;
		M.Undo();
		M.Route.Port=1;
		M.bPorts=false;
		Gesture.Physical=true;
		Stroke(At(1,1),At(3,2));
		return M.Draft.CabinetDataLinks==Original.Links && M.Points==Original.Points;
	}
#endif
}
