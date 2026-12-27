// Copyright TSAV. All Rights Reserved.
#include "TSAVRoomPicker.h"
#include "UI/TSAVCalculation.h"

#include "Core/TSAVUnits.h"
#include "Imports/TSAVModel.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "UI/TSAVDialogStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVRoomPicker
{
    static const FLinearColor Ink(.009f,.019f,.033f),Card(.026f,.047f,.077f),Button(.065f,.112f,.166f),
        Dim(.56f,.69f,.81f),Mint(.13f,.87f,.74f),Gold(1.f,.58f,.17f),Sky(.32f,.73f,1.f);
    // Each pair represents the lower and upper limits of one model axis.
    static const TCHAR* Names[]={TEXT("Bottom wall"),TEXT("Top wall"),TEXT("Left wall"),TEXT("Right wall"),TEXT("Floor"),TEXT("Ceiling")};
    static FString Dimensions(const FVector& V)
    {
        return FString::Printf(TEXT("W %s    D %s    H %s"),*TSAVUnits::Length(V.Y),*TSAVUnits::Length(V.X),*TSAVUnits::Length(V.Z));
    }
    static TSharedRef<STextBlock> Label(const FString& Name,int32 Size=10,FLinearColor Color=Dim,bool bBold=false)
    {
        return SNew(STextBlock).Text(FText::FromString(Name)).AutoWrapText(true).ColorAndOpacity(Color)
            .Font(FCoreStyle::GetDefaultFontStyle(bBold?"Bold":"Regular",Size));
    }
    static TSharedRef<SButton> Action(const FString& Name,TFunction<void()> Click,TFunction<bool()> Highlight={})
    {
        return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,7)).HAlign(HAlign_Center)
            .ButtonColorAndOpacity_Lambda([Highlight]{return Highlight && Highlight()?Mint:Button;})
            .OnClicked_Lambda([Click]{Click();return FReply::Handled();})
            [SNew(STextBlock).Text(FText::FromString(Name)).Font(FCoreStyle::GetDefaultFontStyle("Bold",10))
                .ColorAndOpacity_Lambda([Highlight]{return FSlateColor(Highlight && Highlight()?Ink:FLinearColor::White);})];
    }

    struct FPlaneHit
    {
        double Coord=0.,Area=0.;
        FBox Span=FBox(ForceInit);
    };

    struct FRoom
    {
        FVector Size;
        FBox Limits;
        double Bearing;
        TArray<FPlaneHit> Faces[3];
        int32 Selected=4;
        bool bSnap=true,bReset=false;
        FString Feedback;

        explicit FRoom(const FTSAVModelSpec& Spec) : Size(Spec.SizeCm()), Limits(Spec.RoomBoundsCm()), Bearing(Spec.UpstageDeg)
        {
            TArray<FVector> Points;
            if (!Spec.RoomTrianglesCm(Points)) return;
            // Aggregate coplanar triangles before drawing or ranking. A tiled floor should
            // be as easy to pick as one large polygon, even on a very detailed import.
            TMap<int32,int32> Groups[3];
            for (int32 I=0;I+2<Points.Num();I+=3)
            {
                const FVector A=Points[I],B=Points[I+1],C=Points[I+2];
                const FVector Cross=FVector::CrossProduct(B-A,C-A).GetAbs();
                const int32 Axis=Cross.X>=Cross.Y && Cross.X>=Cross.Z?0:Cross.Y>=Cross.Z?1:2;
                const double Area=Cross[Axis]*.5;
                if (Area<1.e-6 || Cross[Axis]*Cross[Axis]<.9999*Cross.SizeSquared() ||
                    FMath::Max3(A[Axis],B[Axis],C[Axis])-FMath::Min3(A[Axis],B[Axis],C[Axis])>.1) continue;
                const double P=FMath::Clamp((A[Axis]+B[Axis]+C[Axis])/3.,0.,Size[Axis]);
                const int32 Key=FMath::RoundToInt(P*10.);
                auto& List=Faces[Axis];
                int32& Index=Groups[Axis].FindOrAdd(Key,INDEX_NONE);
                if (Index==INDEX_NONE) Index=List.AddDefaulted();
                auto& Face=List[Index];
                Face.Coord+=(P-Face.Coord)*Area/(Area+Face.Area);
                Face.Area+=Area;
                Face.Span+=A; Face.Span+=B; Face.Span+=C;
            }
            for (auto& List:Faces)
            {
                List.Sort([](const FPlaneHit& A,const FPlaneHit& B){return A.Area!=B.Area?A.Area>B.Area:A.Coord<B.Coord;});
                if (List.Num()>256) List.SetNum(256);
            }
        }
        double At(int32 Side) const {return (Side%2?Limits.Max:Limits.Min)[Side/2];}
        double Inset(int32 Side,double Coord) const {return Side%2?Size[Side/2]-Coord:Coord;}
        bool Allowed(int32 Side,double Coord) const
        {
            return Coord>=0 && Coord<=Size[Side/2] && (Side%2?Coord-At(Side-1):At(Side+1)-Coord)>=1.;
        }
        void Pick(int32 Side,double Coord,double Tolerance=0.)
        {
            Selected=Side;
            double Best=Coord;
            bool bHit=false;
            for (const auto& Face:Faces[Side/2])
            {
                if (Tolerance<=0.) break;
                const double Distance=FMath::Abs(Coord-Face.Coord);
                if (Distance<Tolerance && Allowed(Side,Face.Coord))
                {
                    Tolerance=Distance;
                    Best=Face.Coord;
                    bHit=true;
                }
            }
            Coord=Best;
            if (!Allowed(Side,Coord))
            {
                Feedback=TEXT("Keep the planes inside the model and clear of the opposite surface.");
                return;
            }
            bReset=false;
            (Side%2?Limits.Max:Limits.Min)[Side/2]=Coord;
            Feedback=bHit?TEXT("Snapped to a model face."):FString();
        }
        // Rank actual, in-range planes by surface area, restricted to this side
        // of the room. The full list is still available for snapping in the views.
        const FPlaneHit* Candidate(int32 Row) const
        {
            for (const auto& Face:Faces[Selected/2])
                if (Allowed(Selected,Face.Coord) && Inset(Selected,Face.Coord)<=Size[Selected/2]*.5 && Row--==0)
                    return &Face;
            return nullptr;
        }
        void SetBearing(double Degrees)
        {
            if (!FMath::IsFinite(Degrees)) return;
            Bearing=FRotator::ClampAxis(Degrees);
            bReset=false;
            Feedback.Reset();
        }
        FVector LayoutSize() const {return FTSAVModelSpec::LayoutFor(Limits.GetSize(),Bearing);}
        bool Commit(FTSAVModelSpec& Spec)
        {
            if (bReset) {Spec.ResetRoomBounds();return true;}
            if (Spec.SetRoomBoundsCm(Limits))
            {
                Spec.UpstageDeg=Bearing;
                return true;
            }
            Feedback=TEXT("Check the interior dimensions before applying.");
            return false;
        }
    };

    class SSection final : public SLeafWidget
    {
    public:
        SLATE_BEGIN_ARGS(SSection) {}
        SLATE_END_ARGS()
        void Construct(const FArguments&, TSharedRef<FRoom> Data,bool bFront)
        {
            Room=Data;
            Vertical=bFront?2:0;
            SetCursor(EMouseCursor::Crosshairs);
            ForceVolatile(true);
        }
        FVector2D ComputeDesiredSize(float) const override {return FVector2D(360,145);}
        bool SupportsKeyboardFocus() const override {return true;}
        // Keep the picker fixed to the model so turning upstage never moves a picked face.
        struct FView
        {
            FVector2f Min,Max;
            double Scale;
            FView(const FVector2f& Extent,const FRoom& Data,int32 Up)
            {
                Scale=FMath::Min(FMath::Max(1.f,Extent.X-100.f)/Data.Size.Y,FMath::Max(1.f,Extent.Y-58.f)/Data.Size[Up]);
                const FVector2f Half(float(Data.Size.Y*Scale*.5),float(Data.Size[Up]*Scale*.5));
                Min=Extent*.5f-Half;
                Max=Extent*.5f+Half;
            }
            float Map(int32 Axis,double Cm) const {return Axis==1 ? Min.X+float(Cm*Scale) : Max.Y-float(Cm*Scale);}
            double Read(int32 Axis,FVector2f P) const {return (Axis==1 ? P.X-Min.X : Max.Y-P.Y)/Scale;}
        };

        int32 SideAt(const FView& View,FVector2f P) const
        {
            int32 Side=Room->Selected;
            const bool bSameView=Side/2==Vertical || (Vertical==0 && Side/2==1);
            float Distance=bSameView?7.f:TNumericLimits<float>::Max();
            for(int32 I=Vertical==2?4:0;I<(Vertical==2?6:4);++I)
            {
                const bool bWall=I/2==1;
                const float D=FMath::Abs(View.Map(I/2,Room->At(I))-(bWall?P.X:P.Y));
                if (D<Distance) {Side=I;Distance=D;}
            }
            return Side;
        }
        void SetPoint(const FView& View,FVector2f P,int32 Side,bool bSnap)
        {
            const int32 Axis=Side/2;
            Room->Pick(Side,FMath::Clamp(View.Read(Axis,P),0.,Room->Size[Axis]),bSnap?7./View.Scale:0.);
        }
        FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E) override
        {
            if (E.GetEffectingButton()!=EKeys::LeftMouseButton) return FReply::Unhandled();
            const FView View(FVector2f(G.GetLocalSize()),*Room,Vertical);
            const FVector2f P(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
            if (P.X<View.Min.X-10 || P.X>View.Max.X+10 || P.Y<View.Min.Y-10 || P.Y>View.Max.Y+10) return FReply::Handled();
            // Commit the previous numeric field before a click updates the same surface.
            FSlateApplication::Get().SetKeyboardFocus(SharedThis(this),EFocusCause::Mouse);
            DragSide=SideAt(View,P);
            SetPoint(View,P,DragSide,Room->bSnap && !E.IsShiftDown());
            return FReply::Handled().CaptureMouse(SharedThis(this));
        }
        FReply OnMouseMove(const FGeometry& G,const FPointerEvent& E) override
        {
            if (!HasMouseCapture()) return FReply::Unhandled();
            if (!E.IsMouseButtonDown(EKeys::LeftMouseButton)) return FReply::Handled().ReleaseMouseCapture();
            const FView View(FVector2f(G.GetLocalSize()),*Room,Vertical);
            SetPoint(View,FVector2f(G.AbsoluteToLocal(E.GetScreenSpacePosition())),DragSide,Room->bSnap && !E.IsShiftDown());
            return FReply::Handled();
        }
        FReply OnMouseButtonUp(const FGeometry& G,const FPointerEvent& E) override
        {
            if (E.GetEffectingButton()!=EKeys::LeftMouseButton || !HasMouseCapture()) return FReply::Unhandled();
            const FView View(FVector2f(G.GetLocalSize()),*Room,Vertical);
            SetPoint(View,FVector2f(G.AbsoluteToLocal(E.GetScreenSpacePosition())),DragSide,Room->bSnap && !E.IsShiftDown());
            return FReply::Handled().ReleaseMouseCapture();
        }

        int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& Out,
            int32 Layer,const FWidgetStyle&,bool) const override
        {
            const FView View(FVector2f(G.GetLocalSize()),*Room,Vertical);
            const auto Rect=[&](int32 Z,float X,float Y,float W,float H,FLinearColor Color)
            {
                FSlateDrawElement::MakeBox(Out,Layer+Z,G.ToPaintGeometry(FVector2f(W,H),FSlateLayoutTransform(FVector2f(X,Y))),
                    FCoreStyle::Get().GetBrush("WhiteBrush"),ESlateDrawEffect::None,Color);
            };
            const auto Text=[&](float X,float Y,const TCHAR* Caption,FLinearColor Color)
            {
                FSlateDrawElement::MakeText(Out,Layer+7,G.ToPaintGeometry(FVector2f(96,18),FSlateLayoutTransform(FVector2f(X,Y))),
                    FString(Caption),FCoreStyle::GetDefaultFontStyle("Bold",9),ESlateDrawEffect::None,Color);
            };
            const float W=View.Max.X-View.Min.X,H=View.Max.Y-View.Min.Y;
            Rect(0,View.Min.X,View.Min.Y,W,H,FLinearColor(.036f,.061f,.09f));
            for (int32 I=1;I<10;++I)
            {
                Rect(1,View.Min.X+W*I/10.f,View.Min.Y,1,H,Button);
                Rect(1,View.Min.X,View.Min.Y+H*I/10.f,W,1,Button);
            }
            // Edge-on faces retain their real spans. No false wall diagonals from triangulation.
            for (const int32 Axis:{Vertical,1})
            {
                const int32 Across=Axis==1?Vertical:1;
                const auto& Planes=Room->Faces[Axis];
                for (int32 I=0;I<Planes.Num();++I)
                {
                    const auto& Face=Planes[I];
                    const float P=View.Map(Axis,Face.Coord);
                    const float A=View.Map(Across,Face.Span.Min[Across]),B=View.Map(Across,Face.Span.Max[Across]);
                    const float D=FMath::Abs(B-A);
                    if (D<2.f) continue;
                    const FLinearColor Tint(.43f,.62f,.77f,I<6?.85f:I<30?.42f:.18f);
                    if (Axis==1) Rect(2,P,B,1,D,Tint);
                    else Rect(2,A,P,D,1,Tint);
                }
            }
            const float X0=View.Map(1,Room->Limits.Min.Y),X1=View.Map(1,Room->Limits.Max.Y);
            const float Top=View.Map(Vertical,Room->Limits.Max[Vertical]),Bottom=View.Map(Vertical,Room->Limits.Min[Vertical]);
            Rect(3,X0,Top,X1-X0,Bottom-Top,FLinearColor(.035f,.6f,.47f,.14f));
            const auto Color=[&](int32 Side){return Room->Selected==Side?Gold:Mint;};
            for (int32 I=0;I<2;++I)
            {
                const float Y=I?Top:Bottom,X=I?X1:X0;
                const int32 Side=Vertical*2+I;
                Rect(4,X0,Y-1,X1-X0,2,Color(Side));
                Rect(5,(X0+X1)*.5f-12,Y-4,24,8,Color(Side));
                Rect(4,X-1,Top,2,Bottom-Top,Color(2+I));
                if (!Vertical)
                {
                    Rect(5,X-4,(Top+Bottom)*.5f-12,8,24,Color(2+I));
                    Text(I?View.Max.X+6:View.Min.X-39,(View.Min.Y+View.Max.Y)*.5f-7,I?TEXT("RIGHT"):TEXT("LEFT"),Color(2+I));
                }
            }
            const float Mid=(View.Min.X+View.Max.X)*.5f;
            Text(Mid-(Vertical?24:12),View.Min.Y-21,Vertical?TEXT("CEILING"):TEXT("TOP"),Color(2*Vertical+1));
            Text(Mid-(Vertical?18:26),View.Max.Y+6,Vertical?TEXT("FLOOR"):TEXT("BOTTOM"),Color(2*Vertical));
            if (!Vertical)
            {
                const auto Line=[&](TArray<FVector2f> Points,float Thickness)
                {
                    FSlateDrawElement::MakeLines(Out,Layer+6,G.ToPaintGeometry(),MoveTemp(Points),ESlateDrawEffect::None,Sky,true,Thickness);
                };
                const FVector2f Center((X0+X1)*.5f,(Top+Bottom)*.5f);
                const double Radians=FMath::DegreesToRadians(Room->Bearing);
                const FVector2f Forward(float(FMath::Sin(Radians)),float(-FMath::Cos(Radians)));
                const FVector2f Right(-Forward.Y,Forward.X);
                const FVector Layout=Room->LayoutSize();
                const FVector2f Depth=Forward*float(Layout.X*.5*View.Scale),Width=Right*float(Layout.Y*.5*View.Scale);
                if (!FMath::IsNearlyZero(FMath::Fmod(Room->Bearing,90.)))
                    Line({Center+Depth-Width,Center+Depth+Width,Center-Depth+Width,Center-Depth-Width,Center+Depth-Width},1.5f);
                const float Length=FMath::Min(55.f,float(Layout.X*.4*View.Scale));
                const FVector2f Tip=Center+Forward*Length;
                const float Wing=FMath::Min3(9.f,Length*.38f,float(Layout.Y*.2*View.Scale));
                const FVector2f Neck=Tip-Forward*(Wing*1.4f);
                Line({Center-Forward*(Length*.5f),Tip},3.f);
                Line({Neck-Right*Wing,Tip,Neck+Right*Wing},3.f);
            }
            return Layer+7;
        }
    private:
        TSharedPtr<FRoom> Room;
        int32 Vertical=0,DragSide=0;
    };

    class SPicker final : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SPicker) {}
        SLATE_END_ARGS()
        TSharedPtr<FRoom> Room;
        TSharedPtr<SSection> Plan,Front;
        TFunction<void(bool)> Finish;

        bool SupportsKeyboardFocus() const override {return true;}
        FReply OnKeyDown(const FGeometry& G,const FKeyEvent& Event) override
        {
            if (Event.GetKey()!=EKeys::Escape) return SCompoundWidget::OnKeyDown(G,Event);
            if (Finish) Finish(false);
            return FReply::Handled();
        }

        TSharedRef<SWidget> Row(int32 Side)
        {
            return SNew(SHorizontalBox)
                +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)
                [SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,7))
                    .ButtonColorAndOpacity_Lambda([this,Side]{return Room->Selected==Side?Gold:Button;})
                    .OnClicked_Lambda([this,Side]{Room->Selected=Side;Room->Feedback.Reset();return FReply::Handled();})
                    [SNew(STextBlock).Text(FText::FromString(Names[Side])).Font(FCoreStyle::GetDefaultFontStyle("Bold",10))
                        .ColorAndOpacity_Lambda([this,Side]{return FSlateColor(Room->Selected==Side?Ink:FLinearColor::White);})]]
                +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [SNew(SBox).WidthOverride(113)
                    [SNew(SNumericEntryBox<double>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<double>>()).AllowSpin(false).MinValue(0.).MaxValue(TSAVUnits::Short(Room->Size[Side/2]))
                        .MinFractionalDigits(0).MaxFractionalDigits(4)
                        .Value_Lambda([this,Side]{return TSAVUnits::Short(Room->Inset(Side,Room->At(Side)));})
                        .OnValueCommitted_Lambda([this,Side](double Number,ETextCommit::Type)
                        {
                            Room->Pick(Side,Room->Inset(Side,TSAVUnits::ShortCm(Number)));
                        })]]
                +SHorizontalBox::Slot().AutoWidth().Padding(5,0,0,0).VAlign(VAlign_Center)[Label(TSAVUnits::DetailUnit())];
        }

        TSharedRef<SWidget> Plot(bool bFront)
        {
            TSharedPtr<SSection>& Chart=bFront?Front:Plan;
            return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Card).Padding(12,9)
                [SNew(SVerticalBox)
                    +SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
                        +SHorizontalBox::Slot().FillWidth(1)[Label(bFront?TEXT("MODEL ELEVATION"):TEXT("FLOOR PLAN"),10,Mint,true)]
                        +SHorizontalBox::Slot().AutoWidth()[Label(bFront?TEXT("Floor and ceiling"):TEXT("Arrow points upstage"),10,bFront?Dim:Sky)]]
                    +SVerticalBox::Slot().FillHeight(1)[SAssignNew(Chart,SSection,Room.ToSharedRef(),bFront)]];
        }

        TSharedRef<SWidget> Orientation()
        {
            auto Buttons=SNew(SHorizontalBox);
            Buttons->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,12,0)[Label(TEXT("Upstage"),12,Sky,true)];
            int32 Quarter=0;
            for (int32 Side:{1,3,0,2})
            {
                const double Angle=90.*Quarter++;
                Buttons->AddSlot().FillWidth(1).Padding(0,0,5,0)[Action(Names[Side],
                    [this,Angle]{Room->SetBearing(Angle);},
                    [this,Angle]{return Room->Bearing==Angle;})];
            }
            Buttons->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(8,0,7,0)[Label(TEXT("Custom"),10,FLinearColor::White,true)];
            Buttons->AddSlot().AutoWidth().VAlign(VAlign_Center)
                [SNew(SBox).WidthOverride(90)
                    [SNew(SNumericEntryBox<double>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<double>>()).AllowSpin(true).MinValue(-360.).MaxValue(360.)
                        .MinSliderValue(0.).MaxSliderValue(360.).Delta(1.).MaxFractionalDigits(2)
                        .Value_Lambda([this]{return Room->Bearing;})
                        .OnValueChanged_Lambda([this](double Value){Room->SetBearing(Value);})
                        .OnValueCommitted_Lambda([this](double Value,ETextCommit::Type){Room->SetBearing(Value);})]];
            Buttons->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(5,0,0,0)[Label(TEXT("deg"))];
            return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Card).Padding(12,8)
                [SNew(SVerticalBox)
                    +SVerticalBox::Slot().AutoHeight()[Buttons]
                    +SVerticalBox::Slot().AutoHeight().Padding(0,5,0,0)
                    [Label(TEXT("Choose a wall or enter degrees clockwise from the top. The blue outline shows the usable area for an angled layout."))]];
        }

        TSharedRef<SWidget> Inspector()
        {
            auto Controls=SNew(SVerticalBox);
            Controls->AddSlot().AutoHeight()[Label(TEXT("Surface offsets"),14,FLinearColor::White,true)];
            Controls->AddSlot().AutoHeight().Padding(0,3,0,10)[Label(TEXT("Select a surface, then click its position in the view or enter its inset from the outer edge."))];
            for (const int32 Side:{4,5,1,0,2,3})
                Controls->AddSlot().AutoHeight().Padding(0,Side==1?6:0,0,4)[Row(Side)];
            Controls->AddSlot().AutoHeight().Padding(0,9,0,5)
                [SNew(STextBlock).ColorAndOpacity(Gold).Font(FCoreStyle::GetDefaultFontStyle("Bold",11))
                    .Text_Lambda([this]{return FText::FromString(FString(Names[Room->Selected])+TEXT("   /   Model faces"));})];
            Controls->AddSlot().AutoHeight().Padding(0,0,0,5)
                [SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Dim).Font(FCoreStyle::GetDefaultFontStyle("Regular",10))
                    .Text_Lambda([this]{return FText::FromString(Room->Candidate(0)?
                        TEXT("Choose an inset from the largest nearby faces. Check for beams and recesses."):
                        TEXT("No flat faces available here. Drag a limit or enter the inset above."));})];
            for (int32 I=0;I<5;++I)
            {
                Controls->AddSlot().AutoHeight().Padding(0,0,0,3)
                    [SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(9,5)).ButtonColorAndOpacity(Button)
                        .Visibility_Lambda([this,I]{return Room->Candidate(I)?EVisibility::Visible:EVisibility::Collapsed;})
                        .OnClicked_Lambda([this,I]
                        {
                            if (const auto* Face=Room->Candidate(I)) Room->Pick(Room->Selected,Face->Coord);
                            return FReply::Handled();
                        })
                        [SNew(SHorizontalBox)
                            +SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).ColorAndOpacity(FLinearColor::White)
                                .Font(FCoreStyle::GetDefaultFontStyle("Bold",10)).Text_Lambda([this,I]
                                {
                                    const auto* Face=Room->Candidate(I);
                                    if (!Face) return FText::GetEmpty();
                                    return FText::FromString(FString::Printf(TEXT("%s %s   %s"),
                                        *TSAVUnits::Number(TSAVUnits::Short(Room->Inset(Room->Selected,Face->Coord)),3),TSAVUnits::DetailUnit(),
                                        FMath::Abs(Room->At(Room->Selected)-Face->Coord)<.02?TEXT("Selected"):TEXT("")));
                                })]
                            +SHorizontalBox::Slot().AutoWidth()[SNew(STextBlock).ColorAndOpacity(Dim)
                                .Font(FCoreStyle::GetDefaultFontStyle("Regular",10)).Text_Lambda([this,I]
                                {
                                    const auto* Face=Room->Candidate(I);
                                    if (!Face) return FText::GetEmpty();
                                    const double Size=TSAVUnits::ToCm(1.);
                                    return FText::FromString(FString::Printf(TEXT("%.1f sq %s"),Face->Area/(Size*Size),TSAVUnits::DistanceUnit()));
                                })]]];
            }
            return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Card).Padding(13)
                [SNew(SScrollBox)+SScrollBox::Slot().Padding(0,0,6,0)[Controls]];
        }

        void Construct(const FArguments&,const FTSAVModelSpec& Spec)
        {
            Room=MakeShared<FRoom>(Spec);
            ChildSlot
            [SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Ink).Padding(18)
                [SNew(SVerticalBox)
                    +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)
                    [SNew(SHorizontalBox)
                        +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                            [Label(TEXT("Room surfaces"),18,FLinearColor::White,true)]
                        +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(TEXT("Model    ")+Dimensions(Room->Size))]
                        +SHorizontalBox::Slot().AutoWidth().Padding(16,0,0,0)
                            [Action(TEXT("Snap to faces"),[this]{Room->bSnap=!Room->bSnap;},[this]{return Room->bSnap;})]]
                    +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,13)
                        [Label(TEXT("Drag a boundary to the inside face. Hold Shift for free placement. Use the lowest clear ceiling above the rig."))]
                    +SVerticalBox::Slot().FillHeight(1)
                    [SNew(SHorizontalBox)
                        +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,12,0)
                        [SNew(SVerticalBox)
                            +SVerticalBox::Slot().FillHeight(.62f).Padding(0,0,0,10)[Plot(false)]
                            +SVerticalBox::Slot().FillHeight(.38f)[Plot(true)]]
                        +SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(335)[Inspector()]]]
                    +SVerticalBox::Slot().AutoHeight().Padding(0,10,0,0)[Orientation()]
                    +SVerticalBox::Slot().AutoHeight().Padding(0,12,0,0)
                    [SNew(SHorizontalBox)
                        +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                        [SNew(SVerticalBox)
                            +SVerticalBox::Slot().AutoHeight()
                            [SNew(STextBlock).ColorAndOpacity(Mint).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Bold",11))
                                .Text_Lambda([this]{return FText::FromString(TEXT("Event layout    ")+Dimensions(Room->LayoutSize()));})]
                            +SVerticalBox::Slot().AutoHeight()
                            [SNew(STextBlock).ColorAndOpacity(Gold).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular",10))
                                .Text_Lambda([this]{return FText::FromString(Room->Feedback);})]]
                        +SHorizontalBox::Slot().AutoWidth().Padding(8,0)[Action(TEXT("Reset"),[this]
                        {
                            Room->Limits=FBox(FVector::ZeroVector,Room->Size);
                            Room->Bearing=0.;
                            Room->bReset=true;
                            Room->Feedback=TEXT("Apply to clear the surfaces and restore the original orientation.");
                        })]
                        +SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)[Action(TEXT("Cancel"),[this]{if(Finish)Finish(false);})]
                        +SHorizontalBox::Slot().AutoWidth()[Action(TEXT("Apply surfaces"),[this]{if(Finish)Finish(true);},[]{return true;})]]]];
        }
    };

    TSharedRef<SWidget> CreatePicker(const FTSAVModelSpec& Spec)
    {
        return SNew(SPicker,Spec);
    }

    bool Open(const TSharedRef<SWidget>& Parent,FTSAVModelSpec& Spec)
    {
        if (Spec.bStage || Spec.SizeCm().GetMin()<1. || (!Spec.Valid() && !Spec.HasRoomBounds())) return false;
        const auto Panel=StaticCastSharedRef<SPicker>(CreatePicker(Spec));
        auto Window=SNew(SWindow).Title(FText::FromString(TEXT("Room surfaces   /   ")+Spec.Name))
            .SizingRule(ESizingRule::UserSized).SupportsMaximize(true).SupportsMinimize(false).UseOSWindowBorder(true)
            .MinWidth(820).MinHeight(540).ClientSize(FVector2D(1100,710)).AutoCenter(EAutoCenter::PreferredWorkArea)
            [Panel];
        bool bApplied=false;
        // A modal protects the import draft from being replaced while we edit it.
        Panel->Finish=[&](bool bApply)
        {
            if (bApply && !Panel->Room->Commit(Spec)) return;
            bApplied=bApply;
            Window->RequestDestroyWindow();
        };
        Window->SetWidgetToFocusOnActivate(Panel);
        FSlateApplication::Get().AddModalWindow(Window,Parent);
        Panel->Finish=nullptr;
        return bApplied;
    }

