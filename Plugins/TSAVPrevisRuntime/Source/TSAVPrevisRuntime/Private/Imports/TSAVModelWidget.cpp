// Copyright TSAV. All Rights Reserved.
#include "Imports/TSAVModelWidget.h"
#include "UI/TSAVMathField.h"
#include "TSAVRoomPicker.h"
#include "Imports/TSAVRoomBounds.h"
#include "Core/TSAVUnits.h"

#include "Async/Async.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "UI/TSAVDialogStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVModelUI
{
    static const FLinearColor Teal(.13f,.84f,.72f),Dim(.63f,.76f,.87f),Ink(.014f,.026f,.047f),
        Card(.029f,.05f,.084f),Muted(.066f,.113f,.172f),Warning(1.f,.57f,.24f);

    static TSharedRef<STextBlock> Label(const FString& Text,int32 Size=10,FLinearColor Color=Dim)
    {
        return SNew(STextBlock).Text(FText::FromString(Text)).AutoWrapText(true).ColorAndOpacity(Color)
            .Font(FCoreStyle::GetDefaultFontStyle(Size>=13?"Bold":"Regular",Size));
    }

    static TSharedRef<SButton> Button(const FString& Text,TFunction<void()> Action,bool bPrimary=false)
    {
        return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(11,7)).HAlign(HAlign_Center)
            .ButtonColorAndOpacity(bPrimary?Teal:Muted).OnClicked_Lambda([Action]()
            {
                Action();
                return FReply::Handled();
            })[Label(Text,10,bPrimary?Ink:FLinearColor::White)];
    }

    static double Parse(const FText& Text,double Invalid)
    {
        const FString Value=Text.ToString().TrimStartAndEnd();
        double Number=0.;
        return Value.IsNumeric() && LexTryParseString(Number,*Value) && FMath::IsFinite(Number)?Number:Invalid;
    }

    class SModelChoice final : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SModelChoice) {}
        SLATE_END_ARGS()

        void Construct(const FArguments&,FTSAVModelSpec* InValue,bool bIsStage,TFunction<void()> InChanged)
        {
            Value=InValue;
            bStage=bIsStage;
            Changed=MoveTemp(InChanged);
            TSAVUnits::OnChanged().AddSP(this,&SModelChoice::DisplayChanged);
            Rebuild();
        }

    private:
        FTSAVModelSpec* Value=nullptr;
        bool bStage=false;
        bool bWorking=false;
        bool bMeshes=false;
        bool bLibrary=false;
        bool bSaved=false;
        TFunction<void()> Changed;
        TArray<FString> MeshPaths;
        TSharedPtr<SScrollBox> Results;
        TSharedPtr<SEditableTextBox> Calibrate,Mass;
        double CalibrationCm=0;
        bool bChangingUnits=false;
        FString Error;

        FText WeightText() const
        {
            return FText::FromString(Value->MassKg>0 ? TSAVUnits::Number(TSAVUnits::ToWeight(Value->MassKg),4) : FString());
        }

        void DisplayChanged()
        {
            // Change the representation without reimporting or recalibrating geometry.
            TGuardValue<bool> Changing(bChangingUnits,true);
            if (Calibrate && CalibrationCm>0)
                Calibrate->SetText(FText::FromString(TSAVUnits::Number(TSAVUnits::ToDisplay(CalibrationCm),6)));
            if (Mass && Value->MassKg>=0)
                Mass->SetText(WeightText());
        }

        void Updated()
        {
            bSaved=false;
            Error.Reset();
            if (Changed) Changed();
        }

        void Browse()
        {
            if (bWorking) return;
            bWorking=true;
            bLibrary=false;
            bMeshes=false;
            Error.Reset();
            Rebuild();
            // A slow network share or large model must not freeze the main window.
            TWeakPtr<SModelChoice> Self=SharedThis(this);
            Async(EAsyncExecution::ThreadPool,[Self,bIsStage=bStage]()
            {
                auto Pending=MakeShared<FTSAVModelSpec>();
                FString Message;
                const bool bImported=FTSAVModelSpec::Import(FString(),bIsStage,*Pending,Message);
                AsyncTask(ENamedThreads::GameThread,[Self,Pending,Message,bImported]()
                {
                    if (auto Panel=Self.Pin())
                    {
                        Panel->bWorking=false;
                        Panel->Error=Message;
                        if (bImported)
                        {
                            *Panel->Value=MoveTemp(*Pending);
                            Panel->Updated();
                        }
                        Panel->Rebuild();
                    }
                });
            });
        }

        void Filter(const FString& Query)
        {
            Results->ClearChildren();
            int32 Num=0;
            for (const FString& Path : MeshPaths)
            {
                if (!Query.IsEmpty() && !Path.Contains(Query)) continue;
                FString Package,Short;
                if (bLibrary)
                {
                    if (!FPaths::GetBaseFilename(Path).Split(TEXT(" - "),&Package,&Short))
                        Short=FPaths::GetBaseFilename(Path);
                }
                else Path.Split(TEXT("."),&Package,&Short,ESearchCase::CaseSensitive,ESearchDir::FromEnd);
                Results->AddSlot().Padding(0,0,0,3)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle())
                    .ButtonColorAndOpacity(Muted).ContentPadding(FMargin(10,5)).ToolTipText(FText::FromString(Path))
                    .OnClicked_Lambda([this,Path]()
                    {
                        if (bLibrary?FTSAVModelSpec::ReadModel(Path,bStage,*Value,Error):
                            FTSAVModelSpec::UseMesh(Path,bStage,*Value,Error))
                        {
                            bMeshes=false;
                            bLibrary=false;
                            Updated();
                            Rebuild();
                        }
                        return FReply::Handled();
                    })[SNew(SHorizontalBox)
                        +SHorizontalBox::Slot().FillWidth(.4f)[Label(Short,10,FLinearColor::White)]
                        +SHorizontalBox::Slot().FillWidth(.6f)[Label(bLibrary?Package:FPaths::GetPath(Package),9)]]];
                if (++Num==60)
                {
                    Results->AddSlot()[Label(TEXT("Showing 60 matches. Narrow your search for more."))];
                    break;
                }
            }
            if (!Num) Results->AddSlot()[Label(bLibrary?TEXT("No saved matches. Browse for a model, then save a copy to use in future events."):
                TEXT("No matching static meshes. Try a shorter name."))];
            Results->ScrollToStart();
        }

        void Width()
        {
            const double Desired=CalibrationCm;
            const double WidthCm=Value->SizeCm().Y;
            if (Desired<=0 || WidthCm<=0)
            {
                Error=TEXT("Enter the real model width. Rotate the model if its width is zero.");
                return;
            }
            const double Previous=Value->Multiplier;
            Value->Multiplier=Previous*Desired/WidthCm;
            if (!Value->Valid())
            {
                Value->Multiplier=Previous;
                Error=TEXT("Check the model name, inventory details and width.");
                return;
            }
            Updated();
            Rebuild();
        }

        FString Summary() const
        {
            const FVector D=Value->SizeCm();
            return FString::Printf(TEXT("W %s     D %s     H %s"),
                *TSAVUnits::Length(D.Y,3),*TSAVUnits::Length(D.X,3),*TSAVUnits::Length(D.Z,3));
        }

        FString Notice() const
        {
            if (!Error.IsEmpty()) return Error;
            if (Value->Empty()) return FString();
            if (Value->Name.TrimStartAndEnd().IsEmpty()) return TEXT("Give this model a name.");
            if (Value->Key.TrimStartAndEnd().IsEmpty()) return TEXT("Add an inventory ID, or turn off inventory tracking.");
            if (Value->MassKg<0) return FString::Printf(TEXT("Enter a valid weight in %s or leave it blank."),TSAVUnits::WeightUnit());
            if (!Value->Valid()) return FString::Printf(TEXT("Check source units and scale. The longest dimension must be between %s %s and %s."),
                *TSAVUnits::Number(TSAVUnits::Short(.01),6),TSAVUnits::DetailUnit(),*TSAVUnits::Length(2000000.));
            return FString();
        }

        void Details(const TSharedRef<SVerticalBox>& Col)
        {
            auto Units=SNew(SHorizontalBox);
            Units->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,7,0)[SNew(STextBlock).ColorAndOpacity(Dim).Text(FText::FromString(TEXT("File units")))
                .ToolTipText(FText::FromString(TEXT("Match the units used to create this file. This rescales the model. Display units are set once for the app.")))];
            struct FUnit {const TCHAR* Title;double Cm;};
            const FUnit Choices[]={{TEXT("mm"),.1},{TEXT("cm"),1.},{TEXT("m"),100.},{TEXT("in"),2.54},{TEXT("ft"),30.48}};
            for (const auto& Unit:Choices)
            {
                Units->AddSlot().AutoWidth().Padding(0,0,4,0)[Button(Unit.Title,[this,Unit]()
                {
                    Value->UnitCm=Unit.Cm;
                    Value->Multiplier=1.;
                    Updated();
                    Rebuild();
                },FMath::IsNearlyEqual(Value->UnitCm,Unit.Cm,.0001))];
            }
            if (Value->CookedPath.IsEmpty())
            {
                Units->AddSlot().AutoWidth().Padding(5,0,5,0)[Button(Value->bYUp?TEXT("Y up"):TEXT("Z up"),[this]()
                {
                    Value->bYUp=!Value->bYUp;
                    Updated();
                    Rebuild();
                })];
            }
            Units->AddSlot().AutoWidth()[Button(FString::Printf(TEXT("Turn 90 (%d)"),90*Value->Turns),[this]()
            {
                Value->Turns=(Value->Turns+1)%4;
                Updated();
                Rebuild();
            })];
            const FString Info=Value->CookedPath.IsEmpty()?FString::Printf(TEXT("%d triangles embedded"),Value->Triangles):TEXT("Packaged Unreal mesh");
            Col->AddSlot().AutoHeight().Padding(0,7,0,4)[SNew(SHorizontalBox)
                +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(6)
                    .Text(FText::FromString(Value->Name)).HintText(FText::FromString(TEXT("Model name")))
                    .OnTextChanged_Lambda([this](const FText& T){Value->Name=T.ToString().TrimStartAndEnd().Left(96);Updated();})]
                +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(Info)]];
            Col->AddSlot().AutoHeight().Padding(0,5)[Units];
            Col->AddSlot().AutoHeight().Padding(0,4)[SNew(STextBlock).ColorAndOpacity(Teal).AutoWrapText(true)
                .Font(FCoreStyle::GetDefaultFontStyle("Regular",11))
                .Text_Lambda([this]{return FText::FromString(Summary());})];
            if (!bStage)
            {
                Col->AddSlot().AutoHeight().Padding(0,5,0,7)[SNew(SHorizontalBox)
                    +SHorizontalBox::Slot().AutoWidth().Padding(0,0,10,0)
                    [Button(Value->HasRoomBounds()?TEXT("Edit room surfaces"):TEXT("Set room surfaces"),[this]
                    {
                        if (!Value->Valid() && !Value->HasRoomBounds()) {Error=TEXT("Check the model name, scale and inventory ID first.");return;}
                        if (Value->SizeCm().GetMin()<1.) {Error=TEXT("Room surfaces need a model with width, depth and height.");return;}
                        if (TSAVRoomPicker::Open(SharedThis(this),*Value)) {Updated();Rebuild();}
                    },true)]
                    +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                    [SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Dim).Font(FCoreStyle::GetDefaultFontStyle("Regular",10))
                        .Text_Lambda([this]
                        {
                            if (!Value->HasRoomBounds()) return FText::FromString(TEXT("Pick the floor, walls and ceiling, then choose an upstage wall or custom angle."));
                            const auto D=Value->LayoutSizeCm();
                            return FText::FromString(FString::Printf(TEXT("Upstage %s deg    Layout W %s    D %s    H %s"),
                                *TSAVUnits::Number(Value->UpstageDeg,2),*TSAVUnits::Length(D.Y),*TSAVUnits::Length(D.X),*TSAVUnits::Length(D.Z)));
                        })]];
            }
            Col->AddSlot().AutoHeight().Padding(0,5)[SNew(SHorizontalBox)
                +SHorizontalBox::Slot().FillWidth(1)[SAssignNew(Calibrate,STSAVMathText).Padding(6)
                    .HintText_Lambda([]{return FText::FromString(FString::Printf(TEXT("Actual width (%s) to scale all axes"),TSAVUnits::DistanceUnit()));})
                    .OnTextChanged_Lambda([this](const FText& T)
                    {
                        if (!bChangingUnits) CalibrationCm=TSAVUnits::ToCm(Parse(T,-1.));
                    })]
                +SHorizontalBox::Slot().AutoWidth().Padding(5,0)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle())
                    .ButtonColorAndOpacity(Muted).ContentPadding(FMargin(11,7))
                    .OnClicked_Lambda([this]{Width();return FReply::Handled();})
                    [SNew(STextBlock).ColorAndOpacity(FLinearColor::White)
                        .Text_Lambda([]{return FText::FromString(FString::Printf(TEXT("Set width (%s)"),TSAVUnits::DistanceUnit()));})]]];
            auto Inventory=SNew(SHorizontalBox);
            Inventory->AddSlot().AutoWidth().Padding(0,0,9,0)[SNew(SCheckBox)
                .IsChecked(Value->bInventory?ECheckBoxState::Checked:ECheckBoxState::Unchecked)
                .OnCheckStateChanged_Lambda([this](ECheckBoxState State)
                {
                    Value->bInventory=State==ECheckBoxState::Checked;
                    if (!Value->bInventory)
                    {
                        if (Value->Key.IsEmpty()) Value->Key=TEXT("custom-")+FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8);
                        if (Value->MassKg<0) Value->MassKg=0;
                    }
                    Updated();
                    Rebuild();
                })[Label(TEXT("Track in inventory"),10,FLinearColor::White)]];
            if (Value->bInventory)
            {
                Inventory->AddSlot().AutoWidth().VAlign(VAlign_Center)[Label(TEXT("ID"))];
                Inventory->AddSlot().FillWidth(1).Padding(6,0,10,0)[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(5)
                    .Text(FText::FromString(Value->Key)).HintText(FText::FromString(TEXT("Stock ID")))
                    .OnTextChanged_Lambda([this](const FText& T){Value->Key=T.ToString().TrimStartAndEnd().Left(96);Updated();})];
                Inventory->AddSlot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).ColorAndOpacity(Dim)
                    .Text_Lambda([]{return FText::FromString(TSAVUnits::WeightUnit());})];
                Inventory->AddSlot().FillWidth(.52f).Padding(6,0,0,0)[SAssignNew(Mass,STSAVMathText).Padding(5)
                    .Text(WeightText())
                    .HintText(FText::FromString(TEXT("Unknown")))
                    .OnTextChanged_Lambda([this](const FText& T)
                    {
                        if (bChangingUnits) return;
                        const double N=T.IsEmpty()?0.:TSAVUnits::ToKg(Parse(T,-1.));
                        Value->MassKg=(N>=0 && N<=1.e6)?static_cast<float>(N):-1.f;
                        Updated();
                    })];
            }
            Col->AddSlot().AutoHeight().Padding(0,5)[Inventory];
            Col->AddSlot().AutoHeight().Padding(0,5,0,0)[SNew(SHorizontalBox)
                +SHorizontalBox::Slot().AutoWidth().Padding(0,0,9,0)[Button(TEXT("Save to library"),[this]
                {
                    FString SavedName;
                    bSaved=Value->SaveModel(SavedName,Error);
                })]
                +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).AutoWrapText(true)
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular",10)).ColorAndOpacity(Teal)
                    .Text_Lambda([this]{return FText::FromString(bSaved?TEXT("Saved a new copy. Choose Library to reuse it in other events."):
                        TEXT("Each save keeps a new copy, including size and inventory ID."));})]];
        }

        void Rebuild()
        {
            Calibrate.Reset();
            Mass.Reset();
            CalibrationCm=0.;
            auto Col=SNew(SVerticalBox);
            auto Heading=SNew(SHorizontalBox);
            Heading->AddSlot().FillWidth(1).VAlign(VAlign_Center)[Label(bStage?TEXT("Stage model"):TEXT("Venue model"),14,FLinearColor::White)];
            if (!bWorking)
            {
                Heading->AddSlot().AutoWidth().Padding(0,0,5,0)[Button(TEXT("Browse files"),[this]{Browse();},true)];
                Heading->AddSlot().AutoWidth().Padding(0,0,5,0)[Button(bMeshes?TEXT("Hide meshes"):TEXT("Unreal meshes"),[this]
                {
                    bLibrary=false;
                    bMeshes=!bMeshes;
                    if (bMeshes) FTSAVModelSpec::Meshes(MeshPaths);
                    Rebuild();
                })];
                Heading->AddSlot().AutoWidth().Padding(0,0,5,0)[Button(bLibrary?TEXT("Close library"):TEXT("Library"),[this]
                {
                    bMeshes=false;
                    bLibrary=!bLibrary;
                    Error.Reset();
                    if (bLibrary) FTSAVModelSpec::SavedModels(bStage,MeshPaths);
                    Rebuild();
                })];
                if (!Value->Empty())
                    Heading->AddSlot().AutoWidth()[Button(TEXT("Remove"),[this]{*Value=FTSAVModelSpec();Updated();Rebuild();})];
            }
            Col->AddSlot().AutoHeight().Padding(0,0,0,5)[Heading];
            Results.Reset();
            if (bWorking)
                Col->AddSlot().AutoHeight()[Label(TEXT("Choosing and preparing geometry..."),11,Teal)];
            else if (bMeshes || bLibrary)
            {
                Col->AddSlot().AutoHeight().Padding(0,4)[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(6)
                    .HintText(FText::FromString(bLibrary?TEXT("Search your saved models"):TEXT("Search the static meshes shipped with this app")))
                    .OnTextChanged_Lambda([this](const FText& T){if (Results) Filter(T.ToString());})];
                Col->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(152)[SAssignNew(Results,SScrollBox)]];
                Filter(FString());
            }
            else if (!Value->Empty()) Details(Col);
            else
            {
#if PLATFORM_WINDOWS
                Col->AddSlot().AutoHeight()[Label(TEXT("OBJ, STL, GLB and glTF. SKP uses installed SketchUp. FBX, PLY, USD, ABC and BLEND use installed Blender. Up to 500,000 triangles and base colors."))];
#else
                Col->AddSlot().AutoHeight()[Label(TEXT("OBJ, STL, GLB and glTF. Export SketchUp models to GLB or OBJ first. FBX, PLY, USD, ABC and BLEND use installed Blender. Up to 500,000 triangles and base colors."))];
#endif
            }
            Col->AddSlot().AutoHeight().Padding(0,5,0,0)[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular",10))
                .AutoWrapText(true).ColorAndOpacity(Warning).Text_Lambda([this]{return FText::FromString(Notice());})];
            ChildSlot[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Card).Padding(13)[Col]];
        }
    };
}

