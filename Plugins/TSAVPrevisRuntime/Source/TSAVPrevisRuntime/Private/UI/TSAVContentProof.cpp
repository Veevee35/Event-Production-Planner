// Copyright TSAV. All Rights Reserved.
#include "TSAVContentProof.h"
#include "Engine/Texture.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "TSAVLEDWall.h"
#include "TSAVMediaSurfaceActor.h"
#include "TSAVVideoSwitcher.h"
#include "UI/TSAVDialogStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVProof
{
	using FPolygon=TArray<FVector2D>;
	struct FFace
	{
		FPolygon UV;
		FBox2D Input;
		FBox2D Output;
		FVector2D At(FVector2D P) const
		{
			return Output.Min+(P-Input.Min)/Input.GetSize()*Output.GetSize();
		}
	};
	struct FMap
	{
		TArray<FFace> Faces, Regions;
		bool bRepeated=false;
		double Aspect=1.;
		FString Label;
	};

	static FBox2D Full()
	{
		return FBox2D(FVector2D::ZeroVector,FVector2D(1.,1.));
	}
	static FPolygon Corners(FBox2D R)
	{
		return {R.Min,FVector2D(R.Max.X,R.Min.Y),R.Max,FVector2D(R.Min.X,R.Max.Y)};
	}
	static FPolygon Clip(FPolygon In,int32 Axis,double Edge,bool bGreater)
	{
		FPolygon Out;
		if (In.IsEmpty()) return Out;
		auto A=In.Last();
		auto Inside=[=](FVector2D P){return bGreater?P[Axis]>=Edge:P[Axis]<=Edge;};
		for (auto B:In)
		{
			if (Inside(A)!=Inside(B)) Out.Add(A+(B-A)*((Edge-A[Axis])/(B[Axis]-A[Axis])));
			if (Inside(B)) Out.Add(B);
			A=B;
		}
		return Out;
	}
	static FPolygon Portion(const FFace& Face,const FBox2D& Region)
	{
		if (!Face.Input.Intersect(Region)) return {};
		auto P=Face.UV;
		for (int32 I=0;I<2;++I)
		{
			P=Clip(MoveTemp(P),I,Region.Min[I],true);
			P=Clip(MoveTemp(P),I,Region.Max[I],false);
		}
		return P;
	}
	// Cabinet maps may deliberately repeat part of the same source. Partition
	// those faces once, so repeated pixels can never conceal a clipped logo.
	static void UniqueRegions(FMap& View)
	{
		View.bRepeated=true;
		TArray<const FFace*> Order;
		for (const auto& Face:View.Faces) Order.Add(&Face);
		Order.Sort([](const FFace& A,const FFace& B){return A.Input.Min.X<B.Input.Min.X;});
		TArray<const FFace*> Active;
		for (const auto* Face:Order)
		{
			Active.RemoveAll([&](const FFace* Old){return Old->Input.Max.X<=Face->Input.Min.X;});
			TArray<FPolygon> Parts{Face->UV};
			for (const auto* Old:Active)
			{
				if (Old->Input.Max.Y<=Face->Input.Min.Y || Old->Input.Min.Y>=Face->Input.Max.Y) continue;
				TArray<FPolygon> Outside;
				for (auto& Poly:Parts)
				{
					// Keep the portion outside each successive edge. Only the
					// intersection of all inside half-planes is already covered.
					for (int32 I=0;I<Old->UV.Num() && Poly.Num()>2;++I)
					{
						const auto Origin=Old->UV[I];
						const auto Edge=Old->UV[(I+1)%Old->UV.Num()]-Origin;
						auto Distance=[&](FVector2D Point){return FVector2D::CrossProduct(Edge,Point-Origin);};
						FPolygon In,Out;
						auto A=Poly.Last();
						double Da=Distance(A);
						for (const auto B:Poly)
						{
							const double Db=Distance(B);
							if ((Da<0.)!=(Db<0.))
							{
								const auto P=A+(B-A)*(Da/(Da-Db));
								In.Add(P); Out.Add(P);
							}
							if (Db<0.) Out.Add(B); else In.Add(B);
							A=B; Da=Db;
						}
						if (Out.Num()>2) Outside.Add(MoveTemp(Out));
						Poly=MoveTemp(In);
					}
				}
				Parts=MoveTemp(Outside);
				if (Parts.IsEmpty()) break;
			}
			for (auto& Part:Parts) View.Regions.Add(FFace{MoveTemp(Part),Face->Input,Face->Output});
			// A fully covered face will not add anything to later intersections.
			if (!Parts.IsEmpty()) Active.Add(Face);
		}
	}
	static double Coverage(const FMap& View,const FBox2D& Region)
	{
		if (Region.GetArea()<=0.) return 0.;
		double Total=0.;
		for (const auto& Face:(View.bRepeated?View.Regions:View.Faces))
		{
			const auto P=Portion(Face,Region);
			double Area=0.;
			for (int32 I=0;I<P.Num();++I) Area+=FVector2D::CrossProduct(P[I],P[(I+1)%P.Num()]);
			Total+=.5*FMath::Abs(Area);
		}
		return FMath::Clamp(Total/Region.GetArea(),0.,1.);
	}

	static FMap Layout(ATSAVMediaSurfaceActor& Screen)
	{
		FMap View;
		const auto Size=Screen.GetSurfaceResolutionPixels();
		const auto Canvas=Screen.bUseCanvasMapping?Screen.CanvasResolution:Size;
		const auto Origin=Screen.bUseCanvasMapping?Screen.CanvasPosition:FIntPoint::ZeroValue;
		const auto* Id=Screen.FindComponentByClass<UTSAVSceneObjectComponent>();
		View.Label=Id?Id->DisplayName.ToString():Screen.GetName();
		View.Label+=FString::Printf(TEXT("   /   %d x %d   /   %s"),Size.X,Size.Y,*Screen.VideoBusName.ToString());
		if (Size.X<1 || Size.Y<1 || Canvas.X<1 || Canvas.Y<1 || !Screen.IsCanvasMappingValid()) return View;
		View.Aspect=double(Size.X)/Size.Y;
		auto Rect=[](FIntPoint XY,FIntPoint WH,FIntPoint Entire){
			const FVector2D Denom(Entire.X,Entire.Y);
			return FBox2D(FVector2D(XY.X,XY.Y)/Denom,FVector2D(XY.X+WH.X,XY.Y+WH.Y)/Denom);
		};
		if (auto* Wall=Cast<ATSAVLEDWall>(&Screen))
		{
			for (const auto& Panel:Wall->PanelLinks)
			{
				const int32 Col=Panel.GridPosition.X, Row=Panel.GridPosition.Y;
				auto Poly=Wall->ProofFace(Col,Row);
				if (Poly.IsEmpty() || Panel.CabinetResolution.X<1 || Panel.CabinetResolution.Y<1) continue;
				const auto Cell=Panel.CabinetResolution;
				const FIntPoint Place((Wall->bAudienceOrder?Col:Wall->Columns-1-Col)*Cell.X,Row*Cell.Y);
				const auto Input=Rect(Screen.bUseCanvasMapping?Panel.CanvasPixelPosition:Place,Cell,Canvas);
				for (auto& V:Poly) V=Input.Min+V*Input.GetSize();
				View.Faces.Add(FFace{MoveTemp(Poly),Input,Rect(Place,Cell,Size)});
			}
			if (Screen.bUseCanvasMapping && !Wall->CabinetPixelOffsets.IsEmpty()) UniqueRegions(View);
		}
		else
		{
			const auto Input=Rect(Origin,Size,Canvas);
			View.Faces.Add(FFace{Corners(Input),Input,Full()});
		}
		return View;
	}

	struct FArt
	{
		FString Name;
		TStrongObjectPtr<UTexture> Texture;
	};
	struct FSelection
	{
		TArray<FArt> Images;
		int32 Index=0;
		FBox2D Mark=Full();
		double Aspect() const
		{
			const auto* Image=Images[Index].Texture.Get();
			return FMath::Max(.001,double(Image->GetSurfaceWidth())/FMath::Max(1.,double(Image->GetSurfaceHeight())));
		}
	};
	static const FLinearColor Accent(.2f,.9f,.76f), Alert(1.f,.52f,.16f), Paper(.91f,.95f,1.f);

	class SProofImage final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SProofImage) {}
			SLATE_ARGUMENT(TSharedPtr<FSelection>,Selection)
			SLATE_ARGUMENT(TSharedPtr<FMap>,View)
		SLATE_END_ARGS()
		void Construct(const FArguments& Args)
		{
			Selection=Args._Selection;
			View=Args._View;
			ForceVolatile(true);
			if (!View)
			{
				View=MakeShared<FMap>();
				View->Faces.Add(FFace{Corners(Full()),Full(),Full()});
				bSource=true;
			}
		}
		virtual FVector2D ComputeDesiredSize(float) const override {return FVector2D(340,bSource?250:170);}
		FBox2D Bounds(const FGeometry& G) const
		{
			const double Aspect=bSource?Selection->Aspect():View->Aspect;
			const FVector2D Size=G.GetLocalSize();
			const double W=FMath::Min(Size.X,Size.Y*Aspect);
			const FVector2D Half(.5*W,.5*W/Aspect);
			return FBox2D(.5*Size-Half,.5*Size+Half);
		}
		FVector2D Point(const FGeometry& G,const FPointerEvent& E) const
		{
			const auto Box=Bounds(G);
			const auto Raw=(G.AbsoluteToLocal(E.GetScreenSpacePosition())-Box.Min)/Box.GetSize();
			return FVector2D(FMath::Clamp(Raw.X,0.,1.),FMath::Clamp(Raw.Y,0.,1.));
		}
		virtual FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E) override
		{
			if (!bSource || E.GetEffectingButton()!=EKeys::LeftMouseButton) return FReply::Unhandled();
			Anchor=Point(G,E);
			return FReply::Handled().CaptureMouse(AsShared());
		}
		virtual FReply OnMouseMove(const FGeometry& G,const FPointerEvent& E) override
		{
			if (!HasMouseCapture()) return FReply::Unhandled();
			FBox2D Rect(ForceInit);
			Rect+=Anchor; Rect+=Point(G,E);
			if (Rect.GetArea()>1.e-8) Selection->Mark=Rect;
			return FReply::Handled();
		}
		virtual FReply OnMouseButtonUp(const FGeometry& G,const FPointerEvent& E) override
		{
			if (!HasMouseCapture() || E.GetEffectingButton()!=EKeys::LeftMouseButton) return FReply::Unhandled();
			OnMouseMove(G,E);
			return FReply::Handled().ReleaseMouseCapture();
		}
		virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& Out,
			int32 Layer,const FWidgetStyle&,bool) const override
		{
			FSlateDrawElement::MakeBox(Out,Layer,G.ToPaintGeometry(),FCoreStyle::Get().GetBrush("WhiteBrush"),
				ESlateDrawEffect::None,FLinearColor::Black);
			const auto Box=Bounds(G);
			FSlateBrush Brush;
			Brush.DrawAs=ESlateBrushDrawType::Image;
			Brush.SetResourceObject(Selection->Images[Selection->Index].Texture.Get());
			auto Handle=FSlateApplication::Get().GetRenderer()->GetResourceHandle(Brush,FVector2f(Box.GetSize()),1.f);
			if (!Handle.IsValid()) return Layer;
			TArray<FSlateVertex> Verts;
			TArray<SlateIndex> Indices;
			auto Flush=[&]{
				if (!Indices.IsEmpty()) FSlateDrawElement::MakeCustomVerts(Out,Layer+1,Handle,Verts,Indices,nullptr,0,0,ESlateDrawEffect::IgnoreTextureAlpha);
				Verts.Reset(); Indices.Reset();
			};
			for (const auto& Face:View->Faces)
			{
				if (Verts.Num()+Face.UV.Num()>60000) Flush();
				const int32 First=Verts.Num();
				auto Position=[&](FVector2D UV){return FVector2f(Box.Min+Face.At(UV)*Box.GetSize());};
				for (const auto V:Face.UV)
				{
					Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(G.GetAccumulatedRenderTransform(),
						Position(V),FVector2f(V),FColor::White));
				}
				for (int32 I=2;I<Face.UV.Num();++I)
				{
					Indices.Add(SlateIndex(First)); Indices.Add(SlateIndex(First+I-1)); Indices.Add(SlateIndex(First+I));
				}
				if (Selection->Mark.GetArea()<1.)
				{
					const auto Region=Portion(Face,Selection->Mark);
					if (Region.Num()<3) continue;
					TArray<FVector2f> Outline;
					for (const auto V:Region) Outline.Add(Position(V));
					Outline.Add(Position(Region[0]));
					FSlateDrawElement::MakeLines(Out,Layer+2,G.ToPaintGeometry(),MoveTemp(Outline),
						ESlateDrawEffect::None,Alert,true,1.8f);
				}
			}
			Flush();
			return Layer+2;
		}
	private:
		TSharedPtr<FSelection> Selection;
		TSharedPtr<FMap> View;
		bool bSource=false;
		FVector2D Anchor=FVector2D::ZeroVector;
	};

	static TSharedRef<STextBlock> Label(const FString& S,FLinearColor Color=Paper)
	{
		return SNew(STextBlock).Text(FText::FromString(S)).Font(FCoreStyle::GetDefaultFontStyle("Regular",10))
			.AutoWrapText(true).ColorAndOpacity(Color);
	}
	static TSharedRef<SWidget> Action(const TCHAR* Title,TFunction<void()> Handler)
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(TSAVDialog::Surface)
			.ContentPadding(FMargin(9,5)).OnClicked_Lambda([Handler=MoveTemp(Handler)]{Handler();return FReply::Handled();})
			[Label(Title)];
	}
	TSharedRef<SWidget> Open(ATSAVVideoSwitcher* Router)
	{
		if (!IsValid(Router)) return Label(TEXT("Reopen the switcher."));
		auto State=MakeShared<FSelection>();
		for (const auto& Input:Router->Inputs)
			if (Input.StillTexture && !Input.NotesOwnerId.IsValid() && !Input.bStillUnavailable)
				State->Images.Add(FArt{Input.Label.ToString(),TStrongObjectPtr<UTexture>(Input.StillTexture.Get())});
		if (!State->Images.Num()) return SNew(SBox).WidthOverride(280)
			[Label(TEXT("Choose Load still to add a PNG or JPEG, then reopen Content proof."))];
		State->Index=State->Images.Num()-1;
		const auto Source=SNew(SVerticalBox);
		auto Next=[State](int32 D){
			const int32 N=State->Images.Num();
			State->Index=(State->Index+N+D)%N;
			State->Mark=Full();
		};
		Source->AddSlot().AutoHeight()[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().AutoWidth()[Action(TEXT("<"),[Next]{Next(-1);})]
			+SHorizontalBox::Slot().FillWidth(1).Padding(8,0).VAlign(VAlign_Center)
				[SNew(STextBlock).ColorAndOpacity(Accent).Font(FCoreStyle::GetDefaultFontStyle("Bold",11))
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.Text_Lambda([State]{return FText::FromString(State->Images[State->Index].Name);})]
			+SHorizontalBox::Slot().AutoWidth()[Action(TEXT(">"),[Next]{Next(1);})]];
		Source->AddSlot().AutoHeight().Padding(0,10)[SNew(SProofImage).Selection(State)];
		Source->AddSlot().AutoHeight()[Label(TEXT("Drag around a logo, title or caption. Orange outlines show the visible portions on each display."))];
		Source->AddSlot().AutoHeight().Padding(0,8)[Action(TEXT("Check entire image"),[State]{State->Mark=Full();})];
		Source->AddSlot().AutoHeight()[Label(TEXT("Unfolded display maps at opening. Testing a still leaves all live routes and cabinet assignments unchanged."),FLinearColor(.63f,.78f,.86f))];
		auto List=SNew(SScrollBox);
		int32 Count=0;
		for (TActorIterator<ATSAVMediaSurfaceActor> It(Router->GetWorld());It;++It)
		{
			if (!It->FindComponentByClass<UTSAVSceneObjectComponent>()) continue;
			const auto View=MakeShared<FMap>(Layout(**It));
			++Count;
			List->AddSlot().Padding(0,0,6,4)[Label(View->Label)];
			if (View->Faces.IsEmpty())
			{
				List->AddSlot().Padding(0,0,6,12)[Label(TEXT("Check the display map. No valid output."),Alert)];
				continue;
			}
			List->AddSlot().Padding(0,0,6,4)[SNew(SProofImage).Selection(State).View(View)];
			List->AddSlot().Padding(0,0,6,16)[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",10))
				.ColorAndOpacity_Lambda([State,View]{return FSlateColor(Coverage(*View,State->Mark)<.999999?Alert:Accent);})
				.Text_Lambda([State,View]{
					const double PortionShown=Coverage(*View,State->Mark);
					return FText::FromString(PortionShown>=.999999?FString(TEXT("Fully visible")):
						FString::Printf(TEXT("Clipped   /   %.2f%% visible"),100.*PortionShown));
				})];
		}
		if (!Count) List->AddSlot()[Label(TEXT("Add an LED wall or projection screen."))];
		return SNew(SBox).WidthOverride(800).HeightOverride(470)
			[SNew(SBorder).Padding(14).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(.015f,.025f,.045f))
				[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,12,0)[Source]
					+SHorizontalBox::Slot().FillWidth(1).Padding(12,0,0,0)[List]]];
	}