#if !UE_BUILD_SHIPPING
    bool Review(const TSharedRef<SWidget>& Picker,FTSAVModelSpec& Spec,const FBox& DesiredBoundsCm)
    {
        const auto Panel=StaticCastSharedRef<SPicker>(Picker);
        auto& Room=*Panel->Room;
        Room.Limits=FBox(FVector::ZeroVector,Room.Size);
        for (int32 I=0;I<6;++I)
        {
            const auto& Chart=I<4?Panel->Plan:Panel->Front;
            const SSection::FView View(FVector2f(680,260),Room,I<4?0:2);
            const double Target=(I%2?DesiredBoundsCm.Max:DesiredBoundsCm.Min)[I/2];
            FVector2f P=(View.Min+View.Max)*.5f;
            (I/2==1?P.X:P.Y)=View.Map(I/2,Target);
            Chart->SetPoint(View,P,I,false);
            if (!FMath::IsNearlyEqual(Room.At(I),Target,.005)) return false;
        }
        const double Original=Room.Bearing;
        Room.SetBearing(-90.);
        if (!Room.Commit(Spec) || Spec.UpstageDeg!=270. || !Spec.HasRoomBounds()) return false;
        Room.SetBearing(26.5);
        if (!Room.Commit(Spec) || Spec.UpstageDeg!=26.5) return false;
        Room.SetBearing(Original);
        if (!Room.Commit(Spec) || !Spec.HasRoomBounds()) return false;
        const auto Result=Spec.RoomBoundsCm();
        return Result.Min.Equals(DesiredBoundsCm.Min,.005) && Result.Max.Equals(DesiredBoundsCm.Max,.005);
    }
#endif
}