TSharedRef<SWidget> UTSAVModelWidget::Options(FTSAVModelSpec& Spec,bool bStage,TFunction<void()> OnChanged)
{
    return SNew(TSAVModelUI::SModelChoice,&Spec,bStage,MoveTemp(OnChanged));
}

TSharedRef<SWidget> UTSAVModelWidget::RebuildWidget()
{
    using namespace TSAVModelUI;
    if (auto* Current=Editing.Get())
    {
        Draft=Current->GetSpec();
        bStage=Draft.bStage;
        Placement=Current->GetActorLocation();
    }
    auto Controls=SNew(SHorizontalBox);
    Controls->AddSlot().AutoWidth()[Button(TEXT("Cancel"),[this]{RemoveFromParent();})];
    Controls->AddSlot().FillWidth(1).Padding(10,0)[SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Warning)
        .Text_Lambda([this]{return FText::FromString(Feedback);})];
    if (Editing.IsValid()) Controls->AddSlot().AutoWidth().Padding(0,0,8,0)[Button(TEXT("Place a copy"),[this]{Apply(true);})];
    Controls->AddSlot().AutoWidth()[Button(Editing.IsValid()?TEXT("Apply changes"):TEXT("Place model"),[this]{Apply(false);},true)];
    return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(.002f,.007f,.015f,.84f))
        .HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(15)
        [SNew(SBox).WidthOverride(725).HeightOverride(550)
        [SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Ink).Padding(20)
        [SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)[Label(TEXT("Import and scale"),20,FLinearColor::White)]
            +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)
                [Label(bStage?TEXT("The stage rests on its bottom center. Imported geometry travels with the project."):
                    TEXT("Choose the interior floor, walls and ceiling to fit equipment and extend motor chains. The selected floor becomes the room base."))]
            +SVerticalBox::Slot().FillHeight(1)[SNew(SScrollBox)+SScrollBox::Slot()[Options(Draft,bStage,[this]{Feedback.Reset();})]]
            +SVerticalBox::Slot().AutoHeight().Padding(0,12,0,0)[Controls]]]];
}