#if !UE_BUILD_SHIPPING
	bool Verify()
	{
		const FBox2D Logo(FVector2D(.4,.4),FVector2D(.6,.6));
		const FBox2D Left(FVector2D::ZeroVector,FVector2D(.5,1.));
		const FBox2D Right(FVector2D(.5,0.),FVector2D(1.,1.));
		FMap Main,Side,Split;
		Main.Faces.Add(FFace{Corners(Full()),Full(),Full()});
		Side.Faces.Add(FFace{Corners(Left),Left,Full()});
		Split.Faces.Add(FFace{Corners(Right),Right,Left});
		Split.Faces.Add(FFace{Corners(Left),Left,Right});
		const auto UV=Split.Faces[0].At(FVector2D(.75,.5));
		if (!FMath::IsNearlyEqual(Coverage(Main,Logo),1.) || !FMath::IsNearlyEqual(Coverage(Side,Logo),.5) ||
			!FMath::IsNearlyEqual(Coverage(Split,Logo),1.) || !UV.Equals(FVector2D(.25,.5))) return false;
		Side.Faces.Add(FFace{Corners(Left),Left,Right});
		UniqueRegions(Side);
		if (!FMath::IsNearlyEqual(Coverage(Side,Logo),.5)) return false;
		Main.Faces[0].UV.Pop();
		return FMath::IsNearlyEqual(Coverage(Main,Logo),.5);
	}
#endif
}