void UTSAVModelWidget::Apply(bool bCopy)
{
    if (!Draft.Valid())
    {
        Feedback=TEXT("Choose a model and check the highlighted settings.");
        return;
    }
    auto* Commands=GetGameInstance()?GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>():nullptr;
    if (!GetWorld() || !Commands) return;
    ATSAVModel* Model=Editing.Get();
    if (Model && !bCopy)
    {
        auto* Meta=Model->FindComponentByClass<UTSAVSceneObjectComponent>();
        if (!Meta || Meta->bLocked)
        {
            Feedback=TEXT("Unlock this model in the scene to edit it.");
            return;
        }
        if (!Model->GetActorScale3D().Equals(FVector::OneVector,.001))
        {
            Feedback=TEXT("Reset scene scale to 1 or place a new copy to use true dimensions.");
            return;
        }
    }
    const bool bNew=!Model || bCopy;
    if (bNew)
    {
        FVector Position=Placement;
        if (bCopy) Position.Y+=Draft.SizeCm().Y+25.;
        Model=GetWorld()->SpawnActor<ATSAVModel>(Position,Model?Model->GetActorRotation():FRotator::ZeroRotator);
    }
    FString Before,OldName;
    if (!bNew)
    {
        Before=Model->CaptureTSAVState();
        OldName=Model->GetSpec().Name;
    }
    if (!bStage && Model)
    {
        if(!TSAVRoomBounds::Commit(*Model,Draft,bNew,Feedback))
        {
            if(bNew)Model->Destroy();
            return;
        }
        auto* Info=Model->FindComponentByClass<UTSAVSceneObjectComponent>();
        if(!bNew && Info && Draft.Name!=OldName && Info->DisplayName.ToString()==OldName)
            Commands->SetDisplayName(Model,FText::FromString(Draft.Name));
        if (auto* Local=GetOwningLocalPlayer()) Local->GetSubsystem<UTSAVSelectionSubsystem>()->SelectActor(Model);
        RemoveFromParent();
        return;
    }
    if (!Model || !Model->Configure(Draft))
    {
        if (bNew && Model) Model->Destroy();
        Feedback=TEXT("Could not build this model. Check the source geometry and scale.");
        return;
    }
    auto* Meta=UTSAVSceneObjectComponent::EnsureForActor(Model);
    if (bNew)
    {
        Meta->DisplayName=FText::FromString(Draft.Name);
        if(!Commands->CommitSpawnedActor(Model,FText::FromString(TEXT("Place imported model"))))
        {
            Model->Destroy();
            Feedback=TEXT("This model does not fit within the room. Check scale and surface bounds.");
            return;
        }
    }
    else
    {
        Commands->CommitAppliedActorState(Model,Before,FText::FromString(TEXT("Edit imported model")),&Feedback);
        if(!Feedback.IsEmpty())return;
        if (Draft.Name!=OldName && Meta->DisplayName.ToString()==OldName)
            Commands->SetDisplayName(Model,FText::FromString(Draft.Name));
    }
    if (auto* Local=GetOwningLocalPlayer()) Local->GetSubsystem<UTSAVSelectionSubsystem>()->SelectActor(Model);
    RemoveFromParent();
}
